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
constexpr uint32 Mark = 14325, Sting = 14280;
constexpr uint64 RecastHoldMs = 6000;   // as in PlayerbotPvpCore.cpp

bool Held(Ledger const& ledger, uint64 caster, uint32 spellId, uint64 nowMs)
{
    for (DispelMemory::Removal const& removal : ledger.Recent(Rogue, RecastHoldMs, nowMs))
        if (removal.Caster == caster && removal.SpellId == spellId)
            return true;
    return false;
}
}

TEST_CASE("A hunter bot does not answer every cleanse with a new mark", "[DispelMemory]")
{
    // A hunter and a paladin with a global cooldown each and nothing better to
    // do. The paladin never waits: the mark is off again within the global.
    Ledger ledger;
    int marks = 0;
    for (uint64 now = 100000; now < 160000; now += 1500)
    {
        if (Held(ledger, Hunter, Mark, now))
            continue;

        ++marks;
        ledger.Note(Rogue, Hunter, Mark, now + 700);
    }

    // 40 without the wait.
    CHECK(marks >= 6);
    CHECK(marks <= 9);
}

TEST_CASE("Only the same spell of the same caster rests, and only for the window", "[DispelMemory]")
{
    Ledger ledger;
    CHECK_FALSE(Held(ledger, Hunter, Mark, 1000));
    ledger.Note(Rogue, Hunter, Mark, 1000);

    CHECK(Held(ledger, Hunter, Mark, 6999));
    CHECK_FALSE(Held(ledger, Hunter, Mark, 7000));
    CHECK_FALSE(Held(ledger, OtherHunter, Mark, 1001));
    CHECK_FALSE(Held(ledger, Hunter, Sting, 1001));
    CHECK(ledger.Recent(OtherHunter, RecastHoldMs, 1001).empty());

    // Dispelled again: the wait starts over.
    ledger.Note(Rogue, Hunter, Mark, 8000);
    CHECK(Held(ledger, Hunter, Mark, 13999));
    CHECK_FALSE(Held(ledger, Hunter, Mark, 14000));
}

TEST_CASE("Old dispels are forgotten", "[DispelMemory]")
{
    Ledger ledger;
    for (uint64 recipient = 1; recipient <= 50; ++recipient)
        ledger.Note(recipient, Hunter, Mark, 100000);
    CHECK(ledger.Recipients() == 50);

    ledger.Note(99, Hunter, Mark, 100000 + Ledger::KEEP_MS);
    CHECK(ledger.Recipients() == 1);
}
