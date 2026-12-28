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

#include "EternityWorldRules.h"
#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Log.h"
#include "Loot.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "Util.h"
#include "WorldSession.h"
#include <algorithm>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    // Read once, on first use, and quietly: Centurion's conf does not have these lines.
    struct Keys
    {
        bool Camping            = sConfigMgr->GetBoolDefault("Eternity.Rules.Camping", false, true);
        bool QuestCriteria      = sConfigMgr->GetBoolDefault("Eternity.Rules.QuestCriteria", false, true);
        bool DisenchantAnyItem  = sConfigMgr->GetBoolDefault("Eternity.Rules.DisenchantAnyItem", false, true);
        bool DailyBossLoot      = sConfigMgr->GetBoolDefault("Eternity.Rules.DailyBossLoot", false, true);
        bool BattlegroundMarks  = sConfigMgr->GetBoolDefault("Eternity.Rules.BattlegroundMarks", false, true);
        int32 OutdoorPct        = sConfigMgr->GetIntDefault("Eternity.Rules.EnemyDamage.OutdoorPct", 0, true);
        int32 HighDungeonPct    = sConfigMgr->GetIntDefault("Eternity.Rules.EnemyDamage.HighDungeonPct", 0, true);
        std::unordered_set<uint32> HighDungeons = ReadIds(sConfigMgr->GetStringDefault("Eternity.Rules.EnemyDamage.HighDungeonMaps", "", true));

        static std::unordered_set<uint32> ReadIds(std::string const& list)
        {
            std::unordered_set<uint32> ids;
            for (std::string_view token : Trinity::Tokenize(list, ',', false))
                if (Optional<uint32> id = Trinity::StringTo<uint32>(token))
                    ids.insert(*id);
            return ids;
        }
    };

    Keys const& GetKeys()
    {
        static Keys const keys;
        return keys;
    }

    template<typename Accept>
    GameObject* FindObject(WorldObject* center, float range, Accept&& accept)
    {
        GameObject* found = nullptr;
        auto check = [&](GameObject* object) { return object->isSpawned() && accept(object); };
        Trinity::GameObjectSearcher<decltype(check)> searcher(center, found, check);
        Cell::VisitGridObjects(center, searcher, range);
        return found;
    }

    bool IsFire(GameObject const* object)
    {
        GameObjectTemplate const* info = object->GetGOInfo();
        return info->type == GAMEOBJECT_TYPE_SPELL_FOCUS && info->spellFocus.focusId == EternityRules::SPELL_FOCUS_COOKING_FIRE;
    }

    bool IsCrafting(Player const* player)
    {
        Spell const* craft = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        return craft && craft->GetSpellInfo()->HasAttribute(SPELL_ATTR0_TRADESPELL);
    }

    struct Criterion
    {
        uint32 Credit = 0;
        uint32 Asset = 0;
        uint32 Value = 0;
    };

    // by type; empty without the table
    std::unordered_map<uint32, std::vector<Criterion>> const& GetCriteria()
    {
        static std::unordered_map<uint32, std::vector<Criterion>> const table = []
        {
            std::unordered_map<uint32, std::vector<Criterion>> rows;
            uint32 count = 0;
            if (WorldDatabase.Query("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'eternity_quest_criteria'"))
                if (QueryResult result = WorldDatabase.Query("SELECT Credit, Type, Asset, Value FROM eternity_quest_criteria"))
                    do
                    {
                        Field* fields = result->Fetch();
                        rows[fields[1].GetUInt32()].push_back({ fields[0].GetUInt32(), fields[2].GetUInt32(), fields[3].GetUInt32() });
                        ++count;
                    } while (result->NextRow());

            if (count)
                TC_LOG_INFO("server.loading", ">> Eternity: {} rows from eternity_quest_criteria", count);
            else
                TC_LOG_ERROR("server.loading", ">> Eternity.Rules.QuestCriteria is on but eternity_quest_criteria is empty or missing: quests that ask for a skill, a buff or a duel cannot be finished");
            return rows;
        }();
        return table;
    }

    // whether what the row asks for is already so
    bool IsMet(Player const* player, uint32 type, Criterion const& row)
    {
        switch (type)
        {
            case EternityRules::QUEST_CRITERIA_SKILL:
                return player->GetPureSkillValue(row.Asset) >= row.Value;
            case EternityRules::QUEST_CRITERIA_AURA:
                return player->HasAura(row.Asset);
            default:
                return false;
        }
    }
}

bool EternityRules::Camping()
{
    return GetKeys().Camping;
}

uint32 EternityRules::GetCampRestSpell()
{
    static uint32 const spell = sSpellMgr->GetSpellInfo(SPELL_CAMP_REST) ? SPELL_CAMP_REST : SPELL_CAMP_REST_OLD;
    return spell;
}

GameObject* EternityRules::FindCampfire(Player* player)
{
    if (GameObject* fire = FindObject(player, CAMP_FIRE_RANGE, [player](GameObject const* object)
        {
            return IsFire(object) && object->IsWithinDistInMap(player, std::min<float>(CAMP_FIRE_RANGE, float(object->GetGOInfo()->spellFocus.dist)));
        }))
        return fire;

    // a chair can be put down just outside the fire's reach; it still belongs to that fire
    switch (player->GetStandState())
    {
        case UNIT_STAND_STATE_SIT_CHAIR:
        case UNIT_STAND_STATE_SIT_LOW_CHAIR:
        case UNIT_STAND_STATE_SIT_MEDIUM_CHAIR:
        case UNIT_STAND_STATE_SIT_HIGH_CHAIR:
            if (GameObject* chair = player->FindNearestGameObject(GO_CAMP_CHAIR, 2.0f))
                return FindObject(chair, CAMP_FEATURE_RANGE, [chair](GameObject const* object) { return IsFire(object) && object->IsWithinDistInMap(chair, CAMP_FEATURE_RANGE); });
            break;
        default:
            break;
    }
    return nullptr;
}

bool EternityRules::IsAtTrainersCamp(Player* player)
{
    return player->FindNearestCreature(NPC_CAMP_TENT, CAMP_FEATURE_RANGE) || FindObject(player, CAMP_FIRE_RANGE, [player](GameObject const* object)
    {
        return object->GetEntry() == GO_BASIC_CAMPFIRE && object->GetSpawnId() && object->IsWithinDistInMap(player, CAMP_FIRE_RANGE);
    });
}

void EternityRules::UpdateCamping(Player* player, uint32 diff)
{
    if (!Camping())
        return;

    uint32 const now = GameTime::GetGameTimeMS();
    if (now / IN_MILLISECONDS == (now - diff) / IN_MILLISECONDS)
        return;

    uint32 const rest = GetCampRestSpell();
    if (player->HasAura(rest))
    {
        // moving takes it away by itself
        if (player->IsInCombat())
            player->RemoveAurasDueToSpell(rest);
        return;
    }

    if (!player->IsAlive() || player->IsInCombat() || player->isMoving() || !(player->IsSitState() || IsCrafting(player)) || !FindCampfire(player))
        return;

    player->CastSpell(player, rest, true);
    OnQuestCriteria(player, QUEST_CRITERIA_AURA, SPELL_CAMP_REST);
}

void EternityRules::OnPlayerStandsUp(Player* player)
{
    if (Camping() && !IsCrafting(player))
        player->RemoveAurasDueToSpell(GetCampRestSpell());
}

bool EternityRules::QuestCriteria()
{
    return GetKeys().QuestCriteria;
}

void EternityRules::OnQuestCriteria(Player* player, uint32 type, uint32 asset)
{
    if (!QuestCriteria())
        return;

    switch (type)
    {
        case QUEST_CRITERIA_SKILL:
        case QUEST_CRITERIA_BATTLEGROUND:
        case QUEST_CRITERIA_SPELL_TARGET:
        case QUEST_CRITERIA_CAST_SPELL:
        case QUEST_CRITERIA_AURA:
            break;
        case QUEST_CRITERIA_PLAYER_KILL:
            asset = player->GetMapId();
            break;
        case QUEST_CRITERIA_WIN_DUEL:
            asset = 0;
            break;
        default:
            return;
    }

    auto rows = GetCriteria().find(type);
    if (rows == GetCriteria().end())
        return;

    for (Criterion const& row : rows->second)
        if (row.Asset == asset && (type != QUEST_CRITERIA_SKILL || IsMet(player, type, row)))
            player->KilledMonsterCredit(row.Credit);
}

void EternityRules::OnQuestTaken(Player* player, Quest const* quest)
{
    if (!QuestCriteria())
        return;

    for (uint32 type : { QUEST_CRITERIA_SKILL, QUEST_CRITERIA_AURA })
    {
        auto rows = GetCriteria().find(type);
        if (rows == GetCriteria().end())
            continue;

        for (Criterion const& row : rows->second)
            for (int32 wanted : quest->RequiredNpcOrGo)
                if (wanted == int32(row.Credit))
                {
                    if (IsMet(player, type, row))
                        player->KilledMonsterCredit(row.Credit);
                    break;
                }
    }
}

bool EternityRules::DisenchantAnyItem()
{
    return GetKeys().DisenchantAnyItem;
}

bool EternityRules::DailyBossLoot()
{
    return GetKeys().DailyBossLoot;
}

void EternityRules::OnLootItem(Player* player, uint32 item, ObjectGuid const& source)
{
    if (!DailyBossLoot() || !source.IsCreatureOrVehicle())
        return;

    static std::unordered_map<uint64, uint32> const quests = []
    {
        std::unordered_map<uint64, uint32> rows;
        if (QueryResult result = WorldDatabase.Query("SELECT Creature, Item, Quest FROM eternity_daily_loot"))
        {
            do
            {
                Field* fields = result->Fetch();
                uint32 const quest = fields[2].GetUInt32();
                if (sObjectMgr->GetQuestTemplate(quest))
                    rows[uint64(fields[0].GetUInt32()) << 32 | fields[1].GetUInt32()] = quest;
                else
                    TC_LOG_ERROR("sql.sql", "Table `eternity_daily_loot` names quest {}, which does not exist", quest);
            } while (result->NextRow());
        }
        return rows;
    }();

    auto quest = quests.find(uint64(source.GetEntry()) << 32 | item);
    if (quest != quests.end() && !player->IsDailyQuestDone(quest->second))
        player->SetDailyQuestStatus(quest->second);
}

void EternityRules::OnCreatureLootMade(Creature* creature)
{
    if (!DailyBossLoot())
        return;

    Loot const& loot = creature->loot;
    for (auto const& [guid, ffaItems] : loot.GetPlayerFFAItems())
        if (Player* player = ObjectAccessor::GetPlayer(*creature, guid))
            for (NotNormalLootItem const& ffaItem : *ffaItems)
                if (ffaItem.is_looted && ffaItem.index < loot.items.size())
                    OnLootItem(player, loot.items[ffaItem.index].itemid, creature->GetGUID());
}

void EternityRules::GiveBattlegroundMarks(Player* player, uint32 battlegroundType, bool won)
{
    if (!GetKeys().BattlegroundMarks)
        return;

    WorldSession const* session = player->GetSession();
    if (!session || session->IsVirtualSession() || session->IsTransientPlayerSession())
        return;

    uint32 mark = 0;
    switch (battlegroundType)
    {
        case BATTLEGROUND_WS: mark = 20558; break;
        case BATTLEGROUND_AB: mark = 20559; break;
        case BATTLEGROUND_AV: mark = 20560; break;
        default: return;
    }

    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(mark);
    if (!proto)
        return;

    uint32 count = won ? 3 : 1;
    uint32 noRoom = 0;
    ItemPosCountVec dest;
    InventoryResult const result = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, mark, count, &noRoom);

    // nobody can hold more than 30 of a kind: whoever has 29 gets one of the three
    if (result == EQUIP_ERR_CANT_CARRY_MORE_OF_THIS)
    {
        count -= std::min(noRoom, count);
        if (!count || dest.empty())
            return;
    }

    if (result == EQUIP_ERR_OK || result == EQUIP_ERR_CANT_CARRY_MORE_OF_THIS)
    {
        // "created", as the spoils chest: the client hides every other loot line once the match has a winner
        if (Item* item = player->StoreNewItem(dest, mark, true))
            player->SendNewItem(item, count, true, true);
        return;
    }

    if (Item* item = Item::CreateItem(mark, count, player))
    {
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        item->SaveToDB(trans);
        MailDraft(proto->Name1, "Your bags were full at the end of the battle, so your marks were sent here.")
            .AddItem(item)
            .SendMailTo(trans, player, MailSender(MAIL_NORMAL, player->GetGUID().GetCounter(), MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
        CharacterDatabase.CommitTransaction(trans);
    }
}

float EternityRules::GetEnemyDamageMod(Unit const* attacker, Unit const* victim)
{
    Keys const& keys = GetKeys();
    if (!keys.OutdoorPct && !keys.HighDungeonPct)
        return 1.0f;

    if (!attacker->IsCreature() || attacker->GetCharmerOrOwnerPlayerOrPlayerItself() || !victim->GetCharmerOrOwnerPlayerOrPlayerItself())
        return 1.0f;

    Map const* map = attacker->FindMap();
    if (!map)
        return 1.0f;

    if (map->GetEntry()->IsWorldMap())
        return 1.0f + keys.OutdoorPct / 100.0f;

    return keys.HighDungeons.contains(map->GetId()) ? 1.0f + keys.HighDungeonPct / 100.0f : 1.0f;
}
