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

#include "EternityItemRules.h"
#include "Creature.h"
#include "CellImpl.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "EternityClassRules.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Log.h"
#include "MoveSpline.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "Unit.h"
#include "World.h"
#include <algorithm>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace
{
    // Runs `row` for every row of a table that only Eternity's world database
    // has. A realm without Forever's classes, or without the table, logs nothing.
    template<typename Row>
    void ForEachRow(char const* table, char const* columns, Row&& row)
    {
        if (!EternityRules::ForeverClasses())
            return;

        std::string const exists = std::string("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '") + table + "'";
        if (!WorldDatabase.Query(exists.c_str()))
            return;

        uint32 count = 0;
        std::string const query = std::string("SELECT ") + columns + " FROM " + table;
        if (QueryResult result = WorldDatabase.Query(query.c_str()))
        {
            do
            {
                row(result->Fetch());
                ++count;
            } while (result->NextRow());
        }

        TC_LOG_INFO("server.loading", ">> Eternity: {} rows from {}", count, table);
    }

    template<typename T>
    std::vector<T> const& FindList(std::unordered_map<uint32, std::vector<T>> const& table, uint32 key)
    {
        static std::vector<T> const empty;
        auto itr = table.find(key);
        return itr != table.end() ? itr->second : empty;
    }
}

bool EternityRules::WaiveVendorCost(uint32 extendedCost)
{
    if (!extendedCost || !sWorld->getBoolConfig(CONFIG_ETERNITY_FREE_GEAR))
        return false;

    ItemExtendedCostEntry const* cost = sItemExtendedCostStore.LookupEntry(extendedCost);
    if (!cost || cost->ArenaPoints || cost->RequiredArenaRating)
        return false;

    // An extended cost is a single DBC row on both sides. Only drop it if
    // every component is waived. Some tokens are ordinary inventory items.
    bool waive = cost->HonorPoints != 0;
    for (uint32 id : cost->ItemID)
    {
        if (!id)
            continue;

        ItemTemplate const* token = sObjectMgr->GetItemTemplate(id);
        if (!token || !token->IsCurrencyToken())
        {
            switch (id)
            {
                case 20558: case 20559: case 20560: case 274895: // battleground marks
                case 203607: // Weapon Dust
                case 24581: case 32897: // Marks of Thrallmar and the Illidari
                case 26044: case 26045: // Halaa tokens
                case 28558: case 32569: case 32572: // Spirit Shards and Apexis currency
                case 29735: case 29736: // Aldor and Scryer currency
                case 38186: case 46114: // Ethereal Credit and Champion's Writ
                case 21100: case 22484: case 23247: case 37829: case 44791: case 49927: // holidays
                case 24245: case 24368: case 34597: case 42780: // regional turn-in currencies
                case 254432: case 263439: case 274026: // centaur, furbolg and fishing tokens
                    break;
                default:
                    return false;
            }
        }
        waive = true;
    }
    return waive;
}

bool EternityRules::HasHangingThread(Unit const* unit)
{
    // Other realms use the same ID for Lord Cobrahn's poison.
    return ForeverClasses() && unit->HasAura(HangingThread);
}

int32 EternityRules::PetTreatsBonus(Unit const* attacker, Unit const* victim)
{
    // Pockets of Treats (Bag of Pet Treats): the flat bonus depends on the
    // attacker, not a school. Keep the zero mask so the ordinary damage-taken
    // and spell power paths cannot give it to everyone or apply it twice.
    if (!attacker || !victim->HasAuraType(SPELL_AURA_MOD_DAMAGE_TAKEN) || !ForeverClasses())
        return 0;

    if (AuraEffect const* treats = victim->GetAuraEffect(398117, EFFECT_0))
        if (treats->GetAuraType() == SPELL_AURA_MOD_DAMAGE_TAKEN && !treats->GetMiscValue()
            && attacker->GetCreatureType() == CREATURE_TYPE_BEAST)
            return treats->GetAmount();

    return 0;
}

uint32 EternityRules::GetCreatureKinds(Unit const* unit)
{
    if (!unit)
        return 0;

    if (unit->GetTypeId() == TYPEID_PLAYER)
    {
        switch (unit->GetRace())
        {
            case RACE_TROLL:    return CREATURE_KIND_TROLL;
            case RACE_ORC:      return CREATURE_KIND_ORC;
            case RACE_NIGHTELF:
            case RACE_BLOODELF:
            case RACE_HIGH_ORDER_SKYBORNE:
            case RACE_WINDSHAPER_SKYBORNE: return CREATURE_KIND_ELF;
            case RACE_DWARF:    return CREATURE_KIND_DWARF;
            default:            return 0;
        }
    }

    static std::unordered_map<uint32, uint32> const kinds = []
    {
        std::unordered_map<uint32, uint32> rows;
        ForEachRow("eternity_creature_kind", "entry, kinds", [&rows](Field* fields)
        {
            rows[fields[0].GetUInt32()] = fields[1].GetUInt32();
        });
        return rows;
    }();

    // mercenaries and cultists of several races: the one this one was given
    static std::unordered_map<uint32, uint32> const looks = []
    {
        std::unordered_map<uint32, uint32> rows;
        ForEachRow("eternity_display_kind", "display, kinds", [&rows](Field* fields)
        {
            rows[fields[0].GetUInt32()] = fields[1].GetUInt32();
        });
        return rows;
    }();

    auto kind = kinds.find(unit->GetEntry());
    auto look = looks.find(unit->GetNativeDisplayId());
    return (kind != kinds.end() ? kind->second : 0) | (look != looks.end() ? look->second : 0);
}

bool EternityRules::IsInAreaGroup(WorldObject const* object, uint32 areaGroup)
{
    static std::unordered_map<uint32, std::unordered_set<uint32>> const groups = []
    {
        std::unordered_map<uint32, std::unordered_set<uint32>> rows;
        ForEachRow("eternity_area_group", "area_group, area", [&rows](Field* fields)
        {
            rows[fields[0].GetUInt32()].insert(fields[1].GetUInt32());
        });
        return rows;
    }();

    if (!object)
        return false;

    auto itr = groups.find(areaGroup);
    if (itr == groups.end())
        return false;

    // the group names zones and areas: the area itself, or any it lies in
    uint32 area = object->GetAreaId();
    for (uint8 depth = 0; area && depth < 5; ++depth)
    {
        if (itr->second.count(area))
            return true;
        AreaTableEntry const* entry = sAreaTableStore.LookupEntry(area);
        area = entry ? entry->ParentAreaID : 0;
    }

    return itr->second.count(object->GetZoneId()) != 0;
}

EternityRules::SpellVersus const* EternityRules::GetSpellVersus(uint32 spellId)
{
    static std::unordered_map<uint32, SpellVersus> const table = []
    {
        std::unordered_map<uint32, SpellVersus> rows;
        ForEachRow("eternity_spell_versus", "spell, multiplier, type_mask, kind_mask, `condition`, arg, extra_spell, extra_always, nearest_ally", [&rows](Field* fields)
        {
            SpellVersus& versus = rows[fields[0].GetUInt32()];
            versus.Multiplier   = fields[1].GetFloat();
            versus.TypeMask     = fields[2].GetUInt32();
            versus.KindMask     = fields[3].GetUInt32();
            versus.Condition    = fields[4].GetUInt8();
            versus.Arg          = fields[5].GetFloat();
            versus.ExtraSpell   = fields[6].GetUInt32();
            versus.ExtraAlways  = fields[7].GetBool();
            versus.NearestAlly  = fields[8].GetBool();
        });
        return rows;
    }();

    auto itr = table.find(spellId);
    return itr != table.end() ? &itr->second : nullptr;
}

bool EternityRules::Matches(SpellVersus const& versus, Unit const* caster, Unit const* target)
{
    if (!caster || !target)
        return false;

    switch (versus.Condition)
    {
        case VERSUS_FROM_BEHIND:
            if (target->HasInArc(float(M_PI), caster))
                return false;
            break;
        case VERSUS_FROM_FRONT:
            if (!target->HasInArc(float(M_PI), caster))
                return false;
            break;
        case VERSUS_CASTING:
            if (!target->IsNonMeleeSpellCast(false, false, true))
                return false;
            break;
        case VERSUS_BELOW_HEALTH:
            if (target->GetHealthPct() >= versus.Arg)
                return false;
            break;
        case VERSUS_MOVING:
            if (!target->isMoving() && target->movespline->Finalized())
                return false;
            break;
        case VERSUS_IN_WATER:
            if (target->GetTypeId() != TYPEID_PLAYER || !target->IsInWater())
                return false;
            break;
        case VERSUS_FROZEN:
            if (!target->HasAuraState(AURA_STATE_FROZEN))
                return false;
            break;
        case VERSUS_ALONE:
        {
            std::list<Unit*> allies;
            Trinity::AnyFriendlyUnitInObjectRangeCheck check(caster, caster, versus.Arg, true, false, false);
            Trinity::UnitListSearcher<Trinity::AnyFriendlyUnitInObjectRangeCheck> searcher(caster, allies, check);
            Cell::VisitWorldObjects(caster, searcher, versus.Arg);
            if (std::any_of(allies.begin(), allies.end(), [caster](Unit const* ally) { return ally != caster; }))
                return false;
            break;
        }
        default:
            break;
    }

    if (!versus.TypeMask && !versus.KindMask)
        return versus.Condition != VERSUS_ANY;

    return (target->GetCreatureTypeMask() & versus.TypeMask) != 0 || (GetCreatureKinds(target) & versus.KindMask) != 0;
}

float EternityRules::GetVersusMultiplier(uint32 spellId, Unit const* caster, Unit const* target)
{
    SpellVersus const* versus = GetSpellVersus(spellId);
    return versus && Matches(*versus, caster, target) ? versus->Multiplier : 1.0f;
}

void EternityRules::ApplyCastTimeAuras(Unit const* caster, SpellInfo const* spellInfo, int32& castTime)
{
    if (!ForeverClasses() || !caster || !spellInfo || castTime <= 0)
        return;

    // spell -> (aura, percent)
    static std::unordered_map<uint32, std::vector<std::pair<uint32, uint32>>> const table = []
    {
        std::unordered_map<uint32, std::vector<std::pair<uint32, uint32>>> rows;
        ForEachRow("eternity_spell_cast_time", "spell, aura_spell, pct", [&rows](Field* fields)
        {
            rows[fields[0].GetUInt32()].emplace_back(fields[1].GetUInt32(), std::min<uint32>(fields[2].GetUInt32(), 100));
        });
        return rows;
    }();

    for (std::pair<uint32, uint32> const& row : FindList(table, spellInfo->Id))
        if (caster->HasAura(row.first))
            castTime = CalculatePct(castTime, int32(100 - row.second));
}

std::vector<EternityRules::AuraWhile> const& EternityRules::GetAuraWhile(uint32 spellId)
{
    static std::unordered_map<uint32, std::vector<AuraWhile>> const table = []
    {
        std::unordered_map<uint32, std::vector<AuraWhile>> rows;
        ForEachRow("eternity_aura_while", "aura_spell, mode, buff, effect, amount, `condition`, arg", [&rows](Field* fields)
        {
            AuraWhile row;
            row.Mode      = fields[1].GetUInt8();
            row.Buff      = fields[2].GetUInt32();
            row.Effect    = std::min<uint8>(fields[3].GetUInt8(), MAX_SPELL_EFFECTS - 1);
            row.Amount    = fields[4].GetInt32();
            row.Condition = fields[5].GetUInt8();
            row.Arg       = fields[6].GetUInt32();
            rows[fields[0].GetUInt32()].push_back(row);
        });
        return rows;
    }();
    return FindList(table, spellId);
}

void EternityRules::GetTemporaryEnchantRules(SpellInfo const* spellInfo, uint32& durationSecs, uint32& charges)
{
    if (!ForeverClasses() || !spellInfo)
        return;

    switch (spellInfo->Id)
    {
        case 758:       // Lesser Firestone
        case 17945:     // Firestone
        case 17947:     // Greater Firestone
        case 17949:     // Major Firestone
            durationSecs = 2 * HOUR;
            return;
        default:
            break;
    }

    if (spellInfo->SpellFamilyName != SPELLFAMILY_ROGUE)
        return;

    // "lasts for ${$m1/60} minutes", "$m2 charges" or "$m3 charges": the enchant's own value and the marker effects
    int32 most = 0;
    for (SpellEffectInfo const& effect : spellInfo->GetEffects())
    {
        if (effect.IsEffect(SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY))
        {
            if (int32 const seconds = effect.CalcValue(); seconds >= MINUTE)
                durationSecs = uint32(seconds);
        }
        else if (effect.IsEffect(SPELL_EFFECT_DUMMY))
            most = std::max(most, effect.CalcValue());
    }
    charges = uint32(most);
}

bool EternityRules::UseTemporaryEnchantCharge(Player* player, Item* item, uint8 slot)
{
    if (!ForeverClasses() || slot != TEMP_ENCHANTMENT_SLOT || !item)
        return false;

    uint32 const charges = item->GetEnchantmentCharges(TEMP_ENCHANTMENT_SLOT);
    if (!charges)
        return false;

    if (charges > 1)
    {
        item->SetEnchantmentCharges(TEMP_ENCHANTMENT_SLOT, charges - 1);
        return false;
    }

    player->ApplyEnchantment(item, TEMP_ENCHANTMENT_SLOT, false);
    item->ClearEnchantment(TEMP_ENCHANTMENT_SLOT);
    return true;
}

std::vector<EternityRules::Relic> const& EternityRules::GetRelics(uint32 auraId)
{
    static std::unordered_map<uint32, std::vector<Relic>> const table = []
    {
        std::unordered_map<uint32, std::vector<Relic>> rows;
        ForEachRow("eternity_relic", "aura_spell, trigger_name, action, target_name, type_mask, crit_only", [&rows](Field* fields)
        {
            Relic row;
            row.TriggerName = fields[1].GetString();
            row.Action      = fields[2].GetUInt8();
            row.TargetName  = fields[3].GetString();
            row.TypeMask    = fields[4].GetUInt32();
            row.CritOnly    = fields[5].GetBool();
            rows[fields[0].GetUInt32()].push_back(std::move(row));
        });
        return rows;
    }();
    return FindList(table, auraId);
}

std::vector<EternityRules::CrateBundle> const& EternityRules::GetCrateBundles(uint32 spellId)
{
    static std::unordered_map<uint32, std::vector<CrateBundle>> const table = []
    {
        std::unordered_map<uint32, std::vector<CrateBundle>> rows;
        ForEachRow("eternity_spell_crate", "spell, item, count, result", [&rows](Field* fields)
        {
            CrateBundle row;
            row.Item   = fields[1].GetUInt32();
            row.Count  = fields[2].GetUInt32();
            row.Result = fields[3].GetUInt32();
            rows[fields[0].GetUInt32()].push_back(row);
        });
        return rows;
    }();
    return FindList(table, spellId);
}

EternityRules::SpellObject const* EternityRules::GetSpellObject(uint32 spellId)
{
    static std::unordered_map<uint32, SpellObject> const table = []
    {
        std::unordered_map<uint32, SpellObject> rows;
        ForEachRow("eternity_spell_object", "spell, gameobject, replaces, beside, creature, npc_flags", [&rows](Field* fields)
        {
            SpellObject& row = rows[fields[0].GetUInt32()];
            row.GameObjectEntry = fields[1].GetUInt32();
            row.Replaces        = fields[2].GetUInt32();
            row.Beside          = fields[3].GetUInt32();
            row.CreatureEntry   = fields[4].GetUInt32();
            row.NpcFlags        = fields[5].GetUInt32();
        });
        return rows;
    }();

    auto itr = table.find(spellId);
    return itr != table.end() ? &itr->second : nullptr;
}

std::vector<EternityRules::CampBuff> const& EternityRules::GetCampBuffs()
{
    static std::vector<CampBuff> const table = []
    {
        std::vector<CampBuff> rows;
        ForEachRow("eternity_camp_buff", "feature, creature, min_level, buff, amount0, amount1, amount2, team, rested_pct", [&rows](Field* fields)
        {
            CampBuff row;
            row.Feature    = fields[0].GetUInt32();
            row.IsCreature = fields[1].GetBool();
            row.MinLevel   = fields[2].GetUInt8();
            row.Buff       = fields[3].GetUInt32();
            for (uint8 i = 0; i < 3; ++i)
                row.Amounts[i] = fields[4 + i].GetInt32();
            row.Team       = fields[7].GetUInt32();
            row.RestedPct  = fields[8].GetFloat();
            rows.push_back(row);
        });
        // the highest level a player reaches is found first
        std::stable_sort(rows.begin(), rows.end(), [](CampBuff const& left, CampBuff const& right) { return left.MinLevel > right.MinLevel; });
        return rows;
    }();
    return table;
}

std::vector<EternityRules::QuestUse> const& EternityRules::GetQuestUses(uint32 spellId)
{
    static std::unordered_map<uint32, std::vector<QuestUse>> const table = []
    {
        std::unordered_map<uint32, std::vector<QuestUse>> rows;
        ForEachRow("eternity_spell_quest_use", "spell, creature, `range`, credit, item, count, despawn, attack", [&rows](Field* fields)
        {
            QuestUse row;
            row.CreatureEntry = fields[1].GetUInt32();
            row.Range         = fields[2].GetFloat();
            row.Credit        = fields[3].GetUInt32();
            row.Item          = fields[4].GetUInt32();
            row.Count         = fields[5].GetUInt32();
            row.Despawn       = fields[6].GetBool();
            row.Attack        = fields[7].GetBool();
            rows[fields[0].GetUInt32()].push_back(row);
        });
        return rows;
    }();
    return FindList(table, spellId);
}
