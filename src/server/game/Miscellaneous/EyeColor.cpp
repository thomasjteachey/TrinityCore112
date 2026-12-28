#include "Miscellaneous/EyeColor.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include <unordered_map>

namespace EyeColor
{
namespace
{
    // As with body shape, character enumeration and changes run on the world thread.
    bool enabled = false;
    std::unordered_map<ObjectGuid::LowType, uint8> colors;
}

void Load()
{
    colors.clear();
    enabled = bool(CharacterDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'character_eye_color'"));
    if (!enabled)
    {
        TC_LOG_INFO("server.loading", ">> No character_eye_color table, using default eyes.");
        return;
    }
    if (QueryResult result = CharacterDatabase.Query("SELECT guid, color FROM character_eye_color WHERE color BETWEEN 1 AND 19"))
    {
        do
        {
            Field* fields = result->Fetch();
            colors[fields[0].GetUInt32()] = fields[1].GetUInt8();
        } while (result->NextRow());
    }
}

uint8 Get(ObjectGuid::LowType guid)
{
    auto itr = colors.find(guid);
    return itr == colors.end() ? 0 : itr->second;
}

uint8 Allowed(uint8 color, uint8 race, uint8 playerClass)
{
    return enabled && color <= Count(race, playerClass) ? color : 0;
}

void Set(ObjectGuid::LowType guid, uint8 color, CharacterDatabaseTransaction trans)
{
    if (!enabled || color == Get(guid))
        return;
    if (color)
    {
        colors[guid] = color;
        trans->PAppend("REPLACE INTO character_eye_color (guid, color) VALUES ({}, {})", guid, color);
    }
    else
    {
        colors.erase(guid);
        trans->PAppend("DELETE FROM character_eye_color WHERE guid = {}", guid);
    }
}
}
