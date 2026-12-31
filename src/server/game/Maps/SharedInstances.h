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

#ifndef TRINITYCORE_SHARED_INSTANCES_H
#define TRINITYCORE_SHARED_INSTANCES_H

#include "Define.h"

class Player;

// Dungeon maps whose script decides which running copy a player comes into.
//
// An ordinary dungeon ties a copy to a character or a group: strangers cannot be in one together, and
// whoever changes groups is thrown out after a minute. A map registered here has none of that. No
// instance save, no lock, no hourly limit; its copies live as long as somebody is inside, and the
// script says who belongs where.
namespace SharedInstances
{
    struct Rules
    {
        // The running copy this player goes to, 0 for a new one. loginInstanceId is where a character
        // that is just logging in was, 0 otherwise. Called on the world thread.
        uint32 (*Choose)(Player* player, uint32 loginInstanceId);

        // A new copy was made for this player, who is about to enter it.
        void (*Opened)(Player* player, uint32 instanceId);
    };

    // Called from a script's AddSC_, before any session exists.
    TC_GAME_API void Register(uint32 mapId, Rules rules);

    // nullptr for every ordinary map.
    Rules const* For(uint32 mapId);
}

#endif
