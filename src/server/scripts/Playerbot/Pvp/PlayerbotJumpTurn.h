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
    enum class Outcome : uint8
    {
        Started,        // the bot is jumping and casts `context` in the air
        NoRoom,         // a spell to jump for, but not from here: wait, or stop and turn
        NotApplicable   // nothing to jump for: cast it the ordinary way
    };

    // Call with a spell that has passed every other check and only lacks
    // facing.
    Outcome TryStart(Player* player, Unit* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo);

    // Call when a Starfire has just been begun on the move. Shortly before it
    // is done the bot jumps and turns, so that it ends facing the target, and
    // turns back to run on.
    void WatchMovingCast(Player* player);

    // Would TryStart jump right now? Starts nothing.
    bool HasRoom(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo);

    // Running, the target behind it, and a spell to jump for, but no room now.
    bool MustWaitToTurn(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spellInfo);

    // Is the target in front of the bot as other players see it? A running bot
    // is drawn facing the way it runs; SetInFront turns it on the server only,
    // so isInFront can be true for a bot that everyone sees from behind.
    bool IsSeenInFront(Player const* player, Unit const* target, SpellInfo const* spellInfo);

    // How much of what is ahead counts as in front for this spell: half a
    // circle for a shot, a quarter for a cone (Cone of Cold, Dragon's Breath,
    // Wyrm's Shadow), which goes off anyway and hits nobody outside it.
    float FacingArc(SpellInfo const* spellInfo);

    // In the air (or dropping back down after being stopped there). Whatever
    // stops, plants or steers a bot has to wait for this to end.
    bool IsActive(Player const* player);

    // The jump has started and its spell has not been cast, or finished, yet.
    bool IsCastPending(Player const* player);
}
}

#endif
