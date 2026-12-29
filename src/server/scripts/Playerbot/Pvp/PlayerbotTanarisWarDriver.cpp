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

#include "PlayerbotTanarisWarDriver.h"

#include "BattlegroundMgr.h"
#include "Battlegrounds/Zones/BattlegroundTRT.h"
#include "CharacterCache.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Playerbot/Pve/PlayerbotPveManager.h"
#include "PlayerbotObcClone.h"
#include "PlayerbotPvpCore.h"
#include "PlayerbotRandomBotParticipation.h"
#include "PlayerbotResourceGovernor.h"
#include "PlayerbotVhrWaveDriver.h"
#include "Random.h"
#include "WorldSession.h"

#include <algorithm>
#include <map>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
using CloneManager = playerbot::PlayerbotObcCloneManager;

constexpr uint32 kLevelCap = 60;
// A load that has not answered in this long is given up on.
constexpr uint32 kLoadTimeoutMs = 10 * IN_MILLISECONDS;
// A recruit nobody with the right talents was found for takes any bot after this.
constexpr uint32 kAnyTalentsAfterMs = 20 * IN_MILLISECONDS;
// Levels off the match's that cost a bot nothing against a closer one.
constexpr uint32 kLevelLeeway = 2;

// All of this is the world thread's alone: the driver runs there and so do the
// answers to LoadOfflineCloneSourceOnWorldThread.
struct Load
{
    ObjectGuid Source;
    uint32 SinceMs = 0;
};

// (instance, recruit) -> the character being loaded for it
std::map<std::pair<uint32, uint32>, Load> g_Loads;

// What each character's talents make it, learned the first time it is loaded:
// a character nobody is logged in on has only its class to go by.
std::unordered_map<ObjectGuid, uint8> g_KindOf;

uint8 KindOf(Player const* bot)
{
    if (playerbot::PvpCore::IsHealerSpec(bot))
        return TRT_WAR_HEALER;
    return playerbot::PvpCore::UsesMeleeSpacing(bot) ? TRT_WAR_MELEE : TRT_WAR_RANGED;
}

bool ClassCanBe(uint8 classId, uint8 kind)
{
    switch (classId)
    {
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
        case CLASS_DEATH_KNIGHT:
            return kind == TRT_WAR_MELEE;
        case CLASS_HUNTER:
        case CLASS_MAGE:
        case CLASS_WARLOCK:
            return kind == TRT_WAR_RANGED;
        case CLASS_PALADIN:
            return kind != TRT_WAR_RANGED;
        case CLASS_PRIEST:
            return kind != TRT_WAR_MELEE;
        default:
            return true;
    }
}

BattlegroundTRT* FindWar(uint32 instanceId)
{
    Battleground* bg = sBattlegroundMgr->GetBattleground(instanceId, BATTLEGROUND_TRT);
    if (!bg || bg->GetTypeID() != BATTLEGROUND_TRT || bg->GetStatus() != STATUS_IN_PROGRESS)
        return nullptr;
    BattlegroundTRT* tanaris = static_cast<BattlegroundTRT*>(bg);
    return tanaris->War().IsActive() ? tanaris : nullptr;
}

std::vector<ObjectGuid> CollectBots(BattlegroundTRT const* bg)
{
    uint32 const minLevel = bg->GetMinLevel(), maxLevel = bg->GetMaxLevel();
    bool const pvpOnly = maxLevel >= kLevelCap;
    std::vector<ObjectGuid> bots = playerbot::PlayerbotVhrWaveDriver::GetOfflineBots(minLevel, maxLevel, pvpOnly);

    std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, candidate] : ObjectAccessor::GetPlayers())
        if (candidate && candidate->IsInWorld() && candidate->GetLevel() >= minLevel && candidate->GetLevel() <= maxLevel &&
            playerbot::IsManagedRandomBot(candidate) && playerbot::PveManager::IsPvpOnlyBot(candidate) == pvpOnly &&
            std::find(bots.begin(), bots.end(), guid) == bots.end())
            bots.push_back(guid);
    return bots;
}

// Of that class, or of any (0). The bot with the fewest copies in this war already, then the one nearest the
// match's level, at random among equals.
ObjectGuid PickBot(BattlegroundTRT* bg, uint8 kind, uint8 classId, bool anyTalents)
{
    uint32 const instanceId = bg->GetInstanceID();
    std::unordered_map<ObjectGuid, uint32> copies;
    for (CloneManager::CustomGameCloneInfo const& clone : CloneManager::GetCustomGameClones(instanceId))
        ++copies[clone.sourceGuid];
    for (auto const& entry : g_Loads)
        if (entry.first.first == instanceId)
            ++copies[entry.second.Source];

    ObjectGuid best;
    uint32 bestScore = 0, ties = 0;
    for (ObjectGuid const& guid : CollectBots(bg))
    {
        CharacterCacheEntry const* info = sCharacterCache->GetCharacterCacheByGuid(guid);
        if (!info || (classId && info->Class != classId))
            continue;
        if (!anyTalents)
        {
            auto const known = g_KindOf.find(guid);
            if (known != g_KindOf.end() ? known->second != kind : !ClassCanBe(info->Class, kind))
                continue;
        }

        uint32 const level = bg->War().Level();
        uint32 const off = info->Level > level ? info->Level - level : level - info->Level;
        auto const have = copies.find(guid);
        uint32 const score = (have != copies.end() ? have->second * 100 : 0) + (off > kLevelLeeway ? off - kLevelLeeway : 0);
        if (best && score > bestScore)
            continue;
        ties = best && score == bestScore ? ties + 1 : 1;
        if (ties == 1 || !urand(0, ties - 1))
            best = guid;
        bestScore = score;
    }
    return best;
}

// A copy is seated - and its pet called - at its side's start, so point that at
// the gate for the moment it is made.
Player* Seat(BattlegroundTRT* bg, Player* source, TanarisWarRecruit const& recruit)
{
    Position const* start = bg->GetTeamStartPosition(recruit.Team);
    if (!start)
        return nullptr;
    Position const restore = *start;
    bg->SetTeamStartPosition(recruit.Team, recruit.Where);
    Player* bot = CloneManager::CreateCustomGameClone(source, bg, recruit.Team == TEAM_ALLIANCE ? ALLIANCE : HORDE, "");
    bg->SetTeamStartPosition(recruit.Team, restore);
    return bot;
}

void OnLoaded(uint32 instanceId, uint32 recruitId, ObjectGuid sourceGuid, Player* source)
{
    auto const load = g_Loads.find({ instanceId, recruitId });
    if (load == g_Loads.end() || load->second.Source != sourceGuid)
        return;
    g_Loads.erase(load);
    if (!source)
        return;

    uint8 const kind = KindOf(source);
    g_KindOf[sourceGuid] = kind;

    BattlegroundTRT* bg = FindWar(instanceId);
    if (!bg)
        return;
    std::vector<TanarisWarRecruit> const& recruits = bg->War().Recruits();
    auto const itr = std::find_if(recruits.begin(), recruits.end(), [recruitId](TanarisWarRecruit const& recruit) { return recruit.Id == recruitId; });
    if (itr == recruits.end())
        return;
    TanarisWarRecruit const recruit = *itr;
    // Not what its class suggested: remembered now, and the next tick asks another.
    if (kind != recruit.Kind && recruit.WaitedMs < kAnyTalentsAfterMs)
        return;

    if (Player* bot = Seat(bg, source, recruit))
    {
        TC_LOG_DEBUG("playerbots", "TanarisWar {}: {} (class {}, level {}) joins the {} as {}.", instanceId, bot->GetName(),
            uint32(bot->GetClass()), uint32(bot->GetLevel()), recruit.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", uint32(recruit.Kind));
        bg->War().RecruitArrived(recruitId, bot);
    }
    else
        TC_LOG_WARN("playerbots", "TanarisWar {}: {} could not be seated.", instanceId, source->GetName());
}

uint32 CountSoldiers(uint32 instanceId)
{
    return uint32(CloneManager::GetCustomGameClones(instanceId).size() + std::count_if(g_Loads.begin(), g_Loads.end(),
        [instanceId](auto const& entry) { return entry.first.first == instanceId; }));
}

// elsewhere: the soldiers of the other wars, which share the realm's allowance.
void FillRecruits(BattlegroundTRT* bg, uint32 elsewhere)
{
    uint32 const instanceId = bg->GetInstanceID();
    uint32 const nowMs = GameTime::GetGameTimeMS();
    // Copied: a load that answers at once edits the list.
    std::vector<TanarisWarRecruit> const recruits = bg->War().Recruits();
    for (TanarisWarRecruit const& recruit : recruits)
    {
        std::pair<uint32, uint32> const key(instanceId, recruit.Id);
        if (auto const load = g_Loads.find(key); load != g_Loads.end())
        {
            if (nowMs - load->second.SinceMs < kLoadTimeoutMs)
                continue;
            g_Loads.erase(load);
        }

        // The realm has no time for another bot: the recruit waits, and the war
        // pays it back if that lasts.
        if (!playerbot::ResourceGovernor::CanAddCustomMatchBot(CountSoldiers(instanceId), elsewhere))
            return;

        ObjectGuid const source = PickBot(bg, recruit.Kind, recruit.Class, recruit.WaitedMs >= kAnyTalentsAfterMs);
        if (!source)
            continue;
        Load& load = g_Loads[key];
        load.Source = source;
        load.SinceMs = nowMs;
        uint32 const recruitId = recruit.Id;
        if (!CloneManager::LoadOfflineCloneSourceOnWorldThread(source,
            [instanceId, recruitId, source](Player* loaded) { OnLoaded(instanceId, recruitId, source, loaded); }))
            g_Loads.erase(key);
    }
}

// Bots seated from a private game's roster fight in the army too.
void EnlistRosterBots(BattlegroundTRT* bg)
{
    for (auto const& entry : bg->GetPlayers())
    {
        Player* bot = ObjectAccessor::FindPlayer(entry.first);
        if (bot && bot->GetSession() && bot->GetSession()->IsVirtualSession() && bot->FindMap() == bg->FindBgMap() &&
            !bot->IsBeingTeleported() && !bg->IsCustomGameSpectator(bot) && !bot->IsGameMaster() && !bg->War().IsSoldier(entry.first))
            bg->War().Enlist(bot, KindOf(bot));
    }
}
}

namespace playerbot
{
void PlayerbotTanarisWarDriver::OnWorldUpdate()
{
    BattlegroundContainer const* instances = sBattlegroundMgr->GetBattlegroundsByType(BATTLEGROUND_TRT);
    std::vector<uint32> live;
    if (instances)
        for (auto const& entry : *instances)
            if (entry.first && FindWar(entry.first))    // 0 is the template
                live.push_back(entry.first);

    for (uint32 instanceId : live)
    {
        BattlegroundTRT* bg = FindWar(instanceId);
        for (ObjectGuid const& fallen : bg->War().TakeFallen())
            CloneManager::DestroyCustomGameClone(fallen);
        EnlistRosterBots(bg);
        uint32 elsewhere = 0;
        for (uint32 other : live)
            if (other != instanceId)
                elsewhere += CountSoldiers(other);
        FillRecruits(bg, elsewhere);
    }

    for (auto itr = g_Loads.begin(); itr != g_Loads.end();)
    {
        if (std::find(live.begin(), live.end(), itr->first.first) == live.end())
            itr = g_Loads.erase(itr);
        else
            ++itr;
    }
}
}
