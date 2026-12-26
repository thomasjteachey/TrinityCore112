/*
 * Centurion: death throw.
 *
 * A unit killed by a blow is thrown a few yards away from its killer and its body comes to rest
 * where it lands, for every client alike: a creature flies a server-side arc (the knockback
 * spline), a player gets a knockback packet. The Mados client draws the flight as a limp body
 * (ragdollDeaths); any other client sees the death animation slide along the same arc.
 *
 * How far it is thrown is the overkill: the damage past the victim's last health, as a part of its
 * full health. The Mados client reads the same overkill from the combat packets for the body's own
 * tumble (UnitRagdoll.cpp there), and this server's settings from the world states below.
 *
 * Off unless Centurion.DeathThrow.Enable = 1. See DeathThrow.cpp for who is thrown and how far.
 */

#ifndef TRINITY_DEATHTHROW_H
#define TRINITY_DEATHTHROW_H

#include "Define.h"
#include "Unit.h"

namespace DeathThrow
{
    // The settings a client reckons a throw with, under the ids the Mados client knows them by; any other
    // client keeps them unread.
    // The hardest throw's distance (MaxDistance times Scale) in hundredths of a yard, plus 1: a 0 is a server
    // that says nothing. 1, no distance at all, while nothing is thrown.
    constexpr uint32 WORLD_STATE_DISTANCE = 45100;
    // The overkill that throws hardest, in thousandths of full health.
    constexpr uint32 WORLD_STATE_FULL_OVERKILL = 45101;

    // No setting throws a body further than this many yards.
    constexpr float FARTHEST = 60.0f;

    TC_GAME_API uint32 GetDistanceWorldState();
    TC_GAME_API uint32 GetFullOverkillWorldState();
    // Tells everyone online the two above, after a change; others hear of them on entering a zone.
    TC_GAME_API void SendSettings();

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
