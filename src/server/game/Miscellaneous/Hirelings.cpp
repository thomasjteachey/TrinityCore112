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
#include "Group.h"
#include "GroupMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace
{
    std::shared_mutex g_lock;
    std::unordered_map<ObjectGuid, ObjectGuid> g_employerByHireling;

    // What became of a fighter's place in the party. World thread only.
    struct Place
    {
        ObjectGuid::LowType Group = 0;      // the one it was put in, 0 for none
        ObjectGuid::LowType ShutOut = 0;    // the one somebody else threw it out of
        bool PutOut = false;                // its employer did
    };
    std::unordered_map<ObjectGuid, Place> g_places;
    std::atomic<bool> g_any{ false };
}

namespace Hirelings
{
    void Bind(ObjectGuid hireling, ObjectGuid employer)
    {
        if (hireling.IsEmpty() || employer.IsEmpty() || hireling == employer)
            return;

        g_places[hireling] = Place();
        std::unique_lock guard(g_lock);
        g_employerByHireling[hireling] = employer;
        g_any.store(true, std::memory_order_relaxed);
    }

    void Release(ObjectGuid hireling)
    {
        // While it is still known for what it is.
        LeaveParty(hireling);
        g_places.erase(hireling);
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

    uint32 PeopleIn(Group const* group)
    {
        if (!group)
            return 0;
        if (!Any())
            return group->GetMembersCount();

        uint32 people = 0;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            people += IsHireling(slot.guid) ? 0 : 1;
        return people;
    }

    Group* SharedGroup(Player const* player)
    {
        Group* group = player ? const_cast<Player*>(player)->GetGroup() : nullptr;
        if (!group || !Any() || group->isBGGroup() || group->isBFGroup())
            return group;
        return PeopleIn(group) > 1 ? group : nullptr;
    }

    bool HasFighters(Group const* group)
    {
        return group && Any() && PeopleIn(group) < group->GetMembersCount();
    }

    void KeepInParty(Player* hireling, Player* employer)
    {
        if (!hireling || !employer || !hireling->IsInWorld() || !employer->IsInWorld())
            return;
        auto const place = g_places.find(hireling->GetGUID());
        if (place == g_places.end() || EmployerGuid(hireling->GetGUID()) != employer->GetGUID())
            return;

        Group* group = employer->GetGroup();
        Group* const own = hireling->GetGroup();
        if (group && own == group)
            return;

        // Left behind in a group its employer has walked out of.
        if (own)
        {
            LeaveParty(hireling->GetGUID());
            group = employer->GetGroup();
        }

        Map const* map = employer->FindMap();
        if (place->second.PutOut || !map || map->Instanceable() || employer->InBattleground() || employer->IsInCustomGameLobby() ||
            employer->isUsingLfg() || employer->IsBeingTeleported() || hireling->IsBeingTeleported() ||
            employer->GetGroupInvite() || hireling->GetGroupInvite())
            return;

        if (group)
        {
            if (group->isBGGroup() || group->isBFGroup() || group->isLFGGroup() || group->IsFull() ||
                group->GetLowGUID() == place->second.ShutOut)
                return;
        }
        else
        {
            group = new Group;
            if (!group->Create(employer, /*bringInstances*/ false))
            {
                delete group;
                return;
            }
            sGroupMgr->AddGroup(group);
        }

        hireling->TradeCancel(true);
        if (!group->AddMember(hireling))
            return;
        place->second.Group = group->GetLowGUID();
        place->second.ShutOut = 0;
        group->BroadcastGroupUpdate();
        Recolour(hireling);
    }

    void LeaveParty(ObjectGuid hireling)
    {
        auto const place = g_places.find(hireling);
        if (place == g_places.end() || !place->second.Group)
            return;

        Group* group = sGroupMgr->GetGroupByGUID(place->second.Group);
        place->second.Group = 0;
        if (group && group->IsMember(hireling))
            group->RemoveMember(hireling);      // may be the end of the group
    }

    void StepOut(Player* person)
    {
        Group const* group = person ? person->GetGroup() : nullptr;
        if (!group || group->isBGGroup() || group->isBFGroup() || !HasFighters(group))
            return;

        std::vector<ObjectGuid> fighters;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (IsHireling(slot.guid))
                fighters.push_back(slot.guid);
        for (ObjectGuid const& fighter : fighters)
            LeaveParty(fighter);
    }

    void MakeRoom(Group* group)
    {
        if (!group || !group->IsFull() || !HasFighters(group))
            return;

        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (IsHireling(slot.guid))
            {
                ObjectGuid const fighter = slot.guid;
                LeaveParty(fighter);
                return;
            }
    }

    void PutOut(ObjectGuid hireling, ObjectGuid by)
    {
        auto const place = g_places.find(hireling);
        if (place == g_places.end())
            return;
        if (by == EmployerGuid(hireling))
            place->second.PutOut = true;
        else
            place->second.ShutOut = place->second.Group;
        place->second.Group = 0;
    }

    void InviteBack(ObjectGuid hireling)
    {
        if (auto const place = g_places.find(hireling); place != g_places.end())
        {
            place->second.PutOut = false;
            place->second.ShutOut = 0;
        }
    }

    bool IsPutOutByEmployer(ObjectGuid hireling)
    {
        auto const place = g_places.find(hireling);
        return place != g_places.end() && place->second.PutOut;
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
