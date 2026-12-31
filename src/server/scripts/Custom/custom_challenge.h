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

#ifndef CUSTOM_CHALLENGE_H
#define CUSTOM_CHALLENGE_H

#include "Define.h"
#include "ObjectGuid.h"

#include <functional>
#include <string>
#include <vector>

class Player;

// A private match against a crew that called somebody out on the road
// (Tale::Challenge). The sides are always even, and nobody's party is left
// behind: those standing there go in with them, the rest are sent a summons and
// have a while to take it, and the places nobody takes go to bots. The gates'
// countdown starts once every place is filled.
//
// The match is a custom game with stakes (Battleground::SetStakes): it pays what
// a queued one pays, and the winners a multiple of it.
//
// World thread, maps idle.
namespace Challenge
{
    struct Terms
    {
        ObjectGuid Caller;                  // who was called out
        std::vector<ObjectGuid> Beside;     // of their party, and going in with them
        std::vector<ObjectGuid> Called;     // of their party, and sent a summons
        std::vector<ObjectGuid> Crew;       // the other side, to copy; its number is the size of a side
        std::vector<ObjectGuid> Allies;     // bots to copy for the places left on this side
        uint32 Type = 0;                    // BattlegroundTypeId
        std::string Where;
        float Stakes = 2.0f;
        // Once it is decided, and not for a draw.
        std::function<void(Player* caller, bool won)> Over;
    };

    // Somewhere to fight it, or 0: an arena, or one of these battlegrounds.
    uint32 PickPlace(Player const* caller, bool arena, std::vector<uint32> const& battlegrounds, uint32 perSide);
    // As somebody would say it in the middle of a sentence.
    std::string NameOf(uint32 type);

    bool Start(Terms terms);
    void Update();

    // In one now, or on the way in.
    bool IsIn(Player const* player);
    // A summons of ours answered. Nobody named: whichever they have.
    bool OnSummonAnswer(Player* invited, ObjectGuid summoner, bool agree);
}

#endif // CUSTOM_CHALLENGE_H
