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

#ifndef TRINITY_STORY_QUESTS_H
#define TRINITY_STORY_QUESTS_H

#include "Define.h"
#include "ObjectGuid.h"
#include <vector>

class ByteBuffer;
class Player;

// Quests that happen somewhere else for everybody: the realm's tales pick a
// place near whoever is in one (scripts/Custom/custom_tales_adventures.inl).
// Their marks on the map belong to a character, not to the quest.
//
// The client asks for a quest's marks once, when it is new in the log, and
// keeps what it is told. So: the places first, the quest after that. Should it
// ask before anybody knows, it is told nothing at all and asks again.
//
// Any thread.
namespace StoryQuests
{
    constexpr uint32 FIRST = 306500;
    constexpr uint32 LAST = 306599;

    struct Place
    {
        uint8 Objective = 0;        // the mark goes when this one is done
        uint32 MapId = 0;
        float X = 0.0f;
        float Y = 0.0f;
    };

    inline bool Is(uint32 quest) { return quest >= FIRST && quest <= LAST; }

    TC_GAME_API void Set(ObjectGuid person, uint32 quest, std::vector<Place> places);
    TC_GAME_API void Clear(ObjectGuid person, uint32 quest);
    // One quest's part of SMSG_QUEST_POI_QUERY_RESPONSE. False: nobody knows yet.
    TC_GAME_API bool Append(ObjectGuid person, uint32 quest, ByteBuffer& data);
    // Tells a client that has asked too early.
    TC_GAME_API void Send(Player* person, uint32 quest);
}

#endif
