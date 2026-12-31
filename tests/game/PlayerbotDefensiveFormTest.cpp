/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */


#include "../tc_catch2.h"

#include "../../src/server/scripts/Playerbot/Pvp/PlayerbotDefensiveForm.h"

using namespace playerbot::DefensiveForm;

namespace
{
constexpr uint32_t TickMs = 500;

// Plays a bot through a fight a tick at a time, the way BuildClassSpellContext
// asks: hold or leave first, then shift in if that is still wanted. The view
// is refilled every tick; only the form is the simulation's own.
template <class Fill>
int CountShifts(bool wolf, uint32_t lengthMs, Fill&& fill, uint32_t* inFormMs = nullptr)
{
    Memory memory;
    bool inForm = false;
    int shifts = 0;
    for (uint32_t now = 1000; now < 1000 + lengthMs; now += TickMs)
    {
        View view;
        view.ready = true;
        fill(view, inForm, now - 1000);
        view.inForm = inForm;
        uint32_t const again = wolf ? WolfAgainMs : BearAgainMs;
        Observe(memory, view, now, again);
        if (inForm && !(wolf ? KeepsWolf(memory, view, now) : KeepsBear(memory, view, now)))
        {
            inForm = view.inForm = false;
            Observe(memory, view, now, again);
        }
        else if (!inForm && (wolf ? WantsWolf(memory, view, now) : WantsBear(memory, view, now)))
        {
            inForm = true;
            ++shifts;
        }
        if (inForm && inFormMs)
            *inFormMs += TickMs;
    }
    return shifts;
}

View Beaten(float healthPct, uint32_t attackers = 1)
{
    View view;
    view.ready = true;
    view.healthPct = healthPct;
    view.attackers = attackers;
    view.chaserDistance = 3.0f;
    view.ownHeal = true;
    return view;
}
}

TEST_CASE("Playerbot defensive form: only for a reason", "[Playerbot]")
{
    Memory const memory;
    REQUIRE(WantsWolf(memory, Beaten(50.0f), 1000));
    REQUIRE(WantsBear(memory, Beaten(40.0f), 1000));

    // Healthy, or nobody on it.
    REQUIRE_FALSE(WantsWolf(memory, Beaten(90.0f), 1000));
    REQUIRE_FALSE(WantsBear(memory, Beaten(90.0f), 1000));
    REQUIRE_FALSE(WantsWolf(memory, Beaten(20.0f, 0), 1000));
    REQUIRE_FALSE(WantsBear(memory, Beaten(20.0f, 0), 1000));

    // Two attackers are reason enough sooner.
    REQUIRE_FALSE(WantsWolf(memory, Beaten(70.0f), 1000));
    REQUIRE(WantsWolf(memory, Beaten(70.0f, 2), 1000));
    REQUIRE_FALSE(WantsBear(memory, Beaten(60.0f), 1000));
    REQUIRE(WantsBear(memory, Beaten(60.0f, 2), 1000));

    // A dying teammate comes first.
    View view = Beaten(40.0f);
    view.allyCritical = true;
    REQUIRE_FALSE(WantsWolf(memory, view, 1000));
    REQUIRE_FALSE(WantsBear(memory, view, 1000));

    // No running with a snare on, no bear with nothing healing it or with an
    // instant heal still in hand.
    view = Beaten(40.0f);
    view.slowed = true;
    REQUIRE_FALSE(WantsWolf(memory, view, 1000));
    view = Beaten(40.0f);
    view.ownHeal = false;
    REQUIRE_FALSE(WantsBear(memory, view, 1000));
    view = Beaten(40.0f);
    view.burstHeal = true;
    REQUIRE_FALSE(WantsBear(memory, view, 1000));
}

TEST_CASE("Playerbot defensive form: a wolf runs until it is clear, then heals", "[Playerbot]")
{
    // It gains four yards a second on a chaser.
    uint32_t inFormMs = 0;
    int const shifts = CountShifts(true, 9000, [distance = 3.0f](View& view, bool inForm, uint32_t) mutable
    {
        distance += inForm ? 4.0f * TickMs / 1000.0f : 0.0f;
        view.healthPct = 50.0f;
        view.chaserDistance = distance;
        view.attackers = distance <= AttackerRange ? 1 : 0;
    }, &inFormMs);
    REQUIRE(shifts == 1);
    REQUIRE(inFormMs >= 4000);
    REQUIRE(inFormMs <= 6000);
}

TEST_CASE("Playerbot defensive form: a wolf that is caught stops running", "[Playerbot]")
{
    Memory memory;
    View view = Beaten(40.0f);
    view.inForm = true;
    Observe(memory, view, 1000, WolfAgainMs);
    view.slowed = true;
    REQUIRE(KeepsWolf(memory, view, 2000));
    REQUIRE_FALSE(KeepsWolf(memory, view, 1000 + WolfMinMs));
}

TEST_CASE("Playerbot defensive form: Bash lets the bear out to heal", "[Playerbot]")
{
    Memory memory;
    View view = Beaten(40.0f);
    view.inForm = true;
    Observe(memory, view, 1000, BearAgainMs);
    REQUIRE(KeepsBear(memory, view, 1500));

    // The only attacker is stunned: out inside the stun, not on the first tick.
    view.attackers = 0;
    Observe(memory, view, 2000, BearAgainMs);
    REQUIRE(KeepsBear(memory, view, 2500));
    REQUIRE_FALSE(KeepsBear(memory, view, 2000 + BearClearMs));

    // One tick out of range is not a reason to waste the shift.
    view.attackers = 1;
    Observe(memory, view, 2500, BearAgainMs);
    REQUIRE(KeepsBear(memory, view, 2000 + BearClearMs));
}

TEST_CASE("Playerbot defensive form: only a charge that gets away counts", "[Playerbot]")
{
    // A lone caster across the field from the warrior on the bot.
    REQUIRE(ChargeGetsAway({ 2.0f, 18.0f, 0 }));
    // Beside the caster stands somebody else.
    REQUIRE_FALSE(ChargeGetsAway({ 2.0f, 18.0f, 1 }));
    // The melee is as near over there, or no farther than it already is.
    REQUIRE_FALSE(ChargeGetsAway({ 2.0f, ChargeClearDistance - 1.0f, 0 }));
    REQUIRE_FALSE(ChargeGetsAway({ 10.0f, 10.0f + ChargeGainDistance - 1.0f, 0 }));
}

TEST_CASE("Playerbot defensive form: a form lost any other way still waits", "[Playerbot]")
{
    Memory memory;
    View view = Beaten(30.0f);
    view.inForm = true;
    Observe(memory, view, 1000, WolfAgainMs);
    view.inForm = false; // walked indoors
    Observe(memory, view, 1500, WolfAgainMs);
    REQUIRE_FALSE(WantsWolf(memory, view, 1500));
    REQUIRE_FALSE(WantsWolf(memory, view, 1500 + WolfAgainMs - 1));
    REQUIRE(WantsWolf(memory, view, 1500 + WolfAgainMs));
}

TEST_CASE("Playerbot defensive form: never in and out, whatever the fight does", "[Playerbot]")
{
    // Everything the rules look at changes at random every tick.
    for (uint32_t seed = 1; seed <= 200; ++seed)
        for (bool wolf : { true, false })
        {
            uint32_t state = seed * 2654435761u;
            auto roll = [&state](uint32_t sides)
            {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                return state % sides;
            };
            int const shifts = CountShifts(wolf, 120000, [&](View& view, bool, uint32_t)
            {
                view.healthPct = float(1 + roll(100));
                view.attackers = roll(3);
                view.chaserDistance = float(roll(40));
                view.slowed = roll(2) != 0;
                view.allyCritical = roll(4) == 0;
                view.ownHeal = roll(2) != 0;
                view.burstHeal = roll(2) != 0;
            });
            // The old rule shifted every other tick: 120 times here.
            REQUIRE(shifts >= 1);
            REQUIRE(shifts <= int(120000 / (wolf ? WolfAgainMs : BearAgainMs)) + 1);
        }
}
