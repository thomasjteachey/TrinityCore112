/*
 * Centurion: death throw.
 *
 * A unit killed by a blow is thrown a few yards away from its killer and its body comes to rest
 * where it lands, for every client alike: a creature flies a server-side arc (the knockback
 * spline), a player gets a knockback packet. The Mados client draws the flight as a limp body
 * (ragdollDeaths); any other client sees the death animation slide along the same arc.
 *
 * Off unless Centurion.DeathThrow.Enable = 1. See DeathThrow.cpp for who is thrown and how far.
 */

#ifndef TRINITY_DEATHTHROW_H
#define TRINITY_DEATHTHROW_H

#include "Define.h"
#include "Unit.h"

namespace DeathThrow
{
    // The blow Unit::DealDamage is about to kill with. Lives for the length of its Unit::Kill call,
    // so OnUnitKilled can tell a hit from a damage-over-time tick and a graze from a crushing blow.
    class TC_GAME_API KillingBlow
    {
    public:
        KillingBlow(Unit const* victim, uint32 damage, DamageEffectType type);
        ~KillingBlow();

        KillingBlow(KillingBlow const&) = delete;
        KillingBlow& operator=(KillingBlow const&) = delete;

    private:
        ObjectGuid _previousVictim;
        float _previousShare;
        DamageEffectType _previousType;
        bool _previousSet;
    };

    // Called by Unit::Kill right after the victim's death state is set.
    TC_GAME_API void OnUnitKilled(Unit* attacker, Unit* victim);
}

#endif
