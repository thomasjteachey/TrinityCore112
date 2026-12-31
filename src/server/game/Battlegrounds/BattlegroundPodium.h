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

// What a match adds to its scoreboard: how long everybody kept enemies in hard crowd control, and the victory podium, on
// which the three best players of the winning side stand when it is over.
//
// MSG_PVP_LOG_DATA carries both behind the score rows. A client that does not know them never reads that far, so the
// packet stays good for every client. Behind Centurion.VictoryPodium.Enable, off by default; with it off the packet is the
// stock one.
//
// The hard control, in every scoreboard:
//   uint32  HardControlMagic
//   uint8   Version
//   uint32  how many score rows
//   uint32  seconds, for each row in the order of the rows
//
// The podium, once the match is over, on a map that has a spot for it. It stands on the match's own map, and nobody is
// really there: every client puts up the scene for itself, turns its camera to it and hides everybody else. So it does
// not matter where a winner is, or whether they have left. The three are stand-ins, players with guids of their own:
//   uint32  Magic
//   uint8   PodiumVersion
//   float   x, y, z of the middle of the podium on the ground, and the way it faces, to the camera
//   uint8   how many places follow (1 to 3), the best player first
//   each:
//     uint64  the stand-in
//     string  name
//     uint8   class, PodiumReason
//     uint32  the number that earned the place (seconds for hard control)
//   uint8   how many packets follow, to be handled in that order when the scene is put up: names, players, pedestals
//   each:
//     uint16  opcode
//     uint32  size, and so many bytes
//   uint8 for each place: PodiumTitle. A client from before there were titles does not read that far.
namespace VictoryPodium
{
    constexpr uint32 Magic = 0x4D444F50;            // "PODM"
    constexpr uint32 HardControlMagic = 0x54434348; // "HCCT"
    constexpr uint8 Version = 1;
    constexpr uint8 PodiumVersion = 2;              // 1 was a panel beside the scoreboard
    constexpr std::size_t Places = 3;

    // What the number of a place counts. Sent to the client, so the values stay as they are.
    enum class PodiumReason : uint8
    {
        KillingBlows    = 0,
        Healing         = 1,
        Damage          = 2,
        Flags           = 3,    // flags captured and returned
        Bases           = 4,    // bases taken and defended
        FlagsAndBases   = 5,    // Darkspear Islands has both
        Alterac         = 6,    // towers, graveyards and mines
        Siege           = 7,    // gates and demolishers destroyed
        HonorableKills  = 8,    // killing blows and assists
        HardControl     = 9,    // seconds enemies were stunned, feared, polymorphed or otherwise out of control
        ClutchHeals     = 10,   // heals that kept somebody alive who was nearly dead
        Interrupts      = 11,   // enemy casts cut off
        KillStreak      = 12,   // killing blows without dying in between
        Avenged         = 13,   // killing blows on somebody who had just killed a teammate
        Deaths          = 14    // none
    };

    // What is written above a winner: Heroes of the Storm's awards, and Flag Runner, for which it has no match. Sent to the
    // client, so the values stay as they are.
    enum class PodiumTitle : uint8
    {
        None            = 0,
        Painbringer     = 1,    // most damage
        MainHealer      = 2,    // most healing
        Finisher        = 3,    // most killing blows
        Dominator       = 4,    // longest kill streak
        Stunner         = 5,    // most hard control
        ClutchHealer    = 6,    // most clutch heals
        Silencer        = 7,    // most interrupts
        Avenger         = 8,    // most avenged teammates
        SoleSurvivor    = 9,    // did not die
        FlagRunner      = 10,   // the objectives, by what they are
        PointGuard      = 11,
        SiegeMaster     = 12,
        TeamPlayer      = 13,   // most kills and assists
        Scrapper        = 14,   // for who is the best at nothing and still stands here
        Guardian        = 15,
        Protector       = 16
    };

    // One player of the match, as the scoreboard has them.
    struct Candidate
    {
        ObjectGuid Guid;
        bool Winner = false;
        uint32 KillingBlows = 0;
        uint32 Takedowns = 0;       // killing blows and assists
        uint32 Damage = 0;
        uint32 Healing = 0;
        uint32 Deaths = 0;
        uint32 Objectives = 0;      // how many
        uint32 ObjectiveWorth = 0;  // a flag captured or a gate brought down is worth two of the others
        uint32 HardControl = 0;     // seconds
        uint32 ClutchHeals = 0;
        uint32 Interrupts = 0;
        uint32 KillStreak = 0;
        uint32 Avenged = 0;
    };

    struct Place
    {
        ObjectGuid Guid;
        PodiumReason Reason = PodiumReason::KillingBlows;
        uint32 Value = 0;
        PodiumTitle Title = PodiumTitle::None;
    };

    // Who stands on the podium, and only this decides it: the winners with the three highest scores. The weights are those of
    // Heroes of the Storm's most valuable player, where a kill and an assist are 1 each, the match's best hero damage 2, and
    // the best siege damage and experience, what wins a match there, 2 each. What it does not count is on the same scale.
    //
    //   + 1    for every takedown, a killing blow or an assist
    //   + 0.5  more for every killing blow
    //   - 1    for every death
    //   + 1    for every clutch heal
    //   + 0.4  for every interrupt
    //   + 1    for every 15 seconds of hard control
    //   + 2    for the match's most damage, and for the others as much of it as they did
    //   + 2    for the most healing, likewise
    //   + 4    for the most done for the objectives, likewise
    //   + 1    for the winning side's best damage, healing, objectives, hard control, clutch heals and interrupts, each,
    //   + 1    more when that is also the best of the match
    //
    // Heroes of the Storm's numbers are for matches in which the best player has about a dozen takedowns. Where there are
    // more, everything measured against the best counts for more in proportion, or forty kills would drown it. To be the
    // best at hard control, clutch heals and interrupts takes some of them, and in such a match more: one interrupt is not
    // what won it.
    //
    // `kills` and `objective` are what this match's kills and objectives are called. Every winner has a title of their own
    // for what they were the best at, of the match before of their side, and the number that says so. Who was the best at
    // nothing is shown with the number closest to it.
    std::vector<Place> Choose(std::vector<Candidate> players, PodiumReason kills, PodiumReason objective);
}

#endif // TRINITY_BATTLEGROUND_PODIUM_H
