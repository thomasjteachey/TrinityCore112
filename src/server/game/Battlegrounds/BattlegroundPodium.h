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

#ifndef TRINITY_BATTLEGROUND_PODIUM_H
#define TRINITY_BATTLEGROUND_PODIUM_H

#include "Define.h"
#include "ObjectGuid.h"
#include <array>
#include <vector>

// The victory podium: three players of the winning side, shown beside the final scoreboard.
//
// MSG_PVP_LOG_DATA of a finished match carries it behind the score rows. A client that does not know it never reads that
// far, so the packet stays good for every client. Behind Centurion.VictoryPodium.Enable, off by default; with it off the
// packet is the stock one.
//
//   uint32  Magic
//   uint8   Version
//   uint8   how many places follow (1 to 3), the middle of the podium first
//   each:
//     uint64  player
//     uint8   PodiumReason
//     uint32  the number that earned the place
//     the look, field for field what SMSG_MIRRORIMAGE_DATA sends behind its guid:
//       uint32 display id; uint8 race, gender, class, skin, face, hair style, hair color, facial style; uint32 guild;
//       uint32 item display x 11: head, shoulders, shirt, chest, waist, legs, feet, wrists, hands, back, tabard
//     uint8   body shape and eye color (the second byte of PLAYER_BYTES_2)
//     uint32 item display, uint8 inventory type, uint32 enchantments: x 3, main hand, off hand, ranged
namespace VictoryPodium
{
    constexpr uint32 Magic = 0x4D444F50;    // "PODM"
    constexpr uint8 Version = 1;
    constexpr std::size_t Places = 3;

    // What the number of a place counts. Sent to the client, so the values stay as they are.
    enum class PodiumReason : uint8
    {
        KillingBlows    = 0,
        Healing         = 1,
        Damage          = 2,    // a killer's place when nobody left has a killing blow
        Flags           = 3,    // flags captured and returned
        Bases           = 4,    // bases taken and defended
        FlagsAndBases   = 5,    // Darkspear Islands has both
        Alterac         = 6,    // towers, graveyards and mines
        Siege           = 7     // gates and demolishers destroyed
    };

    // One player of the winning side, as the scoreboard has them.
    struct Candidate
    {
        ObjectGuid Guid;
        uint32 KillingBlows = 0;
        uint32 Damage = 0;
        uint32 Healing = 0;
        uint32 Objectives = 0;
    };

    struct Place
    {
        ObjectGuid Guid;
        PodiumReason Reason = PodiumReason::KillingBlows;
        uint32 Value = 0;
    };

    // Who stands on the podium, and only this decides it: the winning side's top killer (the middle), top healer and top
    // objective player. Nobody stands twice, and a place without a candidate goes to the next best killer. `objective` is
    // what this battleground's objectives are called.
    std::vector<Place> Choose(std::vector<Candidate> candidates, PodiumReason objective);
}

#endif // TRINITY_BATTLEGROUND_PODIUM_H
