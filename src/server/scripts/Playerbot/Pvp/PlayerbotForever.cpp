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

    struct BuildStep
    {
        uint32 firstRankSpellId;
        uint8 points; // the talent's total once this step is done
    };

    struct TalentBuild
    {
        uint8 classId;
        uint8 tree;
        std::vector<BuildStep> steps;
    };

    // PvP builds informed by wow-mate.com/forever/builds (2026-12-28).
    // Favor level 60 players with 20+ battlegrounds and 60%+ wins, adapting
    // their picks to the spells the bots use. Each build finishes its own
    // tree at 40, then spends the remaining 20 points in the other trees.
    // Steps are cumulative and must meet tier and prerequisite rules in order.
    std::vector<TalentBuild> const& TalentBuilds()
    {
        static std::vector<TalentBuild> const builds = {
            // Arms (31/17/3)
            { CLASS_WARRIOR, 0, {
                { 16462, 2 }, { 12286, 3 }, { 12295, 3 }, { 12290, 2 }, { 12296, 1 }, { 12834, 3 }, { 12285, 1 },
                { 1310222, 1 }, { 12163, 3 }, { 16493, 1 }, { 12292, 1 }, { 1290261, 4 }, { 12289, 1 }, { 1290261, 5 },
                { 1289682, 2 }, { 16493, 2 }, { 12294, 1 },
                { 12320, 5 }, { 12321, 5 }, { 12323, 1 }, { 12317, 5 }, { 16487, 1 }, { 12962, 3 },
            } },
            // Fury (20/31/0)
            { CLASS_WARRIOR, 1, {
                { 12320, 5 }, { 12322, 5 }, { 12323, 1 }, { 12317, 4 }, { 1329555, 1 }, { 23584, 4 }, { 12328, 1 },
                { 23584, 5 }, { 1323963, 3 }, { 12319, 3 }, { 1310315, 2 }, { 23881, 1 },
                { 12286, 3 }, { 12282, 2 }, { 12295, 3 }, { 12290, 2 }, { 12834, 3 }, { 12296, 1 }, { 12285, 1 },
                { 16493, 2 }, { 12282, 3 }, { 16462, 2 },
            } },
            // Protection (5/15/31)
            { CLASS_WARRIOR, 2, {
                { 12298, 5 }, { 12797, 3 }, { 12297, 2 }, { 12975, 1 }, { 1310316, 2 }, { 12313, 1 }, { 12297, 3 },
                { 1310317, 1 }, { 12311, 2 }, { 12297, 5 }, { 12809, 1 }, { 29787, 2 }, { 12312, 2 }, { 16538, 5 },
                { 23922, 1 },
                { 12320, 5 }, { 12322, 5 }, { 12323, 1 }, { 12317, 4 }, { 16462, 5 },
            } },
            // Holy (31/7/13)
            { CLASS_PALADIN, 0, {
                { 20205, 5 }, { 20237, 3 }, { 1310899, 2 }, { 20216, 1 }, { 20210, 4 }, { 1328548, 1 }, { 426065, 2 },
                { 1310904, 2 }, { 1311606, 1 }, { 1328550, 2 }, { 20210, 5 }, { 429144, 1 }, { 5923, 5 }, { 1310911, 1 },
                { 20101, 5 }, { 20117, 3 }, { 1311074, 2 }, { 26022, 2 }, { 1311074, 3 }, { 20257, 5 }, { 20174, 2 },
            } },
            // Protection (0/31/20)
            { CLASS_PALADIN, 1, {
                { 20127, 5 }, { 20189, 3 }, { 1224697, 2 }, { 1311015, 1 }, { 20150, 2 }, { 20487, 2 }, { 1310994, 1 },
                { 20468, 3 }, { 20487, 3 }, { 20925, 1 }, { 20177, 4 }, { 1311034, 3 }, { 1328546, 2 }, { 1328544, 1 },
                { 20060, 5 }, { 25956, 2 }, { 1311074, 3 }, { 26022, 2 }, { 9453, 2 }, { 20117, 1 }, { 1311087, 1 },
                { 20117, 3 }, { 20101, 2 },
            } },
            // Retribution (12/8/31)
            { CLASS_PALADIN, 2, {
                { 20101, 5 }, { 25956, 2 }, { 20117, 3 }, { 20375, 1 }, { 26022, 2 }, { 9453, 1 }, { 1311074, 1 },
                { 1311087, 1 }, { 20111, 3 }, { 1311074, 2 }, { 20066, 1 }, { 20049, 3 }, { 1311074, 3 }, { 1311084, 5 },
                { 1310735, 1 },
                { 20262, 5 }, { 20224, 5 }, { 1237268, 2 }, { 20257, 5 }, { 20189, 3 },
            } },
            // Beast Mastery (31/20/0)
            { CLASS_HUNTER, 0, {
                { 19552, 5 }, { 1223755, 2 }, { 24443, 2 }, { 19583, 1 }, { 19596, 1 }, { 19616, 4 }, { 1293241, 1 },
                { 19598, 4 }, { 19577, 1 }, { 19590, 2 }, { 19598, 5 }, { 19616, 5 }, { 19621, 5 }, { 19574, 1 },
                { 19426, 5 }, { 1223984, 5 }, { 415405, 2 }, { 1310661, 3 }, { 1299346, 1 }, { 19485, 4 },
            } },
            // Marksmanship (0/31/20)
            { CLASS_HUNTER, 1, {
                { 19498, 3 }, { 19426, 2 }, { 1223984, 5 }, { 415405, 2 }, { 19426, 5 }, { 1299346, 1 }, { 19485, 4 },
                { 19503, 1 }, { 19461, 3 }, { 19485, 5 }, { 19507, 5 }, { 1310687, 1 },
                { 19295, 5 }, { 19255, 3 }, { 19184, 2 }, { 19263, 1 }, { 19290, 3 }, { 19239, 1 }, { 19306, 1 },
                { 19239, 2 }, { 19184, 5 },
            } },
            // Survival (0/20/31)
            { CLASS_HUNTER, 2, {
                { 19295, 5 }, { 19159, 2 }, { 19255, 3 }, { 19263, 1 }, { 19290, 3 }, { 19255, 4 }, { 1310627, 5 },
                { 1317257, 1 }, { 440529, 1 }, { 1310532, 2 }, { 1310496, 1 }, { 19168, 5 }, { 1310533, 1 },
                { 19426, 5 }, { 1223984, 5 }, { 415405, 2 }, { 1310661, 3 }, { 1299346, 1 }, { 19485, 4 },
            } },
            // Assassination (31/19/1)
            { CLASS_ROGUE, 0, {
                { 14138, 5 }, { 14165, 3 }, { 14156, 2 }, { 14983, 2 }, { 14128, 2 }, { 1329256, 1 }, { 14177, 1 },
                { 16513, 3 }, { 14156, 3 }, { 14179, 4 }, { 1329328, 1 }, { 14186, 3 }, { 14174, 2 }, { 399956, 1 },
                { 14162, 3 }, { 13712, 2 }, { 1224716, 3 }, { 13705, 2 }, { 1329265, 2 }, { 13705, 3 }, { 13743, 2 },
                { 1310711, 1 }, { 18427, 1 }, { 13754, 2 }, { 14057, 1 },
            } },
            // Combat (20/31/0)
            { CLASS_ROGUE, 1, {
                { 14162, 3 }, { 13732, 2 }, { 13705, 3 }, { 13743, 2 }, { 13742, 2 }, { 1329265, 2 }, { 13713, 1 },
                { 1310711, 1 }, { 30919, 2 }, { 18427, 1 }, { 13754, 1 }, { 13877, 1 }, { 13715, 2 }, { 13960, 2 },
                { 1329284, 3 }, { 13960, 3 }, { 13754, 2 }, { 13750, 1 },
                { 14138, 5 }, { 14156, 3 }, { 14165, 2 }, { 14128, 2 }, { 14983, 2 }, { 1329256, 1 }, { 14177, 1 },
                { 14113, 1 }, { 14165, 3 }, { 14144, 2 },
            } },
            // Subtlety (12/8/31)
            { CLASS_ROGUE, 2, {
                { 14057, 5 }, { 14082, 2 }, { 13975, 3 }, { 14183, 1 }, { 13976, 3 }, { 14171, 1 }, { 14278, 1 },
                { 13981, 2 }, { 14171, 3 }, { 14185, 1 }, { 16511, 1 }, { 1224782, 2 }, { 1310728, 1 }, { 1329286, 5 },
                { 1316709, 1 },
                { 14138, 5 }, { 14156, 3 }, { 14165, 2 }, { 14128, 2 }, { 14162, 3 }, { 13732, 2 }, { 13705, 1 },
                { 13743, 2 },
            } },
            // Discipline (31/20/0)
            { CLASS_PRIEST, 0, {
                { 1225132, 5 }, { 14531, 2 }, { 14523, 3 }, { 14751, 1 }, { 14748, 3 }, { 14521, 1 }, { 402000, 1 },
                { 14521, 3 }, { 14520, 2 }, { 402174, 1 }, { 425280, 4 }, { 431622, 3 }, { 425280, 5 }, { 14520, 3 },
                { 10060, 1 },
                { 14908, 3 }, { 14913, 2 }, { 18530, 5 }, { 14892, 3 }, { 27811, 1 }, { 14913, 3 }, { 14912, 3 },
                { 1328569, 1 }, { 14889, 1 },
            } },
            // Holy (20/31/0)
            { CLASS_PRIEST, 1, {
                { 14908, 3 }, { 14889, 2 }, { 18530, 5 }, { 14892, 3 }, { 14889, 3 }, { 14913, 1 }, { 14912, 3 },
                { 1328569, 1 }, { 14913, 2 }, { 20711, 1 }, { 14901, 4 }, { 14898, 3 }, { 1317006, 1 }, { 14913, 3 },
                { 401859, 1 },
                { 1225132, 5 }, { 14523, 3 }, { 14531, 2 }, { 14751, 1 }, { 14748, 3 }, { 14521, 1 }, { 402000, 1 },
                { 14521, 3 }, { 14520, 2 },
            } },
            // Shadow (17/3/31)
            { CLASS_PRIEST, 2, {
                { 15326, 5 }, { 17322, 2 }, { 15275, 2 }, { 15260, 1 }, { 15407, 1 }, { 1225139, 2 }, { 15392, 2 },
                { 15286, 1 }, { 15257, 3 }, { 15260, 2 }, { 15487, 1 }, { 1309950, 2 }, { 15260, 4 }, { 15259, 5 },
                { 15473, 1 },
                { 1225132, 5 }, { 14523, 3 }, { 14531, 2 }, { 14748, 3 }, { 14521, 2 }, { 402000, 1 }, { 14521, 3 },
                { 14913, 3 },
            } },
            // Elemental (31/4/16)
            { CLASS_SHAMAN, 0, {
                { 16039, 1 }, { 16035, 4 }, { 16578, 3 }, { 16038, 2 }, { 16164, 1 }, { 28996, 2 }, { 16038, 3 },
                { 16035, 5 }, { 29062, 3 }, { 16086, 2 }, { 16120, 1 }, { 408438, 3 }, { 1222988, 1 }, { 16089, 5 },
                { 16166, 1 },
                { 16179, 5 }, { 1223033, 3 }, { 16173, 2 }, { 408510, 1 }, { 16181, 1 }, { 16173, 5 }, { 16190, 1 },
                { 16255, 4 },
            } },
            // Enhancement (17/31/3)
            { CLASS_SHAMAN, 1, {
                { 16255, 5 }, { 415140, 3 }, { 17485, 2 }, { 16266, 3 }, { 1223030, 1 }, { 17485, 3 }, { 17364, 1 },
                { 16256, 3 }, { 16262, 1 }, { 30812, 2 }, { 1223031, 2 }, { 16262, 2 }, { 408498, 5 }, { 425336, 1 },
                { 16035, 5 }, { 16040, 3 }, { 30160, 2 }, { 16164, 1 }, { 30160, 3 }, { 16038, 3 }, { 16086, 2 },
                { 16179, 3 },
            } },
            // Restoration (0/20/31)
            { CLASS_SHAMAN, 2, {
                { 16179, 5 }, { 16184, 2 }, { 1223033, 3 }, { 408510, 1 }, { 16176, 1 }, { 16181, 3 }, { 16190, 1 },
                { 16194, 4 }, { 16188, 1 }, { 29206, 3 }, { 16194, 5 }, { 16178, 5 }, { 408521, 1 },
                { 17485, 5 }, { 16258, 2 }, { 16255, 3 }, { 16254, 3 }, { 16255, 5 }, { 16252, 5 },
            } },
            // Arcane (31/17/3)
            { CLASS_MAGE, 0, {
                { 11237, 5 }, { 400588, 2 }, { 11213, 3 }, { 400574, 1 }, { 11247, 2 }, { 11242, 2 }, { 1326079, 1 },
                { 11255, 2 }, { 11213, 5 }, { 12043, 1 }, { 11232, 4 }, { 15058, 3 }, { 11232, 5 }, { 11210, 1 },
                { 12042, 1 },
                { 18459, 5 }, { 11119, 5 }, { 11366, 1 }, { 11100, 2 }, { 11103, 2 }, { 400624, 1 }, { 11103, 3 },
                { 29438, 3 },
            } },
            // Fire (17/31/3)
            { CLASS_MAGE, 1, {
                { 18459, 5 }, { 11119, 5 }, { 11366, 1 }, { 11078, 2 }, { 11083, 2 }, { 11095, 3 }, { 400624, 1 },
                { 11083, 3 }, { 11113, 1 }, { 11115, 3 }, { 11103, 1 }, { 11124, 3 }, { 11103, 3 }, { 11129, 1 },
                { 11237, 2 }, { 28574, 3 }, { 11210, 2 }, { 11213, 3 }, { 11247, 1 }, { 11213, 5 }, { 29441, 2 },
                { 11255, 2 }, { 29438, 3 },
            } },
            // Frost (20/0/31)
            { CLASS_MAGE, 2, {
                { 11070, 5 }, { 11207, 5 }, { 1312002, 1 }, { 11175, 3 }, { 11071, 1 }, { 11958, 1 }, { 16757, 2 },
                { 11170, 2 }, { 12472, 1 }, { 400647, 2 }, { 11170, 3 }, { 11071, 3 }, { 11165, 1 }, { 29438, 2 },
                { 11189, 1 }, { 11426, 1 },
                { 28574, 3 }, { 11237, 2 }, { 11213, 5 }, { 11247, 1 }, { 11210, 2 }, { 29441, 2 }, { 11255, 2 },
                { 18462, 3 },
            } },
            // Affliction (31/11/9)
            { CLASS_WARLOCK, 0, {
                { 17810, 5 }, { 18218, 2 }, { 18174, 3 }, { 18288, 1 }, { 427712, 3 }, { 18827, 1 }, { 18223, 1 },
                { 1310949, 2 }, { 18094, 2 }, { 18265, 1 }, { 17804, 3 }, { 18827, 2 }, { 18271, 5 }, { 1316697, 1 },
                { 18697, 5 }, { 18731, 3 }, { 1235316, 2 }, { 1225214, 1 }, { 17793, 5 }, { 1225220, 4 },
            } },
            // Demonology (20/31/0)
            { CLASS_WARLOCK, 1, {
                { 18697, 5 }, { 18731, 3 }, { 1225214, 2 }, { 18788, 1 }, { 18709, 2 }, { 1235316, 2 }, { 18708, 1 },
                { 18769, 4 }, { 19028, 1 }, { 412732, 3 }, { 18769, 5 }, { 23785, 5 }, { 425464, 1 },
                { 17810, 5 }, { 18218, 2 }, { 18174, 3 }, { 18288, 1 }, { 427712, 3 }, { 18827, 1 }, { 18223, 1 },
                { 18094, 2 }, { 18827, 2 }, { 17783, 1 },
            } },
            // Destruction (0/20/31)
            { CLASS_WARLOCK, 2, {
                { 17788, 5 }, { 18119, 4 }, { 17917, 1 }, { 17877, 1 }, { 17959, 4 }, { 1293817, 1 }, { 17927, 3 },
                { 17959, 5 }, { 1225228, 1 }, { 412751, 3 }, { 17917, 2 }, { 426316, 5 }, { 412758, 1 },
                { 18697, 5 }, { 18731, 3 }, { 1235316, 2 }, { 18754, 3 }, { 18709, 2 }, { 18708, 1 }, { 440870, 2 },
                { 1225214, 2 },
            } },
            // Balance (31/0/20)
            { CLASS_DRUID, 0, {
                { 16814, 5 }, { 16845, 3 }, { 16821, 2 }, { 1223082, 2 }, { 1223083, 1 }, { 16819, 2 }, { 5570, 1 },
                { 16909, 4 }, { 16880, 1 }, { 408248, 3 }, { 16909, 5 }, { 1223081, 5 }, { 24858, 1 },
                { 17063, 5 }, { 17069, 5 }, { 1328621, 1 }, { 17106, 3 }, { 17003, 1 }, { 18562, 1 }, { 17003, 5 },
            } },
            // Feral Combat (9/31/11)
            { CLASS_DRUID, 1, {
                { 16934, 5 }, { 17002, 2 }, { 17056, 3 }, { 1238122, 1 }, { 16998, 2 }, { 16942, 2 }, { 16972, 3 },
                { 16958, 2 }, { 17007, 1 }, { 1223242, 2 }, { 1328613, 1 }, { 16966, 1 }, { 1223246, 4 }, { 16966, 2 },
                { 1322605, 1 },
                { 17003, 5 }, { 17069, 5 }, { 1328621, 1 }, { 1223081, 5 }, { 1223082, 2 }, { 16819, 2 },
            } },
            // Restoration (20/0/31)
            { CLASS_DRUID, 2, {
                { 17063, 5 }, { 17069, 5 }, { 1328621, 1 }, { 17104, 4 }, { 18562, 1 }, { 17111, 3 }, { 17104, 5 },
                { 17116, 1 }, { 1309631, 3 }, { 17106, 1 }, { 17074, 5 }, { 408120, 1 },
                { 1223081, 5 }, { 16819, 2 }, { 1223082, 2 }, { 16845, 1 }, { 1223083, 1 }, { 16918, 3 }, { 16845, 2 },
                { 5570, 1 }, { 16845, 3 }, { 16814, 3 },
            } },
        };
        return builds;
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
        for (TalentBuild const& build : TalentBuilds())
        {
            if (build.classId != bot->GetClass() || build.tree != tree)
                continue;

            for (BuildStep const& step : build.steps)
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
