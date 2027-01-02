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

#include "StoryQuests.h"
#include "ByteBuffer.h"
#include "Opcodes.h"
#include "Player.h"
#include "WorldPacket.h"
#include <map>
#include <mutex>
#include <utility>

namespace
{
    std::mutex g_lock;
    std::map<std::pair<ObjectGuid, uint32>, std::vector<StoryQuests::Place>> g_places;
}

void StoryQuests::Set(ObjectGuid person, uint32 quest, std::vector<Place> places)
{
    std::lock_guard<std::mutex> guard(g_lock);
    g_places[{ person, quest }] = std::move(places);
}

void StoryQuests::Clear(ObjectGuid person, uint32 quest)
{
    std::lock_guard<std::mutex> guard(g_lock);
    g_places.erase({ person, quest });
}

bool StoryQuests::Append(ObjectGuid person, uint32 quest, ByteBuffer& data)
{
    std::lock_guard<std::mutex> guard(g_lock);
    auto const itr = g_places.find({ person, quest });
    if (itr == g_places.end())
        return false;
    data << uint32(quest);
    data << uint32(itr->second.size());
    uint32 blob = 0;
    for (Place const& place : itr->second)
    {
        data << uint32(blob++);
        data << int32(place.Objective);
        data << uint32(place.MapId);
        data << uint32(0);          // the map page: only looked at with flag 4
        data << uint32(0);          // the floor
        data << uint32(0);          // what goes first
        data << uint32(1);          // flags
        data << uint32(1);          // points
        data << int32(place.X);
        data << int32(place.Y);
    }
    return true;
}

void StoryQuests::Send(Player* person, uint32 quest)
{
    ByteBuffer body;
    if (!person || !Append(person->GetGUID(), quest, body))
        return;
    WorldPacket data(SMSG_QUEST_POI_QUERY_RESPONSE, 4 + body.size());
    data << uint32(1);
    data.append(body);
    person->SendDirectMessage(&data);
}
