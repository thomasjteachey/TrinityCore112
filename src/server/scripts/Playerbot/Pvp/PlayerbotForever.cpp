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

#include "PlayerbotForever.h"

#include "PlayerbotPvpClassActions.h"

#include "DBCStores.h"
#include "EternityClassRules.h"
#include "EternityPvpBuilds.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "Pet.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using RankList = std::vector<uint32>;

    // Every active class and pet ability, its ranks grouped by spell family and
    // name.
    std::unordered_map<uint32, RankList> const& RankIndex()
    {
        static std::unordered_map<uint32, RankList> const index = []
        {
            std::unordered_set<uint32> abilities;
            auto addWithChain = [&abilities](uint32 spellId)
            {
                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
                if (!spellInfo)
                    return;
                abilities.insert(spellId);
                for (SpellInfo const* rank = spellInfo->ChainEntry ? spellInfo->ChainEntry->first : nullptr; rank;
                    rank = rank->ChainEntry ? rank->ChainEntry->next : nullptr)
                    abilities.insert(rank->Id);
            };

            for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
                if (ability)
                    addWithChain(ability->Spell);
            for (TalentEntry const* talent : sTalentStore)
                if (talent)
                    addWithChain(talent->SpellRank[0]);

            std::map<std::pair<uint32, std::string>, std::vector<SpellInfo const*>> byName;
            for (uint32 const spellId : abilities)
            {
                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
                if (!spellInfo || !spellInfo->SpellFamilyName || spellInfo->IsPassive() || !spellInfo->SpellName[0])
                    continue;
                byName[{ uint32(spellInfo->SpellFamilyName), spellInfo->SpellName[0] }].push_back(spellInfo);
            }

            std::unordered_map<uint32, RankList> built;
            for (auto const& [key, members] : byName)
            {
                // The damage, heal or trap effect a spell triggers carries its
                // name and costs nothing (Holy Nova's heal, Explosive Trap's
                // blast): not a rank anybody casts.
                auto costsSomething = [](SpellInfo const* spellInfo) { return spellInfo->ManaCost || spellInfo->ManaCostPercentage; };
                bool const anyCosts = std::any_of(members.begin(), members.end(), costsSomething);

                std::vector<SpellInfo const*> ranks;
                for (SpellInfo const* member : members)
                    if (!anyCosts || costsSomething(member))
                        ranks.push_back(member);

                std::sort(ranks.begin(), ranks.end(), [](SpellInfo const* left, SpellInfo const* right)
                {
                    if (left->SpellLevel != right->SpellLevel)
                        return left->SpellLevel > right->SpellLevel;
                    return left->Id > right->Id;
                });

                RankList ids;
                ids.reserve(ranks.size());
                for (SpellInfo const* rank : ranks)
                    ids.push_back(rank->Id);
                for (SpellInfo const* member : members)
                    built[member->Id] = ids;
            }

            TC_LOG_INFO("server.loading", ">> Playerbots: {} Forever class and pet spells grouped by rank", built.size());
            return built;
        }();
        return index;
    }

    uint8 TalentPoints(Player const* player, TalentEntry const* talent)
    {
        for (int8 rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            if (talent->SpellRank[rank] && player->HasTalent(talent->SpellRank[rank], player->GetActiveSpec()))
                return uint8(rank + 1);

        return 0;
    }

    struct TreeTalent
    {
        TalentEntry const* talent;
        uint8 tree;
    };

    std::vector<TreeTalent> const& ClassTalents(uint8 classId)
    {
        static std::array<std::vector<TreeTalent>, MAX_CLASSES> const byClass = []
        {
            std::array<std::vector<TreeTalent>, MAX_CLASSES> talents;
            for (TalentEntry const* talent : sTalentStore)
            {
                TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TabID) : nullptr;
                if (!tab || tab->PetTalentMask || tab->OrderIndex > 2)
                    continue;
                for (uint8 candidate = 1; candidate < MAX_CLASSES; ++candidate)
                    if (tab->ClassMask & (1u << (candidate - 1)))
                        talents[candidate].push_back({ talent, uint8(tab->OrderIndex) });
            }
            return talents;
        }();
        static std::vector<TreeTalent> const none;
        return classId < MAX_CLASSES ? byClass[classId] : none;
    }

    // Weapon coatings a rogue applies out of combat. On Forever, as in Classic,
    // they are items rather than spells, so the bot casts the item's spell.
    struct PoisonRank
    {
        uint8 level;
        uint32 spellId;
    };

    constexpr std::array<PoisonRank, 6> INSTANT_POISON = { { { 60, 11340 }, { 52, 11339 }, { 44, 11338 }, { 36, 8688 }, { 28, 8686 }, { 20, 8679 } } };
    constexpr std::array<PoisonRank, 5> DEADLY_POISON = { { { 60, 25351 }, { 54, 11356 }, { 46, 11355 }, { 38, 2824 }, { 30, 2823 } } };
    constexpr std::array<PoisonRank, 2> CRIPPLING_POISON = { { { 50, 11202 }, { 20, 3408 } } };

    template <std::size_t N>
    uint32 PoisonForLevel(std::array<PoisonRank, N> const& ranks, uint8 level)
    {
        for (PoisonRank const& rank : ranks)
            if (level >= rank.level)
                return rank.spellId;
        return 0;
    }

    void CoatWeapon(Player* bot, Item* weapon, uint32 spellId)
    {
        if (!weapon || !spellId || weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) || !sSpellMgr->GetSpellInfo(spellId))
            return;

        bot->CastSpell(weapon, spellId, true);
    }

    uint32 FirstKnown(Player const* bot, std::initializer_list<uint32> spellIds)
    {
        for (uint32 const spellId : spellIds)
            if (uint32 const known = playerbot::Forever::KnownRank(bot, spellId))
                return known;
        return 0;
    }

    void CoatWeapons(Player* bot)
    {
        Item* mainHand = bot->GetWeaponForAttack(BASE_ATTACK, true);
        Item* offHand = bot->GetWeaponForAttack(OFF_ATTACK, true);

        if (bot->GetClass() == CLASS_ROGUE)
        {
            uint8 const level = bot->GetLevel();
            uint32 const instant = PoisonForLevel(INSTANT_POISON, level);
            // Against people the off hand slows them; everywhere else it adds
            // damage over time.
            uint32 second = bot->InBattleground() ? PoisonForLevel(CRIPPLING_POISON, level) : PoisonForLevel(DEADLY_POISON, level);
            CoatWeapon(bot, mainHand, instant);
            CoatWeapon(bot, offHand, second ? second : instant);
        }
        else if (bot->GetClass() == CLASS_SHAMAN)
        {
            bool const enhancement = playerbot::Forever::TalentTree(bot) == 1;
            // Windfury 30, Flametongue 10, Rockbiter 1.
            uint32 const imbue = enhancement ? FirstKnown(bot, { 8232, 8017 }) : FirstKnown(bot, { 8024, 8017 });
            CoatWeapon(bot, mainHand, imbue);
            CoatWeapon(bot, offHand, enhancement ? FirstKnown(bot, { 8024, 8017 }) : imbue);
        }
    }

    // What a spell uses up or needs in the bags. Player characters buy these;
    // a bot has no errand for it.
    struct Supply
    {
        uint8 classId;
        uint32 itemId;
        uint32 count;
        uint32 forSpellId; // the exact rank that asks for the item
        bool anyRank;
    };

    constexpr Supply SUPPLIES[] =
    {
        { CLASS_WARLOCK, 6265,  5, 697,   true },  // Soul Shard: demons, healthstone, Soul Fire, Shadowburn
        { CLASS_ROGUE,   5140,  5, 1856,  true },  // Flash Powder: Vanish
        { CLASS_ROGUE,   5530,  5, 2094,  true },  // Blinding Powder: Blind
        { CLASS_PRIEST,  17028, 5, 21562, false }, // Holy Candle: Prayer of Fortitude
        { CLASS_PRIEST,  17029, 5, 21564, false }, // Sacred Candle: Prayer of Fortitude
        { CLASS_PRIEST,  17029, 5, 27683, false }, //                Prayer of Shadow Protection
        { CLASS_PRIEST,  17029, 5, 27681, false }, //                Prayer of Spirit
        { CLASS_MAGE,    17020, 5, 23028, true },  // Arcane Powder: Arcane Brilliance
        { CLASS_DRUID,   17021, 5, 21849, false }, // Wild Berries: Gift of the Wild
        { CLASS_DRUID,   17026, 5, 21850, false }, // Wild Thornroot: Gift of the Wild
        { CLASS_PALADIN, 21177, 20, 25898, true }, // Symbol of Kings: Greater Blessing of Kings
        { CLASS_PALADIN, 21177, 20, 25782, true }, //                  Greater Blessing of Might
        { CLASS_PALADIN, 21177, 20, 25894, true }, //                  Greater Blessing of Wisdom
        { CLASS_SHAMAN,  5175,  1, 8071,  true },  // Earth Totem
        { CLASS_SHAMAN,  5176,  1, 3599,  true },  // Fire Totem
        { CLASS_SHAMAN,  5177,  1, 5394,  true },  // Water Totem
        { CLASS_SHAMAN,  5178,  1, 8177,  true },  // Air Totem: Grounding
        { CLASS_SHAMAN,  5178,  1, 8512,  true },  //            Windfury
    };

    void StockSupplies(Player* bot)
    {
        for (Supply const& supply : SUPPLIES)
        {
            if (supply.classId != bot->GetClass() ||
                !(supply.anyRank ? playerbot::Forever::KnownRank(bot, supply.forSpellId) != 0 : bot->HasSpell(supply.forSpellId)))
                continue;

            // Refill only once half is gone, so a warlock does not get a shard
            // for every one it spends.
            uint32 const held = bot->GetItemCount(supply.itemId);
            if (held * 2 < supply.count || !held)
                bot->AddItem(supply.itemId, supply.count - held);
        }
    }

    // Demonic Pact keeps the bonus of a sacrificed demon while another one
    // fights (ForeverWarlockDemon in PlayerbotForeverSelectors.inl summons the
    // Imp for it). Should the bonus not hold, the pause keeps the warlock from
    // sacrificing one Imp after the other.
    constexpr uint32 NPC_IMP = 416;
    constexpr uint32 SPELL_DEMONIC_SACRIFICE = 18788;
    constexpr uint32 SPELL_DEMONIC_PACT = 425464;
    constexpr uint32 SPELL_BURNING_SHADOW = 18789;
    constexpr std::chrono::seconds SACRIFICE_PAUSE{ 300 };

    void SacrificeImp(Player* bot)
    {
        Pet const* pet = bot->GetPet();
        if (bot->GetClass() != CLASS_WARLOCK || !pet || !pet->IsAlive() || pet->GetEntry() != NPC_IMP ||
            !bot->HasSpell(SPELL_DEMONIC_SACRIFICE) || !bot->HasAura(SPELL_DEMONIC_PACT) || bot->HasAura(SPELL_BURNING_SHADOW) ||
            playerbot::PvpClassActions::IsCasterSpellCooldownActive(bot, playerbot::Forever::DEMON_SACRIFICE_TOKEN))
            return;

        playerbot::PvpClassActions::RegisterCasterSpellCooldown(bot, playerbot::Forever::DEMON_SACRIFICE_TOKEN, SACRIFICE_PAUSE);
        bot->CastSpell(bot, SPELL_DEMONIC_SACRIFICE, false);
    }

    // Token for the pause between two Upkeep passes of one bot. The other
    // playerbot tokens are 900004-900010 (PlayerbotPvpCore.cpp).
    constexpr uint32 UPKEEP_TOKEN = 900020;
    constexpr std::chrono::seconds UPKEEP_INTERVAL{ 20 };
}

namespace playerbot::Forever
{
    bool Active()
    {
        return EternityRules::ForeverClasses();
    }

    std::vector<uint32> const* RanksOf(uint32 spellId)
    {
        std::unordered_map<uint32, RankList> const& index = RankIndex();
        auto itr = index.find(spellId);
        return itr != index.end() ? &itr->second : nullptr;
    }

    uint32 KnownRank(Player const* player, uint32 spellId)
    {
        return player && spellId ? FindRank(spellId, [player](uint32 rank) { return player->HasSpell(rank); }) : 0;
    }

    uint32 KnownPetRank(Player const* player, uint32 spellId)
    {
        Pet const* pet = player ? player->GetPet() : nullptr;
        return pet && spellId ? FindRank(spellId, [pet](uint32 rank) { return pet->HasSpell(rank); }) : 0;
    }

    bool IsRankOf(uint32 spellId, uint32 otherRankId)
    {
        return spellId && FindRank(otherRankId, [spellId](uint32 rank) { return rank == spellId; }) != 0;
    }

    SpellInfo const* EffectiveSpell(Player const* player, SpellInfo const* spellInfo)
    {
        SpellInfo const* replacement = EternityRules::GetOverrideSpell(player, spellInfo);
        return replacement ? replacement : spellInfo;
    }

    int32 CastTimeMs(Player const* player, SpellInfo const* spellInfo)
    {
        if (!Active())
            return static_cast<int32>(spellInfo->CalcCastTime());

        spellInfo = EffectiveSpell(player, spellInfo);
        int32 time = static_cast<int32>(spellInfo->CalcCastTime());
        player->ModSpellCastTime(spellInfo, time);
        return std::max(0, time);
    }

    bool MeetsCastTimeLimit(Player const* player, int32 castTimeMs, int32 limitMs)
    {
        if (limitMs < 0)
            return true;
        if (!limitMs)
            return castTimeMs <= 0;

        // Match WorldObject::ModSpellCastTime's final multiplier and truncation.
        // Curse of Tongues slows even a successful proc. Haste alone should
        // likewise never qualify an ordinary cast for the shortened window.
        return castTimeMs <= int32(float(limitMs) * player->GetFloatValue(UNIT_MOD_CAST_SPEED));
    }

    bool IsPureDispel(SpellInfo const* spellInfo)
    {
        if (!spellInfo)
            return false;

        bool dispels = false;
        for (SpellEffectInfo const& effect : spellInfo->GetEffects())
        {
            switch (effect.Effect)
            {
                case SPELL_EFFECT_DISPEL:
                    dispels = true;
                    break;
                case SPELL_EFFECT_SCHOOL_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
                case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                    return false;
                default:
                    break;
            }
        }
        return dispels;
    }

    uint8 TalentTree(Player const* player)
    {
        if (!player)
            return NO_TREE;

        // Asked several times per decision, also about group members. Spending,
        // refunding and levelling all change the key; the minute covers a
        // talent change that leaves it alone.
        struct CachedTree
        {
            uint64 guid = 0;
            uint32 key = 0;
            uint8 tree = NO_TREE;
        };
        thread_local std::array<CachedTree, 64> cache;

        uint64 const guid = player->GetGUID().GetRawValue();
        uint32 const minute = GameTime::GetGameTimeMS() / 60000;
        uint32 const key = (minute << 16) ^ (uint32(player->GetLevel()) << 9) ^ (uint32(player->GetActiveSpec()) << 8) ^
            uint32(player->GetFreeTalentPoints());
        CachedTree& cached = cache[guid % cache.size()];
        if (cached.guid == guid && cached.key == key)
            return cached.tree;

        std::array<uint32, 3> points = { };
        for (TreeTalent const& entry : ClassTalents(player->GetClass()))
            points[entry.tree] += TalentPoints(player, entry.talent);

        uint8 tree = NO_TREE;
        for (uint8 candidate = 0; candidate < points.size(); ++candidate)
            if (points[candidate] && (tree == NO_TREE || points[candidate] > points[tree]))
                tree = candidate;

        cached = { guid, key, tree };
        return tree;
    }

    uint32 TreeSignatureSpell(uint8 classId, uint8 tree)
    {
        if (tree > 2)
            return 0;

        switch (classId)
        {
            case CLASS_WARRIOR: return std::array<uint32, 3>{ { 12294, 23881, 23922 } }[tree];
            case CLASS_PALADIN: return std::array<uint32, 3>{ { 1310911, 1328544, 1310735 } }[tree];
            case CLASS_HUNTER:  return std::array<uint32, 3>{ { 19574, 1310687, 1310533 } }[tree];
            case CLASS_ROGUE:   return std::array<uint32, 3>{ { 399956, 13750, 1316709 } }[tree];
            case CLASS_PRIEST:  return std::array<uint32, 3>{ { 10060, 401859, 15473 } }[tree];
            case CLASS_SHAMAN:  return std::array<uint32, 3>{ { 16166, 425336, 408521 } }[tree];
            case CLASS_MAGE:    return std::array<uint32, 3>{ { 12042, 11129, 11426 } }[tree];
            case CLASS_WARLOCK: return std::array<uint32, 3>{ { 1316697, 425464, 412758 } }[tree];
            case CLASS_DRUID:   return std::array<uint32, 3>{ { 24858, 1322605, 408120 } }[tree];
            default:            return 0;
        }
    }

    uint32 SpendTalents(Player* bot, uint8 tree)
    {
        if (!bot || !bot->GetFreeTalentPoints())
            return 0;

        uint32 spent = 0;
        for (EternityRules::Pvp::TalentBuild const& build : EternityRules::Pvp::TalentBuilds())
        {
            if (build.classId != bot->GetClass() || build.tree != tree)
                continue;

            for (EternityRules::Pvp::BuildStep const& step : build.steps)
            {
                TalentSpellPos const* position = GetTalentSpellPos(step.firstRankSpellId);
                TalentEntry const* talent = position ? sTalentStore.LookupEntry(position->talent_id) : nullptr;
                if (!talent)
                {
                    TC_LOG_ERROR("playerbots.pve", "Forever talent build of class {} tree {} names {}, which is no talent here.",
                        uint32(build.classId), uint32(build.tree), step.firstRankSpellId);
                    continue;
                }

                for (uint8 points = TalentPoints(bot, talent); points < step.points; ++points)
                {
                    uint32 const before = bot->GetFreeTalentPoints();
                    if (!before)
                        return spent;
                    bot->LearnTalent(talent->ID, points);
                    if (bot->GetFreeTalentPoints() >= before)
                        break;
                    spent += before - bot->GetFreeTalentPoints();
                }
            }
        }
        return spent;
    }

    std::vector<uint32> const& StartingSpells(uint8 classId)
    {
        static std::array<std::vector<uint32>, MAX_CLASSES> const spells = []
        {
            std::array<std::vector<uint32>, MAX_CLASSES> byClass;
            byClass[CLASS_WARRIOR] = { 2457, 78 };    // Battle Stance, Heroic Strike
            byClass[CLASS_PALADIN] = { 635, 20154 };  // Holy Light, Seal of Righteousness
            byClass[CLASS_HUNTER]  = { 75, 2973 };    // Auto Shot, Raptor Strike
            byClass[CLASS_ROGUE]   = { 1752, 2098 };  // Sinister Strike, Eviscerate
            byClass[CLASS_PRIEST]  = { 585, 2050 };   // Smite, Lesser Heal
            byClass[CLASS_SHAMAN]  = { 403, 331 };    // Lightning Bolt, Healing Wave
            byClass[CLASS_MAGE]    = { 133, 168 };    // Fireball, Frost Armor
            byClass[CLASS_WARLOCK] = { 686, 687 };    // Shadow Bolt, Demon Skin
            byClass[CLASS_DRUID]   = { 5176, 5185 };  // Wrath, Healing Touch
            return byClass;
        }();
        static std::vector<uint32> const none;
        return classId < MAX_CLASSES ? spells[classId] : none;
    }

    bool IsSupply(Player const* bot, uint32 itemId)
    {
        if (!Active() || !bot)
            return false;

        return std::any_of(std::begin(SUPPLIES), std::end(SUPPLIES), [bot, itemId](Supply const& supply)
        {
            return supply.classId == bot->GetClass() && supply.itemId == itemId;
        });
    }

    bool IsStationaryChannel(uint32 spellId)
    {
        // Mind Flay, Volley, Rain of Fire, Blizzard, Tranquility, Hurricane.
        for (uint32 const channel : { 15407u, 1510u, 5740u, 10u, 740u, 16914u })
            if (IsRankOf(spellId, channel))
                return true;
        return false;
    }

    bool IsOffGlobalCooldown(uint32 spellId)
    {
        SpellInfo const* spellInfo = Active() && spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
        return spellInfo && !spellInfo->StartRecoveryTime && !spellInfo->IsNextMeleeSwingSpell() && !spellInfo->IsAutoRepeatRangedSpell() &&
            !spellInfo->IsChanneled() && !spellInfo->CalcCastTime();
    }

    void Upkeep(Player* bot)
    {
        if (!Active() || !bot || !bot->IsAlive() || !bot->IsInWorld() || bot->IsInCombat() ||
            bot->HasUnitState(UNIT_STATE_CASTING) || PvpClassActions::IsCasterSpellCooldownActive(bot, UPKEEP_TOKEN))
            return;

        PvpClassActions::RegisterCasterSpellCooldown(bot, UPKEEP_TOKEN, UPKEEP_INTERVAL);
        StockSupplies(bot);
        CoatWeapons(bot);
        SacrificeImp(bot);
    }
}
