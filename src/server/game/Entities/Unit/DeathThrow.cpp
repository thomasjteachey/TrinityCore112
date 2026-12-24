/*
 * Centurion: death throw. See DeathThrow.h.
 */

#include "DeathThrow.h"
#include "Config.h"
#include "Creature.h"
#include "MovementDefines.h"
#include "MovementTypedefs.h"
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
        float Share = 0.0f;                 // the blow's damage as a part of the victim's full health
        DamageEffectType Type = DIRECT_DAMAGE;
        bool Set = false;
    };

    // Maps update on several threads; a kill and the blow behind it are always on the same one.
    thread_local Blow t_blow;
}

DeathThrow::KillingBlow::KillingBlow(Unit const* victim, uint32 damage, DamageEffectType type)
    : _previousVictim(t_blow.Victim), _previousShare(t_blow.Share), _previousType(t_blow.Type), _previousSet(t_blow.Set)
{
    uint32 const maxHealth = victim->GetMaxHealth();
    t_blow.Victim = victim->GetGUID();
    t_blow.Share = maxHealth ? float(damage) / float(maxHealth) : 1.0f;
    t_blow.Type = type;
    t_blow.Set = true;
}

DeathThrow::KillingBlow::~KillingBlow()
{
    t_blow.Victim = _previousVictim;
    t_blow.Share = _previousShare;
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

    // Bled out or burnt down: nothing hit the body, so nothing throws it.
    if (blow && blow->Type != DIRECT_DAMAGE && blow->Type != SPELL_DIRECT_DAMAGE)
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

    // A blow worth half the victim's health or more throws hardest; a last scratch barely moves it.
    float strength = 1.0f;
    if (blow)
        strength = 0.6f + 0.9f * std::min(blow->Share / 0.5f, 1.0f);

    strength *= frand(0.85f, 1.15f) * sizeFactor;

    float speedXY = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.SpeedXY", 7.0f)) * strength;
    float const speedZ = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.SpeedZ", 5.0f)) * (0.75f + 0.25f * std::min(strength, 1.5f));
    float const airTime = 2.0f * speedZ / float(Movement::gravity);

    if (airTime < 0.1f || speedXY < 0.5f)
        return;

    float const maxDistance = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxDistance", 6.0f));
    float distance = std::min(speedXY * airTime, maxDistance);

    // Straight away from the killer; from a killer standing on the same spot, any way.
    float const away = victim->GetExactDist2d(attacker) > 0.05f
        ? attacker->GetAbsoluteAngle(victim->GetPositionX(), victim->GetPositionY())
        : frand(0.0f, 2.0f * float(M_PI));

    // Where the flight would end: stopped by walls, and never over a ledge or down a stair. A
    // player's own client flies the arc, so the server only allows what it has checked.
    Position landing = victim->GetPosition();
    victim->MovePositionToFirstCollision(landing, distance, away - victim->GetOrientation());

    distance = victim->GetExactDist2d(&landing);
    if (distance < 0.75f)
        return;

    float const maxDrop = sConfigMgr->GetFloatDefault("Centurion.DeathThrow.MaxHeightChange", 2.5f);
    if (std::fabs(landing.GetPositionZ() - victim->GetPositionZ()) > maxDrop)
        return;

    speedXY = distance / airTime;

    victim->KnockbackFrom(victim->GetPositionX() - std::cos(away), victim->GetPositionY() - std::sin(away), speedXY, speedZ);
}
