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

#include "../../src/server/game/Miscellaneous/DispelMemory.h"

using DispelMemory::Ledger;

namespace
{
constexpr uint64 Rogue = 1, Hunter = 2, OtherHunter = 3;
constexpr uint32 Mark = 14325, Poison = 11354;
constexpr uint64 RecastHoldMs = 12000, DispelHoldMs = 8000;   // as in PlayerbotPvpCore.cpp

bool Held(Ledger const& ledger, uint64 owner, uint32 spellId, uint64 windowMs, uint64 nowMs)
{
    for (DispelMemory::Removal const& removal : ledger.Recent(Rogue, windowMs, nowMs))
        if (removal.Owner == owner && removal.SpellId == spellId)
            return true;
    return false;
}

struct Exchange
{
    int Casts = 0;
    int Dispels = 0;
};

// A hunter and a paladin with a global cooldown each and nothing better to do.
// casterWaits: false for a person, who marks again whenever they like.
Exchange PlayMark(uint64 lengthMs, bool casterWaits)
{
    Ledger ledger;
    Exchange result;
    bool marked = false;
    for (uint64 now = 100000; now < 100000 + lengthMs; now += 1500)
    {
        if (!marked && !(casterWaits && Held(ledger, Hunter, Mark, RecastHoldMs, now)))
        {
            marked = true;
            ++result.Casts;
        }
        if (marked && !Held(ledger, Hunter, Mark, DispelHoldMs, now + 700))
        {
            marked = false;
            ++result.Dispels;
            ledger.Note(Rogue, Hunter, Mark, true, now + 700);
        }
    }
    return result;
}
}

TEST_CASE("A mark and a cleanse do not answer each other on every global", "[DispelMemory]")
{
    Exchange const bots = PlayMark(60000, true);
    CHECK(bots.Casts <= 5);
    CHECK(bots.Dispels == bots.Casts);

    // Against a person the paladin still takes it off, every eight seconds.
    Exchange const person = PlayMark(60000, false);
    CHECK(person.Dispels >= 6);
    CHECK(person.Dispels <= 8);
}

TEST_CASE("The first dispel is free, and only the same effect of the same caster rests", "[DispelMemory]")
{
    Ledger ledger;
    CHECK_FALSE(Held(ledger, Hunter, Mark, DispelHoldMs, 1000));
    ledger.Note(Rogue, Hunter, Mark, true, 1000);

    CHECK(Held(ledger, Hunter, Mark, DispelHoldMs, 8999));
    CHECK_FALSE(Held(ledger, Hunter, Mark, DispelHoldMs, 9000));
    CHECK(Held(ledger, Hunter, Mark, RecastHoldMs, 12999));
    CHECK_FALSE(Held(ledger, Hunter, Mark, RecastHoldMs, 13000));

    CHECK_FALSE(Held(ledger, OtherHunter, Mark, DispelHoldMs, 1001));
    CHECK_FALSE(Held(ledger, Hunter, Poison, DispelHoldMs, 1001));
    CHECK(ledger.Recent(Hunter, DispelHoldMs, 1001).empty());
}

TEST_CASE("A stack coming off is no rest until the last one, or a whole stack's worth", "[DispelMemory]")
{
    Ledger ledger;
    ledger.Note(Rogue, Hunter, Poison, false, 1000);
    ledger.Note(Rogue, Hunter, Poison, false, 2500);
    CHECK_FALSE(Held(ledger, Hunter, Poison, DispelHoldMs, 2501));
    ledger.Note(Rogue, Hunter, Poison, true, 4000);
    CHECK(Held(ledger, Hunter, Poison, DispelHoldMs, 4001));

    // Poisoned as fast as it is cleansed: the stacks never run out.
    Ledger endless;
    for (uint32 i = 0; i < Ledger::STACKS_IN_ONE_GO; ++i)
    {
        CHECK_FALSE(Held(endless, Hunter, Poison, DispelHoldMs, 1000 + i * 1500));
        endless.Note(Rogue, Hunter, Poison, false, 1000 + i * 1500);
    }
    CHECK(Held(endless, Hunter, Poison, DispelHoldMs, 7001));

    // Stacks taken off long ago do not add up.
    Ledger slow;
    for (uint32 i = 0; i < 10; ++i)
        slow.Note(Rogue, Hunter, Poison, false, 1000 + i * (Ledger::ONE_GO_MS + 1));
    CHECK_FALSE(Held(slow, Hunter, Poison, DispelHoldMs, 1000 + 9 * (Ledger::ONE_GO_MS + 1)));
}

TEST_CASE("Old dispels are forgotten", "[DispelMemory]")
{
    Ledger ledger;
    for (uint64 recipient = 1; recipient <= 50; ++recipient)
        ledger.Note(recipient, Hunter, Mark, true, 100000);
    CHECK(ledger.Recipients() == 50);

    ledger.Note(99, Hunter, Mark, true, 100000 + Ledger::KEEP_MS);
    CHECK(ledger.Recipients() == 1);
}
