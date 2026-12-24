/*
 * Centurion: death throw. See DeathThrow.h.
 */

#include "DeathThrow.h"
#include "Config.h"
#include "Creature.h"
#include "DoubleJump.h"
#include "EventProcessor.h"
#include "Log.h"
#include "Map.h"
#include "MovementDefines.h"
#include "MovementTypedefs.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Random.h"
#include "SharedDefines.h"
#include <algorithm>
#include <cmath>

namespace
{
    struct Blow
    {
        ObjectGuid Victim;
        float Overkill = 0.0f;              // damage past the victim's last health, as a part of its full health
        DamageEffectType Type = DIRECT_DAMAGE;
        bool Set = false;
    };

    // Maps update on several threads; a kill and the blow behind it are always on the same one.
    thread_local Blow t_blow;

    // Overkill worth this much of the victim's full health throws hardest. The Mados client counts with the
    // same number (UnitRagdoll.cpp, kFullOverkill).
    constexpr float FULL_OVERKILL = 0.5f;
    constexpr float MAX_SCALE = 5.0f;

    float GetScale()
    {
        float const scale = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.Scale", 1.0f);
        return scale > 0.0f ? std::min(scale, MAX_SCALE) : 0.0f;
    }

    // Water deeper than this hides a body; lava and slime do at any depth.
    constexpr float MAX_WATER_DEPTH = 0.75f;
    constexpr float FLIGHT_STEP = 0.5f;

    // Ground a body may lie on: within maxChange of the height it died at, not under water, and - where the
    // map has the double jump's data - ground a player can walk to. groundZ goes in as the height to look
    // from and comes out as the ground. known is false when the map has no such data.
    bool GoodGround(Unit const* body, float x, float y, float fromZ, float maxChange, float& groundZ, bool& known)
    {
        Map const* map = body->GetMap();
        float const ground = map->GetHeight(body->GetPhaseMask(), x, y, groundZ + 1.5f, true, maxChange + 10.0f);
        if (ground <= INVALID_HEIGHT || std::fabs(ground - fromZ) > maxChange)
            return false;

        groundZ = ground;

        LiquidData liquid;
        if (map->GetLiquidStatus(body->GetPhaseMask(), x, y, ground, MAP_ALL_LIQUIDS, &liquid) != LIQUID_MAP_NO_WATER &&
            liquid.level > ground &&
            (liquid.level - ground > MAX_WATER_DEPTH || (liquid.type_flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME))))
            return false;

        DoubleJump::GroundReach const reach = DoubleJump::CheckGround(body->GetMapId(), x, y, ground);
        known = reach != DoubleJump::GroundReach::NoData;
        return reach != DoubleJump::GroundReach::Unreachable;
    }

    // For maps without that data (dungeons): a short walk joins the two spots.
    bool ShortWalk(Unit const* body, Position const& to, float distance)
    {
        PathGenerator path(body);
        if (!path.CalculatePath(to.GetPositionX(), to.GetPositionY(), to.GetPositionZ()) || path.GetPathType() != PATHFIND_NORMAL)
            return false;

        float length = 0.0f;
        Movement::PointsArray const& points = path.GetPath();
        for (size_t i = 1; i < points.size(); ++i)
            length += (points[i] - points[i - 1]).length();

        return length <= distance * 1.5f + 3.0f;
    }

    // A player's own client flies the arc, and may slide along a wall or slip off an edge on the way. If the
    // body did not come down on good ground near where it was meant to, it goes back to where it died.
    void CheckPlayerLanding(Player* player, Position const& from, uint32 mapId, float distance, float maxChange)
    {
        if (!player->IsInWorld() || player->GetMapId() != mapId || player->getDeathState() != CORPSE || player->GetTransport())
            return;                                         // released or raised in the meantime

        float groundZ = player->GetPositionZ();
        bool known = false;
        if (player->GetExactDist2d(from) <= distance + 2.0f &&
            GoodGround(player, player->GetPositionX(), player->GetPositionY(), from.GetPositionZ(), maxChange + 0.5f, groundZ, known))
            return;

        TC_LOG_DEBUG("entities.unit", "DeathThrow: {} came down at {} on map {}, put back to {}",
            player->GetGUID().ToString(), player->GetPosition().ToString(), mapId, from.ToString());
        player->NearTeleportTo(from);
    }
}

uint32 DeathThrow::GetScaleWorldState()
{
    float const scale = sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Enable", false) ? GetScale() : 0.0f;
    return 1 + uint32(std::lround(scale * 1000.0f));
}

DeathThrow::KillingBlow::KillingBlow(Unit const* victim, uint32 damage, DamageEffectType type)
    : _previousVictim(t_blow.Victim), _previousOverkill(t_blow.Overkill), _previousType(t_blow.Type), _previousSet(t_blow.Set)
{
    uint32 const health = victim->GetHealth();
    uint32 const maxHealth = victim->GetMaxHealth();
    t_blow.Victim = victim->GetGUID();
    t_blow.Overkill = maxHealth && damage > health ? float(damage - health) / float(maxHealth) : 0.0f;
    t_blow.Type = type;
    t_blow.Set = true;
}

DeathThrow::KillingBlow::~KillingBlow()
{
    t_blow.Victim = _previousVictim;
    t_blow.Overkill = _previousOverkill;
    t_blow.Type = _previousType;
    t_blow.Set = _previousSet;
}

void DeathThrow::OnUnitKilled(Unit* attacker, Unit* victim)
{
    if (!sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Enable", false))
        return;

    // Somebody has to have struck the blow: a fall, a drowning or a suicide drops where it is.
    if (!attacker || attacker == victim || !victim->IsInWorld() || !attacker->IsInMap(victim))
        return;

    Blow const* blow = t_blow.Set && t_blow.Victim == victim->GetGUID() ? &t_blow : nullptr;

    // Killed by a script, bled out or burnt down: nothing hit the body, so nothing throws it.
    if (!blow || (blow->Type != DIRECT_DAMAGE && blow->Type != SPELL_DIRECT_DAMAGE))
        return;

    float const scale = GetScale();
    if (scale <= 0.0f)
        return;

    // Not from a seat or a deck, not out of the water, and not a body that is already in the air
    // (a dead flyer falls by itself, a player killed mid-jump keeps the jump).
    if (victim->GetTransport() || victim->GetVehicle() || victim->IsInWater() || victim->IsFalling())
        return;

    float sizeFactor = 1.0f;

    if (Creature const* creature = victim->ToCreature())
    {
        // Bosses die where their scripts expect them; a totem, a trigger and anything rooted to
        // its spot (turrets, plants) is no body to throw; knockback-immune creatures stay immune.
        if (creature->IsTotem() || creature->IsTrigger() || creature->IsVehicle() || creature->isWorldBoss() ||
            creature->IsDungeonBoss() || creature->HasUnitState(UNIT_STATE_ROOT))
            return;

        if (creature->GetCreatureTemplate()->MechanicImmuneMask & (1 << (MECHANIC_KNOCKOUT - 1)))
            return;

        // The bigger the body, the less it moves; past about five times a man's reach, not at all.
        float const reach = creature->GetCombatReach();
        if (reach > 1.5f)
            sizeFactor = 1.5f / reach;

        if (sizeFactor < 0.3f)
            return;
    }
    else if (!sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Players", true))
        return;

    // The overkill decides: a blow that only just kills drops the body where it stood, one that would have
    // killed it half again over throws it hardest. The root makes the distance grow evenly with the overkill.
    float const strength = 1.5f * std::sqrt(std::min(blow->Overkill / FULL_OVERKILL, 1.0f)) * sizeFactor;

    // The scale stretches the whole arc, its length and its height alike, so speeds take its root.
    float const stretch = std::sqrt(scale);
    float speedXY = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.SpeedXY", 7.0f)) * strength * stretch;
    float const speedZ = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.SpeedZ", 5.0f)) * (0.5f + 0.4f * strength) * stretch;
    float const airTime = 2.0f * speedZ / float(Movement::gravity);

    if (airTime < 0.1f || speedXY < 0.5f)
        return;

    float const maxDistance = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxDistance", 6.0f)) * scale;
    float distance = std::min(speedXY * airTime, maxDistance);

    // Straight away from the killer; from a killer standing on the same spot, any way.
    float const away = victim->GetExactDist2d(attacker) > 0.05f
        ? attacker->GetAbsoluteAngle(victim->GetPositionX(), victim->GetPositionY())
        : frand(0.0f, 2.0f * float(M_PI));

    // Never onto ground nobody can reach, into deep water, over a ledge or up a stair: the flight ends short
    // of the first such spot under its whole path, because a body can also come down early.
    float const maxChange = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxHeightChange", 2.5f);
    Position const from = victim->GetPosition();
    float groundZ = from.GetPositionZ();
    bool known = false;

    if (!GoodGround(victim, from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(), maxChange, groundZ, known))
        return;

    // One step past the end, so that a body never stops with its edge over a drop.
    for (float at = FLIGHT_STEP; at < distance + 2.0f * FLIGHT_STEP; at += FLIGHT_STEP)
    {
        if (!GoodGround(victim, from.GetPositionX() + std::cos(away) * at, from.GetPositionY() + std::sin(away) * at,
            from.GetPositionZ(), maxChange, groundZ, known))
        {
            distance = std::min(distance, at - 2.0f * FLIGHT_STEP);
            break;
        }
    }

    if (distance < 0.75f)
        return;

    // Walls stop it too.
    Position landing = from;
    victim->MovePositionToFirstCollision(landing, distance, away - victim->GetOrientation());

    distance = victim->GetExactDist2d(&landing);
    if (distance < 0.75f)
        return;

    groundZ = landing.GetPositionZ();
    if (!GoodGround(victim, landing.GetPositionX(), landing.GetPositionY(), from.GetPositionZ(), maxChange, groundZ, known) ||
        (!known && !ShortWalk(victim, landing, distance)))
        return;

    speedXY = distance / airTime;

    if (Player* player = victim->ToPlayer())
        player->m_Events.AddEventAtOffset([player, from, mapId = player->GetMapId(), distance, maxChange]()
        {
            CheckPlayerLanding(player, from, mapId, distance, maxChange);
        }, Milliseconds(uint32(airTime * 1000.0f) + 1500));

    victim->KnockbackFrom(victim->GetPositionX() - std::cos(away), victim->GetPositionY() - std::sin(away), speedXY, speedZ);
}
