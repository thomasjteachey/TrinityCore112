/*
 * Legacy system. See Legacy.h for what it is and LegacyRules.h for the rules.
 */

#include "Legacy.h"
#include "LegacyRules.h"

#include "AddonRequestRoutes.h"
#include "Chat.h"
#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameObject.h"
#include "GameObjectData.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "Loot.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <array>
#include <map>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace Legacy
{
    // What a Player carries. Loaded in LoadPlayer; absent for bots and virtual sessions.
    struct EarnedChallenge
    {
        uint32 Date = 0;
        uint32 Guid = 0;                // the character that earned it first
        std::string Name;
    };

    struct PlayerState
    {
        uint32 Account = 0;
        bool Hardcore = false;                              // a Hardcore challenge mode character
        Rules::RankMap Ranks;                               // node -> rank
        std::array<uint8, PERK_MAX> PerkRank = { };
        std::map<uint32, EarnedChallenge> Earned;           // achievement -> who and when
        std::set<std::pair<uint32, uint32>> Claims;         // (character guid or 0, reward id)
        uint32 EarnedPoints = 0;
    };
}

namespace
{
    using namespace Legacy;

    constexpr char const* LINE_PREFIX = "CCGAME\tLEGACY:";
    constexpr std::size_t LINE_PAYLOAD_MAX = 230;           // a chat message is 255 bytes; the prefix takes 14
    constexpr uint32 PROTOCOL_VERSION = 1;
    constexpr uint32 CURRENCY_ID = 4225;                    // Forever's LEGACY_POINTS_TRAIT_CURRENCY_ID
    constexpr uint32 TRACK_FACTION_ID = 2802;               // Forever's LEGACY_REWARD_TRACK_FACTION_ID
    constexpr uint32 NODE_FLAG_NEVER_PURCHASABLE = 0x2;     // Enum.TraitNodeFlag.NeverPurchasable
    constexpr uint32 SETTING_HARDCORE_MODE = 0;             // ChallengeModes.h, SETTING_HARDCORE

    enum ApplyAura : uint8
    {
        APPLY_NEVER         = 0,
        APPLY_ALWAYS        = 1,
        APPLY_OUTSIDE_BG    = 2,
        APPLY_AS_GHOST      = 3
    };

    enum TrackSource : uint32
    {
        TRACK_SOURCE_POINTS = 0,        // Legacy Points earned by the account (Forever's rule)
        TRACK_SOURCE_KILLS  = 1         // the character's lifetime honorable kills
    };

    enum RewardKind : uint8
    {
        REWARD_ITEM = 1, REWARD_TITLE = 2, REWARD_SPELL = 3, REWARD_GOLD = 4, REWARD_HONOR = 5,
        REWARD_QUEST = 6                // param1 the item shown, param2 the quest that hands it out
    };

    struct Challenge
    {
        uint8 Points = 1;
        uint8 Ruleset = 0;              // 0 normal characters, 1 Hardcore characters
        uint8 Class = 0;
    };

    struct RankDef
    {
        uint32 Spell = 0;
        uint32 Entry = 0;
        uint32 Definition = 0;
        std::array<int32, 2> Value = { };
    };

    struct NodeDef
    {
        uint32 Id = 0;
        uint32 Tree = 0;
        int32 X = 0;
        int32 Y = 0;
        uint8 Type = 0;
        uint32 Flags = 0;
        uint8 Gate = 0;
        uint8 PerkId = 0;
        uint8 Apply = APPLY_NEVER;
        std::vector<RankDef> Ranks;
    };

    struct Reward
    {
        uint32 Id = 0;
        uint16 Level = 0;
        uint8 Kind = 0;
        uint32 Param1 = 0;
        uint32 Param2 = 0;
        uint8 Scope = 0;                // 0 once per account, 1 once per character
    };

    struct LegacyConfig
    {
        bool Enable = false;
        uint32 PointCap = 16;
        bool HardcoreChallenges = true;
        bool TournamentChallenges = false;
        uint32 TrackSource = TRACK_SOURCE_POINTS;
    };

    // Filled once by Load() before any player exists, never changed after: read without a lock.
    struct LegacyData
    {
        bool Loaded = false;
        bool HasChallengeModes = false;                     // `character_challenge_modes` exists
        std::map<uint32, Challenge> Challenges;
        std::unordered_set<uint32> HeldChallenges;          // in `legacy_challenge`, but not run with these settings
        std::map<uint32, NodeDef> Nodes;
        std::vector<uint32> Trees;
        Rules::NodeMap RuleNodes;
        std::vector<Rules::Edge> RuleEdges;
        std::array<uint32, PERK_MAX> PerkNode = { };
        std::map<std::pair<uint8, uint8>, int32> Params;
        std::unordered_set<uint32> PermanenceSpells;
        std::unordered_set<uint32> FoodBuffs;               // without the stock food-buff attribute
        std::unordered_set<uint32> ReagentSpells;
        std::vector<uint32> TrackThresholds;
        std::vector<Reward> Rewards;
        uint32 TotalPoints = 0;
        std::vector<std::string> DefinitionLines;
    };

    LegacyConfig Config;
    LegacyData Data;
    PlayerProbe BotProbe = nullptr;

    thread_local float t_scarceBonus = 0.0f;                // Bountiful Harvest, see ScarceLootScope

    bool TablesExist(bool world, std::vector<char const*> const& names)
    {
        for (char const* name : names)
        {
            std::string const sql = Trinity::StringFormat(
                "SELECT COUNT(*) FROM `information_schema`.`TABLES` WHERE `TABLE_SCHEMA` = DATABASE() AND `TABLE_NAME` = '{}'", name);
            QueryResult result = world ? WorldDatabase.Query(sql.c_str()) : CharacterDatabase.Query(sql.c_str());
            if (!result || (*result)[0].GetUInt64() == 0)
            {
                TC_LOG_WARN("server.loading", "Legacy: table `{}` is missing from the {} database.", name, world ? "world" : "characters");
                return false;
            }
        }
        return true;
    }

    // The state, when the system applies to this character right now.
    PlayerState* Active(Player const* player)
    {
        if (!player || !Data.Loaded || !Config.Enable)
            return nullptr;

        return player->LegacyState.get();
    }

    // A level-60 tournament kit must not automatically earn account-wide class challenges.
    bool CanEarnChallenges(Player const* player)
    {
        return Config.TournamentChallenges || !player->HasTournamentModeFlag();
    }

    NodeDef const* NodeOfPerk(Perk perk)
    {
        if (perk <= PERK_NONE || perk >= PERK_MAX || !Data.PerkNode[perk])
            return nullptr;

        auto itr = Data.Nodes.find(Data.PerkNode[perk]);
        return itr != Data.Nodes.end() ? &itr->second : nullptr;
    }

    bool InInstanceOrBattleground(Player const* player)
    {
        Map const* map = player->FindMap();
        return map && (map->IsDungeon() || map->IsBattlegroundOrArena());
    }

    void RecomputeDerived(PlayerState& state)
    {
        state.PerkRank.fill(0);
        for (auto const& [nodeId, rank] : state.Ranks)
        {
            auto itr = Data.Nodes.find(nodeId);
            if (itr != Data.Nodes.end() && itr->second.PerkId < PERK_MAX)
                state.PerkRank[itr->second.PerkId] = rank;
        }
        state.PerkRank[PERK_NONE] = 0;

        state.EarnedPoints = 0;
        for (auto const& [achievement, earned] : state.Earned)
        {
            auto itr = Data.Challenges.find(achievement);
            if (itr != Data.Challenges.end())
                state.EarnedPoints += itr->second.Points;
        }
    }

    uint32 TrackProgress(Player const* player, PlayerState const& state)
    {
        if (Config.TrackSource == TRACK_SOURCE_KILLS)
            return player->GetUInt32Value(PLAYER_FIELD_LIFETIME_HONORABLE_KILLS);
        return state.EarnedPoints;
    }

    uint32 TrackMaxLevel()
    {
        uint32 maxLevel = 0;
        for (Reward const& reward : Data.Rewards)
            maxLevel = std::max<uint32>(maxLevel, reward.Level);
        if (!maxLevel)
            maxLevel = Data.TrackThresholds.empty() ? Data.TotalPoints : uint32(Data.TrackThresholds.size());
        return maxLevel;
    }

    // ---- talking ---------------------------------------------------------------------------
    void SendLine(Player* player, std::string const& record)
    {
        if (!player || !player->GetSession() || player->GetSession()->IsVirtualSession())
            return;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
            LINE_PREFIX + record, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    // "KIND item,item,..." split over as many records as the length limit asks for.
    void AppendList(std::vector<std::string>& lines, std::string const& kind, std::vector<std::string> const& items)
    {
        std::string line;
        for (std::string const& item : items)
        {
            if (!line.empty() && line.size() + 1 + item.size() > LINE_PAYLOAD_MAX)
            {
                lines.push_back(line);
                line.clear();
            }

            if (line.empty())
                line = kind + ' ' + item;
            else
                line += ',' + item;
        }

        if (!line.empty())
            lines.push_back(line);
    }

    void SendDefinitions(Player* player)
    {
        for (std::string const& line : Data.DefinitionLines)
            SendLine(player, line);
    }

    void SendState(Player* player, PlayerState const& state)
    {
        uint32 const spent = Rules::Spent(state.Ranks);
        uint32 const progress = TrackProgress(player, state);
        uint32 const level = Rules::TrackLevel(progress, Data.TrackThresholds);

        uint32 inLevel = 0;
        uint32 next = 1;
        if (!Data.TrackThresholds.empty())
        {
            uint32 const floor = level ? Data.TrackThresholds[level - 1] : 0;
            inLevel = progress - floor;
            next = level < Data.TrackThresholds.size() ? Data.TrackThresholds[level] - floor : 0;
        }

        std::vector<std::string> lines;
        lines.push_back(Trinity::StringFormat("STATE {} {} {} {} {} {} {} {}", state.EarnedPoints,
            Rules::Available(state.EarnedPoints, Config.PointCap, spent, player->HasTournamentModeFlag()), Config.PointCap, spent,
            level, TrackMaxLevel(), inLevel, next));

        std::vector<std::string> items;
        for (uint32 tree : Data.Trees)
            items.push_back(Trinity::StringFormat("{}:{}", tree, Rules::SpentInTree(Data.RuleNodes, state.Ranks, tree)));
        AppendList(lines, "SPENT", items);

        items.clear();
        for (auto const& [node, rank] : state.Ranks)
            if (rank)
                items.push_back(Trinity::StringFormat("{}:{}", node, uint32(rank)));
        AppendList(lines, "RANKS", items);

        items.clear();
        for (auto const& [achievement, earned] : state.Earned)
            if (Data.Challenges.count(achievement))
                items.push_back(Trinity::StringFormat("{}:{}:{}:{}", achievement, earned.Date,
                    player->HasAchieved(achievement) ? 1 : 0, earned.Name.empty() ? "?" : earned.Name));
        AppendList(lines, "EARNED", items);

        items.clear();
        for (auto const& [guid, reward] : state.Claims)
            items.push_back(std::to_string(reward));
        for (Reward const& reward : Data.Rewards)
            if (reward.Kind == REWARD_QUEST && player->GetQuestRewardStatus(reward.Param2))
                items.push_back(std::to_string(reward.Id));
        AppendList(lines, "CLAIMED", items);

        // Reagent Economy: the spells the server waives, for a client whose own
        // reagent check the hidden mask aura cannot reach (spells with no family flags).
        if (state.PerkRank[PERK_REAGENT_ECONOMY])
        {
            items.clear();
            for (uint32 spell : Data.ReagentSpells)
                if (player->HasSpell(spell))
                    items.push_back(std::to_string(spell));
            std::sort(items.begin(), items.end());
            AppendList(lines, "NOREAGENT", items);
        }

        lines.emplace_back("STATEEND");
        for (std::string const& line : lines)
            SendLine(player, line);
    }

    void SendResult(Player* player, char const* op, Rules::Result code, uint32 extra = 0)
    {
        if (extra)
            SendLine(player, Trinity::StringFormat("RESULT {} {} {}", op, uint32(code), extra));
        else
            SendLine(player, Trinity::StringFormat("RESULT {} {}", op, uint32(code)));
    }

    // ---- talents ---------------------------------------------------------------------------
    uint32 UsedTalentPoints(Player const* player, uint8 spec)
    {
        uint32 spent = 0;
        for (uint32 talentId = 0; talentId < sTalentStore.GetNumRows(); ++talentId)
        {
            TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
            if (!talent)
                continue;

            TalentTabEntry const* tab = sTalentTabStore.LookupEntry(talent->TabID);
            if (!tab || (player->GetClassMask() & tab->ClassMask) == 0)
                continue;

            for (int8 rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            {
                if (talent->SpellRank[rank] && player->HasTalent(talent->SpellRank[rank], spec))
                {
                    spent += rank + 1;
                    break;
                }
            }
        }
        return spent;
    }

    uint32 TalentStartLevel(uint8 talentedRank)
    {
        NodeDef const* node = NodeOfPerk(PERK_TALENTED);
        if (!node || !talentedRank || talentedRank > node->Ranks.size())
            return 10;
        return uint32(std::max<int32>(1, node->Ranks[talentedRank - 1].Value[0]));
    }

    // ---- applying a build ------------------------------------------------------------------
    void SaveRanks(Player const* player, Rules::RankMap const& before, Rules::RankMap const& after)
    {
        uint32 const guid = player->GetGUID().GetCounter();
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        for (auto const& [node, rank] : before)
            if (!Rules::RankOf(after, node))
                trans->PAppend("DELETE FROM `character_legacy_node` WHERE `guid` = {} AND `node` = {}", guid, node);
        for (auto const& [node, rank] : after)
            if (rank && Rules::RankOf(before, node) != rank)
                trans->PAppend("REPLACE INTO `character_legacy_node` (`guid`, `node`, `rank`) VALUES ({}, {}, {})", guid, node, uint32(rank));
        CharacterDatabase.CommitTransaction(trans);
    }

    // Everything that follows from the ranks: the study spell, talent points, the rest cap, auras.
    void ApplyBuild(Player* player, PlayerState& state, bool talentsChanged)
    {
        RecomputeDerived(state);

        if (uint32 const study = uint32(GetPerkParam(PERK_DEDICATED_STUDY, 0)))
        {
            bool const owned = Active(player) && state.PerkRank[PERK_DEDICATED_STUDY];
            if (owned && !player->HasSpell(study))
                player->LearnSpell(study, false);
            else if (!owned && player->HasSpell(study))
                player->RemoveSpell(study, false, false);
        }

        if (talentsChanged)
            player->InitTalentForLevel();

        player->SetRestBonus(player->GetRestBonus());       // re-clamps to the (possibly lower) cap
        RefreshAuras(player);
    }

    Rules::Result TryCommit(Player* player, PlayerState& state, Rules::RankMap const& wanted)
    {
        if (player->IsInCombat())
            return Rules::RESULT_IN_COMBAT;

        Rules::RankMap after = state.Ranks;
        for (auto const& [node, rank] : wanted)
        {
            if (!Data.Nodes.count(node))
                return Rules::RESULT_BAD_REQUEST;
            if (rank)
                after[node] = rank;
            else
                after.erase(node);
        }

        Rules::Result const verdict = Rules::Validate(Data.RuleNodes, Data.RuleEdges, after, state.EarnedPoints,
            Config.PointCap, player->HasTournamentModeFlag());
        if (verdict != Rules::RESULT_OK)
            return verdict;

        // "Talented" going down must not leave more talent points spent than the
        // character would then have, in ANY of its specs: the core answers a
        // deficit by wiping the spec.
        uint32 const talentedNode = Data.PerkNode[PERK_TALENTED];
        uint8 const oldTalented = Rules::RankOf(state.Ranks, talentedNode);
        uint8 const newTalented = Rules::RankOf(after, talentedNode);
        if (talentedNode && newTalented < oldTalented)
        {
            uint32 const points = uint32(Rules::TalentPointsForLevel(player->GetLevel(), TalentStartLevel(newTalented)) * sWorld->getRate(RATE_TALENT));
            for (uint8 spec = 0; spec < player->GetSpecsCount(); ++spec)
                if (UsedTalentPoints(player, spec) > points)
                    return Rules::RESULT_TALENT_DEFICIT;
        }

        SaveRanks(player, state.Ranks, after);
        state.Ranks = std::move(after);
        ApplyBuild(player, state, newTalented != oldTalented);
        return Rules::RESULT_OK;
    }

    // ---- requests --------------------------------------------------------------------------
    void HandleSet(Player* player, PlayerState& state, std::string_view argument)
    {
        Rules::RankMap wanted;
        for (std::string_view item : Trinity::Tokenize(argument, ',', false))
        {
            std::size_t const eq = item.find('=');
            if (eq == std::string_view::npos)
                return SendResult(player, "SET", Rules::RESULT_BAD_REQUEST);

            Optional<uint32> node = Trinity::StringTo<uint32>(item.substr(0, eq));
            Optional<uint32> rank = Trinity::StringTo<uint32>(item.substr(eq + 1));
            if (!node || !rank || *rank > 255)
                return SendResult(player, "SET", Rules::RESULT_BAD_REQUEST);

            wanted[*node] = uint8(*rank);
        }

        if (wanted.empty())
            return SendResult(player, "SET", Rules::RESULT_BAD_REQUEST);

        Rules::Result const result = TryCommit(player, state, wanted);
        SendResult(player, "SET", result);
        if (result == Rules::RESULT_OK)
            SendState(player, state);
    }

    void HandleReset(Player* player, PlayerState& state, std::string_view argument)
    {
        Optional<uint32> tree = Trinity::StringTo<uint32>(argument);
        if (!tree || (*tree && std::find(Data.Trees.begin(), Data.Trees.end(), *tree) == Data.Trees.end()))
            return SendResult(player, "RESET", Rules::RESULT_BAD_REQUEST);

        // Refund the whole tree; if that strands another tree's node (it cannot:
        // gates and edges never cross trees) the commit would say so.
        Rules::RankMap wanted;
        for (auto const& [node, rank] : state.Ranks)
        {
            auto itr = Data.Nodes.find(node);
            if (itr != Data.Nodes.end() && (!*tree || itr->second.Tree == *tree))
                wanted[node] = 0;
        }

        Rules::Result const result = wanted.empty() ? Rules::RESULT_OK : TryCommit(player, state, wanted);
        SendResult(player, "RESET", result);
        SendState(player, state);
    }

    bool GrantReward(Player* player, Reward const& reward)
    {
        switch (reward.Kind)
        {
            case REWARD_ITEM:
            {
                uint32 const count = std::max<uint32>(1, reward.Param2);
                if (!sObjectMgr->GetItemTemplate(reward.Param1))
                    return false;
                if (player->AddItem(reward.Param1, count))
                    return true;

                // no room: by post
                Item* item = Item::CreateItem(reward.Param1, count, player);
                if (!item)
                    return false;
                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                item->SaveToDB(trans);
                MailDraft("Legacy reward", "Your bags were full, so your Legacy reward was sent here.")
                    .AddItem(item)
                    .SendMailTo(trans, player, MailSender(player, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
                CharacterDatabase.CommitTransaction(trans);
                return true;
            }
            case REWARD_TITLE:
                if (CharTitlesEntry const* title = sCharTitlesStore.LookupEntry(reward.Param1))
                {
                    player->SetTitle(title);
                    return true;
                }
                return false;
            case REWARD_SPELL:
                if (!sSpellMgr->GetSpellInfo(reward.Param1))
                    return false;
                player->LearnSpell(reward.Param1, false);
                return true;
            case REWARD_GOLD:
                return player->ModifyMoney(int32(reward.Param1));
            case REWARD_HONOR:
                player->ModifyHonorPoints(int32(reward.Param1));
                return true;
            default:
                return false;
        }
    }

    void HandleClaim(Player* player, PlayerState& state, std::string_view argument)
    {
        Optional<uint32> rewardId = Trinity::StringTo<uint32>(argument);
        Reward const* reward = nullptr;
        if (rewardId)
            for (Reward const& candidate : Data.Rewards)
                if (candidate.Id == *rewardId)
                    reward = &candidate;

        uint32 const level = Rules::TrackLevel(TrackProgress(player, state), Data.TrackThresholds);
        uint32 const guid = player->GetGUID().GetCounter();
        std::pair<uint32, uint32> const key(reward && reward->Scope ? guid : 0, reward ? reward->Id : 0);

        Rules::Result result = Rules::RESULT_OK;
        if (!reward || reward->Level > level || state.Claims.count(key))
            result = Rules::RESULT_NO_REWARD;
        else if (reward->Kind == REWARD_QUEST)
            result = player->GetQuestRewardStatus(reward->Param2) ? Rules::RESULT_NO_REWARD : Rules::RESULT_AT_NPC;
        else if (!GrantReward(player, *reward))
            result = Rules::RESULT_NO_ROOM;
        else
        {
            state.Claims.insert(key);
            CharacterDatabase.PExecute("REPLACE INTO `account_legacy_track_claim` (`account`, `guid`, `reward`, `date`) VALUES ({}, {}, {}, {})",
                state.Account, key.first, key.second, uint32(GameTime::GetGameTime()));
        }

        SendResult(player, "CLAIM", result, rewardId ? *rewardId : 0);
        SendState(player, state);
    }

    // CCGAMEREQ\tLEGACY:<request>
    void HandleRequest(Player* player, std::string_view argument)
    {
        if (!player)
            return;

        PlayerState* state = Active(player);
        if (!state)
        {
            SendLine(player, "OFF");
            return;
        }

        std::size_t const space = argument.find(' ');
        std::string_view const op = argument.substr(0, space);
        std::string_view const rest = space == std::string_view::npos ? std::string_view() : argument.substr(space + 1);

        if (op == "SYNC")
        {
            SendDefinitions(player);
            SendState(player, *state);
        }
        else if (op == "DEFS")
            SendDefinitions(player);
        else if (op == "STATE")
            SendState(player, *state);
        else if (op == "SET")
            HandleSet(player, *state, rest);
        else if (op == "RESET")
            HandleReset(player, *state, rest);
        else if (op == "CLAIM")
            HandleClaim(player, *state, rest);
        else
            SendResult(player, "?", Rules::RESULT_BAD_REQUEST);
    }

    // ---- loading ---------------------------------------------------------------------------
    void BuildDefinitionLines()
    {
        std::vector<std::string>& lines = Data.DefinitionLines;
        lines.clear();
        lines.push_back(Trinity::StringFormat("DEFS {} {} {} {}", PROTOCOL_VERSION, CURRENCY_ID, Config.PointCap, TRACK_FACTION_ID));

        uint32 order = 0;
        for (uint32 tree : Data.Trees)
            lines.push_back(Trinity::StringFormat("TREE {} {} 0 {}", tree, tree, ++order));

        uint32 entries = 0;
        for (auto const& [id, node] : Data.Nodes)
        {
            lines.push_back(Trinity::StringFormat("NODE {} {} {} {} {} {} {} {} {}", id, node.Tree, node.X, node.Y,
                uint32(node.Type), node.Flags, node.Ranks.size(), uint32(node.Gate), uint32(node.PerkId)));

            // consecutive ranks sharing an entry are that entry's ranks
            uint32 index = 0;
            for (std::size_t i = 0; i < node.Ranks.size();)
            {
                std::size_t j = i;
                std::string spells;
                while (j < node.Ranks.size() && node.Ranks[j].Entry == node.Ranks[i].Entry)
                {
                    if (!spells.empty())
                        spells += ',';
                    spells += std::to_string(node.Ranks[j].Spell);
                    ++j;
                }
                lines.push_back(Trinity::StringFormat("ENTRY {} {} {} {} {} {}", id, index++, node.Ranks[i].Entry,
                    node.Ranks[i].Definition, j - i, spells));
                ++entries;
                i = j;
            }
        }

        uint32 edges = 0;
        if (QueryResult result = WorldDatabase.Query("SELECT `from_node`, `to_node`, `type`, `visual_style` FROM `legacy_tree_edge` ORDER BY `from_node`, `to_node`"))
        {
            do
            {
                Field* fields = result->Fetch();
                lines.push_back(Trinity::StringFormat("EDGE {} {} {} {}", fields[0].GetUInt32(), fields[1].GetUInt32(),
                    uint32(fields[2].GetUInt8()), uint32(fields[3].GetUInt8())));
                ++edges;
            } while (result->NextRow());
        }

        std::vector<std::string> items;
        for (auto const& [achievement, challenge] : Data.Challenges)
            items.push_back(Trinity::StringFormat("{}:{}:{}", achievement, uint32(challenge.Points), uint32(challenge.Ruleset)));
        AppendList(lines, "CHAL", items);

        for (Reward const& reward : Data.Rewards)
            lines.push_back(Trinity::StringFormat("TRWD {} {} {} {} {} {}", reward.Id, uint32(reward.Level), uint32(reward.Kind),
                reward.Param1, reward.Param2, uint32(reward.Scope)));

        lines.push_back(Trinity::StringFormat("DEFSEND {} {} {} {} {} {}", Data.Trees.size(), Data.Nodes.size(), entries, edges,
            Data.Challenges.size(), Data.Rewards.size()));
    }
}

namespace Legacy
{
void LoadConfig()
{
    LegacyConfig loaded;
    loaded.Enable = sConfigMgr->GetBoolDefault("Eternity.Legacy.Enable", false);
    loaded.PointCap = uint32(std::max(0, sConfigMgr->GetIntDefault("Eternity.Legacy.PointCap", 16)));
    loaded.HardcoreChallenges = sConfigMgr->GetBoolDefault("Eternity.Legacy.HardcoreChallenges", true);
    loaded.TournamentChallenges = sConfigMgr->GetBoolDefault("Eternity.Legacy.TournamentCharacters", false);
    loaded.TrackSource = uint32(std::max(0, sConfigMgr->GetIntDefault("Eternity.Legacy.Track.Source", 0)));
    Config = loaded;
}

bool IsEnabled()
{
    return Data.Loaded && Config.Enable;
}

void SetBotProbe(PlayerProbe probe)
{
    BotProbe = probe;
}

void Load()
{
    uint32 const start = getMSTime();
    Data = LegacyData();

    // The challenges are rows of Achievement.dbc. While they are not run (the system
    // is off, or the Hardcore set is), nobody may earn them as ordinary achievements:
    // a login would complete most of them, and they would count as points later.
    if (WorldDatabase.Query("SELECT 1 FROM `information_schema`.`TABLES` WHERE `TABLE_SCHEMA` = DATABASE() AND `TABLE_NAME` = 'legacy_challenge'"))
        if (QueryResult result = WorldDatabase.Query("SELECT `achievement` FROM `legacy_challenge`"))
        {
            do
            {
                Data.HeldChallenges.insert((*result)[0].GetUInt32());
            } while (result->NextRow());
        }

    if (!Config.Enable)
    {
        TC_LOG_INFO("server.loading", ">> Legacy system is disabled (Eternity.Legacy.Enable = 0).");
        return;
    }

    AddonRequestRoutes::Register("LEGACY", &HandleRequest);

    if (!TablesExist(true, { "legacy_challenge", "legacy_tree", "legacy_tree_node", "legacy_tree_node_rank", "legacy_tree_edge",
            "legacy_perk_param", "legacy_perk_spell", "legacy_track_level", "legacy_track_reward" }) ||
        !TablesExist(false, { "account_legacy_challenge", "character_legacy_node", "account_legacy_track_claim" }))
    {
        TC_LOG_WARN("server.loading", ">> Legacy system is OFF: its tables are not all there.");
        return;
    }

    if (QueryResult probe = CharacterDatabase.Query("SELECT COUNT(*) FROM `information_schema`.`TABLES` "
        "WHERE `TABLE_SCHEMA` = DATABASE() AND `TABLE_NAME` = 'character_challenge_modes'"))
        Data.HasChallengeModes = (*probe)[0].GetUInt64() > 0;

    // challenges
    if (QueryResult result = WorldDatabase.Query("SELECT `achievement`, `points`, `ruleset`, `class` FROM `legacy_challenge` WHERE `enabled` <> 0"))
    {
        do
        {
            Field* fields = result->Fetch();
            uint32 const achievement = fields[0].GetUInt32();
            Challenge challenge;
            challenge.Points = fields[1].GetUInt8();
            challenge.Ruleset = fields[2].GetUInt8();
            challenge.Class = fields[3].GetUInt8();

            if (!sAchievementStore.LookupEntry(achievement))
            {
                TC_LOG_ERROR("sql.sql", "Legacy: challenge {} is not in Achievement.dbc, skipped.", achievement);
                continue;
            }
            if (challenge.Ruleset && !Config.HardcoreChallenges)
                continue;

            Data.Challenges[achievement] = challenge;
            Data.HeldChallenges.erase(achievement);
            Data.TotalPoints += challenge.Points;
        } while (result->NextRow());
    }

    // trees
    if (QueryResult result = WorldDatabase.Query("SELECT `tree` FROM `legacy_tree` ORDER BY `ui_order`, `tree`"))
    {
        do
        {
            Data.Trees.push_back((*result)[0].GetUInt32());
        } while (result->NextRow());
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `node`, `tree`, `pos_x`, `pos_y`, `type`, `flags`, `gate_points`, `perk`, `apply_aura` FROM `legacy_tree_node`"))
    {
        do
        {
            Field* fields = result->Fetch();
            NodeDef node;
            node.Id = fields[0].GetUInt32();
            node.Tree = fields[1].GetUInt32();
            node.X = fields[2].GetInt32();
            node.Y = fields[3].GetInt32();
            node.Type = fields[4].GetUInt8();
            node.Flags = fields[5].GetUInt32();
            node.Gate = fields[6].GetUInt8();
            node.PerkId = fields[7].GetUInt8();
            node.Apply = fields[8].GetUInt8();
            if (node.PerkId >= PERK_MAX)
            {
                TC_LOG_ERROR("sql.sql", "Legacy: node {} names perk {}, which the core does not know; it will do nothing.", node.Id, uint32(node.PerkId));
                node.PerkId = PERK_NONE;
            }
            Data.Nodes[node.Id] = node;
        } while (result->NextRow());
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `node`, `rank`, `spell`, `entry`, `definition` FROM `legacy_tree_node_rank` ORDER BY `node`, `rank`"))
    {
        do
        {
            Field* fields = result->Fetch();
            auto itr = Data.Nodes.find(fields[0].GetUInt32());
            if (itr == Data.Nodes.end())
                continue;

            NodeDef& node = itr->second;
            RankDef rank;
            rank.Spell = fields[2].GetUInt32();
            rank.Entry = fields[3].GetUInt32();
            rank.Definition = fields[4].GetUInt32();

            if (fields[1].GetUInt8() != node.Ranks.size() + 1)
            {
                TC_LOG_ERROR("sql.sql", "Legacy: node {} has a gap in its ranks at {}.", node.Id, uint32(fields[1].GetUInt8()));
                continue;
            }

            // The rank spell IS the perk's numbers. Without it the node cannot be sold.
            if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(rank.Spell))
            {
                rank.Value[0] = spellInfo->GetEffect(EFFECT_0).CalcValue();
                rank.Value[1] = spellInfo->GetEffect(EFFECT_1).CalcValue();
            }
            else
            {
                TC_LOG_ERROR("sql.sql", "Legacy: node {} rank {} uses spell {}, which is not in Spell.dbc; the node will not be sold.",
                    node.Id, uint32(fields[1].GetUInt8()), rank.Spell);
                node.Flags |= NODE_FLAG_NEVER_PURCHASABLE;
            }
            node.Ranks.push_back(rank);
        } while (result->NextRow());
    }

    for (auto& [id, node] : Data.Nodes)
    {
        if (node.Ranks.empty())
            node.Flags |= NODE_FLAG_NEVER_PURCHASABLE;

        Rules::Node rule;
        rule.Id = id;
        rule.Tree = node.Tree;
        rule.MaxRanks = uint8(node.Ranks.size());
        rule.Gate = node.Gate;
        rule.Purchasable = (node.Flags & NODE_FLAG_NEVER_PURCHASABLE) == 0;
        Data.RuleNodes[id] = rule;

        if (node.PerkId != PERK_NONE && rule.Purchasable)
            Data.PerkNode[node.PerkId] = id;
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `from_node`, `to_node` FROM `legacy_tree_edge`"))
    {
        do
        {
            Rules::Edge edge;
            edge.From = (*result)[0].GetUInt32();
            edge.To = (*result)[1].GetUInt32();
            Data.RuleEdges.push_back(edge);
        } while (result->NextRow());
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `perk`, `slot`, `value` FROM `legacy_perk_param`"))
    {
        do
        {
            Field* fields = result->Fetch();
            Data.Params[{ fields[0].GetUInt8(), fields[1].GetUInt8() }] = fields[2].GetInt32();
        } while (result->NextRow());
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `perk`, `spell` FROM `legacy_perk_spell`"))
    {
        do
        {
            Field* fields = result->Fetch();
            if (fields[0].GetUInt8() == PERK_PERMANENCE)
                Data.PermanenceSpells.insert(fields[1].GetUInt32());
            else if (fields[0].GetUInt8() == PERK_GOURMAND)
                Data.FoodBuffs.insert(fields[1].GetUInt32());
            else if (fields[0].GetUInt8() == PERK_REAGENT_ECONOMY)
                Data.ReagentSpells.insert(fields[1].GetUInt32());
        } while (result->NextRow());
    }

    // reward track
    if (QueryResult result = WorldDatabase.Query("SELECT `threshold` FROM `legacy_track_level` ORDER BY `level`"))
    {
        do
        {
            Data.TrackThresholds.push_back((*result)[0].GetUInt32());
        } while (result->NextRow());
    }

    if (QueryResult result = WorldDatabase.Query("SELECT `id`, `level`, `kind`, `param1`, `param2`, `scope` FROM `legacy_track_reward` ORDER BY `level`, `id`"))
    {
        do
        {
            Field* fields = result->Fetch();
            Reward reward;
            reward.Id = fields[0].GetUInt32();
            reward.Level = fields[1].GetUInt16();
            reward.Kind = fields[2].GetUInt8();
            reward.Param1 = fields[3].GetUInt32();
            reward.Param2 = fields[4].GetUInt32();
            reward.Scope = fields[5].GetUInt8();
            Data.Rewards.push_back(reward);
        } while (result->NextRow());
    }

    BuildDefinitionLines();
    Data.Loaded = true;

    TC_LOG_INFO("server.loading", ">> Loaded Legacy system: {} challenges ({} points), {} trees, {} nodes, {} track rewards in {} ms",
        Data.Challenges.size(), Data.TotalPoints, Data.Trees.size(), Data.Nodes.size(), Data.Rewards.size(), GetMSTimeDiffToNow(start));
}

// ---- a character's life ------------------------------------------------------------------
void LoadPlayer(Player* player)
{
    player->LegacyState.reset();
    if (!Data.Loaded || !Config.Enable || !player->GetSession() || player->GetSession()->IsVirtualSession())
        return;
    if (BotProbe && BotProbe(player))
        return;

    auto state = std::make_shared<PlayerState>();
    state->Account = player->GetSession()->GetAccountId();
    uint32 const guid = player->GetGUID().GetCounter();

    if (Data.HasChallengeModes)
        if (QueryResult result = CharacterDatabase.PQuery("SELECT 1 FROM `character_challenge_modes` WHERE `guid` = {} AND `mode` = {} AND `value` <> 0",
            guid, SETTING_HARDCORE_MODE))
            state->Hardcore = true;

    if (QueryResult result = CharacterDatabase.PQuery("SELECT `achievement`, `guid`, `name`, `date` FROM `account_legacy_challenge` WHERE `account` = {}", state->Account))
    {
        do
        {
            Field* fields = result->Fetch();
            EarnedChallenge earned;
            earned.Guid = fields[1].GetUInt32();
            earned.Name = fields[2].GetString();
            earned.Date = fields[3].GetUInt32();
            state->Earned[fields[0].GetUInt32()] = earned;
        } while (result->NextRow());
    }

    if (QueryResult result = CharacterDatabase.PQuery("SELECT `node`, `rank` FROM `character_legacy_node` WHERE `guid` = {}", guid))
    {
        do
        {
            Field* fields = result->Fetch();
            if (fields[1].GetUInt8())
                state->Ranks[fields[0].GetUInt32()] = fields[1].GetUInt8();
        } while (result->NextRow());
    }

    if (QueryResult result = CharacterDatabase.PQuery("SELECT `guid`, `reward` FROM `account_legacy_track_claim` WHERE `account` = {} AND `guid` IN (0, {})",
        state->Account, guid))
    {
        do
        {
            Field* fields = result->Fetch();
            state->Claims.emplace(fields[0].GetUInt32(), fields[1].GetUInt32());
        } while (result->NextRow());
    }

    RecomputeDerived(*state);

    // A build the data no longer allows (a challenge switched off, a tree changed) is handed back whole.
    if (Rules::Validate(Data.RuleNodes, Data.RuleEdges, state->Ranks, state->EarnedPoints,
        Config.PointCap, player->HasTournamentModeFlag()) != Rules::RESULT_OK)
    {
        TC_LOG_INFO("entities.player", "Legacy: {} ({}) held a build that is no longer valid; its points were refunded.",
            player->GetName(), player->GetGUID().ToString());
        CharacterDatabase.PExecute("DELETE FROM `character_legacy_node` WHERE `guid` = {}", guid);
        state->Ranks.clear();
        RecomputeDerived(*state);
    }

    player->LegacyState = std::move(state);
}

void OnLogin(Player* player)
{
    PlayerState* state = player ? player->LegacyState.get() : nullptr;
    if (!state)
        return;

    if (!Active(player))
    {
        ApplyBuild(player, *state, false);
        return;
    }

    // A challenge this character holds that the account does not know yet
    // (earned while the system was off, or granted by hand).
    if (CanEarnChallenges(player))
        for (auto const& [achievement, challenge] : Data.Challenges)
            if (!state->Earned.count(achievement) && player->HasAchieved(achievement))
                OnAchievementCompleted(player, sAchievementStore.LookupEntry(achievement));

    ApplyBuild(player, *state, false);
    SendDefinitions(player);
    SendState(player, *state);
}

bool OnTournamentModeChanged(Player* player)
{
    PlayerState* state = Active(player);
    if (!state)
        return true;

    // Match login validation on return to world mode. Keep affordable builds and
    // use the normal refund checks so removing Talented cannot wipe a spec.
    if (!player->HasTournamentModeFlag() && Rules::Spent(state->Ranks) > Rules::SpendLimit(state->EarnedPoints, Config.PointCap))
    {
        Rules::RankMap refunds;
        for (auto const& [node, rank] : state->Ranks)
            refunds[node] = 0;
        if (TryCommit(player, *state, refunds) != Rules::RESULT_OK)
            return false;
    }

    SendState(player, *state);
    return true;
}

void RefreshAuras(Player* player)
{
    if (!player || !player->LegacyState || !Data.Loaded)
        return;

    PlayerState const* state = Active(player);
    bool const inBattleground = player->InBattleground() || (player->FindMap() && player->FindMap()->IsBattlegroundOrArena());
    bool const ghost = player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);

    for (auto const& [id, node] : Data.Nodes)
    {
        if (node.Apply == APPLY_NEVER)
            continue;

        uint8 rank = state ? Rules::RankOf(state->Ranks, id) : 0;
        if ((node.Apply == APPLY_OUTSIDE_BG && inBattleground) || (node.Apply == APPLY_AS_GHOST && !ghost))
            rank = 0;

        for (std::size_t i = 0; i < node.Ranks.size(); ++i)
        {
            uint32 const spell = node.Ranks[i].Spell;
            if (i + 1 == rank)
            {
                if (!player->HasAura(spell))
                    player->AddAura(spell, player);
            }
            else if (player->HasAura(spell))
                player->RemoveAurasDueToSpell(spell);
        }
    }

    // Reagent Economy: the mask the stock client's reagent check reads.
    bool const reagents = state && state->PerkRank[PERK_REAGENT_ECONOMY];
    for (auto const& [key, value] : Data.Params)
    {
        if (key.first != PERK_REAGENT_ECONOMY || value <= 0)
            continue;

        bool const mine = reagents && key.second == player->GetClass();
        if (mine && !player->HasAura(uint32(value)))
            player->AddAura(uint32(value), player);
        else if (!mine && player->HasAura(uint32(value)))
            player->RemoveAurasDueToSpell(uint32(value));
    }
}

void OnKill(Player* killer, Unit* victim)
{
    int32 const percent = GetPerkValue(killer, PERK_THRILL);
    if (percent <= 0 || !victim || !killer->IsAlive() || InInstanceOrBattleground(killer) || !killer->isHonorOrXPTarget(victim))
        return;

    uint32 const spell = uint32(GetPerkParam(PERK_THRILL, 0));
    SpellInfo const* spellInfo = spell ? sSpellMgr->GetSpellInfo(spell) : nullptr;
    if (!spellInfo)
        return;

    // The spell ticks five times over its ten seconds; the total is `percent` of the maximum.
    uint32 const ticks = std::max<uint32>(1, spellInfo->GetMaxTicks());
    CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
    args.AddSpellBP0(std::max<int32>(1, int32(killer->GetMaxHealth() * uint64(percent) / 100 / ticks)));
    args.AddSpellBP1(std::max<int32>(1, int32(killer->GetMaxPower(POWER_MANA) * uint64(percent) / 100 / ticks)));
    killer->CastSpell(killer, spell, args);
}

void OnResurrect(Player* player)
{
    if (!player || !player->LegacyState)
        return;

    RefreshAuras(player);                                   // the ghost speed goes

    int32 const duration = GetPerkValue(player, PERK_QUICK_AND_DEAD, 1);
    uint32 const spell = uint32(GetPerkParam(PERK_QUICK_AND_DEAD, 0));
    if (duration <= 0 || !spell || !player->IsAlive())
        return;

    if (Aura* aura = player->AddAura(spell, player))
    {
        aura->SetMaxDuration(duration);
        aura->SetDuration(duration);
    }
}

void OnEnterCombat(Player* player)
{
    if (!player->LegacyState)
        return;

    if (uint32 const spell = uint32(GetPerkParam(PERK_QUICK_AND_DEAD, 0)))
        player->RemoveAurasDueToSpell(spell);
}

// ---- challenges ----------------------------------------------------------------------------
bool CanProgressCriteria(Player const* player, AchievementEntry const* achievement)
{
    if (!achievement)
        return true;

    if (!Data.HeldChallenges.empty() && Data.HeldChallenges.count(achievement->ID))
        return false;

    if (!Data.Loaded)
        return true;

    auto itr = Data.Challenges.find(achievement->ID);
    if (itr == Data.Challenges.end())
        return true;

    PlayerState const* state = Active(player);
    if (!state || !CanEarnChallenges(player))
        return false;

    Challenge const& challenge = itr->second;
    if (challenge.Class && challenge.Class != player->GetClass())
        return false;

    // With the Hardcore set on, each kind of character works on its own twin.
    // With it off, the Hardcore twins are held (above) and everyone works on the
    // normal ones.
    if (Config.HardcoreChallenges && (challenge.Ruleset != 0) != state->Hardcore)
        return false;

    return true;
}

bool IsRewardQuestOpen(Player const* player, uint32 questId)
{
    PlayerState const* state = Active(player);
    if (!state)
        return false;

    uint32 const level = Rules::TrackLevel(TrackProgress(player, *state), Data.TrackThresholds);
    for (Reward const& reward : Data.Rewards)
        if (reward.Kind == REWARD_QUEST && reward.Param2 == questId)
            return level >= reward.Level;

    return false;
}

void OnQuestStatusChange(Player* player, uint32 questId)
{
    PlayerState const* state = Active(player);
    if (!state)
        return;

    for (Reward const& reward : Data.Rewards)
        if (reward.Kind == REWARD_QUEST && reward.Param2 == questId && player->GetQuestRewardStatus(questId))
            return SendState(player, *state);
}

void OnAchievementCompleted(Player* player, AchievementEntry const* achievement)
{
    if (!Data.Loaded || !achievement || !player)
        return;

    auto itr = Data.Challenges.find(achievement->ID);
    if (itr == Data.Challenges.end())
        return;

    PlayerState* state = Active(player);
    if (!state || !CanEarnChallenges(player) || state->Earned.count(achievement->ID))
        return;

    EarnedChallenge earned;
    earned.Date = uint32(GameTime::GetGameTime());
    earned.Guid = player->GetGUID().GetCounter();
    earned.Name = player->GetName();
    state->Earned[achievement->ID] = earned;
    RecomputeDerived(*state);

    std::string name = earned.Name;
    CharacterDatabase.EscapeString(name);
    CharacterDatabase.PExecute("INSERT IGNORE INTO `account_legacy_challenge` (`account`, `achievement`, `guid`, `name`, `date`) VALUES ({}, {}, {}, '{}', {})",
        state->Account, achievement->ID, earned.Guid, name, earned.Date);

    TC_LOG_INFO("entities.player", "Legacy: account {} earned challenge {} on {} ({} points now).",
        state->Account, achievement->ID, earned.Name, state->EarnedPoints);

    // During the login load nothing can be sent yet; the login sync follows.
    if (player->GetSession() && !player->GetSession()->PlayerLoading() && player->IsInWorld())
    {
        SendLine(player, Trinity::StringFormat("EARN {} {} {} {}", achievement->ID, earned.Date, earned.Name, uint32(itr->second.Points)));
        SendState(player, *state);
    }
}

// ---- perks ---------------------------------------------------------------------------------
uint8 GetPerkRank(Player const* player, Perk perk)
{
    PlayerState const* state = Active(player);
    return state && perk < PERK_MAX ? state->PerkRank[perk] : 0;
}

int32 GetPerkValue(Player const* player, Perk perk, uint8 effect /*= 0*/)
{
    uint8 const rank = GetPerkRank(player, perk);
    if (!rank || effect > 1)
        return 0;

    NodeDef const* node = NodeOfPerk(perk);
    if (!node || rank > node->Ranks.size())
        return 0;

    return node->Ranks[rank - 1].Value[effect];
}

int32 GetPerkParam(Perk perk, uint8 slot)
{
    auto itr = Data.Params.find({ uint8(perk), slot });
    return itr != Data.Params.end() ? itr->second : 0;
}

// Dedicated Study -----------------------------------------------------------------------------
namespace
{
    constexpr uint32 SecondarySkills[] = { SKILL_COOKING, SKILL_FIRST_AID, SKILL_FISHING };
    constexpr uint32 StudySkillGoal = 300;

    struct StudyPlan
    {
        StudyOutcome Outcome = STUDY_NOTHING;
        uint32 Skill = 0;
    };

    StudyPlan PlanStudy(Player const* player)
    {
        StudyPlan plan;
        uint32 lowest = 0;
        uint32 primaries = 0;
        uint32 secondaries = 0;
        bool allAtGoal = true;

        auto consider = [&](uint32 skill, bool primary)
        {
            if (!player->HasSkill(skill))
                return;

            (primary ? primaries : secondaries) += 1;
            uint32 const value = player->GetPureSkillValue(skill);
            uint32 const max = player->GetPureMaxSkillValue(skill);
            if (value < StudySkillGoal)
                allAtGoal = false;

            // only a skill that training still leaves room in can go up
            if (value < max && (!plan.Skill || value < lowest))
            {
                plan.Skill = skill;
                lowest = value;
            }
        };

        for (uint32 id = 0; id < sSkillLineStore.GetNumRows(); ++id)
            if (SkillLineEntry const* line = sSkillLineStore.LookupEntry(id))
                if (line->CategoryID == SKILL_CATEGORY_PROFESSION && IsPrimaryProfessionSkill(id))
                    consider(id, true);
        for (uint32 skill : SecondarySkills)
            consider(skill, false);

        if (plan.Skill)
            plan.Outcome = STUDY_SKILL;
        else if (allAtGoal && primaries >= sWorld->getIntConfig(CONFIG_MAX_PRIMARY_TRADE_SKILL) && secondaries == std::size(SecondarySkills))
            plan.Outcome = STUDY_ESSENCE;

        return plan;
    }
}

StudyOutcome DedicatedStudyPreview(Player const* player)
{
    if (!GetPerkRank(player, PERK_DEDICATED_STUDY))
        return STUDY_NOTHING;
    return PlanStudy(player).Outcome;
}

void DedicatedStudy(Player* player, int32 essenceCount)
{
    if (!GetPerkRank(player, PERK_DEDICATED_STUDY))
        return;

    StudyPlan const plan = PlanStudy(player);
    if (plan.Outcome == STUDY_SKILL)
    {
        player->SetSkill(plan.Skill, player->GetSkillStep(plan.Skill), player->GetPureSkillValue(plan.Skill) + 1, player->GetPureMaxSkillValue(plan.Skill));
    }
    else if (plan.Outcome == STUDY_ESSENCE)
    {
        std::vector<uint32> essences;
        for (uint8 slot = 1; slot <= 8; ++slot)
            if (int32 const item = GetPerkParam(PERK_DEDICATED_STUDY, slot); item > 0 && sObjectMgr->GetItemTemplate(uint32(item)))
                essences.push_back(uint32(item));

        if (!essences.empty())
            player->AddItem(essences[urand(0, uint32(essences.size()) - 1)], uint32(std::max(1, essenceCount)));
    }
}

// ---- hooks ---------------------------------------------------------------------------------
int32 ModSkillUpChance(Player const* player, int32 chance)
{
    int32 const percent = GetPerkValue(player, PERK_WORKING_OVERTIME);
    return percent > 0 && chance > 0 ? chance + chance * percent / 100 : chance;
}

uint32 ExtraCookingResults(Player const* player, SpellInfo const* recipe)
{
    int32 const percent = GetPerkValue(player, PERK_MASTER_CHEF);
    if (percent <= 0 || !recipe)
        return 0;

    SkillLineAbilityMapBounds bounds = sSpellMgr->GetSkillLineAbilityMapBounds(recipe->Id);
    for (auto itr = bounds.first; itr != bounds.second; ++itr)
        if (itr->second->SkillLine == SKILL_COOKING)
            return roll_chance_i(percent) ? 1 : 0;

    return 0;
}

uint32 ModVendorPrice(Player const* player, uint32 price)
{
    int32 const percent = GetPerkValue(player, PERK_BARTERING);
    if (percent <= 0 || !price)
        return price;
    return uint32(uint64(price) * uint32(std::max(0, 100 - percent)) / 100);
}

void OnFishLoot(Player* player, Loot* loot)
{
    int32 const percent = GetPerkValue(player, PERK_LUREMASTER);
    if (percent <= 0 || !loot)
        return;

    // "with a Lure active": a temporary enchantment on the fishing pole in hand
    Item const* pole = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (!pole || pole->GetTemplate()->Class != ITEM_CLASS_WEAPON || pole->GetTemplate()->SubClass != ITEM_SUBCLASS_WEAPON_FISHING_POLE ||
        !pole->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
        return;

    if (!roll_chance_i(percent))
        return;

    for (LootItem& item : loot->items)
    {
        if (item.needs_quest || item.count == 0 || item.count == 255)
            continue;
        ++item.count;                                       // one more of the fish caught
        break;
    }
}

float RestGainMultiplier(Player const* player)
{
    return 1.0f + float(GetPerkValue(player, PERK_WELL_RESTED, 0)) / 100.0f;
}

float RestCapMultiplier(Player const* player)
{
    return 1.0f + float(GetPerkValue(player, PERK_WELL_RESTED, 1)) / 100.0f;
}

bool TalentPointsForLevel(Player const* player, uint8 level, uint32& points)
{
    uint8 const rank = GetPerkRank(player, PERK_TALENTED);
    if (!rank)
        return false;

    points = Rules::TalentPointsForLevel(level, TalentStartLevel(rank));
    return true;
}

uint32 ModTaxiCost(Player const* player, uint32 cost)
{
    int32 const percent = GetPerkValue(player, PERK_FREQUENT_FLIER, 0);
    if (percent <= 0 || !cost)
        return cost;
    return uint32(uint64(cost) * uint32(std::max(0, 100 - percent)) / 100);
}

float TaxiSpeedMultiplier(Player const* player)
{
    return 1.0f + float(GetPerkValue(player, PERK_FREQUENT_FLIER, 1)) / 100.0f;
}

void ModAuraDuration(SpellInfo const* spellInfo, WorldObject const* caster, int32& duration)
{
    if (duration <= 0 || !caster || !Data.Loaded)
        return;

    Player const* player = caster->ToPlayer();
    if (!player || !player->LegacyState)
        return;

    if (spellInfo->Id == uint32(GetPerkParam(PERK_FIELD_MEDICINE, 0)))
    {
        // the value is negative milliseconds
        int32 const change = GetPerkValue(player, PERK_FIELD_MEDICINE);
        if (change < 0 && !InInstanceOrBattleground(player))
            duration = std::max(1000, duration + change);
        return;
    }

    if (spellInfo->HasAttribute(SPELL_ATTR2_FOOD_BUFF) || Data.FoodBuffs.count(spellInfo->Id))
    {
        if (int32 const percent = GetPerkValue(player, PERK_GOURMAND); percent > 0)
            duration += int32(int64(duration) * percent / 100);
        return;
    }

    if (Data.PermanenceSpells.count(spellInfo->Id))
        if (int32 const percent = GetPerkValue(player, PERK_PERMANENCE); percent > 0)
            duration += int32(int64(duration) * percent / 100);
}

float HarmfulCostCorrection(Unit const* caster, SpellInfo const* spellInfo)
{
    // The buff after a resurrection takes 100% off every cost through a stock
    // aura, so that the client agrees the spell is free. It is meant for helpful
    // spells only: a harmful one gets the 100% back here.
    Player const* player = caster ? caster->ToPlayer() : nullptr;
    if (!player || !player->LegacyState || spellInfo->IsPositive())
        return 0.0f;

    uint32 const spell = uint32(GetPerkParam(PERK_QUICK_AND_DEAD, 0));
    return spell && player->HasAura(spell) ? 1.0f : 0.0f;
}

double ModDeathDurabilityLoss(Player const* player, double percent)
{
    int32 const less = GetPerkValue(player, PERK_REINFORCE);
    return less > 0 ? percent * double(std::max(0, 100 - less)) / 100.0 : percent;
}

bool IsReagentWaived(Player const* player, SpellInfo const* spellInfo)
{
    return spellInfo && GetPerkRank(player, PERK_REAGENT_ECONOMY) && Data.ReagentSpells.count(spellInfo->Id);
}

// Bountiful Harvest ---------------------------------------------------------------------------
ScarceLootScope::ScarceLootScope(Player const* player, bool gathering) : _previous(t_scarceBonus)
{
    t_scarceBonus = gathering ? float(GetPerkValue(player, PERK_BOUNTIFUL_HARVEST)) : 0.0f;
}

ScarceLootScope::~ScarceLootScope()
{
    t_scarceBonus = _previous;
}

float ScarceLootChance(float chance)
{
    if (t_scarceBonus <= 0.0f || chance <= 0.0f)
        return chance;

    // "Scarce": an entry the node gives only now and then.
    float const threshold = float(GetPerkParam(PERK_BOUNTIFUL_HARVEST, 0));
    return chance < threshold ? chance * (1.0f + t_scarceBonus / 100.0f) : chance;
}

bool IsGatheringNode(GameObject const* go)
{
    if (!go || go->GetGoType() != GAMEOBJECT_TYPE_CHEST)
        return false;

    LockEntry const* lock = sLockStore.LookupEntry(go->GetGOInfo()->GetLockId());
    if (!lock)
        return false;

    for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
        if (lock->Type[i] == LOCK_KEY_SKILL && (lock->Index[i] == LOCKTYPE_HERBALISM || lock->Index[i] == LOCKTYPE_MINING))
            return true;

    return false;
}
}
