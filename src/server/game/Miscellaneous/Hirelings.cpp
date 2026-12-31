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

#include "Hirelings.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace
{
    std::shared_mutex g_lock;
    std::unordered_map<ObjectGuid, ObjectGuid> g_employerByHireling;
    std::atomic<bool> g_any{ false };
}

namespace Hirelings
{
    void Bind(ObjectGuid hireling, ObjectGuid employer)
    {
        if (hireling.IsEmpty() || employer.IsEmpty() || hireling == employer)
            return;

        std::unique_lock guard(g_lock);
        g_employerByHireling[hireling] = employer;
        g_any.store(true, std::memory_order_relaxed);
    }

    void Release(ObjectGuid hireling)
    {
        std::unique_lock guard(g_lock);
        g_employerByHireling.erase(hireling);
        g_any.store(!g_employerByHireling.empty(), std::memory_order_relaxed);
    }

    bool Any()
    {
        return g_any.load(std::memory_order_relaxed);
    }

    bool IsHireling(ObjectGuid who)
    {
        return !EmployerGuid(who).IsEmpty();
    }

    bool IsHireling(Player const* player)
    {
        return player && Any() && IsHireling(player->GetGUID());
    }

    ObjectGuid EmployerGuid(ObjectGuid hireling)
    {
        if (!Any())
            return ObjectGuid::Empty;

        std::shared_lock guard(g_lock);
        auto const itr = g_employerByHireling.find(hireling);
        return itr != g_employerByHireling.end() ? itr->second : ObjectGuid::Empty;
    }

    uint32 CountOf(ObjectGuid employer)
    {
        if (!Any())
            return 0;

        std::shared_lock guard(g_lock);
        uint32 count = 0;
        for (auto const& [hireling, who] : g_employerByHireling)
            count += who == employer ? 1 : 0;
        return count;
    }

    Player* EmployerOf(Player const* hireling)
    {
        if (!hireling || !Any())
            return nullptr;

        ObjectGuid const employer = EmployerGuid(hireling->GetGUID());
        if (employer.IsEmpty())
            return nullptr;

        Map const* map = hireling->FindMap();
        return map ? ObjectAccessor::GetPlayer(map, employer) : nullptr;
    }

    void Recolour(Player* hireling)
    {
        if (!hireling || !hireling->IsInWorld())
            return;

        hireling->ForceValuesUpdateAtIndex(UNIT_FIELD_BYTES_2);
        hireling->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);
        for (Unit* controlled : hireling->m_Controlled)
            if (controlled && controlled->IsInWorld())
            {
                controlled->ForceValuesUpdateAtIndex(UNIT_FIELD_BYTES_2);
                controlled->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);
            }
    }
}
