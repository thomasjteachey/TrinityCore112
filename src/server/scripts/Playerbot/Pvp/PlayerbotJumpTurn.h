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

#ifndef TRINITY_PLAYERBOT_JUMP_TURN_H
#define TRINITY_PLAYERBOT_JUMP_TURN_H

#include "Define.h"

class Player;
class SpellInfo;
class Unit;

namespace playerbot
{
struct PvpClassSpellContext;

// A bot running from its target fires an instant at it the way a player does:
// jump along the run, turn to the target in the air, cast, turn back, land and
// keep running. One movement generator owns all of it (see the .cpp).
namespace JumpTurn
{
    // Call with a spell that has passed every other check and only lacks
    // facing. True: the bot is jumping and casts `context` in the air. False:
    // no room or no reason to jump, cast it the ordinary way.
    bool TryStart(Player* player, Unit* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo,
        float minRange, float maxRange);

    // In the air (or dropping back down after being stopped there). Whatever
    // stops, plants or steers a bot has to wait for this to end.
    bool IsActive(Player const* player);

    // The jump has started and its spell has not been cast yet.
    bool IsCastPending(Player const* player);
}
}

#endif
