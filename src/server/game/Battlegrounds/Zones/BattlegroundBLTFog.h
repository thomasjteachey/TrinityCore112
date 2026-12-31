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

#ifndef __BATTLEGROUNDBLTFOG_H
#define __BATTLEGROUNDBLTFOG_H

// WC3's fog of war for Balin's Tomb. The whole party shares one sight: what a
// living hero, companion or summon sees (1800 units, over no higher cliff,
// through no trees, sight blockers or shut gates) everybody sees. Ground nobody
// sees now but somebody has seen is fogged; ground nobody has ever seen is black.
//
//  - The server keeps the grid (BattlegroundBLTSightData.h, one cell a WC3
//    terrain tile) and hides every enemy standing in a cell nobody sees
//    (BltHero::HiddenByFog, asked by WorldObject::CanSeeOrDetect). Crates, rocks
//    and doors are hidden on ground nobody has ever seen, then stay.
//  - The darkness is the client's: the addon asks with "BLT:FOG" and gets
//      FOG:S:<width>:<height>:<cell yards>:<x>:<y>   the grid; everything black
//      FOG:E:<changes>                                explored before now
//      FOG:D:<changes>                                seen now (also explores)
//      FOG:X                                          no more fog
//    A change is four characters of base64 (A-Z a-z 0-9 + /): the byte's index,
//    12 bits, then its new value, 12 bits. Bit b of byte n is cell n * 8 + b,
//    row after row.

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

class BattlegroundBLT;
class Player;

class BltFog
{
public:
    explicit BltFog(BattlegroundBLT* bg) : _bg(bg) { }

    void Reset();
    void OnEnd();
    void Update(uint32 diff);

    bool Sees(Position const& where) const;         // the party, now
    void Listen(Player* player);                    // "BLT:FOG": the whole picture, then the changes
    void Forget(ObjectGuid guid) { _listeners.erase(guid); }
    bool HidesObject(ObjectGuid twin) const { return _dark.count(twin) != 0; }
    std::string Describe() const;                   // .balin state
    std::vector<std::string> Draw(Position const& around) const;            // .balin fog

    void Reveal(uint16 rect);                       // seen from now on
    void Explore(uint16 rect);                      // known, not seen
    void RevealCircle(Position const& where, float yards, uint32 ms = 0);   // 0: from now on

private:
    static uint32 constexpr BYTES = 160 * 128 / 8;
    using Bits = std::array<uint8, BYTES>;

    struct Circle
    {
        Position where;
        float yards = 0.0f;
        uint32 until = 0;
    };

    void Look(Position const& from, float yards, Bits const& gates, Bits& out) const;
    static void Fill(Position const& center, float yards, Bits& out);
    static void FillRect(uint16 rect, Bits& out);
    void Tell(Player* player, char const* what, Bits const& from, Bits const& to) const;
    void UpdateObjects();

    BattlegroundBLT* _bg;
    Bits _seen{}, _known{}, _always{};
    std::vector<Circle> _circles;
    std::set<ObjectGuid> _dark;                     // crates, rocks and doors nobody has seen yet
    bool _darkKnown = false;
    std::map<ObjectGuid, uint32> _listeners;        // and when each last asked for the whole picture
    uint32 _timer = 0;
    bool _lit = false;                              // the run is over: no more fog
};

#endif
