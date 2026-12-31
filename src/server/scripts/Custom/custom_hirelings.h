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

#ifndef CUSTOM_HIRELINGS_H
#define CUSTOM_HIRELINGS_H

#include "Define.h"
#include "ObjectGuid.h"

#include <string_view>

class GameObject;
class Player;

// Hired help off the inn bounty boards.
//
//   BLADES      A bot posted on a board can be paid to fight at your side for a
//               while. It is that very bot, called over from wherever it was,
//               and it goes back to its own life afterwards.
//
//   BODYGUARDS  Any player can put their own likeness on the board at a price
//               per hour they choose. Whoever hires it gets a copy of that
//               character - gear, talents and all - and the owner gets the
//               money, less the board's cut. The owner can be asleep or in the
//               middle of a raid; nothing is asked of them and nothing of
//               theirs is ever at stake.
//
// The clock only runs while the fighter is alive and at its employer's side, so
// a logout, a battleground, a dungeon, a flight or a death costs nothing. What a
// fighter does with its time is the playerbot manager's (RunHirelingTick); whose
// side it is on is Miscellaneous/Hirelings.h.
//
// The money is held here until the time has been served. A likeness's owner is
// paid when a contract ends, so a refund never pays the same gold out twice.
//
// Everything is a Centurion.BountyBoard.Hirelings.* switch, read on .reload config.
namespace CustomHirelings
{
    bool Enabled();

    // Whether this person may have one more bot beside them: Centurion.Hirelings.Max
    // counts paid ones, here or not, and those met on the road (custom_tales).
    // World thread.
    bool HasRoom(ObjectGuid employer);

    // --- the board (world thread) -------------------------------------------

    // BBHO when a board opens, and the reader's own contract and listing.
    void SendBoardState(Player* viewer);

    // BBPH with a poster: what that bot asks, or why it cannot be had.
    void SendPosterPrice(Player* viewer, Player* bot);

    // HIRE:<guid>:<minutes>, GUARDS:0, GUARD:<guid>:<minutes>, OFFER:<copper an
    // hour, 0 to take it down>. True when the verb was one of these.
    bool HandleRequest(Player* player, std::string_view verb, std::string_view argument);

    // Let the current fighter go, unserved time and all. World thread.
    void Dismiss(Player* employer);

    // --- the board's own click ----------------------------------------------

    // The no-addon gossip. Map thread.
    void AddGossipOptions(Player* player);
    // World thread. True when it was ours.
    bool OnGossipSelect(Player* player, GameObject* board, uint32 sender, uint32 action);
    bool OnGossipSelectCode(Player* player, uint32 sender, uint32 action, char const* code);
}

#endif // CUSTOM_HIRELINGS_H
