/*
 * `.legacy measure`: asks every perk hook of the Legacy system what it answers
 * for one character, here and now. It calls the same functions the core calls, so
 * a perk that is off in a battleground reads as off in one. Nothing is changed.
 */

#include "Legacy.h"

#include "Loot.h"
#include "LootMgr.h"
#include "Map.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"

#include <map>

namespace
{
    constexpr uint32 ROLLS = 10000;
    constexpr uint32 SPELL_RECIPE_WOLF_MEAT = 2538;         // Charred Wolf Meat, a cooking recipe
    constexpr uint32 SPELL_WELL_FED = 19705;                // "Well Fed", a food buff
    constexpr uint32 SPELL_GROUP_BUFF = 21562;              // Prayer of Fortitude
    constexpr int32 MINUTE_MS = 60000;

    int32 DurationWithPerks(Player const* player, uint32 spell, int32 duration)
    {
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spell))
            Legacy::ModAuraDuration(spellInfo, player, duration);
        return duration;
    }

    std::map<uint32, uint32> RollLoot(LootTemplate const* loot, Player const* player, bool gathering)
    {
        std::map<uint32, uint32> drops;
        Legacy::ScarceLootScope const scope(player, gathering);
        for (uint32 i = 0; i < ROLLS; ++i)
        {
            Loot rolled;
            loot->Process(rolled, true, LOOT_MODE_DEFAULT);
            for (LootItem const& item : rolled.items)
                ++drops[item.itemid];
        }
        return drops;
    }
}

std::vector<std::string> Legacy::Measure(Player* player, uint32 gatherLoot)
{
    std::vector<std::string> out;
    auto line = [&](Perk perk, char const* name, std::string const& text)
    {
        out.push_back(Trinity::StringFormat("LM {} {} rank {}: {}", uint32(perk), name, uint32(GetPerkRank(player, perk)), text));
    };

    Map const* map = player->FindMap();
    out.push_back(Trinity::StringFormat("LM at map {} dungeon {} battleground {} level {}", player->GetMapId(),
        map && map->IsDungeon() ? 1 : 0, map && map->IsBattlegroundOrArena() ? 1 : 0, uint32(player->GetLevel())));

    line(PERK_WORKING_OVERTIME, "skill-up chance 500 of 1000 becomes", std::to_string(ModSkillUpChance(player, 500)));

    if (LootTemplate const* loot = gatherLoot ? LootTemplates_Gameobject.GetLootFor(gatherLoot) : nullptr)
    {
        std::map<uint32, uint32> const plain = RollLoot(loot, player, false);
        std::map<uint32, uint32> const perk = RollLoot(loot, player, true);
        for (auto const& entry : plain)
        {
            auto itr = perk.find(entry.first);
            line(PERK_BOUNTIFUL_HARVEST, "drops in 10000", Trinity::StringFormat("item {} plain {} with perk {}", entry.first,
                entry.second, itr != perk.end() ? itr->second : 0));
        }
    }

    uint32 extra = 0;
    if (SpellInfo const* recipe = sSpellMgr->GetSpellInfo(SPELL_RECIPE_WOLF_MEAT))
        for (uint32 i = 0; i < ROLLS; ++i)
            extra += ExtraCookingResults(player, recipe);
    line(PERK_MASTER_CHEF, "extra results in 10000", std::to_string(extra));

    line(PERK_BARTERING, "price 10000 becomes", std::to_string(ModVendorPrice(player, 10000)));

    uint32 fish = 0;
    for (uint32 i = 0; i < ROLLS; ++i)
    {
        Loot caught;
        LootStoreItem const entry(6289, 0, 100.0f, false, LOOT_MODE_DEFAULT, 0, 1, 1);
        caught.AddItem(entry);
        OnFishLoot(player, &caught);
        for (LootItem const& item : caught.items)
            fish += item.count - 1;
    }
    line(PERK_LUREMASTER, "extra fish in 10000 (pole and lure needed)", std::to_string(fish));

    line(PERK_DEDICATED_STUDY, "would give (0 nothing, 1 skill, 2 essence)", std::to_string(uint32(DedicatedStudyPreview(player))));
    line(PERK_WELL_RESTED, "gain x, cap x", Trinity::StringFormat("{:.2f} {:.2f}", RestGainMultiplier(player), RestCapMultiplier(player)));
    line(PERK_THRILL, "percent per kill", std::to_string(GetPerkValue(player, PERK_THRILL)));
    line(PERK_HIGH_ALERT, "stealth detection from auras", std::to_string(player->GetTotalAuraModifier(SPELL_AURA_MOD_STEALTH_DETECT)));

    std::string talents;
    for (uint8 level : { 4, 5, 6, 7, 8, 9, 10, 30, 59, 60 })
        talents += Trinity::StringFormat("{}:{} ", uint32(level), player->CalculateTalentsPointsForLevel(level));
    line(PERK_TALENTED, "talent points by level", talents);

    line(PERK_FIELD_MEDICINE, "60 s Recently Bandaged becomes ms",
        std::to_string(DurationWithPerks(player, uint32(GetPerkParam(PERK_FIELD_MEDICINE, 0)), MINUTE_MS)));
    line(PERK_FREQUENT_FLIER, "fare 1000 becomes, speed x", Trinity::StringFormat("{} {:.2f}", ModTaxiCost(player, 1000), TaxiSpeedMultiplier(player)));
    line(PERK_GOURMAND, "60 s Well Fed becomes ms", std::to_string(DurationWithPerks(player, SPELL_WELL_FED, MINUTE_MS)));
    line(PERK_QUICK_AND_DEAD, "ghost speed percent, free time ms", Trinity::StringFormat("{} {}",
        GetPerkValue(player, PERK_QUICK_AND_DEAD, 0), GetPerkValue(player, PERK_QUICK_AND_DEAD, 1)));
    line(PERK_REINFORCE, "death durability loss 0.1000 becomes", Trinity::StringFormat("{:.4f}", ModDeathDurabilityLoss(player, 0.1)));
    line(PERK_GREAT_HONOR, "honor gain x", Trinity::StringFormat("{:.2f}", player->GetTotalAuraMultiplier(SPELL_AURA_MOD_HONOR_GAIN_PCT)));
    line(PERK_PERMANENCE, "60 s Prayer of Fortitude becomes ms", std::to_string(DurationWithPerks(player, SPELL_GROUP_BUFF, MINUTE_MS)));
    line(PERK_DIPLOMAT, "reputation gain percent from auras", std::to_string(player->GetTotalAuraModifier(SPELL_AURA_MOD_REPUTATION_GAIN)));

    std::string waived;
    for (auto const& [spell, data] : player->GetSpellMap())
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spell))
            if (IsReagentWaived(player, spellInfo))
                waived += std::to_string(spell) + ' ';
    line(PERK_REAGENT_ECONOMY, "known spells waived", waived.empty() ? "none" : waived);

    return out;
}
