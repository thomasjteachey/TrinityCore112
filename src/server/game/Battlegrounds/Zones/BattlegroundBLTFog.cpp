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

#include "BattlegroundBLTFog.h"
#include "BattlegroundBLT.h"
#include "BattlegroundBLTData.h"
#include "BattlegroundBLTHero.h"
#include "BattlegroundBLTSightData.h"
#include "Creature.h"
#include "GameTime.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "StringFormat.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace
{
    int32 constexpr W = int32(kBltSightWidth), H = int32(kBltSightHeight);
    uint32 constexpr PERIOD = 250;
    float constexpr SIGHT = 1800.0f * kBltWc3ToYards;       // a hero's, day and night
    float constexpr LEVEL = 128.0f * kBltWc3ToYards;        // a cliff level is as high as a cell is wide
    int32 constexpr GROUND_LEVEL = 2;                       // the level at height 0
    int32 constexpr BLOCKER_LEVELS = 1;                     // a sight blocker hides who stands up to a level above its foot
    uint32 constexpr LISTEN_AGAIN = 1000;                   // the whole picture at most this often
    size_t constexpr LINE_CHANGES = 55;                     // of four characters: an addon line holds 255

    struct Tile { int32 i = 0, j = 0; };

    Tile TileOf(float x, float y)
    {
        return { int32(std::floor((kBltSightY - y) / kBltSightCell)), int32(std::floor((x - kBltSightX) / kBltSightCell)) };
    }

    bool OnGrid(int32 i, int32 j) { return i >= 0 && i < W && j >= 0 && j < H; }

    int32 LowOf(int32 i, int32 j)
    {
        char const c = kBltSightLow[j][i];
        return c >= 'a' ? c - 'a' : c - '0';
    }

    bool Blocker(int32 i, int32 j) { return kBltSightLow[j][i] >= 'a'; }

    template <class Bits>
    bool Has(Bits const& bits, int32 i, int32 j)
    {
        uint32 const cell = uint32(j * W + i);
        return (bits[cell >> 3] >> (cell & 7)) & 1;
    }

    template <class Bits>
    void Set(Bits& bits, int32 i, int32 j)
    {
        uint32 const cell = uint32(j * W + i);
        bits[cell >> 3] |= uint8(1 << (cell & 7));
    }

    // What WC3 keeps lit once a checkpoint is reached (triggers aGM, YC, YF, YI, Ym, Yp).
    struct CheckpointLight { uint8 index; uint16 rect; };
    CheckpointLight constexpr kLights[] = { { 0, BLT_RECT_DZ }, { 0, BLT_RECT_D0 }, { 1, BLT_RECT_ed }, { 2, BLT_RECT_D2 },
        { 3, BLT_RECT_ee }, { 4, BLT_RECT_D3 }, { 5, BLT_RECT_e8 } };
}

static_assert(kBltSightWidth * kBltSightHeight / 8 == 160 * 128 / 8, "BltFog::BYTES must follow the sight grid");

void BltFog::Reset()
{
    BattlegroundBLT* const bg = _bg;
    *this = BltFog(bg);
    // The start chamber and its shops are never dark.
    for (uint16 rect : { BLT_RECT_D7, BLT_RECT_eA, BLT_RECT_Dz, BLT_RECT_D1 })
        Reveal(rect);
}

void BltFog::FillRect(uint16 rect, Bits& out)
{
    BltRect const& r = kBltRects[rect];
    Tile const a = TileOf(r.minX, r.maxY), b = TileOf(r.maxX - 0.01f, r.minY + 0.01f);
    for (int32 j = std::max(0, a.j); j <= std::min(H - 1, b.j); ++j)
        for (int32 i = std::max(0, a.i); i <= std::min(W - 1, b.i); ++i)
            Set(out, i, j);
}

void BltFog::Fill(Position const& center, float yards, Bits& out)
{
    Tile const c = TileOf(center.GetPositionX(), center.GetPositionY());
    int32 const reach = int32(yards / kBltSightCell) + 1;
    for (int32 j = std::max(0, c.j - reach); j <= std::min(H - 1, c.j + reach); ++j)
        for (int32 i = std::max(0, c.i - reach); i <= std::min(W - 1, c.i + reach); ++i)
            if (std::hypot(float(i - c.i), float(j - c.j)) * kBltSightCell <= yards)
                Set(out, i, j);
}

void BltFog::Reveal(uint16 rect)
{
    FillRect(rect, _always);
}

void BltFog::Explore(uint16 rect)
{
    Bits const before = _known;
    FillRect(rect, _known);
    for (auto const& [guid, asked] : _listeners)
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            Tell(player, "E", before, _known);
}

void BltFog::RevealCircle(Position const& where, float yards, uint32 ms)
{
    if (ms)
        _circles.push_back({ where, yards, GameTime::GetGameTimeMS() + ms });
    else
        Fill(where, yards, _always);
}

bool BltFog::Sees(Position const& where) const
{
    if (_lit)
        return true;
    Tile const c = TileOf(where.GetPositionX(), where.GetPositionY());
    return OnGrid(c.i, c.j) && Has(_seen, c.i, c.j);
}

// The client would show the name and health of a crate through the dark. WC3 hides
// one until its ground is explored and keeps it on the picture from then on.
void BltFog::UpdateObjects()
{
    Map* map = _bg->FindBgMap();
    if (!map || (_darkKnown && _dark.empty()))
        return;
    std::vector<Creature*> changed;
    for (auto const& state : _bg->_objects)
    {
        if (state.twin.IsEmpty() || (_darkKnown && !_dark.count(state.twin)))
            continue;
        Creature* twin = map->GetCreature(state.twin);
        if (!twin)
            continue;
        Tile const c = TileOf(twin->GetPositionX(), twin->GetPositionY());
        bool const dark = !_lit && OnGrid(c.i, c.j) && !Has(_known, c.i, c.j);
        if (dark == (_dark.count(state.twin) != 0))
            continue;
        if (dark)
            _dark.insert(state.twin);
        else
            _dark.erase(state.twin);
        changed.push_back(twin);
    }
    _darkKnown = true;
    for (Creature* twin : changed)
        twin->UpdateObjectVisibility();
}

// Every cell within reach that no higher ground, blocker or shut gate stands before.
void BltFog::Look(Position const& from, float yards, Bits const& gates, Bits& out) const
{
    Tile const c = TileOf(from.GetPositionX(), from.GetPositionY());
    if (!OnGrid(c.i, c.j))
        return;
    // The top of the ramp someone stands on, or the bridge high above the chasm's floor.
    int32 const eye = std::max(int32(kBltSightHigh[c.j][c.i] - '0'),
        int32(std::floor(from.GetPositionZ() / LEVEL + 0.25f)) + GROUND_LEVEL);
    auto shut = [eye, &gates](int32 x, int32 y)
    {
        int32 const low = LowOf(x, y);
        return low > eye || Has(gates, x, y) || (Blocker(x, y) && eye <= low + BLOCKER_LEVELS);
    };
    Set(out, c.i, c.j);
    float const reach = yards / kBltSightCell;
    int32 const span = int32(reach) + 1;
    for (int32 j = std::max(0, c.j - span); j <= std::min(H - 1, c.j + span); ++j)
        for (int32 i = std::max(0, c.i - span); i <= std::min(W - 1, c.i + span); ++i)
        {
            int32 const di = i - c.i, dj = j - c.j;
            if (float(di * di + dj * dj) > reach * reach || Has(out, i, j) || LowOf(i, j) > eye)
                continue;
            int32 const steps = std::max(std::abs(di), std::abs(dj));
            bool open = true;
            int32 px = c.i, py = c.j;
            for (int32 k = 1; k <= steps && open; ++k)
            {
                int32 const x = c.i + int32(std::floor(float(di) * k / steps + 0.5f));
                int32 const y = c.j + int32(std::floor(float(dj) * k / steps + 0.5f));
                // No peeking between two walls or trees that meet at a corner.
                if (x != px && y != py && shut(px, y) && shut(x, py))
                    open = false;
                else if (k < steps)
                    open = !shut(x, y);
                px = x;
                py = y;
            }
            if (open)
                Set(out, i, j);
        }
}

void BltFog::Update(uint32 diff)
{
    if (_lit)
        return;
    _timer += diff;
    if (_timer < PERIOD)
        return;
    _timer = 0;
    uint32 const now = GameTime::GetGameTimeMS();

    for (CheckpointLight const& light : kLights)
        if (_bg->_checkpointsSeen.count(light.index))
            Reveal(light.rect);

    Bits gates{};
    for (BltSightGate const& gate : kBltSightGates)
    {
        uint8 const barrier = kBltObjects[gate.object].barrier;
        if (_bg->_objects[gate.object].removed || (barrier < BLT_BARRIER_COUNT && _bg->_barrierOpen[barrier]))
            continue;
        for (uint8 n = 0; n < gate.count; ++n)
            Set(gates, gate.cells[n][0], gate.cells[n][1]);
    }

    Bits seen = _always;
    _circles.erase(std::remove_if(_circles.begin(), _circles.end(), [now](Circle const& circle) { return circle.until <= now; }), _circles.end());
    for (Circle const& circle : _circles)
        Fill(circle.where, circle.yards, seen);
    for (Position const& viewer : _bg->GetHeroLayer()->Viewers())
        Look(viewer, SIGHT, gates, seen);

    Bits const before = _seen;
    _seen = seen;
    for (uint32 n = 0; n < BYTES; ++n)
        _known[n] |= seen[n];
    _bg->GetFoes()->UpdateSeen(*this);
    UpdateObjects();
    if (before == seen)
        return;
    for (auto itr = _listeners.begin(); itr != _listeners.end();)
    {
        Player* player = ObjectAccessor::FindPlayer(itr->first);
        if (!player)
        {
            itr = _listeners.erase(itr);
            continue;
        }
        Tell(player, "D", before, seen);
        ++itr;
    }
}

void BltFog::Listen(Player* player)
{
    if (!player)
        return;
    uint32 const now = GameTime::GetGameTimeMS();
    if (auto const last = _listeners.find(player->GetGUID()); last != _listeners.end() && now - last->second < LISTEN_AGAIN)
        return;
    if (_lit)
    {
        _bg->GetHeroLayer()->SendLine(player, "FOG:X");
        return;
    }
    _bg->GetHeroLayer()->SendLine(player, Trinity::StringFormat("FOG:S:{}:{}:{:.2f}:{:.2f}:{:.2f}", W, H, kBltSightCell, kBltSightX, kBltSightY));
    Bits const nothing{};
    Tell(player, "E", nothing, _known);
    Tell(player, "D", nothing, _seen);
    _listeners[player->GetGUID()] = now;
}

void BltFog::Tell(Player* player, char const* what, Bits const& from, Bits const& to) const
{
    static char const* const kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string line;
    auto flush = [&]
    {
        if (!line.empty())
            _bg->GetHeroLayer()->SendLine(player, Trinity::StringFormat("FOG:{}:{}", what, line));
        line.clear();
    };
    for (uint32 n = 0; n < BYTES; ++n)
    {
        if (from[n] == to[n])
            continue;
        line += kDigits[n >> 6];
        line += kDigits[n & 63];
        line += kDigits[to[n] >> 6];
        line += kDigits[to[n] & 63];
        if (line.size() >= LINE_CHANGES * 4)
            flush();
    }
    flush();
}

// WC3 lifts the fog when a run is decided.
void BltFog::OnEnd()
{
    _lit = true;
    _bg->GetFoes()->UpdateSeen(*this);
    UpdateObjects();
    for (auto const& [guid, asked] : _listeners)
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            _bg->GetHeroLayer()->SendLine(player, "FOG:X");
    _listeners.clear();
}

// The grid 64 yards around, north up, a letter a cell: # never seen, . explored, o seen now, X the spot itself.
std::vector<std::string> BltFog::Draw(Position const& around) const
{
    std::vector<std::string> rows;
    Tile const c = TileOf(around.GetPositionX(), around.GetPositionY());
    for (int32 j = c.j + 20; j >= c.j - 20; --j)
    {
        std::string row;
        for (int32 i = c.i - 24; i <= c.i + 24; ++i)
            row += i == c.i && j == c.j ? 'X' : !OnGrid(i, j) ? ' ' : Has(_seen, i, j) ? 'o' : Has(_known, i, j) ? '.' : '#';
        rows.push_back(row);
    }
    return rows;
}

std::string BltFog::Describe() const
{
    uint32 seen = 0, known = 0;
    for (uint32 i = 0; i < BYTES; ++i)
    {
        seen += std::popcount(_seen[i]);
        known += std::popcount(uint8(_known[i] | _seen[i]));
    }
    return Trinity::StringFormat("fog: {} of {} cells seen, {} explored, {} listening{}", seen, BYTES * 8, known, _listeners.size(), _lit ? ", lit" : "");
}
