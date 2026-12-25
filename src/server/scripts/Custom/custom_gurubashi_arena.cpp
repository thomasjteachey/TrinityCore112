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

#include "Chat.h"
#include "Bag.h"
#include "Configuration/Config.h"
#include "Creature.h"
#include "custom_barracks_hardcore.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "Item.h"
#include "Map.h"
#include "MapManager.h"
#include "Miscellaneous/DepletedMarks.h"
#include "Miscellaneous/TournamentMode.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
#include "StringConvert.h"
#include "TaskScheduler.h"
#include "TemporarySummon.h"
#include "Util.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace std::chrono_literals;

namespace
{
constexpr uint32 GURUBASHI_ARENA_MAP_ID = 0;
constexpr uint32 STRANGLETHORN_VALE_ZONE_ID = 33;
// The floor's area id as GetAreaId reports it: the sand is its own WMO, whose
// WMOAreaTable row gives 30232, while the terrain grid underneath says 2177 -
// see Player::IsInGurubashiRingArea.
constexpr uint32 GURUBASHI_BATTLE_RING_AREA_ID = 30232;
constexpr float GURUBASHI_BATTLE_RING_MAX_Z = 27.0f;
constexpr uint32 GURUBASHI_CHEST_ENTRY = 179697;
constexpr uint32 SHADOW_SIGHT_ENTRY = 184663;
constexpr uint32 CHROMIE_ENTRY = 10667;
// Centurion's tournament hub Chromie: a copy of Legionnaire+'s 10667, so the
// Andorhal quest giver there keeps the stock template.
constexpr uint32 HUB_CHROMIE_ENTRY = 920213;
constexpr uint32 PVP_CONSUMABLE_ITEM_LIMIT_CATEGORY = 5;
constexpr uint32 TELEPORT_VISUAL_SPELL = 64446;
constexpr uint32 FORCED_DEATH_STARFIRE_SPELL_ID = 48465;
// One person in Stranglethorn is enough: IsPlayerEligible already leaves out
// bots and anyone with the chest off (every world character until it opts in).
constexpr uint32 REQUIRED_PLAYER_COUNT = 1;
constexpr Seconds CHEST_DESPAWN_TIME = 5min;

namespace GurubashiShadowSight
{
constexpr uint32 Entry = 184663;
constexpr float PlayerClearance = 5.0f;
constexpr float TriggerRadius = 5.0f;
constexpr float MaxSpawnRadius = 30.0f;
constexpr uint8 SpawnAttempts = 128;
constexpr Seconds DespawnTime = 30s;
constexpr Seconds RespawnInterval = 30s;
}

constexpr std::chrono::milliseconds CHECK_INTERVAL = 1h;
char const* const GURUBASHI_EXIT_KILL_WHISPERS[] =
{
    "The only way out of the arena is death.",
    "One does not simply walk out of the Battle Ring.",
    "Coward.",
    "Enemy players impede the exit from the Battle Ring."
};

Position const ChestSpawnPosition = { -13205.281250f, 273.045685f, 20.550077f, 4.423725f };
char const* const GURUBASHI_REENTRY_RULE_WHISPER = "You died in the chest battle. No re-entry to the Battle Ring until it opens to all.";
char const* const GURUBASHI_LATE_ENTRY_RULE_WHISPER = "You were not part of this chest battle. Entering the Battle Ring now is forbidden.";
char const* const GURUBASHI_CHEST_APPEARED_YELL = "The Gurubashi Arena chest has appeared!";
char const* const GURUBASHI_RING_OPEN_YELL = "The Battle Ring is open to all!";

// How often an emptied ring is looked for, and how long after the chest appears
// before it may count as empty - the players pulled in are still arriving.
constexpr uint32 RING_EMPTY_CHECK_MS = 500;
constexpr Seconds RING_EMPTY_GRACE = 10s;

void ClearChestDeathLockouts();
void ClearChestParticipants();
void StopGurubashiShadowSightSpawns();
void MarkChestParticipants(std::vector<ObjectGuid> const& participantGuids);
bool IsChestParticipant(ObjectGuid guid);
std::vector<ObjectGuid> GetChestParticipants();

// A character with no client behind it: a bot on a virtual session, or a
// transient copy (the bounty hunters, battleground fill). Neither counts toward
// the chest nor is ported to it - it is a scrap between people.
bool IsWithoutAPlayer(Player const* player)
{
    WorldSession const* session = player->GetSession();
    return !session || session->IsVirtualSession() || session->IsTransientPlayerSession();
}

uint32 GetChestMarkRewardCount()
{
    time_t const now = GameTime::GetGameTime();
    tm localTime {};
#ifdef _WIN32
    localtime_s(&localTime, &now);
#else
    localtime_r(&now, &localTime);
#endif
    return localTime.tm_hour == 21 ? 3u : 1u;
}

bool IsPlayerEligible(Player* player)
{
    if (!player || !player->IsInWorld())
        return false;

    // The fleet does not count towards the chest, and does not anchor it.
    //
    // Stranglethorn is a banded zone with bots living in it around the clock, so
    // counting them made the hourly event fire on an empty arena every single
    // hour - and FindEligibleSummoner would then pick one of them to own the
    // spawn. This is a scrap between people over one prize; if no person is in
    // the zone there is nothing to scrap over.
    if (BarracksHardcore::IsPlayerbot(player))
        return false;

    // Nor is anything else nobody is playing: a copy (a bounty hunter chasing
    // somebody through Stranglethorn), or any other character without a client.
    if (IsWithoutAPlayer(player))
        return false;

    // Chest off on the Battlegrounds tab: not counted, not a summoner. World
    // characters start with it off and opt in; tournament characters start on.
    if (!player->WantsGurubashiChest())
        return false;

    if (player->GetMapId() != GURUBASHI_ARENA_MAP_ID)
        return false;

    if (player->IsBeingTeleported())
        return false;

    if (!player->IsAlive())
        return false;

    return player->GetZoneId() == STRANGLETHORN_VALE_ZONE_ID;
}

enum class GurubashiAreaState
{
    Outside,
    BattleRing,
    NonRing
};

GurubashiAreaState GetGurubashiAreaState(Player const* player, uint32 zoneId, uint32 areaId)
{
    if (!player)
        return GurubashiAreaState::Outside;

    if (player->GetMapId() != GURUBASHI_ARENA_MAP_ID)
        return GurubashiAreaState::Outside;

    if (Map const* map = player->FindMap())
        map->GetZoneAndAreaId(player->GetPhaseMask(), zoneId, areaId, player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());

    if (zoneId != STRANGLETHORN_VALE_ZONE_ID)
        return GurubashiAreaState::Outside;

    if (areaId == GURUBASHI_BATTLE_RING_AREA_ID && player->GetPositionZ() <= GURUBASHI_BATTLE_RING_MAX_Z)
        return GurubashiAreaState::BattleRing;

    return GurubashiAreaState::NonRing;
}


void WhisperFromChromi(Player* player, std::string_view message)
{
    if (!player)
        return;

    ObjectGuid chromieGuid = ObjectGuid::Create<HighGuid::Player>(1);
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER_FOREIGN, LANG_UNIVERSAL, chromieGuid, player->GetGUID(), message, 0, "Chromie");
    player->SendDirectMessage(&data);
}

void WhisperRandomExitKillLineFromChromie(Player* player)
{
    if (!player)
        return;

    WhisperFromChromi(player, GURUBASHI_EXIT_KILL_WHISPERS[urand(0, 3)]);
}

void PlayForcedDeathStarfireVisual(Player* player)
{
    if (!player || !player->IsInWorld())
        return;

    SpellInfo const* starfireInfo = sSpellMgr->GetSpellInfo(FORCED_DEATH_STARFIRE_SPELL_ID);
    if (!starfireInfo || !starfireInfo->SpellVisual[0])
        return;

    SpellVisualEntry const* spellVisual = sSpellVisualStore.LookupEntry(starfireInfo->SpellVisual[0]);
    if (!spellVisual)
        return;

    uint32 const visualKit = spellVisual->TargetImpactKit ? spellVisual->TargetImpactKit :
        (spellVisual->ImpactKit ? spellVisual->ImpactKit : spellVisual->CastKit);
    if (!visualKit)
        return;

    player->SendPlaySpellVisual(visualKit);
}

// Chromie's executions: the re-entry and late-entry rules and the exit kill.
// They leave no death chest, wherever the body falls.
void ExecuteByChromie(Player* player)
{
    PlayForcedDeathStarfireVisual(player);
    BarracksHardcore::SetDeathChestSuppressed(player, true);
    Unit::Kill(player, player);
    BarracksHardcore::SetDeathChestSuppressed(player, false);
}

bool HasLivingHostileInGurubashiBattleRing(Player const* player)
{
    if (!player)
        return false;

    std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
    for (auto const& playerPair : ObjectAccessor::GetPlayers())
    {
        Player* other = playerPair.second;
        if (!other || other == player || !other->IsAlive())
            continue;

        if (other->GetMapId() != player->GetMapId() || other->GetZoneId() != STRANGLETHORN_VALE_ZONE_ID)
            continue;

        if (GetGurubashiAreaState(other, other->GetZoneId(), other->GetAreaId()) != GurubashiAreaState::BattleRing)
            continue;

        if (other->HasStealthAura() || other->HasInvisibilityAura())
            continue;

        if (!player->IsInSameRaidWith(other))
            return true;
    }

    return false;
}

// Whether anybody pulled into this chest's fight still stands on the sand. One
// still arriving counts as there.
bool HasLivingParticipantInBattleRing()
{
    for (ObjectGuid const& guid : GetChestParticipants())
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld() || player->IsGameMaster() || !player->IsAlive())
            continue;

        if (player->IsBeingTeleported() ||
            GetGurubashiAreaState(player, player->GetZoneId(), player->GetAreaId()) == GurubashiAreaState::BattleRing)
            return true;
    }

    return false;
}

uint32 CountEligiblePlayers(ObjectGuid* firstEligibleGuid = nullptr)
{
    uint32 playerCount = 0;

    std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
    for (auto const& playerPair : ObjectAccessor::GetPlayers())
    {
        Player* player = playerPair.second;
        if (!IsPlayerEligible(player))
            continue;

        if (firstEligibleGuid && !*firstEligibleGuid)
            *firstEligibleGuid = player->GetGUID();

        ++playerCount;
    }

    return playerCount;
}

Player* FindEligibleSummoner(ObjectGuid preferredGuid)
{
    if (preferredGuid)
        if (Player* player = ObjectAccessor::FindPlayer(preferredGuid))
            if (IsPlayerEligible(player))
                return player;

    std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
    for (auto const& playerPair : ObjectAccessor::GetPlayers())
    {
        Player* player = playerPair.second;
        if (IsPlayerEligible(player))
            return player;
    }

    return nullptr;
}

void YellFromChromie(char const* yellText)
{
    std::unordered_set<Creature*> signaledChromies;

    sMapMgr->DoForAllMaps([&signaledChromies, yellText](Map* map)
    {
        for (auto const& spawnPair : map->GetCreatureBySpawnIdStore())
        {
            if (Creature* creature = spawnPair.second)
            {
                if ((creature->GetEntry() == CHROMIE_ENTRY || creature->GetEntry() == HUB_CHROMIE_ENTRY) &&
                    creature->IsAlive() && signaledChromies.insert(creature).second)
                    creature->Yell(yellText, LANG_UNIVERSAL);
            }
        }
    });
}

Position BuildRandomBattleRingPosition(Player* player)
{
    Position destination = ChestSpawnPosition;

    if (!player)
        return destination;

    constexpr float twoPi = 6.28318530718f;

    for (uint8 attempt = 0; attempt < 8; ++attempt)
    {
        float const angle = frand(0.0f, twoPi);
        float const radius = frand(3.0f, GurubashiShadowSight::MaxSpawnRadius);

        float const x = ChestSpawnPosition.GetPositionX() + std::cos(angle) * radius;
        float const y = ChestSpawnPosition.GetPositionY() + std::sin(angle) * radius;
        float const z = player->GetMap()->GetHeight(player->GetPhaseMask(), x, y, ChestSpawnPosition.GetPositionZ() + 6.0f);

        if (!std::isfinite(z))
            continue;

        destination.Relocate(x, y, z + 0.25f, frand(0.0f, twoPi));
        return destination;
    }

    return destination;
}

bool IsBattleRingPointClearOfPlayers(Map const* map, Position const& position)
{
    if (!map)
        return false;

    std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
    for (auto const& playerPair : ObjectAccessor::GetPlayers())
    {
        Player* player = playerPair.second;
        if (!player || !player->IsInWorld() || !player->IsAlive())
            continue;

        if (player->GetMap() != map || GetGurubashiAreaState(player, player->GetZoneId(), player->GetAreaId()) != GurubashiAreaState::BattleRing)
            continue;

        if (player->GetExactDist2d(position.GetPositionX(), position.GetPositionY()) < GurubashiShadowSight::PlayerClearance)
            return false;
    }

    return true;
}

bool BuildRandomShadowSightPosition(Player* summoner, Position& destination)
{
    if (!summoner || !summoner->GetMap())
        return false;

    constexpr float twoPi = 6.28318530718f;
    Map* map = summoner->GetMap();

    for (uint8 attempt = 0; attempt < GurubashiShadowSight::SpawnAttempts; ++attempt)
    {
        float const angle = frand(0.0f, twoPi);
        // sqrt keeps selection uniform across the circular battle-ring surface.
        float const radius = std::sqrt(frand(0.0f, 1.0f)) * GurubashiShadowSight::MaxSpawnRadius;
        float const x = ChestSpawnPosition.GetPositionX() + std::cos(angle) * radius;
        float const y = ChestSpawnPosition.GetPositionY() + std::sin(angle) * radius;
        float const z = map->GetHeight(summoner->GetPhaseMask(), x, y, ChestSpawnPosition.GetPositionZ() + 6.0f);

        if (!std::isfinite(z))
            continue;

        Position candidate(x, y, z + 0.25f, frand(0.0f, twoPi));
        if (!IsBattleRingPointClearOfPlayers(map, candidate))
            continue;

        destination = candidate;
        return true;
    }

    return false;
}

void TeleportStranglethornPlayersToBattleRing()
{
    std::vector<ObjectGuid> playersToTeleport;
    std::vector<ObjectGuid> teleportedPlayers;
    std::vector<ObjectGuid> alreadyInRing;

    {
        std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
        for (auto const& playerPair : ObjectAccessor::GetPlayers())
        {
            // Nobody is taken off a gryphon for this. A player teleported while
            // in flight keeps UNIT_STATE_IN_FLIGHT, and Unit.h defines
            //
            //     UNIT_STATE_UNATTACKABLE = UNIT_STATE_IN_FLIGHT
            //
            // so they arrive unattackable BY DEFINITION, unable to move (the same
            // state sits inside UNIT_STATE_NOT_MOVE) and still sitting on the
            // mount, their flight generator still pointed at a landing pad in
            // another zone. Ending the flight for them would be worse than
            // skipping them: a bot that paid for a trip should get the trip.
            Player* player = playerPair.second;
            if (!player || !player->IsInWorld() || player->IsBeingTeleported() ||
                !player->IsAlive() || player->IsInFlight())
                continue;

            // Whoever stands on the sand as the chest appears is in this fight,
            // pulled in or not (the chest off, a bot). The rule against coming in
            // late would otherwise execute them where they stood.
            if (GetGurubashiAreaState(player, player->GetZoneId(), player->GetAreaId()) == GurubashiAreaState::BattleRing)
                alreadyInRing.push_back(player->GetGUID());

            // And the fleet is not dragged into the ring. Bots live in
            // Stranglethorn permanently, so this emptied the whole band into the
            // arena on the hour, every hour, and each one arrived stripped of
            // its group and its cooldowns for a fight it was never in.
            if (BarracksHardcore::IsPlayerbot(player) || IsWithoutAPlayer(player))
                continue;

            // Nor anyone with the chest off on the Battlegrounds tab (every
            // world character until it opts in) - a character levelling in
            // Stranglethorn can keep levelling.
            if (!player->WantsGurubashiChest())
                continue;

            if (player->GetMapId() != GURUBASHI_ARENA_MAP_ID || player->GetZoneId() != STRANGLETHORN_VALE_ZONE_ID)
                continue;

            playersToTeleport.push_back(player->GetGUID());
        }
    }

    for (ObjectGuid const& guid : playersToTeleport)
    {
        // Re-checked rather than trusted: the list was built under the player
        // lock, and anyone on it may have died, left or boarded a flight since.
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld() || player->IsBeingTeleported() ||
            !player->IsAlive() || player->IsInFlight())
            continue;

        if (player->GetGroup())
            player->RemoveFromGroup();

        player->CastSpell(player, TELEPORT_VISUAL_SPELL, TRIGGERED_FULL_MASK);
        Position const destination = BuildRandomBattleRingPosition(player);
        player->NearTeleportTo(destination.GetPositionX(), destination.GetPositionY(), destination.GetPositionZ(), destination.GetOrientation(), true);
        player->SetFullHealth();
        for (Powers powerType = POWER_MANA; powerType < MAX_POWERS; powerType = Powers(powerType + 1))
            if (int32 maxPower = player->GetMaxPower(powerType); maxPower > 0)
                player->SetPower(powerType, maxPower);
        player->RemoveArenaSpellCooldowns(true);
        player->CastSpell(player, TELEPORT_VISUAL_SPELL, TRIGGERED_FULL_MASK);
        teleportedPlayers.push_back(guid);
    }

    teleportedPlayers.insert(teleportedPlayers.end(), alreadyInRing.begin(), alreadyInRing.end());
    MarkChestParticipants(teleportedPlayers);
}
bool IsChestGuidActiveInWorld(ObjectGuid chestGuid)
{
    if (!chestGuid)
        return false;

    bool found = false;
    sMapMgr->DoForAllMaps([&](Map* map)
    {
        if (found)
            return;

        if (GameObject* chest = map->GetGameObject(chestGuid))
            found = chest->IsInWorld();
    });

    return found;
}

}

class go_custom_gurubashi_hourly_chest : public GameObjectScript
{
public:
    go_custom_gurubashi_hourly_chest() : GameObjectScript("go_custom_gurubashi_hourly_chest") { }

    struct go_custom_gurubashi_hourly_chestAI : public GameObjectAI
    {
        go_custom_gurubashi_hourly_chestAI(GameObject* go) : GameObjectAI(go) { }

        void OnLootStateChanged(uint32 state, Unit* unit) override
        {
            if (state != GO_ACTIVATED)
                return;

            if (_rewardGranted)
                return;

            Player* player = unit ? unit->ToPlayer() : nullptr;
            if (!player)
                return;

            // The Legionnaire Mark of Honor, whichever item id this realm
            // gives it (Centurion.Marks.RestoredEntry).
            uint32 const markEntry = Trinity::Custom::GetRestoredMarkEntry();
            uint32 const rewardCount = GetChestMarkRewardCount();
            ItemPosCountVec dest;
            if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, markEntry, rewardCount) != EQUIP_ERR_OK)
            {
                player->SendEquipError(EQUIP_ERR_INVENTORY_FULL, nullptr, nullptr);
                me->SetLootState(GO_READY);
                return;
            }

            if (Item* item = player->StoreNewItem(dest, markEntry, true))
                player->SendNewItem(item, rewardCount, true, false);

            _rewardGranted = true;
            ClearChestDeathLockouts();
            ClearChestParticipants();
            StopGurubashiShadowSightSpawns();
            me->DespawnOrUnsummon();
        }

    private:
        bool _rewardGranted = false;
    };

    GameObjectAI* GetAI(GameObject* go) const override
    {
        return new go_custom_gurubashi_hourly_chestAI(go);
    }
};

enum class SpawnResult
{
    Success,
    NotEnoughPlayers,
    NoEligiblePlayers,
    MapNotAvailable,
    ChestAlreadyActive
};

class gurubashi_arena_hourly_event : public WorldScript
{
public:
    gurubashi_arena_hourly_event() : WorldScript("gurubashi_arena_hourly_event")
    {
        s_Instance = this;
    }

    ~gurubashi_arena_hourly_event() override
    {
        if (s_Instance == this)
            s_Instance = nullptr;
    }

    void OnStartup() override
    {
        ScheduleNextCheck(CalculateDelayUntilNextHour(true));
    }

    void OnShutdown() override
    {
        _scheduler.CancelAll();
        StopShadowSightSpawns();
        _currentChestGuid.Clear();
        _nextCheckTimeMs = 0;
        _nextCheckTime = 0;
        _chestExpiresAt = 0;
        _lastEligibleCount = 0;
        _chestActive = false;
        _ringLocked = false;
        _ringOpenYellPending = false;
        ClearChestDeathLockouts();
        ClearChestParticipants();
        PublishClock();
    }

    void OnUpdate(uint32 diff) override
    {
        _scheduler.Update(diff);
        _shadowSightScheduler.Update(diff);
        DespawnTriggeredShadowSights();

        // The summon's own despawn timer does not run: AttemptSpawn hands the chest
        // to everyone with SetRespawnTime(0), which switches it off, so the chest
        // used to stay until somebody looted it. Its lifetime is kept here instead,
        // and it is what the Battlegrounds-tab timer counts down to.
        if (_chestActive && _chestExpiresAt && GameTime::GetGameTime() >= _chestExpiresAt)
            DespawnChest();

        if (_chestActive && !IsChestGuidActiveInWorld(_currentChestGuid))
        {
            _currentChestGuid.Clear();
            _chestActive = false;
            _chestExpiresAt = 0;
            StopShadowSightSpawns();
            ClearChestDeathLockouts();
            ClearChestParticipants();
            OpenRing();
            PublishClock();
        }

        // Everybody who was pulled in is dead or gone - two last fighters killing
        // each other at once used to leave the chest standing with every one of them
        // locked out. The ring opens to all and the chest stays up for the taking.
        if (IsRingLocked())
        {
            _ringEmptyCheckMs += diff;
            if (_ringEmptyCheckMs >= RING_EMPTY_CHECK_MS)
            {
                _ringEmptyCheckMs = 0;
                if (GameTime::GetGameTime() >= _chestSpawnedAt + RING_EMPTY_GRACE.count() && !HasLivingParticipantInBattleRing())
                    OpenRing();
            }
        }

        // Every way the ring opens ends here, looting included, which happens on the
        // chest's map thread; the yell walks every map, so it waits for this thread.
        if (_ringOpenYellPending.exchange(false))
            YellFromChromie(GURUBASHI_RING_OPEN_YELL);
    }

    static gurubashi_arena_hourly_event* GetInstance()
    {
        return s_Instance;
    }

    uint32 GetLastEligibleCount() const
    {
        return _lastEligibleCount;
    }

    std::chrono::milliseconds GetTimeUntilNextScan() const
    {
        if (!_nextCheckTimeMs)
            return std::chrono::milliseconds::zero();

        uint32 const nowMs = GameTime::GetGameTimeMS();
        if (_nextCheckTimeMs <= nowMs)
            return std::chrono::milliseconds::zero();

        return std::chrono::milliseconds(_nextCheckTimeMs - nowMs);
    }

    SpawnResult ForceSpawn()
    {
        return AttemptSpawn(true);
    }

    bool IsChestActive() const
    {
        return _currentChestGuid && _chestActive;
    }

    // While the chest is up and the ring locked, only the players pulled in may be
    // on the sand and a death there keeps them out. It opens to all when the chest
    // is looted or despawns, or when none of those players still stands in it.
    bool IsRingLocked() const
    {
        return IsChestActive() && _ringLocked;
    }

    time_t GetChestExpiresAt() const
    {
        return _chestExpiresAt;
    }

    void OnChestLooted()
    {
        _currentChestGuid.Clear();
        _chestActive = false;
        _chestExpiresAt = 0;
        StopShadowSightSpawns();
        OpenRing();
        PublishClock();
    }

private:
    static std::chrono::milliseconds CalculateDelayUntilNextHour(bool allowImmediate)
    {
        time_t const now = GameTime::GetGameTime();
        uint32 const secondsIntoHour = uint32(now % HOUR);

        if (secondsIntoHour == 0)
            return allowImmediate ? std::chrono::milliseconds::zero() : CHECK_INTERVAL;

        uint32 const secondsUntilNextHour = HOUR - secondsIntoHour;
        return std::chrono::milliseconds(secondsUntilNextHour * IN_MILLISECONDS);
    }

    static bool IsEightPmServerTime()
    {
        time_t const now = GameTime::GetGameTime();
        tm localTime {};
#ifdef _WIN32
        localtime_s(&localTime, &now);
#else
        localtime_r(&now, &localTime);
#endif
        return localTime.tm_hour == 21;
    }

    // Tell the Battlegrounds-tab timer (Tournament::SendGurubashiChestTimer).
    void PublishClock() const
    {
        Tournament::SetGurubashiChestClock(_nextCheckTime, _chestActive ? _chestExpiresAt : 0);
    }

    // Lifts the chest battle's rules. Callable from the chest's map thread: the
    // lockout sets have their own lock, and the yell is left to OnUpdate.
    void OpenRing()
    {
        if (!_ringLocked.exchange(false))
            return;

        ClearChestDeathLockouts();
        ClearChestParticipants();
        _ringOpenYellPending = true;
    }

    void DespawnChest()
    {
        ObjectGuid const chestGuid = _currentChestGuid;
        sMapMgr->DoForAllMaps([&chestGuid](Map* map)
        {
            if (GameObject* chest = map->GetGameObject(chestGuid))
                chest->DespawnOrUnsummon();
        });

        _currentChestGuid.Clear();
        _chestActive = false;
        _chestExpiresAt = 0;
        StopShadowSightSpawns();
        ClearChestDeathLockouts();
        ClearChestParticipants();
        OpenRing();
        PublishClock();
    }

    void ScheduleNextCheck(std::chrono::milliseconds delay)
    {
        _nextCheckTimeMs = GameTime::GetGameTimeMS() + static_cast<uint32>(delay.count());
        _nextCheckTime = GameTime::GetGameTime() + time_t(std::chrono::duration_cast<std::chrono::seconds>(delay).count());
        PublishClock();
        _scheduler.Schedule(delay, [this](TaskContext /*context*/)
        {
            AttemptSpawn(false);
            ScheduleNextCheck(CalculateDelayUntilNextHour(false));
        });
    }

    SpawnResult AttemptSpawn(bool force)
    {
        ObjectGuid summonerGuid;
        uint32 const playerCount = CountEligiblePlayers(&summonerGuid);
        _lastEligibleCount = playerCount;

        bool const bypassPlayerRequirement = !force && IsEightPmServerTime();
        if (!force && !bypassPlayerRequirement && playerCount < REQUIRED_PLAYER_COUNT)
            return SpawnResult::NotEnoughPlayers;

        Player* summoner = FindEligibleSummoner(summonerGuid);
        if (!summoner || !summoner->IsInWorld())
            return SpawnResult::NoEligiblePlayers;

        Map* map = summoner->GetMap();
        if (!map)
            return SpawnResult::MapNotAvailable;

        if (GameObject* existing = _currentChestGuid ? map->GetGameObject(_currentChestGuid) : nullptr)
        {
            if (existing->IsInWorld())
                return SpawnResult::ChestAlreadyActive;

            _currentChestGuid.Clear();
            _chestActive = false;
            _chestExpiresAt = 0;
            _ringLocked = false;
            StopShadowSightSpawns();
            ClearChestDeathLockouts();
            ClearChestParticipants();
        }

        if (GameObject* chest = summoner->SummonGameObject(GURUBASHI_CHEST_ENTRY, ChestSpawnPosition, QuaternionData::fromEulerAnglesZYX(ChestSpawnPosition.GetOrientation(), 0.f, 0.f), CHEST_DESPAWN_TIME))
        {
            // Clear temporary ownership so all players in the arena can interact with the chest.
            summoner->RemoveGameObject(chest, false);
            chest->SetRespawnTime(0);
            _currentChestGuid = chest->GetGUID();
            _chestActive = true;
            _chestSpawnedAt = GameTime::GetGameTime();
            _chestExpiresAt = _chestSpawnedAt + CHEST_DESPAWN_TIME.count();
            _ringLocked = true;
            _ringEmptyCheckMs = 0;
            PublishClock();
            ClearChestDeathLockouts();
            TeleportStranglethornPlayersToBattleRing();
            ScheduleShadowSightSpawns();
            YellFromChromie(GURUBASHI_CHEST_APPEARED_YELL);
            return SpawnResult::Success;
        }

        return SpawnResult::MapNotAvailable;
    }

    void ScheduleShadowSightSpawns()
    {
        _shadowSightScheduler.CancelAll();
        _shadowSightScheduler.Schedule(GurubashiShadowSight::RespawnInterval, [this](TaskContext context)
        {
            if (!IsChestActive())
                return;

            AttemptShadowSightSpawn();
            context.Repeat(GurubashiShadowSight::RespawnInterval);
        });
    }

    void StopShadowSightSpawns()
    {
        _shadowSightScheduler.CancelAll();
        DespawnShadowSights();
    }

    void DespawnShadowSights()
    {
        if (_shadowSightGuids.empty())
            return;

        std::vector<ObjectGuid> shadowSightGuids = std::move(_shadowSightGuids);
        _shadowSightGuids.clear();

        sMapMgr->DoForAllMaps([&shadowSightGuids](Map* map)
        {
            for (ObjectGuid const& guid : shadowSightGuids)
                if (GameObject* shadowSight = map->GetGameObject(guid))
                    shadowSight->DespawnOrUnsummon();
        });
    }


    void DespawnPickedUpShadowSight(GameObject* shadowSight, Player* triggerPlayer)
    {
        if (!shadowSight || !shadowSight->IsInWorld())
            return;

        if (triggerPlayer)
            if (GameObjectTemplate const* goInfo = shadowSight->GetGOInfo())
                if (goInfo->type == GAMEOBJECT_TYPE_TRAP && goInfo->trap.spellId)
                    shadowSight->CastSpell(triggerPlayer, goInfo->trap.spellId);

        ObjectGuid const shadowSightGuid = shadowSight->GetGUID();
        shadowSight->DespawnOrUnsummon();
        _shadowSightGuids.erase(std::remove(_shadowSightGuids.begin(), _shadowSightGuids.end(), shadowSightGuid), _shadowSightGuids.end());
    }

    void DespawnTriggeredShadowSights()
    {
        if (!_chestActive)
            return;

        std::vector<ObjectGuid> playerGuids;
        {
            std::shared_lock<std::shared_mutex> guard(*HashMapHolder<Player>::GetLock());
            for (auto const& playerPair : ObjectAccessor::GetPlayers())
            {
                Player* player = playerPair.second;
                if (!IsPlayerEligible(player))
                    continue;

                playerGuids.push_back(player->GetGUID());
            }
        }

        for (ObjectGuid const& playerGuid : playerGuids)
        {
            Player* player = ObjectAccessor::FindPlayer(playerGuid);
            if (!IsPlayerEligible(player))
                continue;

            if (GameObject* shadowSight = player->FindNearestGameObject(GurubashiShadowSight::Entry, GurubashiShadowSight::TriggerRadius))
                DespawnPickedUpShadowSight(shadowSight, player);
        }

        PruneShadowSightGuids();
    }

    void PruneShadowSightGuids()
    {
        _shadowSightGuids.erase(std::remove_if(_shadowSightGuids.begin(), _shadowSightGuids.end(), [](ObjectGuid const& guid)
        {
            bool active = false;
            sMapMgr->DoForAllMaps([&](Map* map)
            {
                if (active)
                    return;

                if (GameObject* shadowSight = map->GetGameObject(guid))
                    active = shadowSight->IsInWorld();
            });
            return !active;
        }), _shadowSightGuids.end());
    }

    void AttemptShadowSightSpawn()
    {
        PruneShadowSightGuids();

        ObjectGuid summonerGuid;
        CountEligiblePlayers(&summonerGuid);
        Player* summoner = FindEligibleSummoner(summonerGuid);
        if (!summoner || !summoner->IsInWorld())
            return;

        Position shadowSightPosition;
        if (!BuildRandomShadowSightPosition(summoner, shadowSightPosition))
            return;

        DespawnShadowSights();

        if (GameObject* shadowSight = summoner->SummonGameObject(GurubashiShadowSight::Entry, shadowSightPosition, QuaternionData::fromEulerAnglesZYX(shadowSightPosition.GetOrientation(), 0.f, 0.f), GurubashiShadowSight::DespawnTime))
        {
            summoner->RemoveGameObject(shadowSight, false);
            shadowSight->SetRespawnTime(0);
            _shadowSightGuids.push_back(shadowSight->GetGUID());
        }
    }

    TaskScheduler _scheduler;
    TaskScheduler _shadowSightScheduler;
    ObjectGuid _currentChestGuid;
    uint32 _nextCheckTimeMs = 0;
    time_t _nextCheckTime = 0;
    time_t _chestSpawnedAt = 0;
    time_t _chestExpiresAt = 0;
    std::atomic<bool> _ringLocked{ false };
    std::atomic<bool> _ringOpenYellPending{ false };
    uint32 _ringEmptyCheckMs = 0;
    bool _chestActive = false;
    uint32 _lastEligibleCount = 0;
    std::vector<ObjectGuid> _shadowSightGuids;

    static gurubashi_arena_hourly_event* s_Instance;
};

gurubashi_arena_hourly_event* gurubashi_arena_hourly_event::s_Instance = nullptr;

namespace
{
void StopGurubashiShadowSightSpawns()
{
    if (gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance())
        event->OnChestLooted();
}
}

namespace
{
std::mutex g_GurubashiTrackedPlayersMutex;
std::unordered_set<ObjectGuid> g_GurubashiTrackedPlayers;
std::unordered_set<ObjectGuid> g_GurubashiChestDeathLockouts;
std::unordered_set<ObjectGuid> g_GurubashiChestParticipants;

bool IsChestDeathLockoutActive(ObjectGuid guid)
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    return g_GurubashiChestDeathLockouts.find(guid) != g_GurubashiChestDeathLockouts.end();
}

void MarkChestDeathLockout(ObjectGuid guid)
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    g_GurubashiChestDeathLockouts.insert(guid);
}

void ClearChestDeathLockouts()
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    g_GurubashiChestDeathLockouts.clear();
}

void ClearChestParticipants()
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    g_GurubashiChestParticipants.clear();
}

void MarkChestParticipants(std::vector<ObjectGuid> const& participantGuids)
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    g_GurubashiChestParticipants.clear();

    for (ObjectGuid const& guid : participantGuids)
        g_GurubashiChestParticipants.insert(guid);
}

bool IsChestParticipant(ObjectGuid guid)
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    return g_GurubashiChestParticipants.find(guid) != g_GurubashiChestParticipants.end();
}

std::vector<ObjectGuid> GetChestParticipants()
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    return std::vector<ObjectGuid>(g_GurubashiChestParticipants.begin(), g_GurubashiChestParticipants.end());
}


bool ShouldTrackGurubashiPlayer(Player const* player)
{
    return player && player->IsInWorld() && player->GetMapId() == GURUBASHI_ARENA_MAP_ID && player->GetZoneId() == STRANGLETHORN_VALE_ZONE_ID;
}

// Where a player gets their PvP consumable charges topped back up.
//
// Deliberately NOT ShouldTrackGurubashiPlayer, even though that is what the refresh
// used to ask. That predicate is the whole of Stranglethorn Vale - it drives the
// arena exit enforcer, which has to watch people walk towards the ring from a long
// way off - and it handed out free charges to anybody questing in the jungle. The
// arena is BarracksHardcore::IsInGurubashiArena: the grounds, the catacombs and the
// sand, and nothing outside the bowl.
//
// Config rather than code for two reasons: both realms build one branch and only L+
// has malls, so a hardcoded list would change B+ too; and a mall can move or gain a
// floor without anybody wanting a rebuild for it.
//
// Matched against BOTH the zone and the area id, so one entry can name a whole zone
// (25, Blackrock Mountain) or a single area inside a much bigger one (4024, Coldarra,
// which sits inside Borean Tundra - matching its zone would cover the entire
// continent's worth of tundra instead of the mall).
std::mutex g_PvpConsumableRestoreAreasMutex;
std::unordered_set<uint32> g_PvpConsumableRestoreAreas;

void LoadPvpConsumableRestoreAreas()
{
    std::string const configured = sConfigMgr->GetStringDefault("Centurion.PvpConsumableRestore.AreaIds", "");

    std::unordered_set<uint32> parsed;
    for (std::string_view token : Trinity::Tokenize(configured, ',', false))
        if (Optional<uint32> const value = Trinity::StringTo<uint32>(token))
            if (*value)
                parsed.insert(*value);

    std::lock_guard<std::mutex> lock(g_PvpConsumableRestoreAreasMutex);
    g_PvpConsumableRestoreAreas = std::move(parsed);
}

bool IsInPvpConsumableRestoreArea(Player const* player)
{
    if (!player || !player->IsInWorld())
        return false;

    // The arena tops EVERYBODY up - world characters included, and deliberately
    // above the mode test below.
    //
    // The malls are the tournament's own ground and a world character has no
    // business being resupplied there. The Gurubashi Arena is the one place on
    // the realm where the two modes fight each other, and a fight where one side's
    // vials refill and the other's do not is not a fight. Gurubashi also keeps
    // working with nothing configured, so B+ still has it.
    if (BarracksHardcore::IsInGurubashiArena(player))
        return true;

    // The configured malls are Legionnaire+'s tournament grounds: on a realm with
    // character modes only tournament characters are topped up there.
    if (Tournament::IsEnabled() && !Tournament::IsTournamentCharacter(player))
        return false;

    // The set is rebuilt on the world thread by OnConfigLoad while this is read from
    // whichever map thread owns the player, so the read is locked. It is cheap to
    // hold: the callers are login, map change, zone change, and the arena scan,
    // which reaches this line only for the handful of people in Stranglethorn who
    // are not in the bowl - everyone inside it has already returned above.
    std::lock_guard<std::mutex> lock(g_PvpConsumableRestoreAreasMutex);
    if (g_PvpConsumableRestoreAreas.empty())
        return false;

    return g_PvpConsumableRestoreAreas.count(player->GetAreaId()) != 0
        || g_PvpConsumableRestoreAreas.count(player->GetZoneId()) != 0;
}

bool HasBelowMaxCharges(Item const* item)
{
    if (!item)
        return false;

    ItemTemplate const* itemTemplate = item->GetTemplate();
    if (!itemTemplate || itemTemplate->ItemLimitCategory != PVP_CONSUMABLE_ITEM_LIMIT_CATEGORY)
        return false;

    for (uint8 spellIndex = 0; spellIndex < MAX_ITEM_PROTO_SPELLS; ++spellIndex)
    {
        int32 const maxCharges = itemTemplate->Spells[spellIndex].SpellCharges;
        if (maxCharges == 0)
            continue;

        int32 const currentCharges = item->GetSpellCharges(spellIndex);
        bool const isBelowMaxCharges = (maxCharges > 0) ? (currentCharges < maxCharges) : (currentCharges > maxCharges);
        if (isBelowMaxCharges)
            return true;
    }

    return false;
}

bool RestoreItemCharges(Player* owner, uint8 bagSlot, uint8 slot)
{
    if (!owner)
        return false;

    Item* item = owner->GetItemByPos(bagSlot, slot);
    if (!HasBelowMaxCharges(item))
        return false;

    uint32 const itemEntry = item->GetEntry();
    int32 const randomPropertyId = item->GetItemRandomPropertyId();

    owner->DestroyItem(bagSlot, slot, true);

    ItemPosCountVec dest;
    if (owner->CanStoreNewItem(bagSlot, slot, dest, itemEntry, 1) != EQUIP_ERR_OK)
        return false;

    owner->StoreNewItem(dest, itemEntry, true, randomPropertyId);
    return true;
}

bool RestorePvpConsumableCharges(Player* player)
{
    if (!player)
        return false;

    std::vector<std::pair<uint8, uint8>> itemsToRestore;

    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        if (HasBelowMaxCharges(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)))
            itemsToRestore.emplace_back(INVENTORY_SLOT_BAG_0, slot);

    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        if (Bag* bag = player->GetBagByPos(bagSlot))
            for (uint8 slot = 0; slot < bag->GetBagSize(); ++slot)
                if (HasBelowMaxCharges(bag->GetItemByPos(slot)))
                    itemsToRestore.emplace_back(bagSlot, slot);

    bool restoredAny = false;
    for (auto const& [bagSlot, slot] : itemsToRestore)
        restoredAny = RestoreItemCharges(player, bagSlot, slot) || restoredAny;

    return restoredAny;
}

void UpdateGurubashiPlayerTracking(Player* player)
{
    if (!player)
        return;

    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    if (ShouldTrackGurubashiPlayer(player))
        g_GurubashiTrackedPlayers.insert(player->GetGUID());
    else
        g_GurubashiTrackedPlayers.erase(player->GetGUID());
}

void RemoveGurubashiPlayerTracking(ObjectGuid guid)
{
    std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
    g_GurubashiTrackedPlayers.erase(guid);
}

void RefreshPvpConsumablesIfInRestoreArea(Player* player)
{
    if (!IsInPvpConsumableRestoreArea(player))
        return;

    if (RestorePvpConsumableCharges(player))
        WhisperFromChromi(player, "Your PvP consumable charges have been restored.");
}
}

class gurubashi_arena_exit_tracker : public PlayerScript
{
public:
    gurubashi_arena_exit_tracker() : PlayerScript("gurubashi_arena_exit_tracker") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        RefreshPvpConsumablesIfInRestoreArea(player);
        UpdateGurubashiPlayerTracking(player);
    }

    void OnMapChanged(Player* player) override
    {
        RefreshPvpConsumablesIfInRestoreArea(player);
        UpdateGurubashiPlayerTracking(player);
    }

    void OnUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override
    {
        RefreshPvpConsumablesIfInRestoreArea(player);
        UpdateGurubashiPlayerTracking(player);
    }

    void OnLogout(Player* player) override
    {
        if (player)
            RemoveGurubashiPlayerTracking(player->GetGUID());
    }

    void OnPVPKill(Player* /*killer*/, Player* killed) override
    {
        gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance();
        if (!killed || !event || !event->IsRingLocked())
            return;

        GurubashiAreaState const areaState = GetGurubashiAreaState(killed, killed->GetZoneId(), killed->GetAreaId());
        if (areaState == GurubashiAreaState::BattleRing)
            MarkChestDeathLockout(killed->GetGUID());
    }

    void OnPlayerKilledByCreature(Creature* /*killer*/, Player* killed) override
    {
        gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance();
        if (!killed || !event || !event->IsRingLocked())
            return;

        GurubashiAreaState const areaState = GetGurubashiAreaState(killed, killed->GetZoneId(), killed->GetAreaId());
        if (areaState == GurubashiAreaState::BattleRing)
            MarkChestDeathLockout(killed->GetGUID());
    }

    void OnPlayerRepop(Player* player) override
    {
        gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance();
        if (!player || !event || !event->IsRingLocked() || !IsChestDeathLockoutActive(player->GetGUID()))
            return;

        WhisperFromChromi(player, GURUBASHI_REENTRY_RULE_WHISPER);
    }
};

class gurubashi_arena_exit_enforcer : public WorldScript
{
public:
    gurubashi_arena_exit_enforcer() : WorldScript("gurubashi_arena_exit_enforcer") { }

    // Reloadable on purpose: `.reload config` picks up a new mall without a restart.
    void OnConfigLoad(bool /*reload*/) override
    {
        LoadPvpConsumableRestoreAreas();
    }

    void OnUpdate(uint32 diff) override
    {
        _scanAccumulator += diff;
        if (_scanAccumulator < _scanIntervalMs)
            return;

        _scanAccumulator = 0;

        std::vector<ObjectGuid> trackedPlayers;
        {
            std::lock_guard<std::mutex> lock(g_GurubashiTrackedPlayersMutex);
            trackedPlayers.reserve(g_GurubashiTrackedPlayers.size());
            for (ObjectGuid const& guid : g_GurubashiTrackedPlayers)
                trackedPlayers.push_back(guid);
        }

        std::unordered_set<ObjectGuid> processedPlayers;
        processedPlayers.reserve(trackedPlayers.size());

        for (ObjectGuid const& guid : trackedPlayers)
        {
            Player* player = ObjectAccessor::FindPlayer(guid);
            if (!player || !player->IsInWorld())
            {
                RemoveGurubashiPlayerTracking(guid);
                _trackedPlayers.erase(guid);
                continue;
            }

            if (!ShouldTrackGurubashiPlayer(player))
            {
                UpdateGurubashiPlayerTracking(player);
                _trackedPlayers.erase(guid);
                continue;
            }

            processedPlayers.insert(guid);

            TrackedState& tracked = _trackedPlayers[guid];
            Position const currentPosition = player->GetPosition();
            GurubashiAreaState const currentState = GetGurubashiAreaState(player, player->GetZoneId(), player->GetAreaId());

            gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance();
            bool const ringLocked = event && event->IsRingLocked();
            if (ringLocked && IsChestDeathLockoutActive(guid) && currentState == GurubashiAreaState::BattleRing && player->IsAlive() && !player->IsGameMaster())
            {
                ExecuteByChromie(player);
                WhisperFromChromi(player, GURUBASHI_REENTRY_RULE_WHISPER);
            }
            else if (ringLocked && currentState == GurubashiAreaState::BattleRing && player->IsAlive() && !player->IsGameMaster() && !IsChestParticipant(guid))
            {
                ExecuteByChromie(player);
                WhisperFromChromi(player, GURUBASHI_LATE_ENTRY_RULE_WHISPER);
                MarkChestDeathLockout(guid);
            }

            if (tracked.HasPosition)
            {
                float const distance2d = tracked.LastPosition.GetExactDist2d(currentPosition);
                bool const isTeleportTransition = player->IsBeingTeleported() || tracked.MapId != player->GetMapId() || distance2d > 45.0f;
                bool const crossedBattleRingBoundary =
                    tracked.AreaState == GurubashiAreaState::BattleRing && currentState == GurubashiAreaState::NonRing;

                if (crossedBattleRingBoundary && !isTeleportTransition && !player->IsGameMaster() && player->IsAlive() &&
                    HasLivingHostileInGurubashiBattleRing(player))
                {
                    ExecuteByChromie(player);
                    MarkChestDeathLockout(guid);

                    WhisperRandomExitKillLineFromChromie(player);
                }
            }

            // Walking in through the gate is an AREA change inside Stranglethorn,
            // and an area change fires no script hook - PlayerScript::OnUpdateZone
            // only runs when the ZONE moves. So while the top-up was the whole of
            // Stranglethorn the border did the work, and now that it is the arena
            // alone this scan is what notices somebody arriving. Login, teleport
            // and map change still come in through the tracker's own hooks.
            //
            // On the EDGE and nowhere else: charges that refilled themselves while
            // the fight was still going would not be charges at all. A fresh entry
            // starts outside, so anyone already standing in the bowl when this first
            // sees them is topped up once and then left alone.
            bool const inRestoreArea = IsInPvpConsumableRestoreArea(player);
            if (inRestoreArea && !tracked.InRestoreArea)
                RefreshPvpConsumablesIfInRestoreArea(player);

            tracked.InRestoreArea = inRestoreArea;
            tracked.AreaState = currentState;
            tracked.LastPosition = currentPosition;
            tracked.MapId = player->GetMapId();
            tracked.HasPosition = true;
        }

        for (auto itr = _trackedPlayers.begin(); itr != _trackedPlayers.end();)
            if (processedPlayers.find(itr->first) == processedPlayers.end())
                itr = _trackedPlayers.erase(itr);
            else
                ++itr;
    }

private:
    struct TrackedState
    {
        GurubashiAreaState AreaState = GurubashiAreaState::Outside;
        Position LastPosition;
        uint32 MapId = 0;
        bool HasPosition = false;
        bool InRestoreArea = false;
    };

    std::unordered_map<ObjectGuid, TrackedState> _trackedPlayers;
    uint32 _scanAccumulator = 0;
    static constexpr uint32 _scanIntervalMs = 250;
};


namespace
{
using namespace Trinity::ChatCommands;

std::string FormatDuration(std::chrono::milliseconds duration)
{
    if (duration <= std::chrono::milliseconds::zero())
        return "0s";

    uint64 seconds = std::chrono::duration_cast<std::chrono::seconds>(duration).count();
    if (duration.count() % 1000)
        ++seconds;

    return secsToTimeString(seconds, TimeFormat::ShortText, false);
}

class gurubashi_arena_commands : public CommandScript
{
public:
    gurubashi_arena_commands() : CommandScript("gurubashi_arena_commands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable gurubashiCommandTable =
        {
            { "status", HandleStatus, rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "scan",   HandleScan,   rbac::RBAC_PERM_COMMAND_GM, Console::Yes },
            { "force",  HandleForce,  rbac::RBAC_PERM_COMMAND_GM, Console::Yes }
        };

        static ChatCommandTable rootTable =
        {
            { "gurubashi", gurubashiCommandTable }
        };

        return rootTable;
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        if (gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance())
        {
            handler->PSendSysMessage("Last eligible players counted: %u", event->GetLastEligibleCount());
            handler->PSendSysMessage("Next automatic scan in: %s", FormatDuration(event->GetTimeUntilNextScan()).c_str());
            if (event->IsChestActive() && event->GetChestExpiresAt())
                handler->PSendSysMessage("Chest despawns in: %s", FormatDuration(std::chrono::seconds(std::max<time_t>(0, event->GetChestExpiresAt() - GameTime::GetGameTime()))).c_str());
            handler->PSendSysMessage("Battle Ring: %s", event->IsRingLocked() ? "locked to the chest battle" : "open to all");
            return true;
        }

        handler->SendSysMessage("Gurubashi arena event script is not initialized.");
        handler->SetSentErrorMessage(true);
        return false;
    }

    static bool HandleScan(ChatHandler* handler)
    {
        uint32 const count = CountEligiblePlayers();
        handler->PSendSysMessage("Currently %u eligible players are in Stranglethorn Vale.", count);
        return true;
    }

    static bool HandleForce(ChatHandler* handler)
    {
        gurubashi_arena_hourly_event* event = gurubashi_arena_hourly_event::GetInstance();
        if (!event)
        {
            handler->SendSysMessage("Gurubashi arena event script is not initialized.");
            handler->SetSentErrorMessage(true);
            return false;
        }

        switch (event->ForceSpawn())
        {
            case SpawnResult::Success:
                handler->SendSysMessage("Gurubashi chest spawned.");
                return true;
            case SpawnResult::ChestAlreadyActive:
                handler->SendSysMessage("A Gurubashi chest is already active.");
                return false;
            case SpawnResult::NoEligiblePlayers:
                handler->SendSysMessage("No eligible players are currently in Stranglethorn Vale to anchor the spawn.");
                handler->SetSentErrorMessage(true);
                return false;
            case SpawnResult::MapNotAvailable:
                handler->SendSysMessage("Unable to access the map to spawn the chest.");
                handler->SetSentErrorMessage(true);
                return false;
            case SpawnResult::NotEnoughPlayers:
            default:
                handler->SendSysMessage("Force spawn failed for an unknown reason.");
                handler->SetSentErrorMessage(true);
                return false;
        }
    }
};
}

void AddSC_custom_gurubashi_arena()
{
    new go_custom_gurubashi_hourly_chest();
    new gurubashi_arena_hourly_event();
    new gurubashi_arena_exit_tracker();
    new gurubashi_arena_exit_enforcer();
    new gurubashi_arena_commands();
}
