/*
 * Centurion: death throw.
 *
 * A unit killed by a blow is thrown a few yards away from its killer and its body comes to rest
 * where it lands, for every client alike: a creature flies a server-side arc (the knockback
 * spline), a player gets a knockback packet. The Mados client draws the flight as a limp body
 * (ragdollDeaths); any other client sees the death animation slide along the same arc.
 *
 * How hard it is thrown is the overkill: the damage past the victim's last health, as a part of its
 * full health. The Mados client reads the same overkill from the combat packets for the body's own
 * tumble (UnitRagdoll.cpp there), and the server's scale from the world state below.
 *
 * Off unless Centurion.DeathThrow.Enable = 1. See DeathThrow.cpp for who is thrown and how far.
 */

#ifndef TRINITY_DEATHTHROW_H
#define TRINITY_DEATHTHROW_H

#include "Define.h"
#include "Unit.h"

namespace DeathThrow
{
    // Tells the client Centurion.DeathThrow.Scale. The id is the Mados client's too. No client shows it
    // or needs it: one that does not know it keeps it unread.
    constexpr uint32 WORLD_STATE_SCALE = 45100;

    // 1 + the scale in thousandths, so that 0 stays "this server says nothing" (which means a scale of 1).
    // While nothing is thrown the scale told is 0.
    TC_GAME_API uint32 GetScaleWorldState();

    // The blow Unit::DealDamage is about to kill with. Lives for the length of its Unit::Kill call,
    // so OnUnitKilled can tell a hit from a damage-over-time tick and a graze from a crushing blow.
    // Made while the victim still has its last health.
    class TC_GAME_API KillingBlow
    {
    public:
        KillingBlow(Unit const* victim, uint32 damage, DamageEffectType type);
        ~KillingBlow();

        KillingBlow(KillingBlow const&) = delete;
        KillingBlow& operator=(KillingBlow const&) = delete;

    private:
        ObjectGuid _previousVictim;
        float _previousOverkill;
        DamageEffectType _previousType;
        bool _previousSet;
    };

    // Called by Unit::Kill right after the victim's death state is set.
    TC_GAME_API void OnUnitKilled(Unit* attacker, Unit* victim);
}

#endif
