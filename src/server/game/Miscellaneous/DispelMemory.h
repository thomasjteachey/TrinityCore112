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

#ifndef TRINITYCORE_DISPEL_MEMORY_H
#define TRINITYCORE_DISPEL_MEMORY_H

#include "Define.h"
#include "Duration.h"
#include "ObjectGuid.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

class Unit;

// What was dispelled off whom a moment ago.
//
// A bot hunter marks a rogue, a bot paladin cleanses the mark, the hunter marks
// again: each answers the other on every global cooldown and neither does
// anything else for the rest of the fight. A bot reads this before putting a
// spell back on somebody it was just dispelled off, and lets it rest a while.
// Dispellers do not wait: whatever comes back is taken off at once.
//
// Only effects players put on players are remembered.
namespace DispelMemory
{
    struct Removal
    {
        uint64 Caster = 0;
        uint32 SpellId = 0;
    };

    // The bookkeeping alone, on plain numbers and a clock handed in.
    class Ledger
    {
    public:
        // Longer than any window a reader asks for.
        static constexpr uint64 KEEP_MS = 60000;

        void Note(uint64 recipient, uint64 caster, uint32 spellId, uint64 nowMs)
        {
            if (nowMs >= _lastPruneMs + KEEP_MS)
                Prune(nowMs);

            std::vector<Entry>& entries = _entries[recipient];
            auto itr = std::find_if(entries.begin(), entries.end(), [&](Entry const& entry)
            {
                return entry.What.Caster == caster && entry.What.SpellId == spellId;
            });
            if (itr == entries.end())
                itr = entries.insert(entries.end(), Entry{ Removal{ caster, spellId } });

            itr->DispelledMs = nowMs;
        }

        // Everything dispelled off recipient less than windowMs ago.
        std::vector<Removal> Recent(uint64 recipient, uint64 windowMs, uint64 nowMs) const
        {
            std::vector<Removal> recent;
            auto const found = _entries.find(recipient);
            if (found != _entries.end())
                for (Entry const& entry : found->second)
                    if (nowMs < entry.DispelledMs + windowMs)
                        recent.push_back(entry.What);
            return recent;
        }

        std::size_t Recipients() const { return _entries.size(); }

    private:
        struct Entry
        {
            Removal What;
            uint64 DispelledMs = 0;
        };

        void Prune(uint64 nowMs)
        {
            _lastPruneMs = nowMs;
            for (auto itr = _entries.begin(); itr != _entries.end();)
            {
                std::vector<Entry>& entries = itr->second;
                entries.erase(std::remove_if(entries.begin(), entries.end(), [nowMs](Entry const& entry)
                {
                    return nowMs >= entry.DispelledMs + KEEP_MS;
                }), entries.end());

                if (entries.empty())
                    itr = _entries.erase(itr);
                else
                    ++itr;
            }
        }

        std::unordered_map<uint64, std::vector<Entry>> _entries;
        uint64 _lastPruneMs = 0;
    };

    // Called by the core when a dispel or a steal has taken the last of an
    // effect off a unit. Thread-safe, as is Recent: maps update side by side.
    TC_GAME_API void Note(Unit const* recipient, ObjectGuid caster, uint32 spellId);

    TC_GAME_API std::vector<Removal> Recent(Unit const* recipient, Milliseconds window);
}

#endif // TRINITYCORE_DISPEL_MEMORY_H
