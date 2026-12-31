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

 // Barracks+ hardcore ruleset (config-gated; entirely inert on Legionnaire+):
 //  - Loot drop on death: WORN GREEN-AND-BETTER EQUIPMENT is at stake - a
 //    configurable share drops into a chest at the corpse (Dire Maul beads
 //    style), the rest is destroyed as a deflationary sink. White and grey gear
 //    are the floor: they neither drop nor burn, and bags, inventory and money
 //    are safe. Whatever the death took is replaced with plain white field kit
 //    on resurrection, so nobody is ever left unable to fight. Open world only - battlegrounds,
 //    arenas, dungeons and raids all exempt, so a wipe costs a group nothing.
 //  - Opt-in free-for-all PvP: a flagger NPC in the capitals toggles it. The
 //    flag only ARMS in zones of a configurable minimum level - never in
 //    starter zones, capitals or sanctuaries - and while armed the player
 //    earns double experience and loot gold.
 //  - Playerbots are ALWAYS armed in eligible zones and render red to
 //    everyone.
 // Item bindings are removed by the core-side Centurion.Hardcore.NoBinding
 // switch (Item::IsSoulBound), which also opens the auction house to
 // everything.

#include "Bag.h"
#include "custom_barracks_hardcore.h"
#include "ChallengeModes.h"
#include "custom_bounty.h"
#include "custom_notoriety.h"
#include "Playerbot/Pve/PlayerbotPveManager.h"   // IsPvpOnlyBot
#include "ScriptMgr.h"
#include "Configuration/Config.h"
#include "Formulas.h"
#include "GameTime.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "Chat.h"
#include "CharacterCache.h"   // offline party members are still party members
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Duration.h"
#include "GameObject.h"
#include "Log.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "InstanceScript.h"
#include "Map.h"
#include "mod_pvpve_dungeon.h"
#include "Group.h"
#include "ObjectMgr.h"
#include "Optional.h"
#include "RBAC.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SharedDefines.h"
#include "StringConvert.h"
#include "Util.h"
#include "World.h"
#include "WorldSession.h"
#include "custom_loot_chest_helper.h"
#include "Miscellaneous/Hirelings.h"
#include "Miscellaneous/TournamentMode.h"
#include <algorithm>
#include <cctype>
#include <array>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace BarracksHardcore
{
    // Copper as a player reads it: "12g 40s", with zero parts left out, because
    // "12g 0s 0c" on a gossip row looks like a bug rather than a price.
    std::string FormatMoney(uint32 copper)
    {
        uint32 const gold = copper / GOLD;
        uint32 const silver = (copper % GOLD) / SILVER;
        uint32 const rest = copper % SILVER;

        std::string out;
        if (gold)
            out = Trinity::StringFormat("{}g", gold);
        if (silver)
            out += Trinity::StringFormat("{}{}s", out.empty() ? "" : " ", silver);
        if (rest || out.empty())
            out += Trinity::StringFormat("{}{}c", out.empty() ? "" : " ", rest);

        return out;
    }

    bool s_enabled = false;
    uint32 s_chestEntry = 0;
    size_t s_maxChestsPerDeath = 4;
    uint32 s_chestDespawnSeconds = 600;
    uint32 s_dropChancePercent = 50;
    uint32 s_minZoneLevel = 20;
    uint32 s_rewardMultiplier = 2;
    // How close a real person must be for a BOT's death to pay out gear.
    // 0 means always, which is what this was before.
    float s_botLootWitnessYards = 200.0f;
    // Visible badge for the war-mode opt-in, so a player can tell at a glance
    // whether their flag is armed. 0 disables it. Configurable because no
    // stock 3.3.5 spell is both named for this and free of side effects -
    // 32609/32610 ("Alliance/Horde Flag Visual Only") are genuinely
    // effect-free and already proven on this realm, and a bespoke "War Mode"
    // spell added through the usual spell_lplus -> dbcgen -> client patch
    // route drops straight in here without a code change.
    uint32 s_warModeAuraSpell = 0;
    // Levels below this are issued GREY field kit instead of white.
    uint32 s_greyKitMaxLevel = 15;
    // The kit dresses the wearer as though they were this many levels lower.
    // Issued gear was landing close enough to what the level could actually
    // earn that there was nothing to look forward to: the kit is meant to stop
    // a corpse run being naked, not to be the gear you keep. Subtracted from
    // the level the item search is run at, so the wearer is still handed the
    // BEST piece for that reduced level - the whole set moves down together
    // rather than becoming patchy. 0 restores the old behaviour.
    uint32 s_kitLevelOffset = 10;
    // Bots sit closer to their own level than people do. A person who finds the
    // kit thin can go and earn better; a bot cannot - it wears what the kit
    // gives it for good, and ten levels down it stops being able to kill the
    // things its own zone band is built around.
    uint32 s_kitBotLevelOffset = 5;
    // How far a worn kit piece may fall behind the level the kit now dresses
    // for before it is replaced. Without this a piece issued at level 15 is
    // still worn at 50, because the kit only fills empty slots.
    uint32 s_kitStaleLevels = 5;
    // Yards of drift between a bot's real position and the one its packets
    // carry to observers before it is reported. 0 disables the watch.
    float s_movementDivergenceYards = 6.0f;
    // Experience paid for killing a playerbot, counted in BUBBLES - the twenty
    // segments the experience bar is divided into, so one bubble is 5% of a
    // level and twenty is a full bar. Fractions are allowed. 0 disables.
    float s_playerKillXpBubbles = 2.0f;
    // How long a victim is remembered for the decay below.
    uint32 s_playerKillDiminishSeconds = 2 * HOUR;
    // How much of a repeat kill's value is LOST each time, inside the window
    // above. 0.25 leaves three quarters standing per repeat, which is the
    // gentle end; 0.5 is the old hardcoded halving; 0 turns it off.
    float s_playerKillXpDecayPerKill = 0.25f;
    // Honor paid for the same open-world kill once the killer is AT THE LEVEL
    // CAP, where experience has nowhere left to go. Flat, and with no decay of
    // its own: the tenth kill of the same bot is worth what the first was. 0
    // disables it, and a levelling character never sees it - below the cap every
    // honor award on this realm is paid as experience instead
    // (Player::RewardHonor).
    uint32 s_playerKillMaxLevelHonor = 10;

    // A bare number, or a value that varies with level written as "level:value"
    // pairs: "9" or "1:9, 25:9, 45:5". Between two points it interpolates;
    // outside the ends it holds the nearest one. Flat is the normal case and
    // reads as one point, so the simple answer stays simple.
    struct LevelCurve
    {
        std::vector<std::pair<uint8, float>> Points;

        bool Parse(std::string const& text)
        {
            std::vector<std::pair<uint8, float>> parsed;
            std::stringstream stream(text);
            std::string token;
            while (std::getline(stream, token, ','))
            {
                size_t const colon = token.find(':');
                try
                {
                    if (colon == std::string::npos)
                    {
                        // A bare number: one point, which reads flat everywhere.
                        parsed.emplace_back(uint8(1), std::stof(token));
                        continue;
                    }

                    int const level = std::stoi(token.substr(0, colon));
                    float const value = std::stof(token.substr(colon + 1));
                    parsed.emplace_back(uint8(std::clamp(level, 1, 255)), value);
                }
                catch (std::exception const&)
                {
                    return false;   // a typo must not silently become a curve
                }
            }

            if (parsed.empty())
                return false;

            std::sort(parsed.begin(), parsed.end(),
                [](auto const& left, auto const& right) { return left.first < right.first; });
            Points = std::move(parsed);
            return true;
        }

        float Get(uint8 level) const
        {
            if (Points.empty())
                return 0.0f;

            if (level <= Points.front().first)
                return Points.front().second;
            if (level >= Points.back().first)
                return Points.back().second;

            for (size_t i = 1; i < Points.size(); ++i)
            {
                if (level > Points[i].first)
                    continue;

                auto const& low = Points[i - 1];
                auto const& high = Points[i];
                if (high.first == low.first)
                    return high.second;

                float const t = float(level - low.first) / float(high.first - low.first);
                return low.second + (high.second - low.second) * t;
            }

            return Points.back().second;
        }
    };

    // Pay a kill in MOBS rather than in a slice of the victim's experience bar.
    //
    // A bubble is a fixed fraction of a level, so a bubble reward is flat in
    // relative terms - but the thing it competes with is a mob, and mob value
    // grows 3.6x from level 10 to 59 while the bar grows 23x. One kill is
    // therefore worth 5.7 same-level mobs at 15 and 24.7 at 58, which is why
    // levelling on bots is slow at the bottom and trivial at the top. Pricing
    // the kill in mobs off TrinityCore's own creature curve removes the drift
    // by construction.
    //
    // Off by default: "bubble" is the previous behaviour, bit for bit.
    bool s_playerKillRewardMob = false;
    LevelCurve s_playerKillMobsPerKill;

    std::unordered_set<uint32> s_botAccountIds;

    // Items a death never takes - see IsDeathProofItem in the header.
    //
    // A fixed array rather than a set: map threads walk this while a
    // `.reload config` may be rewriting it, and an array never reallocates.
    // Count is what bounds a read, so a slot past it holding a stale id is
    // harmless.
    constexpr std::size_t MAX_DEATH_PROOF_ITEMS = 64;
    struct DeathProofItemList
    {
        std::array<uint32, MAX_DEATH_PROOF_ITEMS> Entries = {};
        std::size_t Count = 0;
    };
    DeathProofItemList s_deathProofItems;

    std::shared_mutex s_optInLock;
    std::unordered_set<uint32> s_optInGuids; // low guids of opted-in players

    std::string_view TrimToken(std::string_view token)
    {
        while (!token.empty() && (token.front() == ' ' || token.front() == '\t'))
            token.remove_prefix(1);
        while (!token.empty() && (token.back() == ' ' || token.back() == '\t'))
            token.remove_suffix(1);
        return token;
    }

    // "200990, 200994-201000" -> the nine class Insignias. Written the same way
    // Centurion.Marks.DepletedEntries is read (DepletedMarks.cpp), so an item
    // list in this realm's config always means the same thing.
    void LoadDeathProofItems()
    {
        DeathProofItemList loaded;

        // The default IS the nine class Insignias, which is where this rule came
        // from. Set the key to nothing to switch the exemption off entirely.
        std::string const raw = sConfigMgr->GetStringDefault("Centurion.Hardcore.DeathProofItems",
            "200990,200994-201000,201002");

        std::size_t count = 0;
        for (std::string_view token : Trinity::Tokenize(raw, ',', false))
        {
            token = TrimToken(token);
            if (token.empty())
                continue;

            std::size_t const dash = token.find('-');
            Optional<uint32> const first = Trinity::StringTo<uint32>(TrimToken(token.substr(0, dash)));
            Optional<uint32> const last = dash == std::string_view::npos
                ? first : Trinity::StringTo<uint32>(TrimToken(token.substr(dash + 1)));
            if (!first || !last || *first > *last)
            {
                TC_LOG_ERROR("server.loading",
                    "Centurion.Hardcore.DeathProofItems: ignoring '{}', expected an item id or a range first-last.", token);
                continue;
            }

            for (uint32 entry = *first; ; ++entry)
            {
                if (count == loaded.Entries.size())
                {
                    TC_LOG_ERROR("server.loading",
                        "Centurion.Hardcore.DeathProofItems: more than {} entries, the rest are ignored.", loaded.Entries.size());
                    break;
                }
                loaded.Entries[count++] = entry;
                if (entry == *last)
                    break;
            }
        }

        loaded.Count = count;
        s_deathProofItems = loaded;
    }

    void LoadHardcoreConfig()
    {
        s_enabled = sConfigMgr->GetBoolDefault("Centurion.Hardcore.Enable", false);
        s_chestEntry = uint32(std::max(0, sConfigMgr->GetIntDefault("Centurion.Hardcore.FullLoot.ChestGameObjectId", 0)));
        // Each cache holds 18 rows (a hard client bound), so 4 is 72 rows - past
        // any corpse that is not deliberately absurd. Overflow beyond this stays
        // on the corpse rather than being destroyed, same as before.
        s_maxChestsPerDeath = size_t(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FullLoot.MaxChestsPerDeath", 4), 1, 20));
        s_chestDespawnSeconds = uint32(std::max(30, sConfigMgr->GetIntDefault("Centurion.Hardcore.FullLoot.ChestDespawnSeconds", 600)));
        s_dropChancePercent = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FullLoot.DropChancePercent", 50), 0, 100));
        s_minZoneLevel = uint32(std::max(1, sConfigMgr->GetIntDefault("Centurion.Hardcore.FfaPvp.MinZoneLevel", 20)));
        s_rewardMultiplier = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FfaPvp.RewardMultiplier", 2), 1, 10));
        s_warModeAuraSpell = uint32(std::max(0, sConfigMgr->GetIntDefault("Centurion.Hardcore.FfaPvp.WarModeAuraSpell", 0)));
        s_greyKitMaxLevel = uint32(std::max(0, sConfigMgr->GetIntDefault("Centurion.Hardcore.FieldKit.GreyUntilLevel", 15)));
        s_kitLevelOffset = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FieldKit.LevelOffset", 10), 0, 60));
        s_kitBotLevelOffset = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FieldKit.BotLevelOffset", 5), 0, 60));
        s_kitStaleLevels = uint32(std::clamp(sConfigMgr->GetIntDefault("Centurion.Hardcore.FieldKit.StaleLevels", 5), 1, 60));
        s_movementDivergenceYards = std::max(0.0f, sConfigMgr->GetFloatDefault("Centurion.Hardcore.Diagnostics.MovementDivergenceYards", 6.0f));
        s_botLootWitnessYards = std::max(0.0f,
            sConfigMgr->GetFloatDefault("Centurion.Hardcore.BotLootWitnessYards", 200.0f));
        s_playerKillXpBubbles = std::clamp(
            sConfigMgr->GetFloatDefault("Centurion.Hardcore.PlayerKill.ExperienceBubbles", 2.0f), 0.0f, 20.0f);
        s_playerKillDiminishSeconds = uint32(std::max(0,
            sConfigMgr->GetIntDefault("Centurion.Hardcore.PlayerKill.DiminishSeconds", 2 * HOUR)));
        s_playerKillXpDecayPerKill = std::clamp(
            sConfigMgr->GetFloatDefault("Centurion.Hardcore.PlayerKill.XpDecayPerKill", 0.25f), 0.0f, 1.0f);
        s_playerKillMaxLevelHonor = uint32(std::clamp(
            sConfigMgr->GetIntDefault("Centurion.Hardcore.PlayerKill.MaxLevelHonor", 10), 0, 10000));

        std::string rewardMode = sConfigMgr->GetStringDefault("Centurion.Hardcore.PlayerKill.RewardMode", "bubble");
        std::transform(rewardMode.begin(), rewardMode.end(), rewardMode.begin(),
            [](unsigned char c) { return char(std::tolower(c)); });
        s_playerKillRewardMob = (rewardMode == "mob");

        // A curve that fails to parse keeps whatever it had and says so. Falling
        // back to zero would silently stop paying for kills on a realm where
        // that is the whole point of fighting.
        std::string const mobsPerKill =
            sConfigMgr->GetStringDefault("Centurion.Hardcore.PlayerKill.MobsPerKill", "9");
        if (!s_playerKillMobsPerKill.Parse(mobsPerKill))
            TC_LOG_ERROR("playerbots.hardcore",
                "Centurion.Hardcore.PlayerKill.MobsPerKill could not be read from '{}'; keeping the previous curve.",
                mobsPerKill);

        if (s_playerKillRewardMob)
            TC_LOG_INFO("playerbots.hardcore",
                "Player-kill reward: MOB mode, {:.2f} mobs at level 10, {:.2f} at 30, {:.2f} at 60.",
                s_playerKillMobsPerKill.Get(10), s_playerKillMobsPerKill.Get(30), s_playerKillMobsPerKill.Get(60));
        else
            TC_LOG_INFO("playerbots.hardcore", "Player-kill reward: BUBBLE mode, {:.2f} bubbles.", s_playerKillXpBubbles);

        if (s_playerKillMaxLevelHonor)
            TC_LOG_INFO("playerbots.hardcore",
                "Player-kill reward at the level cap: {} honor per non-grey playerbot, no decay.",
                s_playerKillMaxLevelHonor);
        else
            TC_LOG_INFO("playerbots.hardcore", "Player-kill reward at the level cap: none.");

        s_botAccountIds.clear();
        std::stringstream stream(sConfigMgr->GetStringDefault("Playerbot.RandomPopulation.BotAccountIds", ""));
        std::string token;
        while (std::getline(stream, token, ','))
            if (!token.empty())
                s_botAccountIds.insert(uint32(std::strtoul(token.c_str(), nullptr, 10)));

        // Read whether or not the hardcore rules are armed: Semi-Hardcore is a
        // challenge mode of its own and asks the same question.
        LoadDeathProofItems();

        // The "scripts" logger has no configuration, so it falls back to root,
        // which is ERROR-only: anything logged there is invisible. Everything
        // diagnostic here goes to playerbots.* instead, which reaches
        // Playerbot.log.
        TC_LOG_INFO("playerbots.hardcore", "Hardcore config: enabled={} chest={} minZoneLevel={} botAccounts={} deathProofItems={}",
            uint32(s_enabled), s_chestEntry, s_minZoneLevel, uint32(s_botAccountIds.size()),
            uint32(s_deathProofItems.Count));
    }

    bool IsDeathProofItem(uint32 itemId)
    {
        DeathProofItemList const& items = s_deathProofItems;
        uint32 const* const end = items.Entries.data() + items.Count;
        return std::find(items.Entries.data(), end, itemId) != end;
    }

    bool IsBotAccount(uint32 accountId)
    {
        return s_botAccountIds.contains(accountId);
    }

    bool IsPlayerbot(Player const* player)
    {
        WorldSession const* session = player ? player->GetSession() : nullptr;
        return session && IsBotAccount(session->GetAccountId());
    }

    std::mutex s_suppressedChestLock;
    std::unordered_set<ObjectGuid> s_suppressedChestGuids;

    void SetDeathChestSuppressed(Player const* player, bool suppressed)
    {
        if (!player)
            return;

        std::lock_guard<std::mutex> guard(s_suppressedChestLock);
        if (suppressed)
            s_suppressedChestGuids.insert(player->GetGUID());
        else
            s_suppressedChestGuids.erase(player->GetGUID());
    }

    bool IsDeathChestSuppressed(Player const* player)
    {
        std::lock_guard<std::mutex> guard(s_suppressedChestLock);
        return s_suppressedChestGuids.count(player->GetGUID()) != 0;
    }

    // The Gurubashi Arena as a whole: Gurubashi Arena itself (1741), the
    // Gurubashi Catacombs (2177 - B+'s AreaTable calls the same id "Battle
    // Ring", L+'s names it correctly) and The Battle Ring (30232, a
    // WMOAreaTable id).
    bool IsInGurubashiArena(Player const* player)
    {
        if (player->GetMapId() != 0)
            return false;

        switch (player->GetAreaId())
        {
            case 1741:
            case 2177:
            case 30232:
                return true;
            default:
                return false;
        }
    }

    // Is there a real person close enough for this death to mean anything?
    // Bots and companion/virtual sessions do not count - a hillside full of
    // other bots is still an empty hillside.
    bool AnyHumanPlayerWithin(Player const* victim, float radius)
    {
        Map const* map = victim ? victim->GetMap() : nullptr;
        if (!map)
            return false;

        for (auto const& reference : map->GetPlayers())
        {
            Player const* candidate = reference.GetSource();
            if (!candidate || candidate == victim || !candidate->IsInWorld())
                continue;

            WorldSession const* session = candidate->GetSession();
            if (!session || session->IsVirtualSession() || session->IsTransientPlayerSession() ||
                IsBotAccount(session->GetAccountId()))
                continue;

            if (candidate->IsWithinDist(victim, radius, false))
                return true;
        }

        return false;
    }

    bool IsOptedIn(uint32 guidLow)
    {
        std::shared_lock<std::shared_mutex> guard(s_optInLock);
        return s_optInGuids.contains(guidLow);
    }

    void SetOptedIn(uint32 guidLow, bool optedIn)
    {
        {
            std::unique_lock<std::shared_mutex> guard(s_optInLock);
            if (optedIn)
                s_optInGuids.insert(guidLow);
            else
                s_optInGuids.erase(guidLow);
        }
        if (optedIn)
            CharacterDatabase.PExecute("REPLACE INTO character_ffa_optin (guid) VALUES ({})", guidLow);
        else
            CharacterDatabase.PExecute("DELETE FROM character_ffa_optin WHERE guid = {}", guidLow);
    }

    // "The world": everything hardcore is inert inside battlegrounds/arenas.
    bool IsWorldContext(Player* player)
    {
        return s_enabled && player && !player->InBattleground() && !player->InArena();
    }

    // Inside a dungeon or a raid. Three rules read it, and they all say the same
    // thing about the place: nothing behind an instance portal is open-world PvP.
    //
    // - No War Mode REWARD. The doubled experience and loot gold ride the risk of
    //   being jumped out there, and there is no such risk in here.
    // - Nothing is TAKEN. The full-loot cache stakes no gear (a wipe is a group
    //   failing at PvE, not somebody losing a fight) and the bounty ruleset
    //   charges no death tax and leaves no coin on the floor (custom_bounty.cpp).
    //
    // Deliberately NOT folded into IsWorldContext: that one means "hardcore is
    // switched on here at all", and a dungeon is not a battleground.
    //
    // Map::IsDungeon covers raids as well (instance types 1 and 2); a
    // battleground or arena is a different instance type and is handled by
    // IsWorldContext above.
    bool IsInstancedContent(Player const* player)
    {
        Map const* map = player ? player->FindMap() : nullptr;
        return map && map->IsDungeon();
    }

    // Inside an instance that is hosting a PvPvE run right now (the Stockades,
    // mod_pvpve_dungeon). Nobody else is let in: the instance turns away anyone
    // who did not come through the queue.
    //
    // Asked of the player's own instance rather than of PvpveDungeonMgr. This
    // is read on map threads for every player on every tick, and the manager's
    // run tables are unlocked maps that a boss kill in another instance can
    // rewrite mid-lookup. The instance script belongs to the map that is
    // updating this player.
    bool IsInPvpveRun(Player const* player)
    {
        Map const* map = player ? player->FindMap() : nullptr;
        InstanceMap const* instance = map ? map->ToInstanceMap() : nullptr;
        if (!instance)
            return false;

        PvpveDungeonInstance const* pvpve = dynamic_cast<PvpveDungeonInstance const*>(instance->GetInstanceScript());
        return pvpve && pvpve->HasActivePvpveRun();
    }

    // Classic zone level caps. AreaTableEntry::ExplorationLevel is ZERO for
    // every zone in this realm's rebuilt DBC, so reading it armed nothing,
    // anywhere - the whole FFA system (and every bot's red name) was inert.
    // The zone's top level is the gate: Durotar/Elwynn (10) stay peaceful,
    // Westfall/Silverpine (20) and everything above them arm.
    uint8 ZoneTopLevel(uint32 zoneId)
    {
        switch (zoneId)
        {
        case 1: case 12: case 14: case 85: case 141: case 215:  return 10; // starter zones
        case 3430: case 3524:                                   return 10; // Eversong, Azuremyst
        case 38: case 40: case 130: case 148:                   return 20;
        case 3433: case 3525:                                   return 20; // Ghostlands, Bloodmyst
        case 17: case 44:                                       return 25;
        case 406:                                               return 27;
        case 10: case 11: case 267: case 331:                   return 30;
        case 400:                                               return 35;
        case 36: case 45: case 405:                             return 40;
        case 3: case 8: case 15: case 33:                       return 45;
        case 47: case 51: case 357: case 440:                   return 50;
        case 16: case 361: case 490:                            return 55;
        case 4: case 28: case 46:                               return 58;
        case 139: case 618: case 1377:                          return 60;
        default:                                                return 60; // Outland, Northrend, dungeons
        }
    }

    // Exported for the playerbot manager, which needs the same answer when it
    // decides whether travelling somewhere to pick a fight makes any sense.
    // With hardcore off there is no FFA gate at all and the realm's ordinary
    // PvP rules apply, so every non-sanctuary zone qualifies.
    bool IsOpenWorldPvpZone(uint32 zoneId)
    {
        if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(zoneId))
            if (zone->Flags & (AREA_FLAG_CAPITAL | AREA_FLAG_SANCTUARY))
                return false;

        if (!s_enabled)
            return true;

        return ZoneTopLevel(zoneId) >= s_minZoneLevel;
    }

    // FFA arms only in real PvP-level zones - never in starter zones like
    // Durotar, never in capitals or sanctuaries.
    bool IsFfaEligibleZone(Player* player)
    {
        return IsOpenWorldPvpZone(player->GetZoneId());
    }

    bool IsFfaArmed(Player* player)
    {
        if (!IsWorldContext(player))
            return false;

        // War mode does not reach inside the ropes. Everyone the hourly event
        // drops into the Battle Ring is there to fight whether they opted in or
        // not, and stops being a combatant the moment they step out of it - so
        // this is checked before both the zone gate and the opt-in.
        if (player->IsInGurubashiBattleRing())
            return true;

        // Tournament characters are not part of the hardcore world: War Mode
        // never arms them, whatever their saved opt-in says.
        if (Tournament::IsTournamentCharacter(player))
            return false;

        // Nothing behind an instance portal is open-world PvP. Dungeons have no
        // entry in the band table and so fall through to the level-60 default,
        // which used to leave a War Mode player FFA-flagged inside - and the
        // client will not cast a friendly spell on an FFA-flagged player from an
        // unflagged one, so his own party's heals, buffs and dispels self-cast.
        if (IsInstancedContent(player))
            return false;

        if (!IsFfaEligibleZone(player))
            return false;

        // War Mode is paused in a zone beneath you: you are not a combatant
        // here. This is the whole of the "no ganking lowbies" rule on the
        // attack side - a realm where everybody is one faction has no hostility
        // to draw on except the FFA byte, so disarming it here is what makes a
        // level 60 in the Barrens unable to swing at anyone, and equally unable
        // to be swung at. The assist side cannot be answered from a flag and is
        // handled in WorldObject::IsValidAssistTarget.
        //
        // Asked before the bot branch on purpose: a bot is never paused (it has
        // no opt-in), so the cost is one early false for the fleet and the
        // answer cannot depend on which branch got there first.
        if (IsWarModePaused(player))
            return false;

        // A fighter hired off a bounty board has its employer's War Mode, bot or
        // copy. EmployerOf looks on this map only, so this stays on its thread.
        if (Hirelings::IsHireling(player))
        {
            Player const* employer = Hirelings::EmployerOf(player);
            return employer && employer->IsFFAPvP();
        }

        WorldSession const* session = player->GetSession();
        if (session && IsBotAccount(session->GetAccountId()))
            return true;

        // A transient bounty hunter is armed like a War Mode player. It has no
        // opt-in of its own and no bot account, and unarmed it could never lay a
        // finger on the bountied person it was sent after - who is always armed,
        // since a bounty is only earned with War Mode on.
        if (playerbot::PveManager::IsTransientBountyHunter(player))
            return true;

        return IsOptedIn(player->GetGUID().GetCounter());
    }

    // Called on login, on area and zone changes and every player tick:
    // Player::UpdateArea recomputes the FFA byte on every sub-area crossing and
    // never dirties the faction field when it does, so the state has to be
    // re-asserted rather than set once. MUST CONVERGE: it runs per player per
    // world tick, and a branch that cannot satisfy its own condition would
    // re-dirty the faction field forever, rebuilding a values block for every
    // observer each tick.
    // This realm is always at war. The PvP flag stays lit for everyone and
    // /pvp cannot put it out: the toggle is simply overwritten on the next
    // tick, and the five-minute cool-down timer never gets to expire. GMs are
    // left alone so they can move about unflagged.
    //
    // PLAYER_FLAGS_IN_PVP (the "PvP wanted" bit) is held on too, not just the
    // flag itself. Without it the client shows PvP as off, a friendly-area
    // teleport or resurrection calls UpdatePvP(false) and drops the flag until
    // the next tick, and UpdateZone restarts the toggle-off timer on every zone
    // change. HandleTogglePvP now refuses /pvp outright on this ruleset; this
    // covers everything else that clears the bit (old saved flags, GM toggles).
    void EnforceAlwaysPvP(Player* player)
    {
        if (!s_enabled || !player || !player->IsInWorld() || player->IsGameMaster())
            return;

        if (!player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_IN_PVP))
            player->SetFlag(PLAYER_FLAGS, PLAYER_FLAGS_IN_PVP);

        if (!player->IsPvP() || player->pvpInfo.EndTimer || player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_PVP_TIMER))
        {
            player->pvpInfo.EndTimer = 0;
            player->UpdatePvP(true, true);
            player->RemoveFlag(PLAYER_FLAGS, PLAYER_FLAGS_PVP_TIMER);
        }
    }

    bool IsWarModeOptedIn(Player const* player)
    {
        if (!s_enabled || !player)
            return false;

        // A bot has no War Mode setting to compare against.
        WorldSession const* session = player->GetSession();
        if (!session || IsBotAccount(session->GetAccountId()))
            return false;

        // Nor does a tournament character: the hardcore world is not theirs.
        if (Tournament::IsTournamentCharacter(player))
            return false;

        return IsOptedIn(player->GetGUID().GetCounter());
    }

    // See the header for why this exists. Computed from scratch on every ask
    // rather than read from a cached flag, because IsFfaArmed asks it on the
    // same tick that the gate script writes the flag and the order the two
    // PlayerScripts run in is nobody's business to rely on.
    bool IsWarModePaused(Player const* player)
    {
        if (!s_enabled || !player || !player->IsInWorld())
            return false;

        // A GM is not a combatant in the first place, and the FFA ruleset
        // already leaves them alone.
        if (player->IsGameMaster())
            return false;

        // Somebody who has not opted in has nothing to pause. This also answers
        // false for every playerbot and every tournament character.
        if (!IsWarModeOptedIn(player))
            return false;

        // The Gurubashi Arena is checked FIRST, before the level bands: it sits
        // inside Stranglethorn, and what happens there has nothing to do with
        // how far above Stranglethorn anybody is.
        //
        // Inside the ropes War Mode never pauses - everyone the hourly event
        // drops onto the sand is a combatant whatever their level, the same
        // reason IsFfaArmed arms the ring before anything else.
        //
        // Everywhere else in the arena - the stands, the ramps, the catacombs -
        // War Mode IS paused, whatever the level. Those are a sanctuary
        // (Player::UpdateArea), which already stops the hitting and drops any
        // PvP combat carried out of the ring; the pause adds the half a
        // sanctuary does not cover, healing and buffing the fighters from the
        // stands.
        if (IsInGurubashiArena(player))
            return !player->IsInGurubashiBattleRing();

        // Instances, battlegrounds and arenas are not the open world, and the
        // band table has no entry for them anyway.
        Map const* map = player->FindMap();
        if (!map || map->Instanceable())
            return false;

        uint32 const zoneId = player->GetZoneId();
        if (!IsOpenWorldPvpZone(zoneId))
            return false;

        // The realm's own bands, shared with the drifter draft and the zone-band
        // addon rather than copied. A zone with no band has no opinion: cities,
        // instances and battlegrounds are all unbanded and are all places a War
        // Mode player is entitled to fight in.
        uint8 bottom = 0;
        uint8 top = 0;
        if (!playerbot::GetZoneLevelBand(zoneId, bottom, top))
            return false;

        if (uint32(player->GetLevel()) <= uint32(top))
            return false;

        // A fight you are already in does not end because you crossed a line.
        //
        // Without this the pause is an escape hatch: lose a fight in a zone
        // your own size, run downhill over the border, and become untouchable
        // mid-swing with your opponent left standing there. Held off until the
        // PvP combat references drain on their own - PvE combat is deliberately
        // not counted, or a level 60 grinding mobs in the Barrens would stay a
        // legal target for as long as he kept pulling.
        //
        // It converges: nothing here keeps combat alive, so the pause lands a
        // few seconds later instead of never.
        if (!player->GetCombatManager().GetPvPCombatRefs().empty())
            return false;

        return true;
    }

    // Whether this player has War Mode on AND it is armed where they stand.
    //
    // A War Mode player who is not armed - a starter zone, a capital, a
    // sanctuary, a dungeon, or an open-world zone beneath their level where
    // the pause holds - cannot be attacked by anybody, the same as someone who
    // has it off. That is what lets the two share a party there: nobody in it
    // is fair game while the rest are not.
    //
    // The Battle Ring is left out. It arms everyone on the sand whatever their
    // setting, so the War Mode player is no more a combatant there than the
    // friend beside them, and pulling them out of the party for stepping
    // between the ropes would only punish the hourly event.
    bool IsWarModeCombatant(Player const* player)
    {
        if (!s_enabled || !player || !player->IsInWorld())
            return false;

        if (!IsWarModeOptedIn(player))
            return false;

        if (player->IsInGurubashiBattleRing())
            return false;

        // IsFfaArmed takes a mutable Player only because the helpers it shares
        // with ApplyFfaState do; it changes nothing.
        return IsFfaArmed(const_cast<Player*>(player));
    }

    // A party may mix War Mode settings only while every War Mode member in it
    // is idle. Refused at the invite when either side is armed.
    bool WarModeBlocksGrouping(Player const* left, Player const* right)
    {
        if (!s_enabled || !left || !right)
            return false;

        // Bots group with anybody. Enforcing this against them would break
        // every bot party on the realm for a rule that is about people.
        auto isBot = [](Player const* p)
        {
            WorldSession const* s = p->GetSession();
            return !s || IsBotAccount(s->GetAccountId());
        };
        if (isBot(left) || isBot(right))
            return false;

        // Tournament characters have no War Mode, so there is nothing to split
        // a party over; they group (and play custom games) with anyone.
        if (Tournament::IsTournamentCharacter(left) || Tournament::IsTournamentCharacter(right))
            return false;

        if (IsWarModeOptedIn(left) == IsWarModeOptedIn(right))
            return false;

        // Only one of them has it on, so only one of these can answer true.
        return IsWarModeCombatant(left) || IsWarModeCombatant(right);
    }

    // Whether this party member's War Mode disagrees with the given player's.
    //
    // Answered from the GUID rather than a Player*, so an OFFLINE member counts:
    // they are still in the party and still coming back, and a rule that only
    // noticed whoever happened to be logged in could be dodged by waiting for a
    // friend to step away. IsOptedIn is a guid-keyed set loaded from
    // character_ffa_optin, so it answers for them either way.
    //
    // Bots are exempt, exactly as in WarModeBlocksGrouping: the companion system
    // puts them in people's parties, and splitting a party over a setting a bot
    // does not have would break every companion group on the realm.
    bool MemberDisagreesOnWarMode(Player const* player, ObjectGuid memberGuid)
    {
        uint32 const accountId = sCharacterCache->GetCharacterAccountIdByGuid(memberGuid);
        if (!accountId || IsBotAccount(accountId))
            return false;

        if (Tournament::IsTournamentCharacter(player) || Tournament::IsTournamentCharacter(memberGuid))
            return false;

        return IsOptedIn(memberGuid.GetCounter()) != IsWarModeOptedIn(player);
    }

    // Whether this member's War Mode disagrees with the player's AND the War
    // Mode one of the pair is armed right now - a split that is not allowed.
    //
    // An offline or loading member is never armed here: they are not in the
    // world to be asked. That is safe rather than a hole, because the per-tick
    // check below removes a War Mode player from a mixed party the moment they
    // are armed, which includes the first tick after they log back in.
    bool MemberSplitIsArmed(Player const* player, ObjectGuid memberGuid)
    {
        if (!MemberDisagreesOnWarMode(player, memberGuid))
            return false;

        if (IsWarModeCombatant(player))
            return true;

        Player const* member = ObjectAccessor::FindPlayer(memberGuid);
        return member && IsWarModeCombatant(member);
    }

    // Changing your flag takes you out of a party it makes illegal.
    //
    // OnCanGroupInvite refuses to BUILD an armed split party, but it only
    // guards the moment of joining: a legitimate party becomes illegal the
    // instant somebody flips their flag at the flagger. Without this the
    // flagger is a way AROUND the grouping rule rather than the thing that
    // enforces it.
    //
    // A flip that leaves the party mixed but idle - the flagger stands in a
    // town, so this is the usual case - keeps the party. The flipper is the
    // one who leaves when it does not: switching War Mode OFF beside a War
    // Mode friend who is armed would otherwise have the friend thrown out for
    // a choice somebody else made.
    void LeavePartyIfWarModeSplit(Player* player)
    {
        if (!s_enabled || !player)
            return;

        Group const* group = player->GetGroup();
        if (!group)
            return;

        bool split = false;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
        {
            if (slot.guid == player->GetGUID())
                continue;

            if (MemberSplitIsArmed(player, slot.guid))
            {
                split = true;
                break;
            }
        }

        if (!split)
            return;

        // Said before the removal, so it arrives with the party frame still up
        // and reads as a consequence rather than a mystery.
        ChatHandler(player->GetSession()).PSendSysMessage(
            "You have left your party: War Mode is now %s, they do not share it, "
            "and War Mode is armed here.",
            IsWarModeOptedIn(player) ? "on" : "off");

        player->RemoveFromGroup();
    }

    // War Mode players to take out of a mixed party, gathered on map threads
    // and acted on from the world thread. Group membership is shared between
    // every map its members stand on, so it is not changed from inside one
    // map's update.
    std::mutex s_armedSplitLock;
    std::unordered_set<ObjectGuid> s_armedSplitQueue;

    // Whether this War Mode player is armed in a party with somebody who has
    // it off - who that is, or an empty guid.
    ObjectGuid FindArmedSplitMember(Player const* player)
    {
        if (!s_enabled || !player)
            return ObjectGuid::Empty;

        Group const* group = player->GetGroup();
        if (!group || !IsWarModeCombatant(player))
            return ObjectGuid::Empty;

        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (slot.guid != player->GetGUID() && MemberDisagreesOnWarMode(player, slot.guid))
                return slot.guid;

        return ObjectGuid::Empty;
    }

    // Per player tick. Cheapest test first: almost nobody is a grouped War
    // Mode player standing somewhere armed, and only they walk the party.
    void QueueIfArmedInMixedParty(Player* player)
    {
        if (!player->GetGroup() || FindArmedSplitMember(player).IsEmpty())
            return;

        std::lock_guard<std::mutex> guard(s_armedSplitLock);
        s_armedSplitQueue.insert(player->GetGUID());
    }

    // World thread. Re-checked rather than trusted: the player may have left
    // the party, turned back, or logged out since the tick that queued them.
    void DrainArmedSplitQueue()
    {
        std::unordered_set<ObjectGuid> queued;
        {
            std::lock_guard<std::mutex> guard(s_armedSplitLock);
            if (s_armedSplitQueue.empty())
                return;
            queued.swap(s_armedSplitQueue);
        }

        for (ObjectGuid const& guid : queued)
        {
            Player* player = ObjectAccessor::FindPlayer(guid);
            if (!player || !player->IsInWorld() || player->IsBeingTeleported())
                continue;

            ObjectGuid const other = FindArmedSplitMember(player);
            if (other.IsEmpty())
                continue;

            std::string name;
            sCharacterCache->GetCharacterNameByGuid(other, name);
            ChatHandler(player->GetSession()).PSendSysMessage(
                "You have left your party: War Mode is armed here, and %s has it off. "
                "A party can mix War Mode settings only where War Mode is idle - starter "
                "zones, capitals, sanctuaries, dungeons and zones below your level.",
                name.c_str());

            player->RemoveFromGroup();
        }
    }

    // The war-mode badge. Tracks the OPT-IN rather than the armed state on
    // purpose: armed depends on the zone, so a badge that tracked it would
    // wink out every time the player stepped into a sanctuary and read as the
    // setting having turned itself off. This says "your flag is on", and the
    // flag itself decides where that bites.
    //
    // MUST CONVERGE, for the same reason ApplyFfaState must: it runs per
    // player per world tick, so it compares before it touches anything.
    void ApplyWarModeAura(Player* player)
    {
        if (!s_enabled || !s_warModeAuraSpell || !player || !player->IsInWorld())
            return;

        // Bots need no badge, and a couple of hundred of them re-broadcasting
        // one would cost far more than it could ever tell anybody.
        WorldSession const* session = player->GetSession();
        if (!session || IsBotAccount(session->GetAccountId()))
            return;

        // The badge comes OFF inside a dungeon or raid, and this is the only way
        // to stop it paying there: the experience and gold bonuses are carried by
        // the aura's own effects and applied by the core (SPELL_AURA_MOD_XP_PCT
        // in KillRewarder, the DUMMY percentage at loot time), so no hook of ours
        // gets a say once it is on. It comes straight back on the way out.
        bool const wantsBadge = IsOptedIn(player->GetGUID().GetCounter()) &&
            !IsInstancedContent(player) && !Tournament::IsTournamentCharacter(player);
        if (wantsBadge == player->HasAura(s_warModeAuraSpell))
            return; // converged - the overwhelmingly common case

        if (wantsBadge)
            player->AddAura(s_warModeAuraSpell, player);
        else
            player->RemoveAurasDueToSpell(s_warModeAuraSpell);
    }

    // Re-sends every view an FFA flip changes, whoever made the flip.
    //
    // The bot pseudo-faction render (Unit::BuildValuesUpdate) keys on the byte,
    // and the faction field is never dirtied by the core, so a flip nobody
    // follows up leaves clients colouring by the old state: a red nameplate on
    // something that can no longer be hit, or a green one on something that is
    // hitting you. Transitions only - forcing it on a tick where nothing changed
    // is pure broadcast cost.
    void RefreshFfaViews(Player* player, bool isBot)
    {
        // The player, and the pets, minions and totems that inherit its byte
        // and render through it as their affecting player.
        player->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);
        for (Unit* controlled : player->m_Controlled)
            controlled->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);

        // The bot render override branches on the OBSERVER's byte, but
        // dirtying this player only rebuilds THIS player's values block.
        // Bots already on screen keep the colour they were last sent, so
        // after arming they stay green - and the client refuses to swing at
        // a friendly unit, leaving a player hunted by bots they cannot hit
        // until each one happens to re-send. Re-dirty the bots this flip
        // just re-coloured. Dead ones too, or a corpse keeps a stale colour
        // through its whole rez.
        //
        // A bot's own flip re-colours no other bot: bot observers are never
        // shown the override, so there is nothing of theirs to re-send.
        if (!isBot)
        {
            std::vector<Player*> nearby;
            player->GetPlayerListInGrid(nearby, player->GetVisibilityRange(), false);
            for (Player* other : nearby)
            {
                if (!other->GetSession() || !IsBotAccount(other->GetSession()->GetAccountId()))
                    continue;

                other->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);
                for (Unit* controlled : other->m_Controlled)
                    controlled->ForceValuesUpdateAtIndex(UNIT_FIELD_FACTIONTEMPLATE);
            }
        }

        // Nothing re-checks a fight already under way: the auto-attack swing
        // loop and periodic aura ticks never re-ask IsValidAttackTarget.
        // Without this a player engages a bot, steps into a sanctuary or
        // disarms, and keeps swinging at something that can no longer swing
        // back. This is the core's own tool for exactly that.
        player->ValidateAttackersAndOwnTarget();
    }

    // areaUpdate: called from inside Player::UpdateArea (OnUpdateArea), before
    // the core applies the area's own FFA answer.
    void ApplyFfaState(Player* player, bool areaUpdate = false)
    {
        if (!s_enabled || !player || !player->IsInWorld())
            return;

        // A PvPvE run owns the byte for everyone in it: mod_pvpve_dungeon
        // forces FFA on its players every world tick. Disarming them here as
        // instanced content fought that - cleared each player tick, forced
        // back each world tick, with a faction re-send and a log line every
        // time, for every player in the run. Once the run ends the instance
        // says so, and the instanced-content disarm below takes over again.
        if (IsInPvpveRun(player))
            return;

        // Read before anything below can move it. On an area update the core
        // has not touched the byte yet either, so this is the state clients
        // were last sent.
        bool const wasFfa = player->IsFFAPvP();
        bool const isBot = player->GetSession() && IsBotAccount(player->GetSession()->GetAccountId());

        // Sanctuaries, arena areas and GM mode own the flag outright: the core
        // REFUSES to set the FFA byte there (Player::UpdatePvPState), so a
        // re-assert could never take effect and would simply repeat forever.
        // Sanctuary sub-areas sit inside plenty of eligible zones - Blackrock
        // Mountain, the Stair of Destiny, Gurubashi Arena, Acherus.
        // The Battle Ring is the exception to the arena skip, and it has to be:
        // the ring carries AREA_FLAG_ARENA like every other arena area, so the
        // blanket skip made the one place on the realm that IS a free-for-all the
        // one place this never armed one. The core does not own the flag there
        // either - UpdatePvPState defers to sanctuary and GM and nothing else -
        // so asserting it here converges instead of fighting anyone for it.
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(player->GetAreaId());
        bool const inBattleRing = player->IsInGurubashiBattleRing();
        if (player->pvpInfo.IsInNoPvPArea || player->IsGameMaster() ||
            (!inBattleRing && area && (area->Flags & AREA_FLAG_ARENA)))
        {
            // The core is about to apply its own answer for this area - strip
            // the byte on the way into a sanctuary, set it in an arena area -
            // and nothing would re-send the views that flip changes. Make the
            // same call it makes next (a no-op for it then) so the flip is
            // seen here. Area updates only: on a plain tick there is nothing
            // new for the core to apply.
            if (areaUpdate)
            {
                player->UpdatePvPState(true);
                if (player->IsFFAPvP() != wasFfa)
                    RefreshFfaViews(player, isBot);
            }
            return;
        }

        bool const shouldFfa = IsFfaArmed(player);

        // The client needs both halves of the bot pseudo-faction: FFA makes the
        // server treat the pair as hostile, while the ordinary PvP flag makes
        // the enemy-faction render attackable. Teleport and area-update paths
        // can clear the latter without touching FFA. Treat that split state as
        // drift too; otherwise the early return leaves a blue bot able to keep
        // attacking a player who cannot swing back.
        //
        // One direction only: an ARMED bot missing the flag. A disarmed bot's
        // PvP flag is not ours to clear - EnforceAlwaysPvP lights it for
        // everyone on every tick, and on this PvP realm UpdateZone lights it
        // again in every zone the bot's team does not own. Demanding it off
        // here fought both: cleared on one tick, lit on the next, logged every
        // time, for every bot standing in a starter zone or a capital.
        bool const botPvpDrift = isBot && shouldFfa && !player->IsPvP();
        if (wasFfa == shouldFfa && player->pvpInfo.IsInFFAPvPArea == shouldFfa && !botPvpDrift)
            return; // nothing has drifted - the overwhelmingly common case

        player->pvpInfo.IsInFFAPvPArea = shouldFfa;
        player->UpdatePvPState(true);

        // An armed bot also carries the ordinary PvP flag: the enemy-faction
        // render only reads as attackable on the client when the unit is
        // flagged, exactly like a real enemy player standing in the open.
        // Disarming leaves it lit, the same as every player on the realm: the
        // bot's own faction shows through again, and that alone reads friendly.
        if (isBot && shouldFfa)
            player->UpdatePvP(true, true);

        bool const flipped = player->IsFFAPvP() != wasFfa;
        if (flipped)
            RefreshFfaViews(player, isBot);

        // Every area update re-states IsInFFAPvPArea from the map, so that
        // field alone disagreeing is the core's bookkeeping, put straight
        // above, and no transition: an armed player crossing into the next
        // sub-area keeps the byte throughout and has nothing to report.
        if (!flipped && !botPvpDrift)
            return;

        // Transitions only: the byte moved or a bot's PvP flag was put back.
        // A line here every tick for the same character means something else
        // keeps undoing this - find it, do not silence it.
        TC_LOG_INFO("playerbots.hardcore", "FFA {} for {} (zone {} area {} account {}): armed={} byteNow={} wasByte={}",
            shouldFfa ? "ARM" : "disarm", player->GetName(), player->GetZoneId(), player->GetAreaId(),
            player->GetSession() ? player->GetSession()->GetAccountId() : 0,
            uint32(shouldFfa), uint32(player->IsFFAPvP()), uint32(wasFfa));
    }

    // ---------------------------------------------------------------------
    // The white field kit: the floor every fighter stands on. White gear is
    // never taken by death, so a corpse run always leaves the victim able to
    // swing back - no naked death spiral, for players or bots alike.
    // ---------------------------------------------------------------------

    // Main hand before off hand, so a two-hander is settled before anything
    // tries to fill the slot it occupies.
    constexpr std::array<uint8, 12> kKitSlots = { {
        EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_CHEST,
        EQUIPMENT_SLOT_WAIST, EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET,
        EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_BACK,
        EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND, EQUIPMENT_SLOT_RANGED
    } };

    // The kit issues its own non-sellable DUPLICATES rather than the real
    // items - see sql/custom/world/2026_09_02_01_world_fieldkit_nosell_duplicates.sql.
    // Free gear must not be a gold faucet: the kit comes back on every death, so
    // vendoring the replacements would print money. Each duplicate is a copy of a
    // real item with SellPrice and BuyPrice zeroed, which the client shows as a
    // sell price of zero and merchants refuse - ordinary behaviour for a worthless
    // item, with nothing new to explain to whoever is holding it. The identical
    // item looted or bought normally is untouched and still sells.
    bool IsFieldKitDuplicate(uint32 itemId)
    {
        // One definition of the range, shared with the item handler and Player,
        // which destroy a displaced kit piece rather than bagging it.
        return IsFieldKitDuplicateEntry(itemId);
    }

    // Worn, but not gear: shirts and tabards carry no armour, no stats and no
    // effect on a fight, so there is nothing for a death to take off you. They
    // are identity - a guild tabard, a Lucky Red Shirt, an RP outfit - and the
    // one class of worn item a death has no business touching.
    //
    // Asked by inventory type rather than by equipment slot, so a shirt sitting
    // in a bot's pack is covered by the same rule as the one it has on.
    bool IsCosmeticOnly(ItemTemplate const* proto)
    {
        return proto && (proto->InventoryType == INVTYPE_BODY ||
                         proto->InventoryType == INVTYPE_TABARD);
    }

    bool IsStakedOnDeath(ItemTemplate const* proto, bool carried)
    {
        // The floor survives every death; only green and above is ever lost,
        // so nobody is ever left unable to fight back.
        //
        // The kit's own duplicates are asked about directly rather than by
        // colour. They read artifact quality now, so the quality test alone
        // put the floor itself at stake - and a kit piece is exempt whatever
        // colour it reads, which makes it the stronger claim of the two.
        if (!proto || IsFieldKitDuplicate(proto->ItemId) || proto->Quality < ITEM_QUALITY_UNCOMMON)
            return false;

        // Only weapons and armour leave a pack. Bags themselves, trade goods,
        // consumables and reagents are untouched - a bot stripped of its
        // containers could not carry the field kit it is about to be issued.
        if (carried && proto->Class != ITEM_CLASS_WEAPON && proto->Class != ITEM_CLASS_ARMOR)
            return false;

        // Shirts and tabards are not gear, they are who you are. Nothing
        // about a tabard makes the wearer harder to kill, so taking one is
        // pure loss with no deflation behind it - and a guild tabard or a
        // rare shirt is not something the winner can hand back.
        if (IsCosmeticOnly(proto))
            return false;

        // The insignia every innkeeper gives away is not a prize. Taking it
        // transfers nothing - the loser walks to an inn and asks for another -
        // and burning it leaves them without a trinket break for the fight
        // that follows, which is the one thing a death here should not decide.
        return !IsDeathProofItem(proto->ItemId);
    }

    bool IsFullLootEnabled()
    {
        return s_enabled && s_chestEntry && s_dropChancePercent > 0;
    }

    // When each character's bags were last swept for stray kit pieces.
    //
    // thread_local, not shared-plus-mutex. A player is updated by exactly one
    // map thread at a time, so there is nothing to share - and at a 10ms map
    // interval with a few hundred characters this is reached tens of thousands
    // of times a second, which is no place for a global lock. A player that
    // migrates maps leaves a stale entry behind and gets a fresh one, costing at
    // most one early check.
    thread_local std::unordered_map<uint64, uint32> s_nextKitSweepMs;
    constexpr uint32 KIT_SWEEP_INTERVAL_MS = 2000;

    std::mutex s_whiteKitLock;
    bool s_whiteKitBuilt = false;
    std::unordered_map<uint32, std::vector<uint32>> s_whiteKitByInvType;
    // Greys for the earliest levels. A brand new character in plain white kit
    // is already better equipped than the world it is walking into; grey is
    // the honest floor for the first few levels, and white becomes something
    // the player reaches rather than starts with.
    std::unordered_map<uint32, std::vector<uint32>> s_greyKitByInvType;

    // Duplicate id -> the real item it was copied from.
    //
    // Every duplicate reads artifact quality now, so it is plainly a loaner
    // on the character sheet and not mistaken for earned gear. That costs us
    // the one signal that separated the grey tier from the white one: the two
    // are interleaved across the whole id range, so no range check can stand
    // in for it. The SOURCE item still carries its own quality, which is what
    // this map is for - without it every character below GreyUntilLevel would
    // be quietly promoted from grey kit to white.
    std::unordered_map<uint32, uint32> s_fieldKitSourceItem;

    // Placeholder and developer scaffolding wearing an item's clothes. These
    // sit in item_template at quality white, item level 1 and required level
    // 0, which is exactly the shape of a real starter item - so a level 1 bot
    // kitted out from the template store ends up in "CRobinson Plate Shoulders"
    // and a "[PH]" cap. Anything the world cannot actually hand out is not
    // field kit.
    bool LooksLikeScaffolding(std::string const& rawName)
    {
        // Lowercased once, so the markers need not enumerate every casing a
        // designer happened to use. The live data carries "(Test)", "(test)"
        // and "(TEST)" on sibling items.
        std::string name = rawName;
        std::transform(name.begin(), name.end(), name.begin(),
            [](unsigned char c) { return char(std::tolower(c)); });

        static constexpr std::array<char const*, 7> markers = { {
            "[ph]", "crobinson", "monster ", "old ", "deprecated", "unused", "placeholder"
        } };
        for (char const* marker : markers)
            if (name.find(marker) != std::string::npos)
                return true;

        // "test" as a WORD, however it happens to be punctuated - "Test ",
        // "(Test)", "[TEST]", "- test". The old list matched "Test " with a
        // trailing space, so "Pirates Patch (Test)" sailed straight through it
        // and ended up on a bot's head. Requiring a boundary on both sides
        // keeps real words like "Testament" out.
        for (size_t at = name.find("test"); at != std::string::npos; at = name.find("test", at + 4))
        {
            bool const beforeOk = at == 0 || !std::isalpha(static_cast<unsigned char>(name[at - 1]));
            size_t const after = at + 4;
            bool const afterOk = after >= name.size() || !std::isalpha(static_cast<unsigned char>(name[after]));
            if (beforeOk && afterOk)
                return true;
        }

        return false;
    }

    // Item ids the world can actually produce: sold, dropped, or handed to a
    // new character. Built once alongside the kit cache.
    std::unordered_set<uint32> s_obtainableItems;

    // Item ids run in release order, so the realm's level cap tells us where
    // its content stops: classic ends around 24000, Burning Crusade around
    // 35000.
    uint32 s_kitItemIdCeiling = 0xFFFFFFFF;

    void ComputeKitItemIdCeiling()
    {
        uint32 const maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
        if (maxLevel <= 60)
            s_kitItemIdCeiling = 24000;
        else if (maxLevel <= 70)
            s_kitItemIdCeiling = 35000;
        else
            s_kitItemIdCeiling = 0xFFFFFFFF;
    }

    void LoadObtainableItemsOnce()
    {
        char const* sources[] = {
            "SELECT DISTINCT item FROM npc_vendor",
            "SELECT DISTINCT Item FROM creature_loot_template",
            "SELECT DISTINCT Item FROM gameobject_loot_template",
            "SELECT DISTINCT Item FROM reference_loot_template",
            "SELECT DISTINCT Item FROM item_loot_template",
            "SELECT DISTINCT itemid FROM playercreateinfo_item",
        };

        for (char const* sql : sources)
        {
            QueryResult result = WorldDatabase.Query(sql);
            if (!result)
                continue;
            do
            {
                s_obtainableItems.insert((*result)[0].GetUInt32());
            } while (result->NextRow());
        }

        TC_LOG_INFO("playerbots.hardcore", "White field kit: {} item ids are obtainable in the world.",
            uint32(s_obtainableItems.size()));
    }

    // The duplicate -> source pairing the field-kit migration recorded.
    //
    // Fails OPEN: with no table, or a row whose source has gone, the
    // duplicate is judged on its own quality as before. That is the old
    // behaviour rather than an outage - a realm that never ran the migration
    // has no duplicates to classify in the first place.
    void LoadFieldKitSourcesOnce()
    {
        QueryResult result = WorldDatabase.Query(
            "SELECT kit_entry, source_entry FROM zz_fieldkit_map");
        if (!result)
        {
            TC_LOG_INFO("playerbots.hardcore", "Field kit: no zz_fieldkit_map; duplicates will be judged on their own quality.");
            return;
        }

        do
        {
            s_fieldKitSourceItem[(*result)[0].GetUInt32()] = (*result)[1].GetUInt32();
        } while (result->NextRow());

        TC_LOG_INFO("playerbots.hardcore", "Field kit: {} duplicates mapped back to their source item.",
            uint32(s_fieldKitSourceItem.size()));
    }

    // The quality that decides which tier a kit piece belongs to. Read
    // through to the original item, because the duplicate itself deliberately
    // reads artifact quality and no longer says anything about its tier.
    uint32 KitTierQuality(ItemTemplate const& proto)
    {
        auto itr = s_fieldKitSourceItem.find(proto.ItemId);
        if (itr != s_fieldKitSourceItem.end())
            if (ItemTemplate const* source = sObjectMgr->GetItemTemplate(itr->second))
                return source->Quality;

        return proto.Quality;
    }

    void BuildWhiteKitCacheOnce();

    // Built once, then read-only.
    void BuildWhiteKitCacheOnce()
    {
        std::lock_guard<std::mutex> guard(s_whiteKitLock);
        if (s_whiteKitBuilt)
            return;
        s_whiteKitBuilt = true;

        ComputeKitItemIdCeiling();
        LoadObtainableItemsOnce();
        LoadFieldKitSourcesOnce();

        // Prefer the non-sellable duplicates. They were filtered by exactly the
        // rules below at the moment they were created, so nothing here has to
        // judge them again - taking them wholesale is both correct and cheaper.
        for (auto const& itemPair : sObjectMgr->GetItemTemplateStore())
        {
            ItemTemplate const& proto = itemPair.second;
            if (!IsFieldKitDuplicate(proto.ItemId))
                continue;
            if (KitTierQuality(proto) == ITEM_QUALITY_POOR)
                s_greyKitByInvType[proto.InventoryType].push_back(proto.ItemId);
            else
                s_whiteKitByInvType[proto.InventoryType].push_back(proto.ItemId);
        }

        // Fall back to the real items when the duplicates are absent, so a realm
        // that has not run the migration still gets a field kit rather than none.
        bool const haveDuplicates = !s_whiteKitByInvType.empty() || !s_greyKitByInvType.empty();
        if (haveDuplicates)
            TC_LOG_INFO("scripts", "BarracksHardcore: field kit is using the non-sellable duplicates.");
        else
        {
            for (auto const& itemPair : sObjectMgr->GetItemTemplateStore())
            {
                ItemTemplate const& proto = itemPair.second;
                if (proto.Quality != ITEM_QUALITY_NORMAL && proto.Quality != ITEM_QUALITY_POOR)
                    continue;

                // Never hand out scaffolding, and never anything the world has no
                // way of producing on its own.
                if (LooksLikeScaffolding(proto.Name1))
                    continue;
                if (!s_obtainableItems.empty() && !s_obtainableItems.count(proto.ItemId))
                    continue;
                // Nothing from an expansion this realm does not run. Item ids are
                // laid down in release order, so the realm's level cap picks the
                // ceiling: a level 60 realm has no business issuing a Totem of the
                // Earthen Ring, which is perfectly legal data and pure anachronism
                // in a classic world.
                if (proto.ItemId > s_kitItemIdCeiling)
                    continue;
                if (proto.Class != ITEM_CLASS_ARMOR && proto.Class != ITEM_CLASS_WEAPON)
                    continue;
                if (proto.InventoryType == INVTYPE_NON_EQUIP)
                    continue;
                // Plain field gear only: nothing gated, zone-locked or bound.
                if (proto.RequiredLevel > 60 || proto.ItemLevel > 70)
                    continue;
                if (proto.RequiredSkill || proto.RequiredSpell || proto.RequiredReputationFaction ||
                    proto.RequiredHonorRank || proto.Area || proto.Map)
                    continue;
                if (proto.Bonding == BIND_QUEST_ITEM)
                    continue;
                // Nothing that expires: holiday masks and their kin carry a
                // duration and would rot off the wearer days later.
                if (proto.Duration)
                    continue;

                if (proto.Quality == ITEM_QUALITY_POOR)
                    s_greyKitByInvType[proto.InventoryType].push_back(proto.ItemId);
                else
                    s_whiteKitByInvType[proto.InventoryType].push_back(proto.ItemId);
            }
        }

        // Highest required level first, so a search can stop at its first
        // usable hit instead of walking thousands of items per slot for
        // every one of a few hundred logins.
        uint32 total = 0;
        uint32 greys = 0;
        for (auto* cache : { &s_whiteKitByInvType, &s_greyKitByInvType })
        {
            for (auto& kitPair : *cache)
            {
                std::sort(kitPair.second.begin(), kitPair.second.end(), [](uint32 left, uint32 right)
                {
                    ItemTemplate const* leftProto = sObjectMgr->GetItemTemplate(left);
                    ItemTemplate const* rightProto = sObjectMgr->GetItemTemplate(right);
                    if (leftProto->RequiredLevel != rightProto->RequiredLevel)
                        return leftProto->RequiredLevel > rightProto->RequiredLevel;
                    return leftProto->ItemLevel > rightProto->ItemLevel;
                });
                if (cache == &s_greyKitByInvType)
                    greys += uint32(kitPair.second.size());
                else
                    total += uint32(kitPair.second.size());
            }
        }
        TC_LOG_INFO("scripts", "BarracksHardcore: field kit cache built ({} white, {} grey items).", total, greys);
    }

    // Whether the world can produce this item at all - sold by a vendor,
    // dropped by something, or handed to a new character. Exported so the
    // playerbot manager can strip gear the world has no way of granting
    // without keeping a second copy of the same set.
    //
    // Fails OPEN: if the set has not been built yet, everything is considered
    // obtainable. The alternative is a pass that destroys the fleet's gear
    // because a query had not run.
    bool IsObtainableInWorld(uint32 itemId)
    {
        // A field-kit duplicate is legitimate by construction: it is a copy of an
        // item that IS obtainable. Judging the copy against the loot tables, which
        // will never mention it, would have the playerbot manager strip the kit
        // straight back off as scaffolding.
        if (IsFieldKitDuplicate(itemId))
            return true;

        BuildWhiteKitCacheOnce();
        return s_obtainableItems.empty() || s_obtainableItems.count(itemId) != 0;
    }

    // Classic armor proficiency: the heavy classes step up at 40.
    uint32 DesiredArmorSubclass(Player const* player)
    {
        switch (player->GetClass())
        {
        case CLASS_ROGUE:
        case CLASS_DRUID:
            return ITEM_SUBCLASS_ARMOR_LEATHER;
        case CLASS_HUNTER:
        case CLASS_SHAMAN:
            return player->GetLevel() >= 40 ? uint32(ITEM_SUBCLASS_ARMOR_MAIL) : uint32(ITEM_SUBCLASS_ARMOR_LEATHER);
        case CLASS_WARRIOR:
        case CLASS_PALADIN:
        case CLASS_DEATH_KNIGHT:
            return player->GetLevel() >= 40 ? uint32(ITEM_SUBCLASS_ARMOR_PLATE) : uint32(ITEM_SUBCLASS_ARMOR_MAIL);
        default:
            return ITEM_SUBCLASS_ARMOR_CLOTH;
        }
    }

    // The ammo this character actually shoots, as an ITEM_SUBCLASS_ARROW /
    // ITEM_SUBCLASS_BULLET value, or 0 when they have none.
    //
    // The equipped ammo field first, then the bags: a hunter who has arrows but
    // has not set them as current ammo still plainly shoots arrows, and issuing
    // them a gun on that technicality is the bug this exists to stop.
    uint32 CurrentAmmoSubclass(Player const* player)
    {
        if (uint32 const ammoId = player->GetUInt32Value(PLAYER_AMMO_ID))
            if (ItemTemplate const* ammo = sObjectMgr->GetItemTemplate(ammoId))
                if (ammo->Class == ITEM_CLASS_PROJECTILE)
                    return ammo->SubClass;

        auto fromItem = [](Item const* item) -> uint32
        {
            ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
            return proto && proto->Class == ITEM_CLASS_PROJECTILE ? proto->SubClass : 0u;
        };

        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (uint32 const found = fromItem(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)))
                return found;

        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = const_cast<Player*>(player)->GetBagByPos(bagSlot))
                for (uint32 bagIndex = 0; bagIndex < bag->GetBagSize(); ++bagIndex)
                    if (uint32 const found = fromItem(bag->GetItemByPos(uint8(bagIndex))))
                        return found;

        return 0;
    }

    // Whether a ranged weapon suits the ammo the character is carrying.
    // Anything that is not ammo-fed - thrown, wands, relics - is unaffected.
    bool RangedWeaponSuitsAmmo(ItemTemplate const* proto, uint32 ammoSubclass)
    {
        if (!ammoSubclass || proto->Class != ITEM_CLASS_WEAPON)
            return true;

        switch (proto->SubClass)
        {
        case ITEM_SUBCLASS_WEAPON_BOW:
        case ITEM_SUBCLASS_WEAPON_CROSSBOW:
            return ammoSubclass == ITEM_SUBCLASS_ARROW;
        case ITEM_SUBCLASS_WEAPON_GUN:
            return ammoSubclass == ITEM_SUBCLASS_BULLET;
        default:
            return true;
        }
    }

    // What the character was fighting with when it died.
    //
    // The kit ranks the pool by required level and then item level, which says
    // nothing about SHAPE - so a warrior who died holding a two-handed axe was
    // just as likely to be handed a sword and board, and an axe user spent the
    // rest of its life re-learning a weapon skill it had no reason to change.
    // Recorded on the death path and consumed by the next kit issue, so the
    // replacement comes back the same shape it went out.
    //
    // In memory on purpose: death and the kit that follows it are seconds apart,
    // and if a restart lands between them the miss is harmless - no record means
    // the old level/item-level ranking, which is exactly the barehanded case the
    // owner asked to fall through to anyway.
    struct DiedHoldingWeapon
    {
        uint32 mainSubClass = 0;
        uint32 mainInvType = 0;
        bool   hadWeapon = false;

        // The off-hand, recorded for its own sake and not as a detail of the main
        // one. A character that died with a weapon in EACH hand is a dual-wielder,
        // and that fact changes what the main hand may be handed back - see the
        // two-hander rule in the kit.
        uint32 offSubClass = 0;
        uint32 offInvType = 0;
        bool   hadOffHandWeapon = false;
    };

    std::mutex s_diedHoldingLock;
    std::unordered_map<uint64, DiedHoldingWeapon> s_diedHoldingByGuid;

    void RememberWeaponShapeAtDeath(Player const* player)
    {
        if (!player)
            return;

        DiedHoldingWeapon shape;
        auto const remember = [player](uint8 slot, uint32& subClass, uint32& invType, bool& held)
        {
            Item const* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                return;

            ItemTemplate const* proto = item->GetTemplate();
            // ITEM_CLASS_WEAPON is what decides, which is the point of asking it
            // of the off-hand too: a shield or a held-in-off-hand trinket is
            // armour, and holding one does not make this a dual-wielder.
            if (!proto || proto->Class != ITEM_CLASS_WEAPON)
                return;

            subClass = proto->SubClass;
            invType = proto->InventoryType;
            held = true;
        };

        remember(EQUIPMENT_SLOT_MAINHAND, shape.mainSubClass, shape.mainInvType, shape.hadWeapon);
        remember(EQUIPMENT_SLOT_OFFHAND, shape.offSubClass, shape.offInvType, shape.hadOffHandWeapon);

        std::lock_guard<std::mutex> guard(s_diedHoldingLock);
        s_diedHoldingByGuid[player->GetGUID().GetRawValue()] = shape;
    }

    // Consumed, not merely read: the shape belongs to ONE death. Leaving it
    // behind would pin a character to whatever it happened to die with once,
    // long after it had chosen something else.
    DiedHoldingWeapon TakeWeaponShapeAtDeath(Player const* player)
    {
        if (!player)
            return {};

        std::lock_guard<std::mutex> guard(s_diedHoldingLock);
        auto itr = s_diedHoldingByGuid.find(player->GetGUID().GetRawValue());
        if (itr == s_diedHoldingByGuid.end())
            return {};

        DiedHoldingWeapon const shape = itr->second;
        s_diedHoldingByGuid.erase(itr);
        return shape;
    }

    std::vector<uint32> InventoryTypesForSlot(uint8 slot, Player const* player)
    {
        switch (slot)
        {
        case EQUIPMENT_SLOT_HEAD:      return { INVTYPE_HEAD };
        case EQUIPMENT_SLOT_SHOULDERS: return { INVTYPE_SHOULDERS };
        case EQUIPMENT_SLOT_CHEST:     return { INVTYPE_CHEST, INVTYPE_ROBE };
        case EQUIPMENT_SLOT_WAIST:     return { INVTYPE_WAIST };
        case EQUIPMENT_SLOT_LEGS:      return { INVTYPE_LEGS };
        case EQUIPMENT_SLOT_FEET:      return { INVTYPE_FEET };
        case EQUIPMENT_SLOT_WRISTS:    return { INVTYPE_WRISTS };
        case EQUIPMENT_SLOT_HANDS:     return { INVTYPE_HANDS };
        case EQUIPMENT_SLOT_BACK:      return { INVTYPE_CLOAK };
        case EQUIPMENT_SLOT_MAINHAND:  return { INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND, INVTYPE_2HWEAPON };
        case EQUIPMENT_SLOT_OFFHAND:
        {
            // Dedicated off-hand weapons barely exist: the pool holds three of
            // them against forty-six ordinary one-handers, which is why a rogue
            // or hunter with Dual Wield came away with an empty off-hand almost
            // every time. A dual-wielder can hold INVTYPE_WEAPON in either
            // hand, so offer those too.
            //
            // INVTYPE_WEAPONMAINHAND stays out deliberately - it cannot go in an
            // off-hand at all, and offering it would just fail CanEquipNewItem
            // after the scan had already stopped on it.
            // A spec that fights with two weapons is never handed a shield.
            //
            // The gear scorer refuses one for these specs, but the kit does not go
            // through the scorer - it fills an EMPTY slot straight from the white
            // and grey pools, and those pools hold fifty-three shields. So the kit
            // was quietly re-arming the exact fault the scorer had just fixed:
            // measured live, eight of the seventeen shields on the fleet's fury
            // warriors were kit issue.
            //
            // Proficiency cannot decide this. Every warrior can hold a shield and
            // every warrior past twenty can dual wield, so only the spec separates
            // fury from protection - which is why this asks the playerbot side
            // rather than CanDualWield.
            if (playerbot::SpecPrefersDualWield(player))
                return { INVTYPE_WEAPONOFFHAND, INVTYPE_WEAPON };

            std::vector<uint32> types = { INVTYPE_SHIELD, INVTYPE_WEAPONOFFHAND };

            // A held off-hand - a tome, an orb, a rose - only does anything for a
            // class that casts. On a warrior, rogue or hunter it has no swing and
            // nothing to cast with, and once worn it keeps the kit from ever
            // putting a weapon in that hand, because the kit leaves a filled slot
            // alone. Those three are never handed one; the playerbot side takes
            // one off them too.
            bool const heldItemUser = !player || (player->GetClass() != CLASS_WARRIOR &&
                player->GetClass() != CLASS_ROGUE && player->GetClass() != CLASS_HUNTER);
            if (heldItemUser)
                types.push_back(INVTYPE_HOLDABLE);

            // Rogues and hunters get the one-hander offered unconditionally.
            //
            // CanDualWield is false until the skill is trained - level 10 for a
            // rogue, 20 for a hunter - so gating on it meant exactly the classes
            // that dual wield for a living spent their early levels with a dead
            // off-hand, and the kit had no way to fill it. It is not the right
            // authority here either: CanEquipNewItem further down is, and it
            // refuses the piece harmlessly if the skill really is missing, so
            // offering the type costs a rejected candidate at worst.
            bool const dualWieldClass = player &&
                (player->GetClass() == CLASS_ROGUE || player->GetClass() == CLASS_HUNTER);
            if (dualWieldClass || (player && player->CanDualWield()))
                types.push_back(INVTYPE_WEAPON);
            return types;
        }
                                   // A hunter without a bow is not a hunter; casters get their wand
                                   // and the hybrids their relic out of the same slot.
        case EQUIPMENT_SLOT_RANGED:    return { INVTYPE_RANGED, INVTYPE_RANGEDRIGHT, INVTYPE_THROWN, INVTYPE_RELIC };
        default:                       return {};
        }
    }

    // Kit gear belongs in a slot or nowhere. It is issued straight into an
    // empty slot, a replaced piece is destroyed rather than bagged, and a
    // duplicate sells for nothing - so a copy sitting in a bag is either debris
    // from the spell where the kit was briefly lootable out of a death chest,
    // or a piece somebody moved out of a slot to dodge destroy-on-replace.
    // Either way it is swept.
    //
    // Positions are collected before anything is destroyed. DestroyItem shifts
    // what is in a slot, so deciding and acting in a single pass over live
    // containers is how items get missed.
    void DestroyLooseFieldKit(Player* player)
    {
        std::vector<std::pair<uint8, uint8>> loose;

        auto consider = [&loose](Item* item, uint8 bag, uint8 slot)
        {
            ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
            if (proto && IsFieldKitDuplicate(proto->ItemId))
                loose.push_back({ bag, slot });
        };

        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            consider(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot), INVENTORY_SLOT_BAG_0, slot);

        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = player->GetBagByPos(bagSlot))
                for (uint32 bagIndex = 0; bagIndex < bag->GetBagSize(); ++bagIndex)
                    consider(bag->GetItemByPos(uint8(bagIndex)), bagSlot, uint8(bagIndex));

        for (auto const& [bag, slot] : loose)
            player->DestroyItem(bag, slot, true);

        if (!loose.empty())
            TC_LOG_INFO("playerbots.hardcore", "Swept {} loose field kit pieces from {}'s bags.",
                uint32(loose.size()), player->GetName());
    }

    // Bot position desync watch.
    //
    // m_movementInfo.pos is what player-style packets tell observers; the unit's
    // own position is where the server actually has it. For a socketless bot
    // those are kept in step on every authoritative relocation, so a large gap
    // means something moved the bot without refreshing what observers are told -
    // which is exactly what a client draws as a bot standing somewhere it is not.
    //
    // Silent until it happens, and rate limited per bot: the point is to catch a
    // sporadic fault during ordinary play, not to add noise while it behaves.
    // thread_local for the same reason as the kit sweep above: this is on the
    // per-player tick, and a lock there would cost far more than the check.
    thread_local std::unordered_map<uint64, uint32> s_nextDivergenceCheckMs;
    thread_local std::unordered_map<uint64, uint32> s_nextDivergenceReportMs;
    constexpr uint32 DIVERGENCE_CHECK_INTERVAL_MS = 2000;
    constexpr uint32 DIVERGENCE_REPORT_INTERVAL_MS = 30000;

    void WatchMovementDivergence(Player* player)
    {
        if (!s_enabled || s_movementDivergenceYards <= 0.0f || !player || !IsPlayerbot(player))
            return;

        uint64 const rawGuid = player->GetGUID().GetRawValue();
        uint32 const nowMs = GameTime::GetGameTimeMS();
        uint32& nextCheckMs = s_nextDivergenceCheckMs[rawGuid];
        if (nextCheckMs && nowMs < nextCheckMs)
            return;
        nextCheckMs = nowMs + DIVERGENCE_CHECK_INTERVAL_MS;

        Position const& told = player->m_movementInfo.pos;
        float const drift = player->GetExactDist(told.GetPositionX(), told.GetPositionY(), told.GetPositionZ());
        if (drift < s_movementDivergenceYards)
            return;

        uint32& nextReportMs = s_nextDivergenceReportMs[rawGuid];
        if (nextReportMs && nowMs < nextReportMs)
            return;
        nextReportMs = nowMs + DIVERGENCE_REPORT_INTERVAL_MS;

        MotionMaster* motion = player->GetMotionMaster();
        TC_LOG_ERROR("playerbots.hardcore",
            "BOT DESYNC: {} (class {}) drifted {:.1f}y - server ({:.1f}, {:.1f}, {:.1f}) vs told "
            "({:.1f}, {:.1f}, {:.1f}). moving={} generator={} combat={} casting={} "
            "speed={:.2f} rooted={} zone={} map={}",
            player->GetName(), uint32(player->GetClass()), drift,
            player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
            told.GetPositionX(), told.GetPositionY(), told.GetPositionZ(),
            player->isMoving() ? "yes" : "no",
            motion ? uint32(motion->GetCurrentMovementGeneratorType()) : 999u,
            player->IsInCombat() ? "yes" : "no",
            player->HasUnitState(UNIT_STATE_CASTING) ? "yes" : "no",
            player->GetSpeed(MOVE_RUN),
            player->HasUnitState(UNIT_STATE_ROOT) ? "yes" : "no",
            player->GetZoneId(), player->GetMapId());
    }

    // Kit gear belongs in a slot or nowhere, so a copy that turns up in a bag
    // is swept whatever put it there. Throttled: the scan walks the backpack
    // and every bag, which is far too much to repeat on every tick of every
    // bot.
    void SweepLooseFieldKitThrottled(Player* player)
    {
        if (!s_enabled || !player || Tournament::IsTournamentCharacter(player))
            return;

        uint64 const rawGuid = player->GetGUID().GetRawValue();
        uint32 const nowMs = GameTime::GetGameTimeMS();
        uint32& nextSweepMs = s_nextKitSweepMs[rawGuid];
        if (nextSweepMs && nowMs < nextSweepMs)
            return;
        nextSweepMs = nowMs + KIT_SWEEP_INTERVAL_MS;

        DestroyLooseFieldKit(player);
    }

    // Whether this character is ALLOWED to wear the kit at all.
    //
    // Two challenge modes refuse anything above common quality outright, and
    // the kit reads artifact - so for a player running either of them every kit
    // piece is rejected by their own rules. Burning their white gear would
    // leave them permanently unable to equip ANYTHING, which is not a hardcore
    // rule, it is a bricked character. One person on the realm is running Iron
    // Man today; that is one too many to find out the hard way.
    //
    // The refusal itself lives in ChallengeModes' OnPlayerCanEquipItem hook,
    // which needs a real Item to ask, so it cannot be probed from here. The
    // settings are asked directly instead.
    bool KitMayDress(Player const* player)
    {
        return player && !sChallengeModes->IsEnabledForPlayer(SETTING_IRON_MAN, player) &&
            !sChallengeModes->IsEnabledForPlayer(SETTING_ITEM_QUALITY_LEVEL, player);
    }

    // Everything WORN in a slot the kit dresses that is neither issued kit nor
    // worth putting in a chest.
    //
    // The kit is the floor, and it is now the ONLY floor. White and grey gear
    // used to survive a death on the grounds that it kept the victim able to
    // swing back - but the kit already does that, and letting earned white gear
    // stay produced two lasting problems. A slot the player filled with a white
    // drop was never revisited, because the kit only ever fills an EMPTY slot,
    // so a level 50 character could still be wearing the white bracers they
    // picked up at 12. And the result read as neither one thing nor the other:
    // half issued red, half scavenged white, with no way to tell at a glance
    // which half a death would take.
    //
    // Burned rather than dropped. A corpse's white gear is not a prize, and a
    // chest full of it would bury the one green piece that is.
    //
    // ONLY kKitSlots, which is the whole point: destroy nothing the kit cannot
    // put back. The death rule's own loop walks all nineteen worn slots because
    // green and better go to a chest and are meant to be lost - but neck,
    // rings, trinkets, shirt and tabard have no kit piece behind them, so
    // burning a white one there would empty the slot for good.
    //
    // Positions are collected before anything is destroyed, matching
    // DestroyLooseFieldKit. Equipment slots are fixed and do not shift the way
    // a bag's do, but DestroyItem fans out into the set-bonus evaluators, and
    // those read the very slots being walked.
    uint32 BurnWornFloorGear(Player* player)
    {
        if (!s_enabled || !player || !KitMayDress(player) || Tournament::IsTournamentCharacter(player))
            return 0;

        std::vector<uint8> burning;
        for (uint8 slot : kKitSlots)
        {
            Item const* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
            if (!proto)
                continue;
            // The kit's own duplicates are asked about directly rather than by
            // colour: they read artifact quality, so a quality test alone would
            // put the floor itself on the fire.
            if (IsFieldKitDuplicate(proto->ItemId) || proto->Quality >= ITEM_QUALITY_UNCOMMON)
                continue;
            burning.push_back(slot);
        }

        for (uint8 slot : burning)
            player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);

        return uint32(burning.size());
    }

    // Fills every empty kit slot with the best plain white piece the wearer's
    // level and proficiency allow. Runs on resurrection (dead players cannot
    // equip anything) and at login, so nobody stays bare.
    //
    // `rules` is the character whose standing decides the kit - the playerbot
    // level offset, the tournament exemption, a challenge mode's refusal. That
    // is the wearer itself for everybody except a transient copy, which is
    // judged by the character it copies.
    void IssueFieldKitAs(Player* player, Player const* rules)
    {
        // Tournament characters lose no gear, so there is nothing to replace -
        // and a white kit is no part of their loadout.
        if (!s_enabled || !player || !rules || !player->IsAlive() || player->IsGameMaster() ||
            Tournament::IsTournamentCharacter(rules))
            return;

        // A person the kit may not dress refuses every piece through the
        // ChallengeModes equip hook. A copy has no challenge settings of its
        // own for that hook to find, so the source is asked here - an Iron Man's
        // mirror stays as bare as the Iron Man.
        if (!KitMayDress(rules))
            return;

        // Nothing can be equipped mid-cast, stunned or charmed (CanEquipItem
        // refuses all three), and the stale-piece pass below destroys BEFORE it
        // re-issues - so running now would only take gear away. None of the
        // usual callers (login, resurrection, the quartermaster) happen in that
        // state; the playerbot off-hand shed can, and it waits for the next pass.
        if (player->IsNonMeleeSpellCast(false) || player->HasUnitState(UNIT_STATE_STUNNED) || player->IsCharmed())
            return;

        BuildWhiteKitCacheOnce();
        DestroyLooseFieldKit(player);

        uint32 const wantedArmorSubclass = DesiredArmorSubclass(player);
        uint8 const level = player->GetLevel();

        // The level the ITEM SEARCH runs at, deliberately below the wearer's.
        // Floored at 1 rather than 0 so the bottom of the game still finds the
        // level-1 pieces instead of coming up empty and leaving a slot bare.
        uint32 const levelOffset = IsPlayerbot(rules) || playerbot::PveManager::IsPvpOnlyBot(rules)
            ? s_kitBotLevelOffset : s_kitLevelOffset;
        uint8 const kitLevel = uint8(std::max(1, int32(level) - int32(levelOffset)));

        // Read once: it cannot change while the kit is being handed out, and
        // the bag scan behind it is not worth repeating per candidate.
        uint32 const ammoSubclass = CurrentAmmoSubclass(player);

        // And what this character was holding when it died, consumed here so a
        // single death cannot pin its weapon choice forever.
        DiedHoldingWeapon const diedHolding = TakeWeaponShapeAtDeath(player);

        // What it is holding RIGHT NOW, read before the stale pass below starts
        // retiring pieces.
        //
        // The died-holding record only exists after a death. A LEVEL-UP re-issue
        // has none - the kit simply retires what has fallen behind and searches
        // again - and with no shape to prefer that search ranks one-handers and
        // two-handers together by required level, where a staff or a polearm wins.
        // That is how Baku logged out holding an axe and a sword, levelled, and
        // logged back in holding a staff: the two-hander took the main hand,
        // shoved the sword into the bags, and the loose-kit sweep on the same pass
        // destroyed it. The shape a character is wearing is as good an answer as
        // the shape it died in, and it is the only one a level-up has.
        uint32 wornMainSubClass = 0;
        bool wornMainIsWeapon = false;
        bool wornMainTwoHanded = false;
        bool wornOffHandWeapon = false;
        if (Item const* mainHand = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            if (ItemTemplate const* mainProto = mainHand->GetTemplate();
                mainProto && mainProto->Class == ITEM_CLASS_WEAPON)
            {
                wornMainIsWeapon = true;
                wornMainSubClass = mainProto->SubClass;
                wornMainTwoHanded = mainProto->InventoryType == INVTYPE_2HWEAPON;
            }
        if (Item const* offHand = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
            if (ItemTemplate const* offProto = offHand->GetTemplate();
                offProto && offProto->Class == ITEM_CLASS_WEAPON)
                wornOffHandWeapon = true;

        // The weapon types the spec fights with, from the playerbot side so the
        // kit and the gear scorer apply one rule: a rogue's talent tree, asked of
        // the character whose rules these are (a copy is judged by its source).
        // Empty for everyone else - any type will do.
        //
        // Without it the shape the hand last held was the whole answer, and a
        // rogue starts life holding a dagger: it got a dagger back at every
        // death and every level-up for the rest of its life. Measured live
        // 2026-10-28, all 46 off hands and 30 of 46 main hands on the fleet's
        // world rogues were kit daggers - Combat and Subtlety rogues included.
        //
        // Bots only. A person chose the weapon they died holding, whatever their
        // talents say, and the kit's faithfulness to that choice is for them.
        std::vector<uint32> const specWeaponTypes = IsPlayerbot(rules)
            ? playerbot::SpecWeaponSubclasses(rules) : std::vector<uint32>();
        auto const fitsSpec = [&specWeaponTypes](uint32 subClass)
        {
            return specWeaponTypes.empty() ||
                std::find(specWeaponTypes.begin(), specWeaponTypes.end(), subClass) != specWeaponTypes.end();
        };

        // And the SHAPE the spec fights with: Arms, Retribution and Enhancement
        // swing one two-hander. The search below otherwise ranks one-handers and
        // two-handers together by required level, and the off-hand pass after it
        // fills the hand a one-hander leaves free with a shield - so a ret
        // paladin that died came back in sword and board, and the gear scorer
        // then refused every two-hander in its bags because a shield was on.
        // Measured live 2026-10-29: the ret paladins and enhancement shamans in
        // sword and board were holding kit maces and hammers. Bots only, for the
        // reason specWeaponTypes is.
        bool const specWantsTwoHander = IsPlayerbot(rules) && playerbot::SpecPrefersTwoHandedMainhand(rules);

        uint32 granted = 0;

        for (uint8 slot : kKitSlots)
        {
            bool const handSlot = slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND;

            // A kit weapon of a type the spec does not fight with - a dagger in a
            // Subtlety rogue's hand. It is replaced like a stale piece, but only
            // by a weapon of the right type, so it stays on until the search
            // below finds one: a level the pool has nothing right for costs the
            // character nothing, and the kit does not reissue the same dagger on
            // every pass.
            Item* wrongTypeWeapon = nullptr;

            if (Item* worn = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            {
                // A kit piece that outclasses the level the kit now dresses
                // for is retired here rather than left on. Otherwise lowering
                // the offset would only ever reach an EMPTY slot, so anyone
                // already wearing a full kit would keep the old set for good.
                //
                // Strictly limited to the kit's own duplicates. Gear the
                // player actually earned is never touched, however far above
                // the kit level it sits - that gear is the entire point.
                // Retired in BOTH directions. Only checking for a piece that was
                // too good left the opposite case running forever: a bot reborn at
                // the bottom of its band is kitted for that level and then climbs
                // thirty levels still wearing it, because the kit otherwise only
                // fills an EMPTY slot. Measured on the fleet, worn kit averaged
                // 18 levels behind its wearer and reached 41.
                //
                // The tolerance stops a piece being rebought every level: within a
                // few levels the pool rarely holds anything different anyway.
                ItemTemplate const* wornProto = worn->GetTemplate();
                if (!wornProto || !IsFieldKitDuplicate(wornProto->ItemId))
                    continue;

                bool const tooGood = wornProto->RequiredLevel > kitLevel;
                bool const fallenBehind = int32(kitLevel) - int32(wornProto->RequiredLevel) >
                    int32(s_kitStaleLevels);
                // A kit one-hander in a two-hander spec's main hand is the wrong
                // shape the same way: replaced by a kit two-hander once the
                // search finds one, and left on until it does.
                bool const wrongType = handSlot && wornProto->Class == ITEM_CLASS_WEAPON &&
                    (!fitsSpec(wornProto->SubClass) ||
                     (slot == EQUIPMENT_SLOT_MAINHAND && specWantsTwoHander &&
                      wornProto->InventoryType != INVTYPE_2HWEAPON));
                if (!tooGood && !fallenBehind && !wrongType)
                    continue;

                // Retire only what could be taken off right now. The replacement
                // goes on through CanEquipNewItem, which refuses armour in combat,
                // in a running arena and in any ordinary battleground (only
                // weapons and trinkets change there - IsBattlegroundEquipChange-
                // Allowed in Player.cpp) - and DestroyItem asks none of that. So a
                // resurrection in Warsong Gulch burned a stale cloak off a person
                // and could not put one back, and a battleground copy stood at its
                // start with no chest and no bracers. A stale piece is still gear:
                // it waits for the next pass outside.
                if (player->CanUnequipItem(uint16(INVENTORY_SLOT_BAG_0) << 8 | slot, false) != EQUIP_ERR_OK)
                    continue;

                if (tooGood || fallenBehind)
                    player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
                else
                    wrongTypeWeapon = worn;   // comes off once its replacement is found
            }

            uint32 bestItemId = 0;
            uint32 bestRequiredLevel = 0;
            uint32 bestItemLevel = 0;

            // Hand back the shape it died with, if the pool has one.
            //
            // Only for the hand that actually held it, and only when this death
            // took a weapon: a character that fell over barehanded has nothing
            // to be faithful to and drops straight through to the ordinary
            // search, which is what the owner asked for.
            //
            // Two passes rather than a tie-break, because the scan below stops
            // at the FIRST usable entry (the tier lists are sorted by required
            // level descending, so the first hit is already the best that tier
            // can offer). There is no "best on type" to rank towards - the only
            // way to prefer a shape is to look for that shape alone first, and
            // fall back to the unfiltered search when the pool cannot supply it.
            // ZERO IS A REAL SUBCLASS. ITEM_SUBCLASS_WEAPON_AXE is 0, so somebody
            // who died holding a one-handed axe - about as ordinary a weapon as
            // this game has - produced a preference of 0, which the pass gate read
            // as "nothing to prefer" and skipped outright. That dropped them into
            // the unfiltered search, which ranks by required level across
            // INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND and INVTYPE_2HWEAPON
            // TOGETHER - and a polearm wins that on required level. A flag says
            // whether there is a preference; the number only says what it is.
            //
            // The off-hand is asked the same question now that the shape records
            // it: a hand that held a sword gets a sword back where the pool has
            // one, exactly as the main hand always has.
            bool preferShape = false;
            uint32 preferredSubClass = 0;
            if (slot == EQUIPMENT_SLOT_MAINHAND && diedHolding.hadWeapon)
            {
                preferShape = true;
                preferredSubClass = diedHolding.mainSubClass;
            }
            else if (slot == EQUIPMENT_SLOT_OFFHAND && diedHolding.hadOffHandWeapon)
            {
                preferShape = true;
                preferredSubClass = diedHolding.offSubClass;
            }
            else if (slot == EQUIPMENT_SLOT_MAINHAND && wornMainIsWeapon)
            {
                // No death to be faithful to: be faithful to the hand instead, so
                // an axe comes back an axe across a level-up.
                preferShape = true;
                preferredSubClass = wornMainSubClass;
            }

            // ...but never to a type the spec does not fight with. A rogue that
            // died holding a dagger is no reason to hand a Subtlety rogue another
            // one. The spec's own types are searched next (pass 1), and only then
            // anything at all.
            if (preferShape && !fitsSpec(preferredSubClass))
                preferShape = false;
            bool const preferSpecTypes = handSlot && !specWeaponTypes.empty();

            // The wrong-type weapon is still in the slot while its replacement is
            // looked for, so the search asks about THIS slot with a swap, not for
            // a free one - with both hands full there is none.
            uint8 const probeSlot = wrongTypeWeapon ? slot : uint8(NULL_SLOT);
            bool const probeSwap = wrongTypeWeapon != nullptr;

            // Somebody who died with a weapon in each hand gets one hand back at a
            // time, never a two-hander that swallows both.
            //
            // CanEquipNewItem will not refuse this for us. A two-hander offered for
            // the main hand is ACCEPTED with the off-hand occupied - Player::
            // CanEquipItem simply pushes the off-hand item into the bags - and the
            // off-hand pass that follows this one in kKitSlots then comes back
            // EQUIP_ERR_CANT_EQUIP_WITH_TWOHANDED and leaves the slot empty. So a
            // hunter who fell over holding an axe and a sword stood back up holding
            // a polearm and nothing else.
            // ...and the same for a character that is dual wielding RIGHT NOW,
            // which is the level-up case: the off hand it is about to swallow is
            // not empty, and everything the comment above describes happens just
            // the same when nobody died to record it.
            //
            // Except for a spec that swings a two-hander, for whom one big weapon
            // and an empty off hand is exactly the answer (an arms warrior that
            // was dual wielding off-spec, say).
            bool const wantsTwoHander = slot == EQUIPMENT_SLOT_MAINHAND && specWantsTwoHander;
            bool const diedDualWielding = diedHolding.hadWeapon && diedHolding.hadOffHandWeapon;
            bool const dualWieldingNow = wornOffHandWeapon && !wornMainTwoHanded;
            bool const excludeTwoHanded = (diedDualWielding || dualWieldingNow) &&
                slot == EQUIPMENT_SLOT_MAINHAND && !wantsTwoHander;

            for (uint8 pass = 0; pass < 4 && !bestItemId; ++pass)
            {
                // Pass 0 is the shape-restricted search, pass 1 the spec's weapon
                // types, pass 2 the search this function has always done. A pass
                // with nothing to restrict to has no work and is skipped outright.
                // For a two-hander spec's main hand the first three look at
                // two-handers only, and pass 3 is pass 2 again without that - for
                // a level the pool has no two-hander at.
                bool const restrictToShape = (pass == 0) && preferShape;
                bool const restrictToSpec = (pass == 1) && preferSpecTypes;
                bool const twoHandersOnly = wantsTwoHander && pass < 3;
                if (pass == 0 && !restrictToShape)
                    continue;
                if (pass == 1 && !restrictToSpec)
                    continue;
                if (pass == 3 && !wantsTwoHander)
                    continue;
                // A wrong-type weapon is only ever replaced by a right-type one -
                // for a two-hander spec, pass 2 is still that.
                if ((pass == 2 && wrongTypeWeapon && !wantsTwoHander) || (pass == 3 && wrongTypeWeapon))
                    continue;

            for (uint32 invType : InventoryTypesForSlot(slot, player))
            {
                // Applied to BOTH passes deliberately. The preference is a
                // courtesy that the pool may not be able to honour; this is a
                // rule, and falling back is not a reason to break it.
                if (excludeTwoHanded && invType == INVTYPE_2HWEAPON)
                    continue;
                if (twoHandersOnly && invType != INVTYPE_2HWEAPON)
                    continue;

                // Greys below the threshold, whites from there on, and white
                // as the safety net underneath both.
                //
                // The fallback used to fire only when the grey cache held NO
                // list at all for this inventory type. That is a different
                // question from the one it meant to ask, and the gap is where
                // a whole character falls through: the grey pool holds nine
                // daggers and not one of them below required level 2, so a
                // brand new character asked for a weapon, was handed the grey
                // list, found nothing in it it could use, and walked out of the
                // starting zone bare-handed. Grey helms start at 25 and grey
                // shoulders at 15, so those two slots were empty for everybody
                // below level 15 as well.
                //
                // Falling through when the grey list yields nothing AT THIS
                // LEVEL is what "no grey to offer" was always meant to mean.
                std::vector<std::vector<uint32> const*> tiers;
                {
                    std::lock_guard<std::mutex> guard(s_whiteKitLock);
                    auto offer = [&tiers](std::unordered_map<uint32, std::vector<uint32>> const& cache,
                        uint32 wanted)
                    {
                        auto itr = cache.find(wanted);
                        if (itr != cache.end() && !itr->second.empty())
                            tiers.push_back(&itr->second); // immutable once built
                    };
                    if (level < s_greyKitMaxLevel)
                        offer(s_greyKitByInvType, invType);
                    offer(s_whiteKitByInvType, invType);
                }

                for (std::vector<uint32> const* ids : tiers)
                {
                    // Whether this tier had anything wearable at all. A tier that
                    // produced a candidate settles the inventory type even when
                    // that candidate lost to one from another type - only a tier
                    // with nothing to give falls through to the next.
                    bool tierOffered = false;

                    // The list is sorted by required level descending: the first
                    // usable entry is already the best this slot can offer, so
                    // the scan stops there.
                    for (uint32 itemId : *ids)
                    {
                        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
                        if (!proto || proto->RequiredLevel > kitLevel)
                            continue;

                        // A bow is no use to somebody carrying bullets. Skipping here
                        // rather than after the scan matters: the list is sorted and
                        // the loop stops on its first usable entry, so a mismatched
                        // weapon that got that far would take the slot outright.
                        if (!RangedWeaponSuitsAmmo(proto, ammoSubclass))
                            continue;

                        // Armor proficiency, decided explicitly. Cloaks are cloth
                        // for every class; shields and relics (libram, idol,
                        // totem) are their own subclasses and are gated by the
                        // proficiency check below instead.
                        if (proto->Class == ITEM_CLASS_ARMOR &&
                            proto->InventoryType != INVTYPE_CLOAK &&
                            proto->InventoryType != INVTYPE_SHIELD &&
                            proto->InventoryType != INVTYPE_RELIC &&
                            proto->SubClass != wantedArmorSubclass)
                            continue;

                        // The shape-restricted pass. Off on the second pass, so
                        // this costs nothing once the preference has had its go.
                        if (restrictToShape &&
                            (proto->Class != ITEM_CLASS_WEAPON || proto->SubClass != preferredSubClass))
                            continue;
                        if (restrictToSpec &&
                            (proto->Class != ITEM_CLASS_WEAPON || !fitsSpec(proto->SubClass)))
                            continue;

                        if (player->CanUseItem(proto) != EQUIP_ERR_OK)
                            continue;

                        // PROFICIENCY. CanUseItem(ItemTemplate const*) does NOT
                        // check it - the gate lives in the CanUseItem(Item*)
                        // overload, reached only through CanEquipItem. Without
                        // this a priest is handed the highest-level two-handed
                        // axe in the game: StoreNewItemInBestSlots quietly drops
                        // it in the bags, reports success, and the empty slot
                        // earns another copy on every single resurrection.
                        if (uint32 const itemSkill = proto->GetSkill())
                            if (!player->GetSkillValue(itemSkill))
                                continue;

                        // The authority on whether this can actually be worn.
                        uint16 equipDest = 0;
                        if (player->CanEquipNewItem(probeSlot, equipDest, itemId, probeSwap) != EQUIP_ERR_OK)
                            continue;

                        // Closest to the wearer's own level, then the better item.
                        if (proto->RequiredLevel > bestRequiredLevel ||
                            (proto->RequiredLevel == bestRequiredLevel && proto->ItemLevel > bestItemLevel))
                        {
                            bestItemId = itemId;
                            bestRequiredLevel = proto->RequiredLevel;
                            bestItemLevel = proto->ItemLevel;
                        }
                        tierOffered = true;
                        break;
                    }

                    if (tierOffered)
                        break;
                }
            }
            }   // shape-restricted pass, then the ordinary one

            // Equip or nothing: StoreNewItemInBestSlots would silently bag a
            // piece it could not wear and still report success, which leaves
            // the slot empty and earns another copy at the next death.
            if (!bestItemId)
                continue;

            // Its replacement is in hand: now the wrong-type weapon comes off, and
            // the new one goes into the slot it leaves.
            if (wrongTypeWeapon)
            {
                TC_LOG_INFO("playerbots.hardcore", "{}: field kit {} is the wrong weapon type for the spec; replacing it.",
                    rules->GetName(), wrongTypeWeapon->GetTemplate()->Name1);
                player->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
            }

            uint16 equipDest = 0;
            if (player->CanEquipNewItem(probeSlot, equipDest, bestItemId, false) != EQUIP_ERR_OK)
                continue;
            if (Item* issued = player->EquipNewItem(equipDest, bestItemId, true))
            {
                ++granted;

                // EquipItem leaves the off hand where it is. CanEquipItem only
                // checked that it COULD come off; a two-hander needs it to.
                // A kit off hand is destroyed rather than bagged (equipping=true),
                // anything earned goes to the bags.
                if (issued->GetTemplate()->InventoryType == INVTYPE_2HWEAPON)
                    player->AutoUnequipOffhandIfNeed(false, true);
            }
        }

        // A ranged weapon with nothing to fire is a stick: whoever ends up
        // holding a bow, crossbow or gun gets a basic quiver's worth loaded.
        // Thrown weapons are their own ammunition and wands need none.
        if (Item const* ranged = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
        {
            if (ItemTemplate const* rangedProto = ranged->GetTemplate())
            {
                uint32 ammoId = 0;
                if (rangedProto->SubClass == ITEM_SUBCLASS_WEAPON_BOW ||
                    rangedProto->SubClass == ITEM_SUBCLASS_WEAPON_CROSSBOW)
                    ammoId = 2512; // Rough Arrow
                else if (rangedProto->SubClass == ITEM_SUBCLASS_WEAPON_GUN)
                    ammoId = 2516; // Light Shot

                if (ammoId && !player->GetItemCount(ammoId) && !player->GetUInt32Value(PLAYER_AMMO_ID))
                {
                    ItemPosCountVec ammoDest;
                    if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, ammoDest, ammoId, 200) == EQUIP_ERR_OK)
                    {
                        player->StoreNewItem(ammoDest, ammoId, true);
                        ++granted;
                    }
                }
                if (ammoId && player->GetItemCount(ammoId) && !player->GetUInt32Value(PLAYER_AMMO_ID))
                    player->SetAmmo(ammoId);
            }
        }

        if (rules != player)
        {
            // A copy is dressed once, as it is built, so this is the one record of
            // what it went in wearing - including any slot the pool had nothing
            // for. Its name is an internal one, so it is logged by its source's.
            // The off hand behind a two-hander is not a gap.
            std::string empty;
            for (uint8 slot : kKitSlots)
            {
                if (player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) ||
                    (slot == EQUIPMENT_SLOT_OFFHAND && player->IsTwoHandUsed()))
                    continue;
                if (!empty.empty())
                    empty += ",";
                empty += std::to_string(slot);
            }

            if (granted || !empty.empty())
                TC_LOG_INFO("playerbots.hardcore", "Issued {} pieces of white field kit to a copy of {}; empty kit slots [{}].",
                    granted, rules->GetName(), empty);
        }
        else if (granted)
        {
            player->SaveToDB(false);
            TC_LOG_INFO("playerbots.hardcore", "Issued {} pieces of white field kit to {}.",
                granted, player->GetName());
        }
    }

    void IssueWhiteFieldKit(Player* player)
    {
        // A transient copy was dressed while it was built, by its source's rules.
        // Judged here it would be judged by its own account-less session, as a
        // person - and a resurrection in a battleground, where its weapons can
        // still change, would retire the playerbot-level ones as too good for it.
        if (WorldSession const* session = player ? player->GetSession() : nullptr;
            session && session->IsTransientPlayerSession())
            return;

        IssueFieldKitAs(player, player);
    }

    void IssueWhiteFieldKitToCopy(Player* copy, Player const* source)
    {
        IssueFieldKitAs(copy, source);
    }

    // Full loot: worn GREEN AND BETTER equipment is at stake. White and grey
    // gear is the floor and never drops, and money is always safe. A person's
    // bags are safe too; a bot's carried gear is not - see below.
    void DropFullLootChest(Player* victim)
    {
        if (!s_enabled || !s_chestEntry || !victim || victim->IsGameMaster())
            return;

        // A hired fighter never drops its gear. A copy's was never real, and a
        // bot walked into a fight by whoever is paying it would be a way to buy
        // its equipment for the price of an hour.
        if (Hirelings::IsHireling(victim))
            return;

        // Tournament characters are exempt from the hardcore death rules: their
        // gear never drops and nothing is burned.
        if (Tournament::IsTournamentCharacter(victim))
            return;

        if (!IsWorldContext(victim))
            return;

        // Before anything is taken, and before every early return below it: what
        // this character was holding is what the kit should hand back. Recording
        // it here rather than deeper in costs nothing on the paths that keep the
        // gear - the record is simply never consumed, because the kit only runs
        // where a slot came up empty.
        RememberWeaponShapeAtDeath(victim);

        // Nothing is taken inside a dungeon or a raid. A wipe is a group failing
        // at PvE content, not somebody losing a fight in the open world, and
        // stripping everyone's gear on a wipe would end instance running on this
        // realm outright.
        //
        // This one gate covers both ways gear leaves you, because they funnel
        // through here: the chest that drops green-and-better worn items, and a
        // bot's carried gear below. White and grey no longer leave at all.
        if (IsInstancedContent(victim))
            return;

        // A bot only pays out where somebody could actually collect. The fleet
        // dies to the world about a hundred times more often than to a person -
        // 8197 creature deaths against 85 player kills in one log window - and
        // every one of those was quietly deleting a bot's gear into a chest
        // nobody was ever going to walk to. The corpse run gives up after the
        // second death, so a bot that gets in over its head never gets it back:
        // that is how a level 60 ends up grinding Eastern Plaguelands in white
        // kit nobody took off him.
        //
        // Same witness test the remote chest looting uses, so "is anyone
        // actually here" has one answer on this realm rather than two. Ghosts
        // count - somebody running their corpse back is still a person who came
        // for this - and bots do not, or the fleet would witness itself.
        // 0 restores the old behaviour: a bot always pays out.
        if (IsPlayerbot(victim) && s_botLootWitnessYards > 0.0f &&
            !playerbot::PveManager::AnyPersonWithin(victim, s_botLootWitnessYards))
            return;

        // The Gurubashi Arena pays out through its own chest and nothing else -
        // the Battle Ring, the stands and the tunnels under them alike - and
        // neither does a death Chromie hands out. The hourly event is a scrap
        // over one prize, not a gear sink: a cache for every death in there
        // would bury the prize under a field of loot and make the arena the
        // cheapest place on the realm to farm gear.
        if (IsInGurubashiArena(victim) || IsDeathChestSuppressed(victim))
            return;

        // One cache holds MAX_NR_LOOT_ITEMS rows - eighteen, and that is a hard
        // client bound, not a choice. A player can only ever overflow it by one
        // (nineteen worn slots), but a BOT stakes its carried gear too, so a bot
        // dying with a full pack of looted weapons and armour had everything past
        // the eighteenth row left on the corpse where nothing could reach it.
        //
        // So caches roll: fill one, start another. They stack on the spot, each
        // one on top of the last - summoned at the same height they sat inside
        // each other and a pile of four read as a single chest.
        std::vector<CustomLootChests::PlayerChestBuilder> chests;
        chests.emplace_back(victim, s_chestEntry, Seconds(s_chestDespawnSeconds));

        // A ceiling so one absurd corpse cannot carpet the floor. Past this the
        // item is refused and stays on the corpse, exactly as before.
        auto stakeIntoChest = [&](Item* item) -> bool
        {
            if (chests.back().IsFull())
            {
                if (chests.size() >= s_maxChestsPerDeath)
                    return false;
                chests.emplace_back(victim, s_chestEntry, Seconds(s_chestDespawnSeconds));
            }
            return chests.back().AddItem(item);
        };
        std::vector<CustomLootChests::ItemLocation> droppedItems;
        // Eligible pieces the chest had no room for. They stay on the corpse
        // rather than being destroyed, and they are named in the log, because a
        // count nobody keeps is how this went unnoticed for so long.
        uint32 refusedByChest = 0;

        // ONLY worn equipment is at stake: bags, their contents and money
        // are safe. Deflation: each worn piece leaves the corpse, but only
        // a configurable share reaches the chest - the rest simply burns.
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = victim->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                continue;

            // Green and better, no kit, no shirt or tabard, no insignia - the
            // rule is IsStakedOnDeath's, because the inn bounty boards list a
            // bot's spoils by it and must never promise what this leaves behind.
            if (!IsStakedOnDeath(item->GetTemplate(), false))
                continue;

            // Losing the roll still BURNS the piece - that is the deflation and
            // it stays. But a chest that REFUSED the item must never produce a
            // destroy record: the cap is eighteen rows and this loop walks
            // nineteen worn slots, so the nineteenth was being deleted outright.
            bool const burns = urand(0, 99) >= s_dropChancePercent;
            if (burns || stakeIntoChest(item))
                droppedItems.push_back({ INVENTORY_SLOT_BAG_0, slot });
            else
                ++refusedByChest;
        }

        // Bots put their CARRIED gear at stake as well. A person keeps their
        // bags - losing what you were wearing is the rule, being emptied out is
        // a different game - but a bot is not playing for keeps, and a bot's
        // bags are where gear goes to stop existing: it hoards upgrades it has
        // outlevelled, and a zone-band rebirth moves everything it was wearing
        // straight into them. Left safe, that gear leaves the economy for good.
        //
        // Only weapons and armour, and only green and above, matching the worn
        // rule exactly - IsStakedOnDeath with carried set.
        if (IsPlayerbot(victim))
        {
            auto stakeCarriedGear = [&](Item* item, uint8 bag, uint8 slot)
            {
                if (!item || !IsStakedOnDeath(item->GetTemplate(), true))
                    return;

                bool const burns = urand(0, 99) >= s_dropChancePercent;
                if (burns || stakeIntoChest(item))
                    droppedItems.push_back({ bag, slot });
                else
                    ++refusedByChest;
            };

            for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
                stakeCarriedGear(victim->GetItemByPos(INVENTORY_SLOT_BAG_0, slot), INVENTORY_SLOT_BAG_0, slot);

            for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
                if (Bag* bag = victim->GetBagByPos(bagSlot))
                    for (uint32 bagIndex = 0; bagIndex < bag->GetBagSize(); ++bagIndex)
                        stakeCarriedGear(bag->GetItemByPos(uint8(bagIndex)), bagSlot, uint8(bagIndex));
        }

        // Money is SAFE from the GEAR rule - nothing here ever costs a player
        // a copper for what they were wearing. A bounty is a different debt
        // entirely (custom_bounty.h) and settles into this same chest, so a
        // corpse leaves one object behind rather than two stacked on a spot.
        //
        // Taking it here is also what deducts it: the debt is recorded at
        // death and collected only once something exists to hold the coin.
        uint32 const bountyGold = Bounty::TakePendingChestGold(victim);
        // Coin goes in the first cache; splitting it across a pile would just
        // make somebody click every one of them to collect it.
        chests.front().AddMoney(bountyGold);

        // The chest is only summoned when something could actually be IN it -
        // an empty one would be a cruel joke - but the loss happens either way.
        // Bailing out early on an empty chest meant a victim wearing a single
        // green piece kept it half the time, and the deflationary half of the
        // rule quietly never ran.
        //
        // White and grey never reach the chest, so they cannot be part of this
        // decision: a victim wearing nothing but the floor still loses it, and
        // still leaves no chest behind.
        uint32 chestsSpawned = 0;
        uint32 itemsChested = 0;
        // The cache model (TreasureChest01, stock display 259) is 1.3 yards tall
        // with its lid shut, so each further cache sits on the lid of the one
        // below it.
        constexpr float cacheStackHeight = 1.3f;
        for (CustomLootChests::PlayerChestBuilder& cache : chests)
        {
            itemsChested += cache.GetItemCount();
            if (cache.HasLoot() && cache.Summon(float(chestsSpawned) * cacheStackHeight))
                ++chestsSpawned;
        }

        bool const chestSpawned = chestsSpawned > 0;

        // The PvP-only fleet pays out but is never stripped.
        //
        // Those bots ARE the battleground population, and taking their gear
        // every time somebody farms one degrades the thing they exist for: a
        // stripped bot is re-kitted in white, and after a few deaths the
        // battlegrounds are being fought by naked people. Their gear is what
        // makes them worth queueing against.
        //
        // This does make them a FAUCET rather than a transfer - the chest is a
        // copy, conjured out of nothing. That is the trade, and it is the only
        // place on the realm where the deflationary half of this rule is skipped.
        bool const keepsGear = playerbot::PveManager::IsPvpOnlyBot(victim);
        // chestSpawned was computed and then read by nothing but the log line.
        // Without it here, a summon that failed - a missing gameobject_template
        // row, no ground - stripped the corpse and left nothing on the floor at
        // all. The same guard is the established pattern forty lines away in
        // custom_diremaul_beads.cpp.
        if (!keepsGear && chestSpawned)
            for (CustomLootChests::ItemLocation const& dropped : droppedItems)
                victim->DestroyItem(dropped.Bag, dropped.Slot, true);

        // The floor SURVIVES the death. Realm owner's call, reversing my own.
        //
        // I burned it on 2026-09-04 to make the issued kit the only floor, on
        // the argument that a slot filled with a white drop was never revisited
        // because the kit only fills an EMPTY slot. That reasoning was about the
        // kit's refill rule, and taking a player's earned gear was too blunt an
        // answer to it - the cost lands on somebody who found or bought a white
        // piece and had it burned for wearing it in the wrong slot.
        //
        // Green and better still go to the chest and still burn on a lost roll;
        // that is the deflation and it is untouched. White and grey are the
        // floor again, as they were before that commit.
        uint32 const burned = 0u;

        if (droppedItems.empty() && !burned && !bountyGold)
            return;

        // The coin was deducted the moment the debt was read, before anything
        // knew whether a chest would exist to hold it. Hand it back if none did.
        if (!chestSpawned && bountyGold)
            victim->ModifyMoney(int64(bountyGold));

        // Says what actually happened, in the terms the code actually has.
        //
        // The old line printed droppedItems.size() as "{} worn items" and the
        // per-item drop CHANCE as "% of gear reaches it". Both were wrong in the
        // same direction: droppedItems counts a bot's carried gear too, and it
        // counted items that never reached a chest - so a corpse staking twenty
        // eligible pieces into an eighteen-row chest logged "lost 20 worn items
        // (100% of gear reaches it)" while quietly deleting two of them. There
        // was no number anywhere that could have contradicted it.
        TC_LOG_INFO("playerbots.hardcore", "{} {} {} item(s) into the cache ({} staked, {} refused for want of room, roll {}%), "
            "burned {} of floor gear, {}c bounty; chest spawned: {}.",
            victim->GetName(), keepsGear ? "copied" : "lost", itemsChested,
            uint32(droppedItems.size()) + refusedByChest, refusedByChest, s_dropChancePercent,
            burned, bountyGold, uint32(chestSpawned));
    }
}

using namespace BarracksHardcore;
using namespace Trinity::ChatCommands;

class barracks_hardcore_player : public PlayerScript
{
public:
    barracks_hardcore_player() : PlayerScript("barracks_hardcore_player") {}

    void OnLogin(Player* player, bool firstLogin) override
    {
        if (!s_enabled)
            return;

        uint32 const guidLow = player->GetGUID().GetCounter();
        if (QueryResult result = CharacterDatabase.PQuery("SELECT 1 FROM character_ffa_optin WHERE guid = {}", guidLow))
        {
            std::unique_lock<std::shared_mutex> guard(s_optInLock);
            s_optInGuids.insert(guidLow);
        }
        ApplyFfaState(player);
        ApplyWarModeAura(player);

        // A new character starts in issued kit rather than in the outfit
        // character creation handed it.
        //
        // Done here and not in OnPlayerCreate: that hook fires from inside the
        // create transaction's completion callback, on a Player that is not in
        // the world and is about to be destroyed, so equipping through it would
        // mean a second save racing the first. AT_LOGIN_FIRST is consumed by
        // HandlePlayerLogin before this runs and OnPlayerLogin is its last
        // statement, so by here the character is fully in the world and this is
        // the ordinary equip path.
        //
        // The starting outfit is white and grey by definition, so it is burned
        // once here and the kit dresses the slots it emptied - everyone starts
        // in issued kit rather than in whatever their race and class hands out.
        //
        // This is now the ONLY caller: death stopped burning the floor when the
        // realm owner reversed that rule. Starting clothes are the server's to
        // take; a white piece the player went and found is not.
        if (firstLogin)
            BurnWornFloorGear(player);

        // Anyone already stripped bare (deaths taken before the kit existed)
        // is dressed on the way in.
        IssueWhiteFieldKit(player);
    }

    // Fires for real players and for bots alike: the bot manager revives its
    // dead through Player::ResurrectPlayer, which drives this same hook.
    void OnPlayerResurrect(Player* player) override
    {
        IssueWhiteFieldKit(player);
    }

    void OnUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override
    {
        ApplyFfaState(player);
        ApplyWarModeAura(player);
    }

    // Player::UpdateArea re-states IsInFFAPvPArea from the map on every
    // sub-area crossing and then applies it, which on its own strips an armed
    // player's FFA byte. This runs between the two, so the byte never drops:
    // no flag blinking off for a tick on every client, no faction re-send, no
    // log line. It is also the one place that sees the byte BEFORE the core
    // moves it on the way into a starter zone, a capital or a sanctuary, which
    // is what lets those flips re-send the views they change.
    void OnUpdateArea(Player* player, uint32 /*newArea*/) override
    {
        ApplyFfaState(player, true);
    }

    // War Mode is a decision about whether you can be attacked, so a party
    // split down the middle on it cannot work where War Mode is armed: half of
    // it is fair game in the open world and half is not. Where the War Mode
    // side is idle - a starter zone, a capital, a sanctuary, a dungeon, a zone
    // below their level - nobody in the party can be attacked, so the party is
    // allowed, and it lasts until a War Mode member walks somewhere that arms
    // them (QueueIfArmedInMixedParty).
    //
    // The invite is the one choke point both directions pass through, so it
    // does not matter who invited whom. The core refuses with
    // ERR_INVITE_RESTRICTED when this returns false, which renders as a
    // generic "cannot invite" - so the reason is spelled out first.
    bool OnCanGroupInvite(Player* player, std::string& memberName) override
    {
        if (!s_enabled || !player)
            return true;

        Player* target = ObjectAccessor::FindPlayerByName(memberName);
        if (!target || !WarModeBlocksGrouping(player, target))
            return true;

        bool const selfArmed = IsWarModeCombatant(player);
        ChatHandler(player->GetSession()).PSendSysMessage(
            "%s has War Mode %s and you have it %s, and War Mode is armed where %s. "
            "A party can mix War Mode settings only where War Mode is idle - starter "
            "zones, capitals, sanctuaries, dungeons and zones below the War Mode "
            "player's level.",
            target->GetName().c_str(),
            IsWarModeOptedIn(target) ? "on" : "off",
            IsWarModeOptedIn(player) ? "on" : "off",
            selfArmed ? "you are" : "they are");
        return false;
    }

    // And again at the accept, against the whole party. The invite check is
    // not enough on its own: it compares two people at one instant, so an
    // invite sent while the flags matched could be accepted after either side
    // flipped theirs, and an invitee on a loading screen was not in the world
    // to be looked up at all. The flagger's own leave-the-party rule never
    // sees a pending invite, because the invitee is not in the group yet.
    //
    // Every member slot is asked, offline members included, plus the leader
    // explicitly - a group is not created until its first accept, and until
    // then the leader is only an inviter, not a slot. An offline War Mode
    // member cannot be asked whether they are armed and is let through; the
    // per-tick check takes them out of the party if they log in armed.
    bool OnCanGroupAccept(Player* player, Group* group) override
    {
        if (!s_enabled || !player || !group)
            return true;

        ObjectGuid disagreeing;
        bool mixed = MemberDisagreesOnWarMode(player, group->GetLeaderGUID());
        if (MemberSplitIsArmed(player, group->GetLeaderGUID()))
            disagreeing = group->GetLeaderGUID();
        else
            for (Group::MemberSlot const& slot : group->GetMemberSlots())
            {
                if (slot.guid == player->GetGUID())
                    continue;

                if (MemberDisagreesOnWarMode(player, slot.guid))
                    mixed = true;

                if (MemberSplitIsArmed(player, slot.guid))
                {
                    disagreeing = slot.guid;
                    break;
                }
            }

        if (disagreeing.IsEmpty())
        {
            // Allowed, but on terms worth knowing before they walk out of town.
            if (mixed)
                ChatHandler(player->GetSession()).PSendSysMessage(
                    "This party mixes War Mode settings. That holds only while War Mode is "
                    "idle - any member with it on leaves the party on reaching a place where "
                    "it arms them.");
            return true;
        }

        std::string name;
        sCharacterCache->GetCharacterNameByGuid(disagreeing, name);
        ChatHandler(player->GetSession()).PSendSysMessage(
            "You have War Mode %s and %s has it %s, and War Mode is armed where %s. "
            "A party can mix War Mode settings only where War Mode is idle - starter "
            "zones, capitals, sanctuaries, dungeons and zones below the War Mode "
            "player's level.",
            IsWarModeOptedIn(player) ? "on" : "off", name.c_str(),
            IsWarModeOptedIn(player) ? "off" : "on",
            IsWarModeCombatant(player) ? "you are" : "they are");
        return false;
    }

    // No throttle: a PlayerScript is a singleton shared by every player, so a
    // member timer would only ever service one of them. ApplyFfaState costs a
    // couple of hash lookups and does nothing when nothing has drifted.
    void OnUpdate(Player* player, uint32 /*diff*/) override
    {
        EnforceAlwaysPvP(player);
        ApplyFfaState(player);
        ApplyWarModeAura(player);
        QueueIfArmedInMixedParty(player);
        SweepLooseFieldKitThrottled(player);
        WatchMovementDivergence(player);
    }

    void OnMapChanged(Player* player) override
    {
        ApplyFfaState(player);
        ApplyWarModeAura(player);

        // A persistent managed bot that reaches a battleground short of kit -
        // after a lifecycle transfer - is topped up on the way in. In an
        // ordinary battleground only its weapons can change by now (armour is
        // locked there, IsBattlegroundEquipChangeAllowed in Player.cpp), so this
        // arms it and no more.
        //
        // Transient copies are not dressed here. This used to try, and it is
        // why battleground copies came in with no chest and no bracers: by map
        // entry the copy is already seated, the kit could still retire its
        // armour but not replace it, and it judged the copy as a person. A
        // copy is dressed while it is built, by its source's rules
        // (IssueWhiteFieldKitToCopy, from the clone manager's CopyEquipment).
        //
        // IssueWhiteFieldKit only fills missing kit slots (or refreshes an older
        // issued piece); earned equipment is never replaced.
        if (player && player->InBattleground())
            if (WorldSession const* session = player->GetSession(); session && session->IsVirtualSession())
                IssueWhiteFieldKit(player);
    }

    void OnGiveXP(Player* player, uint32& amount, Unit* victim) override
    {
        if (!s_enabled || s_rewardMultiplier < 2)
            return;

        // Experience for killing a PERSON is not a War Mode reward and must not
        // be multiplied here. That award is already derived from the victim's own
        // level and split between everyone who shared the kill, so scaling it
        // again would pay a flagged player several times over for one corpse - on
        // top of the honor bonus the aura carries in its own right.
        //
        // The aura's SPELL_AURA_MOD_XP_PCT never reaches it either: KillRewarder
        // applies that in _RewardXP, which is the PvE path, and the PvP award
        // calls GiveXP directly.
        if (victim && victim->GetTypeId() == TYPEID_PLAYER)
            return;

        // No War Mode reward behind an instance portal. The badge itself is
        // pulled in there so the aura cannot pay either; this closes the config
        // fallback for a realm running without the aura.
        if (IsInstancedContent(player))
            return;

        // The aura's own SPELL_AURA_MOD_XP_PCT has already been applied by
        // KillRewarder before this runs, so the config path is the fallback for
        // a realm with no War Mode aura, exactly as for gold.
        if (WarModeAuraProvidesXpBonus(player))
            return;

        // The reward rides the RISK: only while the flag is actually armed,
        // and only for real players - bots level at the normal pace.
        WorldSession const* session = player->GetSession();
        if (session && IsBotAccount(session->GetAccountId()))
            return;

        if (IsFfaArmed(player))
            amount *= s_rewardMultiplier;
    }

    // Gold bonus carried by the War Mode aura itself rather than by the engine,
    // so it is retuned by editing the spell instead of rebuilding. Effect 1 is
    // a DUMMY whose base points ARE the percentage.
    //
    // Honor deliberately has no counterpart here: effect 0 is a real
    // SPELL_AURA_MOD_HONOR_GAIN_PCT, which Player::RewardHonor already applies
    // on its own ("AddPct(honor_f, GetMaxPositiveAuraModifier(...))"), so the
    // honor half of this feature is pure data and needs no code at all.
    // True when the aura is carrying the experience bonus itself. If it is, the
    // XP hook below must keep its hands off: SPELL_AURA_MOD_XP_PCT is applied
    // natively by KillRewarder ("xp *= GetTotalAuraMultiplier(...)"), so adding
    // the config multiplier on top would double-count and pay quadruple.
    bool WarModeAuraProvidesXpBonus(Player const* player)
    {
        if (!s_warModeAuraSpell || !player)
            return false;

        Aura const* aura = player->GetAura(s_warModeAuraSpell);
        if (!aura)
            return false;

        AuraEffect const* effect = aura->GetEffect(EFFECT_0);
        return effect && effect->GetAuraType() == SPELL_AURA_MOD_XP_PCT && effect->GetAmount() > 0;
    }

    int32 WarModeGoldBonusPct(Player const* player)
    {
        if (!s_warModeAuraSpell || !player)
            return 0;

        Aura const* aura = player->GetAura(s_warModeAuraSpell);
        if (!aura)
            return 0;

        AuraEffect const* effect = aura->GetEffect(EFFECT_1);
        return effect ? effect->GetAmount() : 0;
    }

    void OnMoneyChanged(Player* player, int32& amount) override
    {
        if (!s_enabled || amount <= 0)
            return;

        // Loot pickups only: the loot window is open while money is looted,
        // which keeps vendor sales, mail and the auction house at face value.
        if (!player->GetLootGUID())
            return;

        WorldSession const* session = player->GetSession();
        if (session && IsBotAccount(session->GetAccountId()))
            return;

        if (!IsFfaArmed(player))
            return;

        // Same rule as the experience: the doubled gold is paid for carrying the
        // risk of open-world PvP, and an instance has none.
        if (IsInstancedContent(player))
            return;

        // Prefer the aura's own number; fall back to the config multiplier so a
        // realm with no War Mode aura configured behaves exactly as before.
        if (int32 const goldPct = WarModeGoldBonusPct(player); goldPct > 0)
            amount += CalculatePct(amount, goldPct);
        else if (s_rewardMultiplier >= 2)
            amount += amount * int32(s_rewardMultiplier - 1);
    }

    // Scale the kill by the level gap, mirroring the creature experience curve
    // in Formulas.h so the con colours mean exactly what a player already
    // expects from mobs:
    //
    //   grey   - worth nothing at all, same threshold the client uses to grey
    //            the name out
    //   green  - falls off linearly, reaching zero exactly at the grey line
    //   yellow - full value
    //   orange - +5% per level above, matching the mob curve
    //   red    - capped at +4 levels, so 1.2x, again as mobs are capped
    float PlayerKillConScale(uint8 killerLevel, uint8 victimLevel)
    {
        if (victimLevel >= killerLevel)
        {
            uint8 levelDiff = victimLevel - killerLevel;
            if (levelDiff > 4)
                levelDiff = 4;

            return float(20 + levelDiff) / 20.0f;
        }

        if (victimLevel <= Trinity::XP::GetGrayLevel(killerLevel))
            return 0.0f;

        uint8 const zeroDifference = Trinity::XP::GetZeroDifference(killerLevel);
        if (!zeroDifference)
            return 0.0f;

        return float(zeroDifference + victimLevel - killerLevel) / float(zeroDifference);
    }

    // What an open-world PvP kill is worth.
    //
    // While levelling, EXPERIENCE. Counted in BUBBLES: the experience bar is
    // drawn as twenty segments, so a bubble is 5% of a level and the whole bar is
    // twenty of them. The reward is therefore a share of the KILLER's own
    // next-level requirement, which keeps it worth the same at every level
    // instead of becoming irrelevant.
    //
    // At the LEVEL CAP, HONOR - experience has nowhere left to go there. See the
    // recipient loop, which decides per person, so a mixed-level group pays each
    // member in whichever of the two is worth having.
    //
    // This custom reward is WORLD PvP only. Battlegrounds and arenas already
    // have their own reward systems and must never receive either half of it.
    void AwardPlayerKillReward(Player* killer, Player* victim)
    {
        if (!s_enabled)
            return;

        if (!killer || !victim || killer == victim)
            return;

        // Nobody scores a hired fighter: it is back within a minute.
        if (Hirelings::IsHireling(victim))
            return;

        if (killer->InBattleground() || victim->InBattleground())
            return;

        // Each half of the reward has its own "switched off" test, and each is
        // asked separately: a realm that turns the experience off still pays its
        // level-capped players, and one that sets MaxLevelHonor to 0 still pays
        // everybody who is levelling. Reading the bubble count in mob mode would
        // disable the whole feature for anybody who set a curve without also
        // clearing ExperienceBubbles, which is why the mode decides which figure
        // is consulted.
        bool const xpEnabled = s_playerKillRewardMob
            ? !s_playerKillMobsPerKill.Points.empty()
            : s_playerKillXpBubbles > 0.0f;

        // Honor is paid for a PLAYERBOT only. A flat amount with no decay is
        // farmable by arrangement between two real people - one stands still and
        // dies over and over - while a bot has to be fought, and fights back.
        bool const honorEnabled = s_playerKillMaxLevelHonor > 0 && IsPlayerbot(victim);

        if (!xpEnabled && !honorEnabled)
            return;

        // Everyone who shared the kill, the way honor divides it: the killer,
        // plus any group member close enough to have been part of the fight.
        std::vector<Player*> recipients;
        if (Group* group = killer->GetGroup())
        {
            for (GroupReference* itr = group->GetFirstMember(); itr != nullptr; itr = itr->next())
                if (Player* member = itr->GetSource())
                    if (member == killer || (member->IsAlive() && member->IsAtGroupRewardDistance(victim) &&
                        !Hirelings::IsHireling(member->GetGUID())))
                        recipients.push_back(member);
        }
        if (recipients.empty())
            recipients.push_back(killer);

        // Divide by the people who will actually be PAID. Bots and the dead are
        // skipped further down, but they were still counted in the divisor, so
        // a person grouped with a bot quietly received a fraction of what the
        // rule says - and the rest went nowhere.
        uint32 payableShares = 0;
        for (Player const* member : recipients)
            if (member->IsAlive() && !IsPlayerbot(member))
                ++payableShares;

        if (!payableShares)
            return;

        // Measured on the VICTIM's bar rather than the killer's: what a kill is
        // worth is decided by who died. A twentieth of that bar is one bubble,
        // so the same victim is worth the same to everybody who helped.
        //
        // Only meaningful in bubble mode. It also silently ate every kill of a
        // level 60: _playerXPperLevel is sized to MaxPlayerLevel, so
        // GetXPForLevel(60) is out of range and returns 0 on a 60 cap - and the
        // return below fired before con, decay, damage share or even the log
        // line. Mob mode prices off the KILLER's level and never asks.
        uint32 const victimLevelXp = sObjectMgr->GetXPForLevel(victim->GetLevel());

        // Whether there is any experience to hand out at all. It is no longer a
        // reason to leave: a level-capped killer is paid in honor, and that does
        // not care what the victim's bar is worth.
        bool const canPayXp = xpEnabled && (s_playerKillRewardMob || victimLevelXp);
        if (!canPayXp && !honorEnabled)
            return;

        // Scaled by how much of the victim's death people were responsible for.
        // A quarter of the damage from players pays a quarter of the experience,
        // so letting a mob do the work and last-hitting is worth what it should
        // be worth. Pets count as their owner.
        float const playerShare = victim->GetPvpDamageShare();

        float const perHead = float(victimLevelXp) * s_playerKillXpBubbles
            / 20.0f * playerShare / float(payableShares);

        for (Player* member : recipients)
        {
            if (!member->IsAlive())
                continue;

            // Only real people are paid. Bots fight each other constantly on an
            // FFA realm - the zone guardians hunt each other by design - so
            // paying them would run the whole fleet to the cap in minutes. The
            // VICTIM may be either: this is the open-world PvP reward, not a
            // playerbot-only one.
            if (IsPlayerbot(member))
                continue;

            // AT THE CAP the kill pays HONOR instead. GiveXP returns without
            // doing anything once a character is at max level, so the fight that
            // levels a recruit paid the veteran standing next to them nothing at
            // all; now it pays them in the currency they actually have a use for.
            //
            // Flat, and with no decay: the tenth kill of the same bot is worth
            // what the first was. Con is not applied either - the only line honor
            // keeps is the GREY one, the same threshold the client draws the name
            // out at, so farming twenty-somethings is worth nothing.
            //
            // Paid through RewardHonor rather than ModifyHonorPoints on purpose:
            // that is the one place the realm decides what an honor award
            // becomes, so the honor-gain aura and the below-the-cap experience
            // rule both apply here without this code restating either. A
            // character standing at the cap on BORROWED Violet Hold levels is
            // refused there, as everywhere else.
            if (member->IsMaxLevel())
            {
                if (!honorEnabled)
                    continue;

                if (victim->GetLevel() <= Trinity::XP::GetGrayLevel(member->GetLevel()))
                    continue;

                member->RewardHonor(nullptr, 1, int32(s_playerKillMaxLevelHonor));

                TC_LOG_INFO("playerbots.hardcore",
                    "{} (level {}) shared the kill of playerbot {} (level {}) for {} honor at the level cap.",
                    member->GetName(), member->GetLevel(), victim->GetName(), victim->GetLevel(),
                    s_playerKillMaxLevelHonor);
                continue;
            }

            if (!canPayXp)
                continue;

            // Con is judged per recipient, because a group can be any spread of
            // levels and a grey victim is worth nothing to the person it is grey
            // to - even if it was worth something to whoever landed the blow.
            // Mob mode gets its con from BaseGain, which carries the same curve
            // internally and returns 0 for a grey victim - so applying this on
            // top of it would count the level gap twice. Bubble mode still
            // needs it, because a slice of the victim's bar carries no con.
            float const conScale = s_playerKillRewardMob
                ? 1.0f
                : PlayerKillConScale(member->GetLevel(), victim->GetLevel());
            if (conScale <= 0.0f)
                continue;

            // And this member's OWN diminishing return against this victim.
            // Held per killer and per victim, so breaking the group up resets
            // nobody's count and somebody who has never killed this victim is
            // not punished for another player's farming.
            float const repeat = member->ConsumePvpXpDiminishing(victim->GetGUID(),
                s_playerKillDiminishSeconds, s_playerKillXpDecayPerKill);

            // Mob mode prices the kill off the KILLER's level through the core's
            // own creature curve: "this bot was worth nine mobs to you". That is
            // what removes the drift - a bubble is 5% of a level however big the
            // level is, while a mob is worth what a mob is worth.
            float perHeadForMember = perHead;
            if (s_playerKillRewardMob)
            {
                // BaseGain already returns 0 for a grey victim, but the
                // MinCreatureScaledXPRatio tail re-floors using the VICTIM's
                // level, so say it out loud rather than leaning on that config
                // being 0.
                if (victim->GetLevel() <= Trinity::XP::GetGrayLevel(member->GetLevel()))
                    continue;

                float const mobs = s_playerKillMobsPerKill.Get(member->GetLevel());
                if (mobs <= 0.0f)
                    continue;

                // CONTENT_1_60 on purpose rather than read from the map: the
                // expansion band sets the base constant, and letting a level 60
                // pick up nBaseExp 235 would pay five times over.
                perHeadForMember = float(Trinity::XP::BaseGain(member->GetLevel(), victim->GetLevel(), CONTENT_1_60))
                    * mobs * playerShare / float(payableShares);
            }

            uint32 const amount = uint32(perHeadForMember * conScale * repeat);
            if (!amount)
                continue;

            // GiveXP walks multiple levels if the award overflows, and honours
            // the level cap and the XP-frozen flag on its own.
            member->GiveXP(amount, victim);

            TC_LOG_INFO("playerbots.hardcore",
                "{} (level {}) shared the kill of {} {} (level {}) for {} xp "
                "({} {:.2f} x{:.2f} con x{:.2f} repeat x{:.2f} player-damage, one of {} shares).",
                member->GetName(), member->GetLevel(), IsPlayerbot(victim) ? "playerbot" : "player",
                victim->GetName(), victim->GetLevel(), amount,
                s_playerKillRewardMob ? "mobs" : "bubbles",
                s_playerKillRewardMob ? s_playerKillMobsPerKill.Get(member->GetLevel()) : s_playerKillXpBubbles,
                conScale, repeat, playerShare, payableShares);
        }
    }

    void OnPVPKill(Player* killer, Player* victim) override
    {
        AwardPlayerKillReward(killer, victim);

        // Bots are players, so bot-on-bot kills land here rather than in the
        // creature hook - and on a full-loot FFA realm the guardians hunt each
        // other constantly. A bot stripping another bot on an empty hillside
        // has the same problem as a bot stripped by a mob: nobody can reach
        // the chest, and the fleet grinds itself out of its gear. A kill
        // involving a real person, or witnessed by one, still costs the gear.
        if (victim && IsPlayerbot(victim) && (!killer || IsPlayerbot(killer)) &&
            !AnyHumanPlayerWithin(victim, 200.0f))
            return;

        DropFullLootChest(victim);
    }

    void OnPlayerKilledByCreature(Creature* killer, Player* victim) override
    {
        // Unit::Kill routes a PET killing blow through OnPlayerKilledByCreature
        // because the literal attacker is a Creature. Resolve the hunter/warlock
        // pet back to its real-player owner and award the exact same WORLD-PvP
        // reward as a direct player killing blow. AwardPlayerKillReward itself
        // rejects BGs/arenas, bots as killers and gray victims, and chooses
        // experience or cap honor per recipient.
        if (killer && killer->IsPet())
            if (Player* owner = killer->GetCharmerOrOwnerPlayerOrPlayerItself())
                AwardPlayerKillReward(owner, victim);

        // A bot killed by a mob with nobody around has stripped itself onto an
        // empty hillside: no one can reach the chest before it despawns, so
        // the only lasting effect is the fleet grinding itself out of its own
        // gear. Deaths a player could actually witness or loot still count,
        // and so does every death at the hands of a player (OnPVPKill).
        if (IsPlayerbot(victim) && !AnyHumanPlayerWithin(victim, 200.0f))
            return;

        DropFullLootChest(victim);
    }
};

// The town flagger: one gossip NPC entry, spawned in the capitals. Gossip
// lives on the CreatureAI in this core, not on CreatureScript.
class npc_ffa_flagger : public CreatureScript
{
public:
    npc_ffa_flagger() : CreatureScript("npc_ffa_flagger") {}

    struct npc_ffa_flaggerAI : public ScriptedAI
    {
        explicit npc_ffa_flaggerAI(Creature* creature) : ScriptedAI(creature) {}

        // The ! over his head. No conditions row can express this: CONDITION_AURA
        // is a bare HasAuraEffect with no stack count, and the whole point is the
        // count.
        //
        // DIALOG_STATUS_NONE, not {}. An empty Optional means "no opinion, use
        // the stock path" - and the stock path sees a questgiver with a
        // creature_queststarter row and puts a ! over him for anybody the
        // conditions row admits, which is everyone holding a single mark. Worse,
        // it does that when the whole system is switched OFF, because
        // ShouldOffer's first test is s_enabled. Say no, do not decline to
        // answer.
        Optional<QuestGiverStatus> GetDialogStatus(Player* player) override
        {
            if (!Tournament::IsTournamentCharacter(player) && Notoriety::ShouldOffer(player))
                return DIALOG_STATUS_AVAILABLE;
            return DIALOG_STATUS_NONE;
        }

        void OnQuestAccept(Player* player, Quest const* quest) override
        {
            if (!player || !quest || quest->GetQuestId() != Notoriety::QuestId())
                return;

            // No contracts for tournament characters: bounties are not theirs.
            if (Tournament::IsTournamentCharacter(player))
            {
                player->RemoveActiveQuest(quest->GetQuestId(), false);
                return;
            }

            // No ground, no contract. Leaving it in the log would give the
            // player a delivery with nowhere to deliver it.
            // `me` is remembered on the contract: there are dozens of Grix
            // spawns, and the fence sends the seller back to THIS one.
            if (!Notoriety::IssueContract(player, me))
            {
                me->Whisper("My man is not meeting anyone near here today. Try me again elsewhere.",
                    LANG_UNIVERSAL, player);
                player->RemoveActiveQuest(quest->GetQuestId(), false);
                return;
            }

            me->Whisper("Go where the mark shows. Ask for the Quiet Man - and do not die on the way, "
                "because nobody buys a dead man's name.", LANG_UNIVERSAL, player);
        }

        bool OnGossipHello(Player* player) override
        {
            if (!s_enabled)
            {
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
                return true;
            }

            // War Mode, contracts, kits and bribes all belong to the hardcore
            // world, which tournament characters are not part of.
            if (Tournament::IsTournamentCharacter(player))
            {
                me->Whisper("I have no business with tournament fighters.", LANG_UNIVERSAL, player);
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
                return true;
            }

            // Greenhorns see the offer but cannot take it: the select
            // handler turns them away until level 10.
            if (player->GetLevel() < 10)
            {
                me->Whisper("Come back when you have seen your tenth season. The mark is not for greenhorns.", LANG_UNIVERSAL, player);
                AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Flag me for free-for-all PvP. (Requires level 10.)", GOSSIP_SENDER_MAIN, 1);
            }
            else if (IsOptedIn(player->GetGUID().GetCounter()))
                AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Remove my free-for-all flag.", GOSSIP_SENDER_MAIN, 2);
            else
                AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Flag me for free-for-all PvP. (Double experience and gold while armed!)", GOSSIP_SENDER_MAIN, 1);
            // A second option is load-bearing: the 3.3.5 client auto-selects
            // a one-option gossip menu, so right-clicking Grix toggled the
            // flag instantly with no window ever shown.
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Farewell.", GOSSIP_SENDER_MAIN, 3);

            // A live contract can be asked about, and moved.
            if (Notoriety::HasLiveContract(player->GetGUID()))
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Where is the Quiet Man?", GOSSIP_SENDER_MAIN, 7);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "The mark has moved.", GOSSIP_SENDER_MAIN, 8);
            }

            // The same kit the corpse gets, on demand. Not a second system:
            // this calls the identical function the resurrection path does, so
            // "what Grix hands you" and "what you wake up in" can never drift.
            // The bare "Kit me out." left players guessing, so the label says
            // what it does - and that it never touches gear they earned.
            AddGossipItemFor(player, GOSSIP_ICON_TABARD,
                "Kit me out. (Free basic gear for every empty equipment slot, sized to your level. "
                "Outgrown kit is swapped for new; gear you earned is never touched.)",
                GOSSIP_SENDER_MAIN, 10);

            // The way out, priced like a repair bill. Only shown when there is
            // something to erase, and the price is in the label so nobody clicks
            // it to find out.
            if (uint32 const bribe = Notoriety::BribeCost(player))
                AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG,
                    Trinity::StringFormat("Strike my name from the ledger. ({} - this also burns any contract I carry.)",
                        FormatMoney(bribe)), GOSSIP_SENDER_MAIN, 9);

            // THE quest row. This hook returns true on every path, and
            // NPCHandler only calls PrepareGossipMenu - and so PrepareQuestMenu -
            // when it returns FALSE. Without this line the creature_queststarter
            // row exists and no player can ever see it. SendGossipMenu packs the
            // quest menu and the gossip menu into one message, so the offer
            // simply appears as a row inside Grix's own menu.
            if (Notoriety::ShouldOffer(player))
                player->PrepareQuestMenu(me->GetGUID());

            // Custom flavor text row (bplusworld.npc_text 900001).
            SendGossipMenuFor(player, 900001, me->GetGUID());
            return true;
        }

        bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
        {
            uint32 const action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
            CloseGossipMenuFor(player);
            if (!s_enabled)
                return true;
            if (player->GetLevel() < 10)
            {
                me->Whisper("Not yet, greenhorn. Come back at level 10.", LANG_UNIVERSAL, player);
                return true;
            }

            // A contract is not a flag change: both of these return before the
            // FFA state below is touched.
            if (action == 7)
            {
                Notoriety::SendRendezvousPoi(player);
                return true;
            }
            if (action == 8)
            {
                if (Notoriety::RerollContract(player))
                    me->Whisper("Then he has moved. Here is where he stands now.", LANG_UNIVERSAL, player);
                else
                    me->Whisper("He has moved for you twice already. Walk it.", LANG_UNIVERSAL, player);
                return true;
            }
            if (action == 10)
            {
                // Fills empty slots, and replaces worn kit that has fallen far
                // enough behind the wearer to be useless - the same two rules the
                // corpse path uses, because it is the same call. Anything that is
                // not field kit is left alone: gear you went and earned is never
                // touched.
                IssueWhiteFieldKit(player);
                me->Whisper("Then take what the quartermaster leaves out. It is not good, "
                    "but it is better than bare. Any slot you left empty is filled now - and it is "
                    "the same kit you will wake up in if the wilds strip you.", LANG_UNIVERSAL, player);
                return true;
            }
            if (action == 9)
            {
                if (Notoriety::AcceptBribe(player))
                    me->Whisper("Ink is cheap and memory is dear. Your page is blank - "
                        "and whoever is still walking towards you will find nothing worth the trip.",
                        LANG_UNIVERSAL, player);
                else
                    me->Whisper("You have not got it. Come back with the coin, or outlive the price.",
                        LANG_UNIVERSAL, player);
                return true;
            }

            uint32 const guidLow = player->GetGUID().GetCounter();
            if (action == 1)
            {
                SetOptedIn(guidLow, true);
                me->Whisper("You are marked for free-for-all combat. The flag arms outside the safe zones - fight well, and profit doubly.", LANG_UNIVERSAL, player);
            }
            else
            {
                // A bounty cannot be walked off. Otherwise the flagger is an
                // escape hatch: earn a price on your head, stroll back here,
                // disarm, and keep it - untouchable while the fleet is still
                // dispatched at you. The debt has to lapse on its own.
                if (Bounty::GetStacks(player))
                {
                    me->Whisper("Your head is bought and paid for. No mark I lift calls off hunters already paid - "
                        "outlive the price, then come back to me.", LANG_UNIVERSAL, player);
                    return true;
                }

                SetOptedIn(guidLow, false);
                me->Whisper("Your mark is lifted. The wilds are merely dangerous again.", LANG_UNIVERSAL, player);
            }
            ApplyFfaState(player);
            ApplyWarModeAura(player);

            // Last, so the badge and flag are already settled and the message
            // describes the state the player is actually in.
            LeavePartyIfWarModeSplit(player);
            return true;
        }
    };

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new npc_ffa_flaggerAI(creature);
    }
};

class barracks_hardcore_world : public WorldScript
{
public:
    barracks_hardcore_world() : WorldScript("barracks_hardcore_world") {}

    void OnConfigLoad(bool /*reload*/) override
    {
        LoadHardcoreConfig();
        if (s_enabled)
            CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS character_ffa_optin (guid INT UNSIGNED NOT NULL, PRIMARY KEY (guid)) ENGINE=InnoDB");
    }

    // Mixed War Mode parties are broken up here, on the world thread, for the
    // players the map threads flagged this tick.
    void OnUpdate(uint32 /*diff*/) override
    {
        DrainArmedSplitQueue();
    }
};

// Killing the same person again and again pays less each time, halving on a
// two-hour memory (Centurion.Hardcore.PlayerKill.DiminishSeconds). That memory
// lives on the KILLER, keyed by whoever they killed, and bots are never paid
// so a bot never holds one: "every bot's factor" is really the set of records
// real players hold AGAINST the fleet. This forgets them.
class barracks_hardcore_commands : public CommandScript
{
public:
    barracks_hardcore_commands() : CommandScript("barracks_hardcore_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable hardcoreTable =
        {
            { "resetkillxp", HandleResetKillXp, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
        };
        static ChatCommandTable commandTable =
        {
            { "hardcore", hardcoreTable },
        };
        return commandTable;
    }

    // .hardcore resetkillxp [me|all]
    //
    //   (nothing)  every online player forgets every online bot
    //   me         only the caller forgets them
    //   all        every online player forgets EVERY victim, bot or not - the
    //              only way to also drop a record held against a bot that has
    //              since logged out, since an offline victim cannot be listed
    //
    // Nothing persists the map, so forgetting is the whole of the reset: the
    // next kill of that bot pays full price again.
    static bool HandleResetKillXp(ChatHandler* handler, Optional<std::string> scope)
    {
        bool const everyVictim = scope && StringEqualI(*scope, "all");
        bool const callerOnly = scope && StringEqualI(*scope, "me");
        if (scope && !everyVictim && !callerOnly)
            return false;

        Player* caller = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (callerOnly && !caller)
        {
            handler->SendSysMessage("hardcore: \"me\" needs a player to be me.");
            return true;
        }

        // One pass to sort the world into the people who hold records and the
        // bots those records are about.
        std::vector<Player*> holders;
        std::vector<ObjectGuid> botGuids;
        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* player = pair.second;
            if (!player || !player->IsInWorld())
                continue;

            if (IsPlayerbot(player))
                botGuids.push_back(player->GetGUID());
            else if (!callerOnly || player == caller)
                holders.push_back(player);
        }

        uint32 records = 0;
        uint32 touched = 0;
        for (Player* holder : holders)
        {
            uint32 cleared = 0;
            if (everyVictim)
                cleared = holder->ClearPvpXpDiminishing();
            else
                for (ObjectGuid const& botGuid : botGuids)
                    cleared += holder->ClearPvpXpDiminishing(botGuid);

            if (cleared)
            {
                ++touched;
                records += cleared;
                TC_LOG_INFO("playerbots.hardcore",
                    "PvP experience diminishing reset: {} forgot {} {}.",
                    holder->GetName(), cleared, everyVictim ? "victims" : "bots");
            }
        }

        if (everyVictim)
            handler->PSendSysMessage("hardcore: cleared %u kill record%s (every victim) held by %u player%s.",
                records, records == 1 ? "" : "s", touched, touched == 1 ? "" : "s");
        else
            handler->PSendSysMessage("hardcore: cleared %u kill record%s held by %u player%s against %u online bot%s.",
                records, records == 1 ? "" : "s", touched, touched == 1 ? "" : "s",
                uint32(botGuids.size()), botGuids.size() == 1 ? "" : "s");
        return true;
    }
};

void AddSC_custom_barracks_hardcore()
{
    LoadHardcoreConfig();
    new barracks_hardcore_player();
    new npc_ffa_flagger();
    new barracks_hardcore_world();
    new barracks_hardcore_commands();
}
