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
#include "World.h"
#include "WorldStatePackets.h"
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

    // A flight goes up this fast for every yard per second along the ground: 20 yards in 1.1 s, 2.8 yards high.
    constexpr float STEEPNESS = 0.55f;
    // A throw shorter than this is none.
    constexpr float SHORTEST = 0.75f;
    // How much ground may rise or fall for every yard of a throw, on top of MaxHeightChange.
    constexpr float SLOPE = 0.35f;

    // How far the hardest throw goes.
    float GetFullDistance()
    {
        float const distance = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxDistance", 20.0f, true) *
            sConfigMgr->GetFloatDefault("Centurion.DeathThrow.Scale", 1.0f, true);
        return distance > 0.0f ? std::min(distance, DeathThrow::FARTHEST) : 0.0f;
    }

    // The overkill, as a part of the victim's full health, that throws that far.
    float GetFullOverkill()
    {
        return std::max(sConfigMgr->GetFloatDefault("Centurion.DeathThrow.FullOverkillPercent", 50.0f, true), 1.0f) / 100.0f;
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

uint32 DeathThrow::GetDistanceWorldState()
{
    float const distance = sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Enable", false, true) ? GetFullDistance() : 0.0f;
    return 1 + uint32(std::lround(distance * 100.0f));
}

uint32 DeathThrow::GetFullOverkillWorldState()
{
    return uint32(std::lround(GetFullOverkill() * 1000.0f));
}

void DeathThrow::SendSettings()
{
    WorldPackets::WorldState::UpdateWorldState distance;
    distance.VariableID = WORLD_STATE_DISTANCE;
    distance.Value = GetDistanceWorldState();
    sWorld->SendGlobalMessage(distance.Write());

    WorldPackets::WorldState::UpdateWorldState fullOverkill;
    fullOverkill.VariableID = WORLD_STATE_FULL_OVERKILL;
    fullOverkill.Value = GetFullOverkillWorldState();
    sWorld->SendGlobalMessage(fullOverkill.Write());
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
    if (!sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Enable", false, true))
        return;

    // Somebody has to have struck the blow: a fall, a drowning or a suicide drops where it is.
    if (!attacker || attacker == victim || !victim->IsInWorld() || !attacker->IsInMap(victim))
        return;

    Blow const* blow = t_blow.Set && t_blow.Victim == victim->GetGUID() ? &t_blow : nullptr;

    // Killed by a script, bled out or burnt down: nothing hit the body, so nothing throws it.
    if (!blow || (blow->Type != DIRECT_DAMAGE && blow->Type != SPELL_DIRECT_DAMAGE))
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
    else if (!sConfigMgr->GetBoolDefault("Centurion.DeathThrow.Players", true, true))
        return;

    // The overkill decides, evenly: a blow that only just kills drops the body where it stood.
    float distance = GetFullDistance() * std::min(blow->Overkill / GetFullOverkill(), 1.0f) * sizeFactor;
    if (distance < SHORTEST)
        return;

    // Straight away from the killer; from a killer standing on the same spot, any way.
    float const away = victim->GetExactDist2d(attacker) > 0.05f
        ? attacker->GetAbsoluteAngle(victim->GetPositionX(), victim->GetPositionY())
        : frand(0.0f, 2.0f * float(M_PI));

    // Never onto ground nobody can reach, into deep water, over a ledge or up a stair: the flight ends short
    // of the first such spot under its whole path, because a body can also come down early. A long throw may
    // follow a slope.
    float const maxChange = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxHeightChange", 2.5f, true);
    Position const from = victim->GetPosition();
    float groundZ = from.GetPositionZ();
    bool known = false;

    if (!GoodGround(victim, from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(), maxChange, groundZ, known))
        return;

    // One step past the end, so that a body never stops with its edge over a drop.
    for (float at = FLIGHT_STEP; at < distance + 2.0f * FLIGHT_STEP; at += FLIGHT_STEP)
    {
        if (!GoodGround(victim, from.GetPositionX() + std::cos(away) * at, from.GetPositionY() + std::sin(away) * at,
            from.GetPositionZ(), maxChange + SLOPE * at, groundZ, known))
        {
            distance = std::min(distance, at - 2.0f * FLIGHT_STEP);
            break;
        }
    }

    if (distance < SHORTEST)
        return;

    // Walls stop it too.
    Position landing = from;
    victim->MovePositionToFirstCollision(landing, distance, away - victim->GetOrientation());

    distance = victim->GetExactDist2d(&landing);
    if (distance < SHORTEST)
        return;

    float const landingChange = maxChange + SLOPE * distance;
    groundZ = landing.GetPositionZ();
    if (!GoodGround(victim, landing.GetPositionX(), landing.GetPositionY(), from.GetPositionZ(), landingChange, groundZ, known) ||
        std::fabs(landing.GetPositionZ() - groundZ) > 1.5f || (!known && !ShortWalk(victim, landing, distance)))
        return;

    float const speedXY = std::sqrt(distance * float(Movement::gravity) / (2.0f * STEEPNESS));
    float const airTime = distance / speedXY;
    float speedZ = speedXY * STEEPNESS;

    if (Player* player = victim->ToPlayer())
    {
        // The player's client flies freely until it meets the ground: aim at the landing spot's height, or the
        // body flies on down a slope and stops short up one. (A creature's flight ends at the spot by itself.)
        speedZ = std::max(speedZ + (landing.GetPositionZ() - from.GetPositionZ()) / airTime, 1.0f);

        player->m_Events.AddEventAtOffset([player, from, mapId = player->GetMapId(), distance, landingChange]()
        {
            CheckPlayerLanding(player, from, mapId, distance, landingChange);
        }, Milliseconds(uint32(airTime * 1000.0f) + 1500));
    }

    victim->KnockbackFrom(victim->GetPositionX() - std::cos(away), victim->GetPositionY() - std::sin(away), speedXY, speedZ);
}
