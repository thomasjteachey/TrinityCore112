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

class Aura;
class Unit;

// What was dispelled off whom a moment ago.
//
// A bot hunter marks a rogue, a bot paladin cleanses the mark, the hunter marks
// again: each answers the other on every global cooldown and neither does
// anything else for the rest of the fight. Both read this to let the exchange
// rest - the caster before putting the same spell back on the same target, the
// dispeller before taking the same spell of the same caster off again.
//
// Only effects players put on players are remembered. What a creature casts is
// an encounter's business, and bots go on dispelling it as fast as they can.
namespace DispelMemory
{
    struct Removal
    {
        uint64 Owner = 0;   // the player behind the effect, a totem's or a pet's included
        uint32 SpellId = 0;
    };

    // The bookkeeping alone, on plain numbers and a clock handed in.
    class Ledger
    {
    public:
        // A stacking effect comes off a stack at a time. That counts once the
        // last stack is gone, or after a whole stack's worth in one go: a rogue
        // who poisons as fast as a paladin cleanses never runs out of stacks.
        static constexpr uint32 STACKS_IN_ONE_GO = 5;
        static constexpr uint64 ONE_GO_MS = 10000;
        // Longer than any window a reader asks for.
        static constexpr uint64 KEEP_MS = 60000;

        void Note(uint64 recipient, uint64 owner, uint32 spellId, bool gone, uint64 nowMs)
        {
            if (nowMs >= _lastPruneMs + KEEP_MS)
                Prune(nowMs);

            std::vector<Entry>& entries = _entries[recipient];
            auto itr = std::find_if(entries.begin(), entries.end(), [&](Entry const& entry)
            {
                return entry.What.Owner == owner && entry.What.SpellId == spellId;
            });
            if (itr == entries.end())
                itr = entries.insert(entries.end(), Entry{ Removal{ owner, spellId } });

            if (nowMs > itr->LastTouchedMs + ONE_GO_MS)
                itr->Stacks = 0;
            itr->LastTouchedMs = nowMs;

            if (++itr->Stacks < STACKS_IN_ONE_GO && !gone)
                return;

            itr->Stacks = 0;
            itr->Dispelled = true;
            itr->DispelledMs = nowMs;
        }

        // Everything dispelled off recipient less than windowMs ago.
        std::vector<Removal> Recent(uint64 recipient, uint64 windowMs, uint64 nowMs) const
        {
            std::vector<Removal> recent;
            auto const found = _entries.find(recipient);
            if (found != _entries.end())
                for (Entry const& entry : found->second)
                    if (entry.Dispelled && nowMs < entry.DispelledMs + windowMs)
                        recent.push_back(entry.What);
            return recent;
        }

        std::size_t Recipients() const { return _entries.size(); }

    private:
        struct Entry
        {
            Removal What;
            uint32 Stacks = 0;
            bool Dispelled = false;
            uint64 LastTouchedMs = 0;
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
                    return nowMs >= entry.LastTouchedMs + KEEP_MS;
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

    // The player an effect belongs to: its caster, or whoever owns the totem or
    // pet that cast it. Empty for a creature's.
    TC_GAME_API ObjectGuid OwnerOf(Aura const* aura);

    // Called by the core for every charge or stack a dispel or a steal takes
    // off a unit. Ask OwnerOf before the removal; gone: nothing of the effect
    // was left. Thread-safe, as is Recent: maps update side by side.
    TC_GAME_API void Note(Unit const* recipient, ObjectGuid owner, uint32 spellId, bool gone);

    TC_GAME_API std::vector<Removal> Recent(Unit const* recipient, Milliseconds window);
}

#endif // TRINITYCORE_DISPEL_MEMORY_H
