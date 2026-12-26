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

#include "Miscellaneous/BodyShape.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "SharedDefines.h"
#include "Timer.h"
#include <algorithm>
#include <unordered_map>

namespace BodyShape
{
namespace
{
bool TableExists = false;
std::unordered_map<ObjectGuid::LowType, uint8> Shapes;
}

void Load()
{
    uint32 const oldMSTime = getMSTime();
    Shapes.clear();

    // Probe first: a missing table aborts the server (ER_NO_SUCH_TABLE).
    TableExists = bool(CharacterDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'character_body_shape'"));
    if (!TableExists)
    {
        TC_LOG_INFO("server.loading", ">> No `character_body_shape` table: characters have no body shapes.");
        return;
    }

    if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `shape` FROM `character_body_shape`"))
    {
        do
        {
            Field* fields = result->Fetch();
            Shapes[fields[0].GetUInt32()] = std::min(fields[1].GetUInt8(), MaxStep);
        }
        while (result->NextRow());
    }

    TC_LOG_INFO("server.loading", ">> Loaded {} body shape(s) in {} ms", Shapes.size(), GetMSTimeDiffToNow(oldMSTime));
}

uint8 Get(ObjectGuid::LowType guid)
{
    auto itr = Shapes.find(guid);
    return itr != Shapes.end() ? itr->second : 0;
}

uint8 Allowed(uint8 step, uint8 race)
{
    // The client offers gnomes none and shows none on them.
    return !TableExists || race == RACE_GNOME ? 0 : std::min(step, MaxStep);
}

void Set(ObjectGuid::LowType guid, uint8 step, CharacterDatabaseTransaction trans)
{
    if (!TableExists)
        return;

    if (step)
    {
        Shapes[guid] = step;
        trans->PAppend("REPLACE INTO `character_body_shape` (`guid`, `shape`) VALUES ({}, {})", guid, step);
    }
    else
    {
        // Also for a new character: its guid may have been a deleted one's.
        Shapes.erase(guid);
        trans->PAppend("DELETE FROM `character_body_shape` WHERE `guid` = {}", guid);
    }
}
}
