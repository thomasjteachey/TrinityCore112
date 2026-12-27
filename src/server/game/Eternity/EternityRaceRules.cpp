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

#include "EternityRaceRules.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellAuras.h"
#include <unordered_map>
#include <vector>

namespace
{
    enum SkyborneSpells
    {
        SPELL_WALK_ON_AIR           = 1259416,
        SPELL_EMBRACE_OF_THE_VIPER  = 1291807       // the set's fifth piece: another cat
    };

    enum SkyborneForms
    {
        DISPLAY_SKYBORNE_CAT        = 144330,
        DISPLAY_SKYBORNE_BEAR       = 144331,
        DISPLAY_SKYBORNE_TRAVEL     = 145284,       // a bird
        DISPLAY_EMBRACE_CAT         = 144059
    };

    constexpr int32 LANDING_GRACE = 1000;           // milliseconds

    using TalkCredits = std::unordered_map<uint32, std::vector<uint32>>;     // creature -> quests

    TalkCredits const& GetTalkCredits()
    {
        static TalkCredits const table = []
        {
            TalkCredits rows;
            // looked for before it is read, so a realm without it logs nothing
            if (!WorldDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'eternity_talk_credit'"))
                return rows;

            uint32 count = 0;
            if (QueryResult result = WorldDatabase.Query("SELECT quest, creature FROM eternity_talk_credit"))
            {
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const quest = fields[0].GetUInt32();
                    uint32 const creature = fields[1].GetUInt32();
                    if (!sObjectMgr->GetQuestTemplate(quest) || !sObjectMgr->GetCreatureTemplate(creature))
                    {
                        TC_LOG_ERROR("sql.sql", "eternity_talk_credit: row ({}, {}) names a quest or creature that does not exist, skipped", quest, creature);
                        continue;
                    }
                    rows[creature].push_back(quest);
                    ++count;
                } while (result->NextRow());
            }

            TC_LOG_INFO("server.loading", ">> Eternity: {} quest goals are counted by talking to a creature", count);
            return rows;
        }();
        return table;
    }
}

bool EternityRules::Skyborne()
{
    // Quiet read: no "missing property" line in a realm whose conf does not have the key.
    static bool const enabled = sConfigMgr->GetBoolDefault("Eternity.Rules.Skyborne", false, true);
    return enabled;
}

bool EternityRules::IsSkyborne(uint8 race)
{
    return race == RACE_HIGH_ORDER_SKYBORNE || race == RACE_WINDSHAPER_SKYBORNE;
}

bool EternityRules::IsRaceOpen(uint8 race)
{
    return !IsSkyborne(race) || Skyborne();
}

uint32 EternityRules::GetSkyborneFormDisplay(Player const* player, ShapeshiftForm form)
{
    if (!player || !IsSkyborne(player->GetRace()) || !Skyborne())
        return 0;

    uint32 display = 0;
    switch (form)
    {
        case FORM_CAT:
            display = player->HasAura(SPELL_EMBRACE_OF_THE_VIPER) ? DISPLAY_EMBRACE_CAT : DISPLAY_SKYBORNE_CAT;
            break;
        case FORM_BEAR:
        case FORM_DIREBEAR:
            display = DISPLAY_SKYBORNE_BEAR;
            break;
        case FORM_TRAVEL:
            display = DISPLAY_SKYBORNE_TRAVEL;
            break;
        default:
            break;
    }

    return display && sCreatureDisplayInfoStore.LookupEntry(display) ? display : 0;
}

bool EternityRules::HoldsThroughLanding(Aura const* aura)
{
    return aura->GetId() == SPELL_WALK_ON_AIR && Skyborne() && aura->GetMaxDuration() - aura->GetDuration() < LANDING_GRACE;
}

void EternityRules::CreditTalk(Player* player, Creature const* creature)
{
    if (!Skyborne() || !player || !creature)
        return;

    TalkCredits const& table = GetTalkCredits();
    auto itr = table.find(creature->GetEntry());
    if (itr == table.end())
        return;

    for (uint32 quest : itr->second)
    {
        if (player->GetQuestStatus(quest) != QUEST_STATUS_INCOMPLETE)
            continue;

        player->KilledMonsterCredit(creature->GetEntry(), creature->GetGUID());
        return;                                     // one credit counts for every quest that wants this creature
    }
}
