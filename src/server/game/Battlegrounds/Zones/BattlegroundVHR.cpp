#include "BattlegroundVHR.h"

#include "BattlegroundMgr.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "CombatManager.h"
#include "Config.h"
#include "Containers.h"
#include "CreatureAI.h"
#include "Group.h"
#include "SpellAuraEffects.h"
#include "VioletHoldTuning.h"
#include "DatabaseEnv.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
// Map.h only forward-declares VMAP::ModelIgnoreFlags, and PickBuffPosition
// names one of its values.
#include "ModelIgnoreFlags.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuras.h"
#include "StringFormat.h"
#include "VioletHoldBoons.h"
#include "VioletHoldClassBoons.h"
#include "Miscellaneous/VioletHoldBars.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
// Cell geometry, taken from the live map 608 gameobject spawns and the boss
// walk-out paths in instance_violet_hold.cpp. The door is where the gate object
// sits; the release point is the first node of that boss's path, which is the
// spot inside the cell the occupant stands on. Spawning on the release point
// rather than the door keeps clones behind the gate while it is shut.
struct VhrCell
{
    uint32 doorEntry;
    Position door;
    float doorRotation2;
    float doorRotation3;
    Position release;
};

VhrCell const kCells[BG_VHR_OBJECT_CELL_MAX] =
{
    // Xevozz - north-east
    { 191556, { 1908.06f, 844.885f, 41.1377f, -0.444615f }, -0.220481f, 0.975391f, { 1908.417f, 845.8502f, 38.71947f, 3.560472f } },
    // Lavanthor - south-west
    { 191566, { 1847.81f, 752.476f, 49.3023f,  2.44346f  },  0.939692f, 0.342021f, { 1844.557f, 748.7083f, 38.74205f, 0.907571f } },
    // Ichoron - south-east
    { 191722, { 1938.43f, 754.695f, 28.7801f,  2.37934f  },  0.928246f, 0.371966f, { 1942.041f, 749.5228f, 30.95229f, 2.251475f } },
    // Moragg - due south
    { 191606, { 1895.07f, 733.715f, 57.6715f,  3.14159f  },  1.0f,      0.000001f, { 1893.895f, 728.1261f, 47.75016f, 1.675516f } },
    // Zuramat - far north-east
    { 191565, { 1931.87f, 859.01f,  54.923f,  -0.698129f }, -0.342019f, 0.939693f, { 1934.151f, 860.9463f, 47.29499f, 3.961897f } },
    // Erekem - north
    { 191564, { 1872.45f, 868.998f, 47.6405f,  0.289969f },  0.144477f, 0.989508f, { 1871.456f, 871.0361f, 43.41524f, 4.345870f } },
    // Erekem's left guard - north-west
    { 191562, { 1854.57f, 860.96f,  47.6405f,  0.546741f },  0.269978f, 0.962866f, { 1853.752f, 862.4528f, 43.41614f, 4.345870f } },
    // Erekem's right guard - north
    { 191563, { 1892.01f, 871.239f, 47.6405f, -0.05735f  }, -0.028671f, 0.999589f, { 1892.418f, 872.2831f, 43.41563f, 4.345870f } }
};

// The prison seal at the west end. Kept shut for the whole run.
constexpr uint32 kMainDoorEntry = 191723;
Position const kMainDoor = { 1822.59f, 803.928f, 44.3647f, 3.14159f };

// Where the party is put down, just inside the seal on the entrance landing.
Position const kPlayerStart = { 1848.03f, 804.62f, 44.07f, 0.027476f };

// The shop keeper (Centurion.VioletHold.Shop.Enable), a few steps north of the
// party's landing spot, between where the stock instance stands its training
// dummy (1840.4, 813.6) and its northern gate guard (1854.0, 810.5) - both on
// the landing's floor.
Position const kShopKeeperSpot = { 1846.0f, 811.0f, 44.07f, 0.0f };

// Middle of the chamber floor, below the ramp. Anyone loitering on a cell that
// is about to open gets moved here - it is the furthest point from every cell.
Position const kChamberCentre = { 1886.251f, 803.0743f, 38.42326f, 3.211406f };

// Clones are placed in a ring around the cell's release point so forty of them
// do not end up inside one another.
constexpr float kCloneRingSpacing = 1.6f;

Position ScatterInCell(Position const& release, uint32 indexInCell)
{
    if (!indexInCell)
        return release;

    // Concentric rings of six, eight, ten... starting one spacing out.
    uint32 ring = 1;
    uint32 consumed = 0;
    uint32 slotsInRing = 6;
    while (consumed + slotsInRing < indexInCell)
    {
        consumed += slotsInRing;
        ++ring;
        slotsInRing += 2;
    }

    uint32 const slot = indexInCell - consumed - 1;
    float const angle = (2.0f * float(M_PI) * float(slot)) / float(slotsInRing);
    float const radius = kCloneRingSpacing * float(ring);

    return { release.GetPositionX() + radius * std::cos(angle),
             release.GetPositionY() + radius * std::sin(angle),
             release.GetPositionZ(),
             release.GetOrientation() };
}

// Ichoron's cell is a flooded basin: its release point (the boss's first path
// node) sits on the pool bed, six yards under a surface that a player could
// not stand in. A clone put down there starts the wave swimming from the
// bottom, and a swimmer's first move is a straight spline - up through the
// basin wall and along under the arena floor until it surfaces near the party
// ("bots teleporting under the arena"). Seat such clones just under the
// surface instead: that is the swim band the playerbot core keeps swimmers in
// (0.5 below the level, inside its swim hysteresis and next to the navmesh
// water polys), and where a player would be treading water anyway. Dry cells
// and water shallow enough to stand in are left exactly where they were.
void SettleSpawnIntoWater(Map const* map, Position& spawn)
{
    if (!map)
        return;

    LiquidData liquid{};
    ZLiquidStatus const status = map->GetLiquidStatus(PHASEMASK_NORMAL, spawn.GetPositionX(), spawn.GetPositionY(),
        spawn.GetPositionZ() + 0.5f, MAP_ALL_LIQUIDS, &liquid, DEFAULT_COLLISION_HEIGHT);
    if (!(status & MAP_LIQUID_STATUS_SWIMMING))
        return;

    bool const tooDeepToStand = (liquid.level - liquid.depth_level) > DEFAULT_COLLISION_HEIGHT;
    if (!tooDeepToStand)
        return;

    spawn.Relocate(spawn.GetPositionX(), spawn.GetPositionY(), liquid.level - 0.5f, spawn.GetOrientation());
}

// Full health and mana for someone on the party's side as a wave falls, and for
// the pet at their heel. Mana only: rage and energy are left to the fight.
void RestoreHealthAndMana(Player* player)
{
    player->SetFullHealth();
    player->SetFullPower(POWER_MANA);

    if (Pet* pet = player->GetPet())
        if (pet->IsAlive())
        {
            pet->SetFullHealth();
            pet->SetFullPower(POWER_MANA);
        }
}
}

void BattlegroundVHRScore::BuildObjectivesBlock(WorldPacket& data)
{
    data << uint32(0); // no extra custom scoreboard columns
}

BattlegroundVHR::BattlegroundVHR()
{
    BgObjects.resize(BG_VHR_OBJECT_MAX);
    BgCreatures.resize(BG_VHR_CREATURE_MAX);

    // Arena-style pre-match countdown, not the one-minute battleground stock:
    // the whole party arrives together from one queue group, so there is
    // nobody to wait for.
    StartDelayTimes[BG_STARTING_EVENT_FIRST]  = BG_START_DELAY_30S;
    StartDelayTimes[BG_STARTING_EVENT_SECOND] = BG_START_DELAY_15S;
    StartDelayTimes[BG_STARTING_EVENT_THIRD]  = BG_START_DELAY_10S;
    StartDelayTimes[BG_STARTING_EVENT_FOURTH] = BG_START_DELAY_NONE;
    StartMessageIds[BG_STARTING_EVENT_THIRD]  = BG_VHR_TEXT_NEXT_WAVE_IN_TEN_SECONDS;

    // Humans always hold Alliance. The queue forces this side regardless of the
    // player's real faction, so a cross-faction party stays together and the
    // clones always have the other side to themselves.
    _humanTeam = ALLIANCE;
    _enemyTeam = HORDE;

    _partySize = 0;
    _waveNumber = 0;
    _highestWaveCleared = 0;
    _lastPartyWave = 0;
    _waveState = WaveState::NotStarted;
    _prepTimerMs = 0;
    _runesOut = false;
    _lastCountdownSecond = 0;
    _stateCheckTimerMs = 0;
    _floorCheckTimerMs = 0;
    _timedReleaseMs = 0;
    _staggerReleaseMs = 0;
    _hasPendingRequest = false;
    _brokerBonusOffers = 0;
    _bonusBrokersPerWave = 0;
    _secondOpinionCharges = 0;
    _hasCrucible = false;
    _humanDiedThisWave = false;
    _nextAllyRequestId = 0;
    _allyRetryMs = 0;
}

void BattlegroundVHR::AddPlayer(Player* player)
{
    bool const isInBattleground = IsPlayerInBattleground(player->GetGUID());

    // The bars it walks in with, written down before the run can change them;
    // RemovePlayer gives them back (Miscellaneous/VioletHoldBars.h).
    if (!isInBattleground)
    {
        VioletHoldBars::Stash(player);
        // And the weapons, so leaving puts them back in hand. Before the base
        // AddPlayer, which may stash them for the tournament loadout.
        VioletHoldBoons::RememberHandsOnEntry(player);
        if (player->GetSession() && !player->GetSession()->IsVirtualSession())
            _handsOnEntry[player->GetGUID()] = player->GetVioletHoldDisplacedWeapons();
    }
    // A relog is a new Player object, which has forgotten them.
    else if (auto itr = _handsOnEntry.find(player->GetGUID()); itr != _handsOnEntry.end())
        player->GetVioletHoldDisplacedWeapons() = itr->second;

    Battleground::AddPlayer(player);

    // Relogging into a personal-broker run restores the private visibility bit
    // that was deliberately kept in the run's map while the character was
    // offline.
    if (_personalBrokerMode && player->GetBGTeam() == _humanTeam)
        EnsurePersonalBrokerPhase(player);

    if (!isInBattleground)
    {
        uint32 const scoreboardTeamMarker = (player->GetBGTeam() == HORDE) ? 1u : 0u;
        PlayerScores[player->GetGUID().GetCounter()] = new BattlegroundVHRScore(player->GetGUID(), scoreboardTeamMarker);
    }

    // A clone summoned into a live wave must not inherit the run's earlier
    // eliminations if its GUID is ever recycled. Only the living get this
    // amnesty: a dead player relogging back into the run is still down, and
    // HandlePlayerResurrect readmits them if they are ever rezzed.
    if (player->IsAlive())
        _eliminated.erase(player->GetGUID());

    UpdateScoreWorldStates();

    // Back into a run with runes on the floor: their timer bars.
    if (player->GetBGTeam() == _humanTeam && _runeFeedMask)
        SendRuneFeed(player);
}

void BattlegroundVHR::RemovePlayer(Player* player, ObjectGuid guid, uint32 team)
{
    // Leaving is indistinguishable from dying as far as the run is concerned:
    // either way that character is no longer holding the line.
    _eliminated.insert(guid);
    // Nor waiting in a cell. If that strands the wave, CheckRunState lets the
    // next one out.
    _heldClones.erase(std::remove_if(_heldClones.begin(), _heldClones.end(),
        [guid](VhrHeldClone const& held) { return held.guid == guid; }), _heldClones.end());
    // Their Undying clock stops with them; the state is never saved.
    EndUndying(guid);
    UpdateScoreWorldStates();

    // Boons are a Violet Hold thing. Every way out of the run - the leave
    // button, the match ending, a GM teleport, an AFK kick - comes through
    // here with the Player still in hand and is stripped now.
    //
    // A LOGOUT also lands here (Battleground::EventPlayerLoggedOut calls
    // RemovePlayer with the live Player, before the character is saved), but
    // that is not leaving: the character stays on the roster with an
    // OfflineRemoveTime and may log straight back into the run. Stripping
    // there would save the character bare and make the marker/re-teach
    // design pointless. So a logout keeps everything, and
    // VioletHoldBoons::OnLogin decides at the next login: back into this
    // run - restore; anywhere else (run over, timed out) - strip then.
    //
    // The action bars go back first, the same way: every exit but a logout,
    // whose next login gives them back instead. First, because the client
    // drops any button whose spell it does not know and tells the server so;
    // handed the real bars while it still knows every spell the run gave, it
    // has nothing on them to drop when StripAll then takes those spells away.
    if (player)
    {
        // Stacks Boon of Inheritance lent them were for this wave only; a
        // logout must not save them onto the character.
        VioletHoldBoons::ReturnInheritanceOf(player, _inherited);

        WorldSession const* session = player->GetSession();
        if (!session || !session->PlayerLogout())
        {
            if (auto itr = _personalBrokerPhases.find(guid); itr != _personalBrokerPhases.end())
            {
                uint32 const phase = itr->second;
                _personalBrokerPhases.erase(itr);
                player->SetPhaseMask(player->GetPhaseMask() & ~phase, true);
            }
            VioletHoldBars::Restore(player);
            if (team == _humanTeam)
                VioletHoldBoons::StripAll(player);
        }
    }
}

void BattlegroundVHR::Reset()
{
    Battleground::Reset();

    _partySize = 0;
    _waveNumber = 0;
    _highestWaveCleared = 0;
    _lastPartyWave = 0;
    _waveState = WaveState::NotStarted;
    _prepTimerMs = 0;
    _runesOut = false;
    _lastCountdownSecond = 0;
    _stateCheckTimerMs = 0;
    _floorCheckTimerMs = 0;
    _timedReleaseMs = 0;
    _staggerReleaseMs = 0;
    _waveCells.clear();
    _waveSlots.clear();
    _waveSeatedSlots.clear();
    _heldClones.clear();
    _waveEnemies.clear();
    _eliminated.clear();
    _handsOnEntry.clear();
    _pendingRequest = VhrWaveSpawnRequest();
    _hasPendingRequest = false;
    _brokerBonusOffers = 0;
    _bonusBrokersPerWave = 0;
    _bonusRunesPerWave = 0;
    _secondOpinionCharges = 0;
    _hasCrucible = false;
    _humanDiedThisWave = false;
    _commonOnlyBrokers.clear();
    _personalBrokerMode = false;
    _shopMode = false;
    _shop.Reset();
    _waveEvent = VhrWaveEvent::None;
    _lastWaveEvent = VhrWaveEvent::None;
    _forcedWaveEvent = VhrWaveEvent::None;
    _bountyGuid.Clear();
    _bountyEscapeMs = 0;
    _doppelgangerName.clear();
    _eventBonusBrokers = 0;
    _skipNextPrep = false;
    _waitingForReady = false;
    _readyTimeoutMs = 0;
    _carriedOver.clear();
    _brokerOwners.clear();
    _personalBrokerPhases.clear();
    _personalSecondOpinionCharges.clear();
    _bigPartyBrokerCarry = 0.0f;
    _allyRequests.clear();
    _nextAllyRequestId = 0;
    _allyRetryMs = 0;
    _allies.clear();
    _fleetingAllies.clear();
    _alliesToDismiss.clear();
    _claimedRunUniqueBoons.reset();
    _multitudesThisWave = 0;
    _oncePerWave.clear();
    _perWaveCounts.clear();
    _undying.clear();
    _recentHits.clear();
    _inherited.clear();
    _menagerie.clear();
    _waveCloneSources.clear();
    _championGuid.Clear();
    _warchiefGuid.Clear();
    _warchiefName.clear();
    _runeFeedMask = 0;
    _runeFeedLocked = false;
    _bombFeedTimerMs = 0;
    _bombFeedSent = false;
}

bool BattlegroundVHR::SetupBattleground()
{
    for (uint32 i = 0; i < BG_VHR_OBJECT_CELL_MAX; ++i)
    {
        VhrCell const& cell = kCells[i];
        if (!AddObject(i, cell.doorEntry, cell.door.GetPositionX(), cell.door.GetPositionY(), cell.door.GetPositionZ(),
            cell.door.GetOrientation(), 0.0f, 0.0f, cell.doorRotation2, cell.doorRotation3, RESPAWN_IMMEDIATELY))
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundVHR::SetupBattleground: failed to spawn cell door {} (entry {}).", i, cell.doorEntry);
            return false;
        }

        if (GameObject* door = GetBGObject(i))
            door->SetFlag(GO_FLAG_NOT_SELECTABLE);
    }

    if (!AddObject(BG_VHR_OBJECT_MAIN_DOOR, kMainDoorEntry, kMainDoor.GetPositionX(), kMainDoor.GetPositionY(),
        kMainDoor.GetPositionZ(), kMainDoor.GetOrientation(), 0.0f, 0.0f, 1.0f, 0.000001f, RESPAWN_IMMEDIATELY))
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundVHR::SetupBattleground: failed to spawn the prison seal (entry {}).", kMainDoorEntry);
        return false;
    }

    if (GameObject* door = GetBGObject(BG_VHR_OBJECT_MAIN_DOOR))
        door->SetFlag(GO_FLAG_NOT_SELECTABLE);

    // Deliberately no AddSpiritGuide call. Map 1608 also ships without
    // graveyard rows, so a released ghost has nowhere to resurrect: death is
    // final for the rest of the run, which is the whole point of the mode.
    return true;
}

void BattlegroundVHR::StartingEventCloseDoors()
{
    for (uint32 i = 0; i < BG_VHR_OBJECT_CELL_MAX; ++i)
        DoorClose(i);

    DoorClose(BG_VHR_OBJECT_MAIN_DOOR);
}

void BattlegroundVHR::StartingEventOpenDoors()
{
    // The prison seal stays shut - there is nowhere to go but the chamber.
    // Only the cells are managed from here, and they open one wave at a time.

    // Fix the difficulty curve to whoever actually made it to the start.
    _partySize = CountAliveHumans();
    if (!_partySize)
        _partySize = 1;

    _personalBrokerMode = sWorld->getBoolConfig(CONFIG_CENTURION_VHR_PERSONAL_BROKERS);
    if (_personalBrokerMode)
        for (ObjectGuid guid : GetHumanRoster(false))
            if (Player* player = ObjectAccessor::FindPlayer(guid))
                EnsurePersonalBrokerPhase(player);

    // The shop replaces the brokers for the whole run. PersonalBrokers still
    // picks the difficulty curve; it just has no brokers to hand out. A GM may
    // already have opened it during the countdown (.vhr shop start).
    if (!_shopMode && VioletHoldShop::IsEnabledInConfig())
        StartShop();

    BeginWave();
}

uint32 BattlegroundVHR::GetFullStrengthCountForWave(uint32 wave) const
{
    if (!wave)
        return 0;

    // A quarter of a clone per wave elapsed; every fourth quarter is a whole
    // clone joining the wave at full strength.
    if (wave <= BG_VHR_QUARTER_RAMP_LAST_WAVE)
        return _partySize + (wave - 1) / BG_VHR_QUARTERS_PER_CLONE;

    // Past the ramp: a climb from where the ramp left off to
    // BG_VHR_MAX_ENEMIES on BG_VHR_FINAL_WAVE, whatever the party size, along
    // the square of the waves climbed. An even climb went from a quarter of a
    // clone per wave to two or three overnight - a duo met twelve clones on
    // wave 18 - while this one adds about one a wave at first and saves the
    // big steps for the last waves, where most of what it adds is horde
    // (GetFullPowerCountForWave). Rounded up, so the last wave is exactly
    // the cap.
    uint32 const atRampEnd = _partySize + (BG_VHR_QUARTER_RAMP_LAST_WAVE - 1) / BG_VHR_QUARTERS_PER_CLONE;
    uint32 const finalCount = std::max<uint32>(BG_VHR_MAX_ENEMIES, atRampEnd);
    uint32 const climbWaves = BG_VHR_FINAL_WAVE - BG_VHR_QUARTER_RAMP_LAST_WAVE;
    uint32 const climbed = std::min<uint32>(wave, BG_VHR_FINAL_WAVE) - BG_VHR_QUARTER_RAMP_LAST_WAVE;
    uint32 const span = climbWaves * climbWaves;
    return atRampEnd + ((finalCount - atRampEnd) * climbed * climbed + span - 1) / span;
}

uint8 BattlegroundVHR::GetPartialCloneStacks(uint32 wave)
{
    // Past the ramp every clone is a full one, and the champion wave has a
    // make-up of its own.
    if (!wave || wave > BG_VHR_QUARTER_RAMP_LAST_WAVE || wave == BG_VHR_MIDBOSS_WAVE)
        return 0;

    uint32 const quarter = (wave - 1) % BG_VHR_QUARTERS_PER_CLONE;
    if (!quarter)
        return 0;   // the ramp landed on a whole clone, nothing partial here

    // quarter 1..3 is a clone at 25%/50%/75% power, and Diminished stacks are
    // the percentage REMOVED - so 25% power is 75 stacks.
    return static_cast<uint8>(100 - quarter * (100 / BG_VHR_QUARTERS_PER_CLONE));
}

uint32 BattlegroundVHR::GetEnemyCountForWave(uint32 wave) const
{
    if (!wave)
        return 0;

    // The champion and its escort. The escort met the owner halfway
    // (2026-11-13): between the old one horde clone per player and the
    // wave's regular count of whole clones, rounded up. Half of it, rounded
    // up, fights at full power (GetFullPowerCountForWave).
    if (wave == BG_VHR_MIDBOSS_WAVE)
        return 1 + GetChampionEscortCount();

    return GetFullStrengthCountForWave(wave) + (GetPartialCloneStacks(wave) ? 1 : 0);
}

uint32 BattlegroundVHR::GetChampionEscortCount() const
{
    return (_partySize + GetFullStrengthCountForWave(BG_VHR_MIDBOSS_WAVE) + 1) / 2;
}

uint32 BattlegroundVHR::GetFullPowerCountForWave(uint32 wave) const
{
    uint32 const enemies = GetEnemyCountForWave(wave);

    // The legacy curve ends with no horde at all. Personal-broker mode's final
    // full-power share is configurable at solo and ten players, interpolated
    // between them for other party sizes.
    if (wave >= BG_VHR_FINAL_WAVE && !_personalBrokerMode)
        return enemies;

    // The champion, then half its escort (rounded up) at full power; the
    // rest is horde.
    if (wave == BG_VHR_MIDBOSS_WAVE)
        return 1 + (GetChampionEscortCount() + 1) / 2;

    // 0 turns the horde off - every clone at full power, as before.
    uint32 const perPlayer = sWorld->getIntConfig(CONFIG_CENTURION_VHR_FULL_POWER_CLONES_PER_PLAYER);
    if (!perPlayer)
        return enemies;

    uint32 const budget = _partySize * perPlayer;
    if (enemies <= budget)
        return enemies;

    // Past the ramp the horde does not all lose its Diminished on the final
    // wave at once: each wave promotes a growing share of it to full power -
    // a tenth more per wave over the climb - so the last horde clone goes on
    // the final wave. Rounded up.
    if (wave <= BG_VHR_QUARTER_RAMP_LAST_WAVE)
        return budget;
    uint32 const climbWaves = BG_VHR_FINAL_WAVE - BG_VHR_QUARTER_RAMP_LAST_WAVE;
    uint32 const climbed = wave - BG_VHR_QUARTER_RAMP_LAST_WAVE;
    uint32 target = enemies;
    if (_personalBrokerMode)
    {
        uint32 const players = std::clamp<uint32>(_partySize, 1, 10);
        float const soloPercent = sWorld->getFloatConfig(CONFIG_CENTURION_VHR_PERSONAL_FINAL_FULL_POWER_SOLO_PERCENT);
        float const fullPartyPercent = sWorld->getFloatConfig(CONFIG_CENTURION_VHR_PERSONAL_FINAL_FULL_POWER_FULL_PARTY_PERCENT);
        float const partyProgress = float(players - 1) / 9.0f;
        float const finalPercent = soloPercent + (fullPartyPercent - soloPercent) * partyProgress;
        uint32 const finalFullPower = uint32(std::ceil(float(enemies) * finalPercent / 100.0f));
        target = std::min(enemies, std::max(budget, finalFullPower));
    }
    return std::min(enemies, budget + ((target - budget) * climbed + climbWaves - 1) / climbWaves);
}

uint8 BattlegroundVHR::GetHordeCloneStacks()
{
    return uint8(std::clamp<uint32>(sWorld->getIntConfig(CONFIG_CENTURION_VHR_HORDE_DIMINISHED_STACKS), 1, 99));
}

uint32 BattlegroundVHR::GetOpeningCountForWave(uint32 wave) const
{
    if (!wave)
        return 0;

    // Capped at the full-strength count so a promotion never reaches the
    // Diminished partial clone. The curve adds a full clone every four waves
    // and a promotion comes every eight, so the cap is never actually hit.
    uint32 const promoted = wave / BG_VHR_RESERVE_PROMOTION_WAVES;
    return std::min(GetFullStrengthCountForWave(wave), _partySize + promoted);
}

void BattlegroundVHR::BeginWave()
{
    uint32 const nextWave = _waveNumber + 1;
    uint32 enemyCount = GetEnemyCountForWave(nextWave);

    // Clearing BG_VHR_FINAL_WAVE is the win condition. The cap test is only a
    // guard: the curve lands on exactly BG_VHR_MAX_ENEMIES at the final wave.
    if (nextWave > BG_VHR_FINAL_WAVE || enemyCount > BG_VHR_MAX_ENEMIES)
    {
        EndBattleground(_humanTeam);
        return;
    }

    // A wave event, if one comes up, may resize the wave (Giants, Swarm).
    RollWaveEvent(nextWave);
    enemyCount = AdjustEnemyCountForEvent(enemyCount);

    _waveNumber = nextWave;
    _humanDiedThisWave = false;
    _waveEnemies.clear();
    _waveCloneSources.clear();
    _championGuid.Clear();
    _waveSeatedSlots.clear();
    _heldClones.clear();
    _timedReleaseMs = 0;
    _staggerReleaseMs = 0;
    _waitingForReady = false;
    _readyTimeoutMs = 0;

    ComposeWave(enemyCount);

    // A swarm's clones fight at no more than Event.SwarmStrengthPercent.
    if (_waveEvent == VhrWaveEvent::Swarm)
    {
        uint8 const weakened = uint8(std::clamp<int32>(100 - VioletHoldTuning::Int("Event.SwarmStrengthPercent"), 0, 99));
        for (uint8& stacks : _pendingRequest.diminishedStacks)
            stacks = std::max<uint8>(stacks, weakened);
    }
    AnnounceWaveEvent();

    _waveState = WaveState::AwaitingSpawn;
    _prepTimerMs = GetPrepWindowMs();
    _lastCountdownSecond = 0;

    // The runes the last wave dropped wait for this one: their labels dim.
    SendRuneFeedIfChanged();

    UpdateScoreWorldStates();
}

// Decide who this wave is made of and where each clone is put down, then
// publish it for the script-side driver. Nothing is summoned here.
void BattlegroundVHR::ComposeWave(uint32 enemyCount)
{
    _pendingRequest = VhrWaveSpawnRequest();
    _pendingRequest.waveNumber = _waveNumber;
    _pendingRequest.enemyTeam = _enemyTeam;
    _waveSlots.clear();

    // Sources are drawn from the living. A dead player's likeness should not
    // keep walking out of the cells after they have been eliminated.
    std::vector<ObjectGuid> roster = GetHumanRoster(true);
    if (roster.empty())
    {
        // Everyone is already down; the wipe check will end the run shortly.
        _hasPendingRequest = false;
        return;
    }

    // The party's level range rides along so the bot driver can pick fair
    // opponents for BotSourced waves.
    uint32 minLevel = 0, maxLevel = 0;
    for (ObjectGuid guid : roster)
        if (Player const* member = ObjectAccessor::FindPlayer(guid))
        {
            uint32 const level = member->GetLevel();
            if (!minLevel || level < minLevel)
                minLevel = level;
            if (level > maxLevel)
                maxLevel = level;
        }
    _pendingRequest.partyMinLevel = minLevel;
    _pendingRequest.partyMaxLevel = maxLevel;

    // A custom game's host can fix the bots' levels instead.
    if (IsCustomGame() && GetCustomRules().VhrBotMinLevel)
    {
        _pendingRequest.hostBotMinLevel = GetCustomRules().VhrBotMinLevel;
        _pendingRequest.hostBotMaxLevel = std::max(GetCustomRules().VhrBotMinLevel, GetCustomRules().VhrBotMaxLevel);
    }

    // Every wave is drawn from the playerbot population, except the two wave
    // events made of the party itself (owner 2026-11-20: the old silent
    // party-mirror rolls - one player over and over, the whole roster, a
    // random mix - are announced events now; their old odds are gone, and
    // Centurion.VioletHold.PartyWaveChancePercent no longer does anything).
    VhrWaveComposition composition = VhrWaveComposition::BotSourced;
    if (_waveEvent == VhrWaveEvent::MirrorMatch)
        composition = VhrWaveComposition::FullRoster;
    else if (_waveEvent == VhrWaveEvent::Doppelganger)
        composition = VhrWaveComposition::SingleSource;
    if (composition != VhrWaveComposition::BotSourced)
        _lastPartyWave = _waveNumber;

    _pendingRequest.composition = composition;
    _pendingRequest.sourceGuids.reserve(enemyCount);
    if (_waveNumber == BG_VHR_MIDBOSS_WAVE)
        _pendingRequest.championSource = _warchiefGuid;

    switch (composition)
    {
        case VhrWaveComposition::SingleSource:
        {
            // One unlucky player, over and over.
            ObjectGuid const source = roster[urand(0, uint32(roster.size()) - 1)];
            _pendingRequest.sourceGuids.assign(enemyCount, source);
            if (Player const* who = ObjectAccessor::FindPlayer(source))
                _doppelgangerName = who->GetName();
            break;
        }
        case VhrWaveComposition::FullRoster:
        {
            // The whole party in order, looped until the wave is full, so
            // everyone is represented as evenly as the count allows.
            for (uint32 i = 0; i < enemyCount; ++i)
                _pendingRequest.sourceGuids.push_back(roster[i % roster.size()]);
            break;
        }
        case VhrWaveComposition::RandomPerSlot:
        case VhrWaveComposition::BotSourced: // party picks are only the fallback
        default:
        {
            for (uint32 i = 0; i < enemyCount; ++i)
                _pendingRequest.sourceGuids.push_back(roster[urand(0, uint32(roster.size()) - 1)]);
            break;
        }
    }

    // Every clone is full strength except the trailing partial one, which is
    // what advances the curve in quarter-clone steps. It goes last so it is the
    // clone spawned into the highest cell slot rather than a random one - and,
    // the slots being laid out opening group first, always a held-back one.
    _pendingRequest.diminishedStacks.assign(_pendingRequest.sourceGuids.size(), 0);
    if (uint8 const stacks = GetPartialCloneStacks(_waveNumber))
        if (!_pendingRequest.diminishedStacks.empty())
            _pendingRequest.diminishedStacks.back() = stacks;

    // Past the party's full-power budget the wave is horde. The budget is
    // spent from slot 0, which is the opening group first, so the clones
    // that walk out with the gates are the real fight and the horde is
    // what trickles out after. The champion wave is slot 0 the champion, then
    // half its escort, then horde. A slot already carrying the partial
    // clone's stacks keeps them.
    uint32 const fullPower = GetFullPowerCountForWave(_waveNumber);
    uint8 const hordeStacks = GetHordeCloneStacks();
    for (size_t i = fullPower; i < _pendingRequest.diminishedStacks.size(); ++i)
        if (!_pendingRequest.diminishedStacks[i])
            _pendingRequest.diminishedStacks[i] = hordeStacks;

    // The opening group, then the held-back extras split in half, in slot
    // order. The odd extra waits on a death rather than the clock.
    uint32 const opening = std::min(enemyCount, GetOpeningCountForWave(_waveNumber));
    uint32 const heldBack = enemyCount - opening;
    uint32 const onDeath = (heldBack + 1) / 2;
    uint32 const afterDelay = heldBack - onDeath;

    struct ReleaseGroup
    {
        VhrCloneRelease release;
        uint32 count;
    };
    ReleaseGroup const groups[] =
    {
        { VhrCloneRelease::WithGates, opening },
        { VhrCloneRelease::OnEnemyDeath, onDeath },
        { VhrCloneRelease::AfterDelay, afterDelay }
    };

    // Each group is spread over as many cells as it needs, and no two groups
    // share one, so a held-back clone stays behind a door that is still shut.
    // The cells are taken in a run starting from a different one each wave so
    // consecutive waves do not pour out of the same door; the static_assert in
    // the header guarantees the run never wraps onto itself.
    //
    // Cells nobody needs go to the held-back groups - the timed half first,
    // then the ones that wait on deaths - one more door each in turn, so a big
    // wave pours out of every door in the room (owner 2026-11-20).
    std::array<uint32, std::size(groups)> cellsFor = { };
    uint32 cellsUsed = 0;
    for (size_t g = 0; g < std::size(groups); ++g)
    {
        cellsFor[g] = (groups[g].count + BG_VHR_CLONES_PER_CELL - 1) / BG_VHR_CLONES_PER_CELL;
        cellsUsed += cellsFor[g];
    }
    for (uint32 spare = cellsUsed < BG_VHR_OBJECT_CELL_MAX ? BG_VHR_OBJECT_CELL_MAX - cellsUsed : 0; spare;)
    {
        bool gave = false;
        for (size_t g : { size_t(2), size_t(1) })
            if (spare && cellsFor[g] && cellsFor[g] < groups[g].count)
            {
                ++cellsFor[g];
                --spare;
                gave = true;
            }
        if (!gave)
            break;
    }

    _waveCells.clear();
    _waveSlots.reserve(enemyCount);
    for (size_t g = 0; g < std::size(groups); ++g)
    {
        ReleaseGroup const& group = groups[g];
        if (!group.count)
            continue;

        uint32 const firstCell = uint32(_waveCells.size());
        uint32 const cellsNeeded = cellsFor[g];
        for (uint32 i = 0; i < cellsNeeded; ++i)
            _waveCells.push_back((_waveNumber - 1 + firstCell + i) % BG_VHR_OBJECT_CELL_MAX);

        for (uint32 i = 0; i < group.count; ++i)
        {
            VhrWaveSlot slot;
            slot.cell = _waveCells[firstCell + i % cellsNeeded];
            slot.release = group.release;
            _waveSlots.push_back(slot);
        }
    }

    ClearPlayersFromSpawn();

    _pendingRequest.spawnPositions.reserve(enemyCount);
    std::array<uint32, BG_VHR_OBJECT_CELL_MAX> perCellCount = { };
    Map const* map = GetBgMap();
    for (VhrWaveSlot const& slot : _waveSlots)
    {
        Position spawn = ScatterInCell(kCells[slot.cell].release, perCellCount[slot.cell]++);
        SettleSpawnIntoWater(map, spawn);
        _pendingRequest.spawnPositions.push_back(spawn);
    }

    for (uint32 cellIndex : _waveCells)
        DoorClose(cellIndex);

    _hasPendingRequest = true;
}

// Anyone standing on a cell that is about to release is moved to the middle of
// the chamber. Checked once per wave, as the cells are chosen.
void BattlegroundVHR::ClearPlayersFromSpawn()
{
    float const radiusSq = float(BG_VHR_SPAWN_CLEAR_RADIUS) * float(BG_VHR_SPAWN_CLEAR_RADIUS);

    for (auto const& itr : GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(itr.first);
        if (!player || player->IsBeingTeleported())
            continue;

        // A clone an early call left standing - most likely one let out of
        // its cell that very moment - must not be shut back in with the
        // next wave either.
        bool const carriedOver = IsCarriedOverClone(itr.first);
        if (player->GetBGTeam() != _humanTeam && !(carriedOver && player->IsAlive()))
            continue;

        for (uint32 cellIndex : _waveCells)
        {
            Position const& release = kCells[cellIndex].release;
            float const dx = player->GetPositionX() - release.GetPositionX();
            float const dy = player->GetPositionY() - release.GetPositionY();
            float const dz = player->GetPositionZ() - release.GetPositionZ();

            if ((dx * dx + dy * dy + dz * dz) > radiusSq)
                continue;

            if (carriedOver)
                player->NearTeleportTo(kChamberCentre.GetPositionX(), kChamberCentre.GetPositionY(),
                    kChamberCentre.GetPositionZ(), kChamberCentre.GetOrientation());
            else
                player->TeleportTo(GetMapId(), kChamberCentre.GetPositionX(), kChamberCentre.GetPositionY(),
                    kChamberCentre.GetPositionZ(), kChamberCentre.GetOrientation());
            break;
        }
    }
}

VhrWaveSpawnRequest const* BattlegroundVHR::GetPendingWaveSpawnRequest() const
{
    return _hasPendingRequest ? &_pendingRequest : nullptr;
}

void BattlegroundVHR::NotifyWaveSpawnFulfilled(uint32 waveNumber, uint32 /*spawnedCount*/)
{
    // A late callback from a wave that has already been cleared must not
    // restart the preparation window.
    if (!_hasPendingRequest || waveNumber != _waveNumber)
        return;

    _hasPendingRequest = false;

    // Record the wave's clones by reading the roster back out: the driver
    // spawned them straight into this battleground, so they are already in
    // m_Players on the enemy side. What an early call left standing is not
    // this wave's: it must not be held, topped up or counted as seated here.
    _waveEnemies.clear();
    for (auto const& itr : GetPlayers())
        if (itr.second.Team == _enemyTeam && _eliminated.find(itr.first) == _eliminated.end()
            && !IsCarriedOverClone(itr.first))
            _waveEnemies.push_back(itr.first);

    // Which of them stay in their cells when the gates open, from the slot
    // each was seated into. Slot order, so the death releases come out in the
    // order the wave was composed and the partial clone is the last of all.
    std::sort(_waveSeatedSlots.begin(), _waveSeatedSlots.end(),
        [](std::pair<uint32, ObjectGuid> const& a, std::pair<uint32, ObjectGuid> const& b) { return a.first < b.first; });
    _heldClones.clear();
    for (auto const& [slot, cloneGuid] : _waveSeatedSlots)
    {
        // Slot 0 of the champion wave grows into the champion before the
        // preparation hold goes on it, so it walks out already at size.
        if (_waveNumber == BG_VHR_MIDBOSS_WAVE && slot == 0 && !_championGuid &&
            std::find(_waveEnemies.begin(), _waveEnemies.end(), cloneGuid) != _waveEnemies.end())
            if (Player* champion = ObjectAccessor::FindPlayer(cloneGuid))
                MakeChampion(champion);

        if (slot >= _waveSlots.size() || _waveSlots[slot].release == VhrCloneRelease::WithGates)
            continue;

        if (std::find(_waveEnemies.begin(), _waveEnemies.end(), cloneGuid) == _waveEnemies.end())
            continue;

        VhrHeldClone held;
        held.guid = cloneGuid;
        held.cell = _waveSlots[slot].cell;
        held.release = _waveSlots[slot].release;
        _heldClones.push_back(held);
    }

    // Slot 0 never arrived - the Warchief's load failed or timed out: the
    // first clone that walks out with the gates is the champion instead, so
    // the wave still has one.
    if (_waveNumber == BG_VHR_MIDBOSS_WAVE && !_championGuid)
        for (auto const& [slot, cloneGuid] : _waveSeatedSlots)
            if (slot < _waveSlots.size() && _waveSlots[slot].release == VhrCloneRelease::WithGates &&
                std::find(_waveEnemies.begin(), _waveEnemies.end(), cloneGuid) != _waveEnemies.end())
                if (Player* champion = ObjectAccessor::FindPlayer(cloneGuid))
                {
                    MakeChampion(champion);
                    break;
                }
    _waveSeatedSlots.clear();

    // Giants grow in their seats.
    ApplyWaveEventToClones();

    if (_waveNumber == 1)
    {
        // The match countdown was the first wave's warning; making the party
        // stand through a second thirty-second wait on top of it kills the
        // opening. The cells open the moment the clones exist, unbuffed -
        // wave one is the easiest fight of the run anyway.
        _waveState = WaveState::Fighting;
        OpenWaveCell();
    }
    else
    {
        ApplyPreparationToWave();
        _waveState = WaveState::Preparing;
        if (_shopMode && !_skipNextPrep && VioletHoldTuning::Int("Wave.ReadyToStart"))
        {
            // No timer: the wave waits for somebody to send it (StartNextWave).
            _waitingForReady = true;
            int32 const timeout = VioletHoldTuning::Int("Wave.ReadyTimeoutSeconds");
            _readyTimeoutMs = timeout > 0 ? uint32(timeout) * IN_MILLISECONDS : 0;
            SendTextToAll(Trinity::StringFormat("Wave {} waits behind the doors. Tell the broker to send it in.", _waveNumber));
            NotifyShopChanged();
        }
        else
        {
            // A GM's .vhr next: the gates open on the next update.
            _prepTimerMs = _skipNextPrep ? 1 : GetPrepWindowMs();
            // Seed above the first tick so the countdown announces the full
            // window itself rather than needing a separate opening message.
            _lastCountdownSecond = (_prepTimerMs / IN_MILLISECONDS) + 1;
            AnnounceWaveCountdown();
        }
        _skipNextPrep = false;
    }

    UpdateScoreWorldStates();
}

void BattlegroundVHR::MakeChampion(Player* champion)
{
    _championGuid = champion->GetGUID();

    // Health: Reinforced is +5% Stamina a stack. Legacy mode keeps the old
    // 100% per-player champion; personal mode has a separately tunable value
    // because its one-boon opening reaches this fight with less power.
    uint32 reinforcedPerPlayer = BG_VHR_CHAMPION_REINFORCED_PER_PLAYER;
    if (_personalBrokerMode)
        reinforcedPerPlayer = uint32(std::lround(float(sWorld->getIntConfig(
            CONFIG_CENTURION_VHR_PERSONAL_CHAMPION_STAMINA_PER_PLAYER)) / 5.0f));
    uint32 const reinforced = std::min<uint32>(reinforcedPerPlayer * _partySize, 255);
    if (reinforced)
    {
        if (Aura* aura = champion->AddAura(BG_VHR_SPELL_REINFORCED, champion))
            aura->SetStackAmount(uint8(reinforced));
        else
            TC_LOG_WARN("bg.battleground", "BattlegroundVHR: could not reinforce champion {} in instance {}.",
                champion->GetName(), GetInstanceID());
    }

    EmpowerChampion(champion);

    champion->SetObjectScale(champion->GetObjectScale() * BG_VHR_CHAMPION_SCALE);

    // A percentage Stamina aura raises the maximum, not the current health.
    champion->SetFullHealth();
}

void BattlegroundVHR::PickWarchief()
{
    _warchiefGuid.Clear();
    _warchiefName.clear();

    // Read once per run, the wave before the champion: the weekly race only
    // changes hands on its reset, and this is a single-row primary-key lookup.
    QueryResult result = CharacterDatabase.Query(
        "SELECT w.current_warchief_guid FROM warchief_honor w "
        "JOIN characters c ON c.guid = w.current_warchief_guid "
        "WHERE w.id = 1 AND c.deleteDate IS NULL");
    if (!result)
        return;   // no Warchief this week, or they deleted the character

    ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>((*result)[0].GetUInt32());
    // The clone loader needs the character cache entry anyway.
    CharacterCacheEntry const* info = sCharacterCache->GetCharacterCacheByGuid(guid);
    if (!info)
        return;

    // A level-60 Warchief walking into a level-20 party's Hold is not a
    // champion, it is the end of the run - and the other way round no fight.
    uint32 minLevel = 0, maxLevel = 0;
    for (ObjectGuid member : GetHumanRoster(true))
        if (Player const* player = ObjectAccessor::FindPlayer(member))
        {
            uint32 const level = player->GetLevel();
            if (!minLevel || level < minLevel)
                minLevel = level;
            maxLevel = std::max(maxLevel, level);
        }
    uint32 const level = info->Level;
    if (!maxLevel || level > maxLevel + BG_VHR_WARCHIEF_LEVEL_SPAN ||
        level + BG_VHR_WARCHIEF_LEVEL_SPAN < minLevel)
    {
        TC_LOG_DEBUG("bg.battleground", "BattlegroundVHR: Warchief {} (level {}) is out of range of the party ({}-{}) in instance {}; plain champion.",
            info->Name, level, minLevel, maxLevel, GetInstanceID());
        return;
    }

    _warchiefGuid = guid;
    _warchiefName = info->Name;
}

void BattlegroundVHR::EmpowerChampion(Player* champion)
{
    // Damage: Boon of Might is +1% damage done a stack. Resolve: 1% shorter
    // crowd control a stack. Never lowered: the champion is a copy of a party
    // member, and when the gates open it is handed that member's boons, Might
    // and Resolve included - which used to knock its +50% damage down to the
    // player's own few percent.
    auto atLeast = [this, champion](uint32 spellId, uint32 stacks)
    {
        if (!stacks)
            return;
        Aura* aura = champion->GetAura(spellId);
        if (!aura)
            aura = champion->AddAura(spellId, champion);
        if (!aura)
        {
            TC_LOG_WARN("bg.battleground", "BattlegroundVHR: could not empower champion {} with {} in instance {}.",
                champion->GetName(), spellId, GetInstanceID());
            return;
        }
        if (aura->GetStackAmount() < stacks)
            aura->SetStackAmount(uint8(std::min<uint32>(stacks, 255)));
    };

    uint32 damageBase = BG_VHR_CHAMPION_DAMAGE_BASE;
    uint32 damagePerPlayer = BG_VHR_CHAMPION_DAMAGE_PER_PLAYER;
    uint32 resolve = BG_VHR_CHAMPION_RESOLVE;
    if (_personalBrokerMode)
    {
        damageBase = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_CHAMPION_DAMAGE_BASE);
        damagePerPlayer = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_CHAMPION_DAMAGE_PER_PLAYER);
        resolve = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_CHAMPION_RESOLVE);
    }

    atLeast(VioletHoldBoons::SPELL_BOON_DAMAGE, damageBase + damagePerPlayer * _partySize);
    atLeast(VioletHoldBoons::SPELL_BOON_CC_DURATION, resolve);
}

void BattlegroundVHR::ApplyPersonalBrokerDifficulty(Player* enemy)
{
    if (!enemy || !_personalBrokerMode || !_waveNumber || _partySize <= 1)
        return;

    // Scale from zero at the configured start wave to the configured final
    // health/damage surcharge at the end wave. Reinforced supplies health in
    // 5% Stamina steps, so health is rounded to the nearest available step.
    uint32 const extraPlayers = _partySize - 1;
    uint32 const rampStart = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_DIFFICULTY_RAMP_START_WAVE);
    uint32 const rampEnd = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_DIFFICULTY_RAMP_END_WAVE);
    float progress = 1.0f;
    if (_waveNumber <= rampStart)
        progress = 0.0f;
    else if (_waveNumber < rampEnd)
        progress = float(_waveNumber - rampStart) / float(rampEnd - rampStart);

    float const healthPercent = float(extraPlayers)
        * sWorld->getFloatConfig(CONFIG_CENTURION_VHR_PERSONAL_HEALTH_PER_EXTRA_PLAYER) * progress;
    uint32 const reinforcedStacks = uint32(std::lround(healthPercent / 5.0f));
    uint32 const damageBonus = uint32(std::lround(float(extraPlayers)
        * sWorld->getFloatConfig(CONFIG_CENTURION_VHR_PERSONAL_DAMAGE_PER_EXTRA_PLAYER) * progress));

    uint32 baseDamage = 0;
    if (sWorld->getBoolConfig(CONFIG_CENTURION_VHR_COPIES_INHERIT_BOONS))
        for (auto const& [cloneGuid, sourceGuid] : _waveCloneSources)
            if (cloneGuid == enemy->GetGUID())
            {
                if (Player const* source = ObjectAccessor::FindPlayer(sourceGuid))
                {
                    baseDamage = VioletHoldBoons::GetStacks(source, VioletHoldBoons::Boon::Damage);
                }
                break;
            }

    auto setStacks = [enemy](uint32 spellId, uint32 stacks)
    {
        if (!stacks)
            return;
        Aura* aura = enemy->GetAura(spellId);
        if (!aura)
            aura = enemy->AddAura(spellId, enemy);
        if (aura)
            aura->SetStackAmount(uint8(std::min<uint32>(stacks, 255)));
    };

    if (reinforcedStacks)
    {
        Aura* reinforced = enemy->GetAura(BG_VHR_SPELL_REINFORCED);
        bool const newlyApplied = !reinforced;
        if (!reinforced)
            reinforced = enemy->AddAura(BG_VHR_SPELL_REINFORCED, enemy);
        if (reinforced && reinforced->GetStackAmount() < reinforcedStacks)
            reinforced->SetStackAmount(uint8(std::min<uint32>(reinforcedStacks, 255)));
        // Adding percentage Stamina raises maximum health but not current
        // health. This first application happens behind the closed gates.
        if (reinforced && newlyApplied)
            enemy->SetFullHealth();
    }
    setStacks(VioletHoldBoons::SPELL_BOON_DAMAGE, baseDamage + damageBonus);
}

void BattlegroundVHR::NotifyCloneSeated(uint32 waveNumber, uint32 slot, ObjectGuid cloneGuid)
{
    // Only the wave still being seated; a load answering for a wave that has
    // already gone ahead is not part of anything.
    if (!_hasPendingRequest || waveNumber != _waveNumber || !cloneGuid || slot >= _waveSlots.size())
        return;

    _waveSeatedSlots.emplace_back(slot, cloneGuid);
}

// The gate window between waves, from config (Centurion.VioletHold.PrepSeconds,
// default BG_VHR_PREP_MS). Read at use time so `.reload config` takes effect
// on the next wave.
uint32 BattlegroundVHR::GetPrepWindowMs() const
{
    return std::max<uint32>(1, sWorld->getIntConfig(CONFIG_CENTURION_VHR_PREP_SECONDS)) * IN_MILLISECONDS;
}

// Announce the wave countdown as a centre-screen notification: once when the
// window opens ("30"), nothing while the party loots and regroups, then once
// per whole second from Centurion.VioletHold.CountdownFromSeconds down.
//
// CHAT_MSG_RAID_BOSS_EMOTE is what the client routes to RaidBossEmoteFrame -
// the large centre text used for boss emotes and raid warnings - rather than
// the chat frame. The wave timer previously announced itself once as an
// ordinary battleground chat line, which is trivially missed while fighting the
// wave that is still alive.
//
// Called every tick; the _lastCountdownSecond guard is what makes it fire on
// the second instead of on every update.
void BattlegroundVHR::AnnounceWaveCountdown()
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    // Round up: with 9.6s left the players should still be reading "10".
    uint32 const secondsLeft = (_prepTimerMs + IN_MILLISECONDS - 1) / IN_MILLISECONDS;
    if (!secondsLeft || secondsLeft >= _lastCountdownSecond)
        return;

    _lastCountdownSecond = secondsLeft;

    // The opening call is the whole window; after that, quiet until the
    // final stretch. Both knobs are live config (Centurion.VioletHold.*).
    uint32 const fullWindow = GetPrepWindowMs() / IN_MILLISECONDS;
    if (secondsLeft != fullWindow && secondsLeft > sWorld->getIntConfig(CONFIG_CENTURION_VHR_COUNTDOWN_FROM_SECONDS))
        return;

    PSendMessageToAll(BG_VHR_STRING_NEXT_WAVE_COUNTDOWN, CHAT_MSG_RAID_BOSS_EMOTE,
                      nullptr, secondsLeft);
}

// The clones' preparation window. Arena Preparation is what the playerbot core keys
// its pre-gates buffing off (SelectPreparationBuffSpell), so applying it here
// is what makes a wave walk out already buffed, exactly as at an arena start.
void BattlegroundVHR::ApplyPreparationToWave()
{
    for (ObjectGuid guid : _waveEnemies)
        if (Player* enemy = ObjectAccessor::FindPlayer(guid))
            HoldWaveClone(enemy);
}

void BattlegroundVHR::ReleaseWaveFromPreparation()
{
    for (ObjectGuid guid : _waveEnemies)
    {
        Player* enemy = ObjectAccessor::FindPlayer(guid);
        if (!enemy)
            continue;

        if (!IsHeldClone(guid))
        {
            FreeWaveClone(enemy);
            continue;
        }

        // Staying in its cell - and from now on out of sight too. Several
        // held-back clones share a cell, and the first one let out opens its
        // door on the rest: still held, immune and untouchable, they used to
        // stand there in plain view (owner 2026-11-20). Hidden, the open cell
        // just looks empty until each of them comes out.
        HoldWaveClone(enemy, VioletHoldTuning::Int("Release.HideHeld") != 0);
    }
}

void BattlegroundVHR::HoldWaveClone(Player* enemy, bool hidden)
{
    // A held-back clone behind open gates: Arena Preparation's invisibility
    // hides it from the party until it is let out (FreeWaveClone takes it off).
    if (hidden)
        enemy->AddAura(SPELL_ARENA_PREPARATION, enemy);

    // AddAura, not CastSpell, and SPELL_PREPARATION rather than the arena
    // one: BOTH preparation spells are location-gated in SpellInfo::
    // CheckLocation to a battleground/arena at STATUS_WAIT_JOIN, and a
    // Violet Hold wave prepares mid-match, so every cast was silently
    // refused with SPELL_FAILED_REQUIRES_AREA and the clones never held
    // the state their bot brain keys its opening buffs off. AddAura skips
    // Spell::CheckCast entirely. The arena spell is deliberately not the
    // one used: it also carries MOD_INVISIBILITY, which would hide the
    // wave the party is watching gear up behind the door.
    enemy->AddAura(SPELL_PREPARATION, enemy);
    // What SPELL_AURA_ARENA_PREPARATION would have set. The bot brain
    // accepts this flag as "not fighting yet", and the core reads it as
    // "no reagents for preparation spells", which is what lets a clone
    // put up a reagent buff it has no bags for.
    enemy->SetUnitFlag(UNIT_FLAG_PREPARATION);
    enemy->ResetAllPowers();

    // Nothing may reach through a shut cell in either direction. The gate is
    // solid, but area effects and targeting are not stopped by geometry alone.
    // NON_ATTACKABLE and the immunities are what make the clone untouchable
    // from outside the cell. UNIT_FLAG_UNINTERACTIBLE is deliberately NOT
    // among them: it refuses every friendly interaction as well, including
    // the clones' own support casting, and it buys nothing here that
    // IMMUNE_TO_PC does not already give against real players.
    enemy->SetImmuneToAll(true);
    enemy->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
}

void BattlegroundVHR::FreeWaveClone(Player* enemy)
{
    enemy->RemoveAurasDueToSpell(SPELL_PREPARATION);
    enemy->RemoveAurasDueToSpell(SPELL_ARENA_PREPARATION);
    enemy->RemoveAurasDueToSpell(SPELL_INSTANT_CAST);
    enemy->RemoveUnitFlag(UNIT_FLAG_PREPARATION);
    enemy->ResetAllPowers();

    enemy->SetImmuneToAll(false);
    enemy->RemoveUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
}

bool BattlegroundVHR::IsHeldClone(ObjectGuid guid) const
{
    return std::any_of(_heldClones.begin(), _heldClones.end(),
        [guid](VhrHeldClone const& held) { return held.guid == guid; });
}

void BattlegroundVHR::ReleaseHeldClone(size_t index)
{
    if (index >= _heldClones.size())
        return;

    VhrHeldClone const held = _heldClones[index];
    _heldClones.erase(_heldClones.begin() + index);

    Player* enemy = ObjectAccessor::FindPlayer(held.guid);
    if (!enemy || !enemy->IsInWorld() || !enemy->IsAlive())
        return;

    DoorOpen(held.cell);
    FreeWaveClone(enemy);
    // Boons bought since the gates opened reach a party copy as it comes out,
    // the same as the rest of its wave got them at the gates.
    RefreshWaveBoonCopies(held.guid);
}

bool BattlegroundVHR::ReleaseNextHeldClone(VhrCloneRelease release)
{
    // A clone that has vanished from its cell is skipped over, so one death
    // always lets out somebody who is actually there.
    for (size_t i = 0; i < _heldClones.size();)
    {
        if (_heldClones[i].release != release)
        {
            ++i;
            continue;
        }

        ObjectGuid const guid = _heldClones[i].guid;
        ReleaseHeldClone(i);

        Player const* enemy = ObjectAccessor::FindPlayer(guid);
        if (enemy && enemy->IsInWorld() && enemy->IsAlive())
            return true;
    }

    return false;
}

void BattlegroundVHR::ReleaseHeldClones(VhrCloneRelease release)
{
    bool releasedOne = true;
    while (releasedOne)
        releasedOne = ReleaseNextHeldClone(release);
}

uint32 BattlegroundVHR::CountHeldClones(VhrCloneRelease release) const
{
    return uint32(std::count_if(_heldClones.begin(), _heldClones.end(),
        [release](VhrHeldClone const& held) { return held.release == release; }));
}

uint32 BattlegroundVHR::GetStaggerIntervalMs()
{
    return uint32(std::max<int32>(1, VioletHoldTuning::Int("Release.StaggerSeconds")) * int32(IN_MILLISECONDS));
}

void BattlegroundVHR::ReleaseTimedBurst()
{
    uint32 const waiting = CountHeldClones(VhrCloneRelease::AfterDelay);
    uint32 const burst = (waiting * uint32(VioletHoldTuning::Int("Release.BurstPercent")) + 99) / 100;
    for (uint32 i = 0; i < burst; ++i)
        if (!ReleaseNextHeldClone(VhrCloneRelease::AfterDelay))
            break;
    _staggerReleaseMs = CountHeldClones(VhrCloneRelease::AfterDelay) ? GetStaggerIntervalMs() : 0;
}

void BattlegroundVHR::NotifyCloneSource(ObjectGuid cloneGuid, ObjectGuid sourceGuid)
{
    if (!cloneGuid || !sourceGuid)
        return;

    _waveCloneSources.emplace_back(cloneGuid, sourceGuid);
}

void BattlegroundVHR::RefreshWaveBoonCopies(ObjectGuid onlyClone)
{
    if (sWorld->getBoolConfig(CONFIG_CENTURION_VHR_COPIES_INHERIT_BOONS))
        for (auto const& [cloneGuid, sourceGuid] : _waveCloneSources)
        {
            if (onlyClone && cloneGuid != onlyClone)
                continue;

            Player* clone = ObjectAccessor::FindPlayer(cloneGuid);
            Player const* source = ObjectAccessor::FindPlayer(sourceGuid);
            if (!clone || !source || !clone->IsInWorld() || !clone->IsAlive())
                continue;

            VioletHoldBoons::CopyBoonsTo(source, clone);
            if (cloneGuid == _championGuid)
                EmpowerChampion(clone);
        }

    // CopyBoonsTo can replace the Might stack count, so the
    // experiment's party-size surcharge is always the last layer applied.
    if (_personalBrokerMode)
        for (ObjectGuid cloneGuid : _waveEnemies)
            if ((!onlyClone || cloneGuid == onlyClone) && cloneGuid != _championGuid)
                if (Player* clone = ObjectAccessor::FindPlayer(cloneGuid))
                    ApplyPersonalBrokerDifficulty(clone);
}

bool BattlegroundVHR::OwnsPreparationState(Player const* player) const
{
    if (!player)
        return false;

    switch (_waveState)
    {
        case WaveState::AwaitingSpawn:
            // Seated ahead of the rest of its wave. A wave that borrows offline
            // bots waits on their character loads - up to the driver's timeout -
            // before the window starts, and the clones already in the world sit
            // that out behind a shut door with no preparation, no immunity and
            // live bot AI. The previous wave's bodies are still on this team
            // until the driver clears them, hence the living only - and not
            // what an early call left standing, which is still fighting.
            return player->IsAlive() && player->GetBGTeam() == _enemyTeam && !IsCarriedOverClone(player->GetGUID());
        case WaveState::Preparing:
            return std::find(_waveEnemies.begin(), _waveEnemies.end(), player->GetGUID()) != _waveEnemies.end();
        case WaveState::Fighting:
            // Still in its cell after the gates opened.
            return IsHeldClone(player->GetGUID());
        default:
            return false;
    }
}

void BattlegroundVHR::GetStandingGates(GuidVector& gates) const
{
    BattlegroundMap* map = FindBgMap();
    if (!map)
        return;

    // DoorOpen sets GO_STATE_ACTIVE, which also takes the door's collision
    // away; only a door still READY blocks anyone. Cells stay open once their
    // wave is out until a later wave reuses them, so what is shut here is a
    // cell never used yet, a held-back group's cell, or the next wave's.
    for (uint32 type = 0; type <= BG_VHR_OBJECT_MAIN_DOOR; ++type)
        if (GameObject* door = map->GetGameObject(BgObjects[type]))
            if (door->IsInWorld() && door->isSpawned() && door->GetGoState() == GO_STATE_READY)
                gates.push_back(door->GetGUID());
}

void BattlegroundVHR::OpenWaveCell()
{
    // Only the opening group's cells. The held-back clones' cells open as the
    // first of them is let out (ReleaseHeldClone).
    for (VhrWaveSlot const& slot : _waveSlots)
        if (slot.release == VhrCloneRelease::WithGates)
            DoorOpen(slot.cell);

    ReleaseWaveFromPreparation();

    // The wave event takes hold with the gates (the held-back clones are
    // known by now, so a bounty goes on one that walks out).
    ApplyWaveEventAtGates();

    // The clock on the timed half starts with the gates.
    bool const anyTimed = std::any_of(_heldClones.begin(), _heldClones.end(),
        [](VhrHeldClone const& held) { return held.release == VhrCloneRelease::AfterDelay; });
    _timedReleaseMs = anyTimed ? uint32(std::max<int32>(1, VioletHoldTuning::Int("Release.TimedDelaySeconds") * int32(IN_MILLISECONDS))) : 0;

    // Anything the party bought from the brokers since the last wave opened is
    // on their reflections too, as of this moment (when copies inherit boons).
    RefreshWaveBoonCopies();

    // The runes can be taken from now on: their labels light up.
    SendRuneFeedIfChanged();

    // The Menagerie walks out with the wave: last wave's guardians go, this
    // wave's arrive beside their owners.
    DespawnMenagerie();
    SummonMenagerie();

    // Boon of the Herald: haste and speed for the whole party as it opens.
    VioletHoldBoons::SoundHerald(this);

    if (_championGuid)
        if (Player const* champion = ObjectAccessor::FindPlayer(_championGuid))
        {
            std::string const name = champion->GetName();
            PSendMessageToAll(BG_VHR_STRING_CHAMPION_FREE, CHAT_MSG_RAID_BOSS_EMOTE, nullptr, name.c_str());
            PSendMessageToAll(BG_VHR_STRING_CHAMPION_FREE, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, name.c_str());
        }

    // The shop window's button turns from "start" to "call the next one".
    NotifyShopChanged();
}

void BattlegroundVHR::CompleteWave()
{
    _highestWaveCleared = _waveNumber;

    // Casualties and rewards both land before BeginWave, which may end the run
    // outright when the enemy cap is reached - there is no point resurrecting
    // anyone into, or dropping powerups into, a finished battleground.
    //
    // The dead come back BEFORE the next wave is composed on purpose: wave size
    // is fixed from the party size captured at the start, but the composition
    // draws its source characters from the living roster, and a party that just
    // clawed through a wave should be whole again when that happens.
    // Reflections last the wave they joined; they go before anyone is raised.
    // (Waves called on top of each other share one floor: all of it is clear.)
    _carriedOver.clear();
    DismissFleetingAllies();
    ResetPerWaveCharges();
    // Undying runs out on the wave, not on the holder: ended here without a
    // death, so the restore below finds them standing and fills them up.
    EndUndying();
    // What Boon of Inheritance lent goes back with the wave; Focus Fire's
    // memory of who hit what is about clones that are gone.
    VioletHoldBoons::ReturnInheritance(_inherited);
    _recentHits.clear();
    RestorePartyAfterWave();
    PayOutWave();
    BeginWave();
}

void BattlegroundVHR::ResetPerWaveCharges()
{
    _multitudesThisWave = 0;
    _oncePerWave.clear();
    _perWaveCounts.clear();
}

void BattlegroundVHR::PayOutWave(bool early)
{
    uint32 const brokers = SpawnWaveRewardBuffs();
    if (_shopMode)
        PayWaveShards(early);

    // The waves before the champion and before the last one are worth a
    // warning: centre screen so it is seen, and in chat so it stays.
    uint32 const nextWave = _waveNumber + 1;
    if (_personalBrokerMode && !_shopMode
        && nextWave == uint32(sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_SECOND_BROKER_WAVE)))
    {
        PSendMessageToAll(BG_VHR_STRING_SECOND_BROKER, CHAT_MSG_RAID_BOSS_EMOTE, nullptr, nextWave);
        PSendMessageToAll(BG_VHR_STRING_SECOND_BROKER, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, nextWave);
    }

    // A shop run has no brokers to count, so its warnings leave them out.
    if (_shopMode && nextWave == BG_VHR_MIDBOSS_WAVE)
    {
        PickWarchief();
        SendTextToAll(_warchiefGuid
            ? Trinity::StringFormat("Wave {} is the Warchief, {}.", nextWave, _warchiefName)
            : Trinity::StringFormat("Wave {} is a champion.", nextWave));
    }
    else if (_shopMode && nextWave == BG_VHR_FINAL_WAVE)
        SendTextToAll("The next wave is the last.");
    else if (nextWave == BG_VHR_MIDBOSS_WAVE)
    {
        PickWarchief();
        if (_warchiefGuid)
        {
            PSendMessageToAll(BG_VHR_STRING_WARCHIEF_NEXT, CHAT_MSG_RAID_BOSS_EMOTE, nullptr, nextWave, _warchiefName.c_str(), brokers);
            PSendMessageToAll(BG_VHR_STRING_WARCHIEF_NEXT, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, nextWave, _warchiefName.c_str(), brokers);
        }
        else
        {
            PSendMessageToAll(BG_VHR_STRING_CHAMPION_NEXT, CHAT_MSG_RAID_BOSS_EMOTE, nullptr, nextWave, brokers);
            PSendMessageToAll(BG_VHR_STRING_CHAMPION_NEXT, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, nextWave, brokers);
        }
    }
    else if (nextWave == BG_VHR_FINAL_WAVE)
    {
        PSendMessageToAll(BG_VHR_STRING_FINAL_NEXT, CHAT_MSG_RAID_BOSS_EMOTE, nullptr, brokers);
        PSendMessageToAll(BG_VHR_STRING_FINAL_NEXT, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, brokers);
    }

    // The event's rewards are in the drop above; now it is over.
    EndWaveEvent();
}

void BattlegroundVHR::OnRuneTaken(Player* taker, uint32 runeSpellId)
{
    if (!taker || !runeSpellId || !VioletHoldBoons::SharesRunes(taker))
        return;

    // Each member casts the rune on themselves, so whatever it does happens
    // around them - their own freeze, their own core, their own reflection.
    // Cast by the member, not the trap, so nothing here can trip another
    // pickup.
    for (ObjectGuid guid : GetHumanRoster(true))
    {
        if (guid == taker->GetGUID())
            continue;
        Player* member = ObjectAccessor::FindPlayer(guid);
        if (!member || !member->IsInWorld() || !member->IsAlive() || member->GetMap() != taker->GetMap())
            continue;
        member->CastSpell(member, runeSpellId, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }
}

bool BattlegroundVHR::CanPickUpPowerup(Player const* player) const
{
    // The clones are Players on the enemy team and walk right over the drop on
    // their way in, so without this the wave eats the party's reward. A
    // Fellowship ally is on the party's side but the runes are the party's.
    return player && player->GetBGTeam() == _humanTeam && !IsAlly(player->GetGUID());
}

// Find a spot for a dropped powerup. This does not fail: the party earned the
// reward, so something is always placed. Only two things are never traded away
// - there has to be real ground, and the spot has to be inside the room. Every
// other preference is given back a step at a time, and if the whole ladder is
// exhausted the drop simply lands next to somebody.
bool BattlegroundVHR::PickBuffPosition(std::vector<Position> const& taken, Position& out) const
{
    Map* map = GetBgMap();
    if (!map)
        return false;

    std::vector<ObjectGuid> const roster = GetHumanRoster(true);

    // Snap to whatever floor is under a point and confirm it is in the room.
    // Height is searched from well above the chamber floor and over a long
    // distance on purpose: the ramp and the cell ledges are metres above it and
    // are perfectly good places for a rune to sit.
    auto groundAt = [map](float x, float y, Position& result) -> bool
    {
        float const z = map->GetHeight(PHASEMASK_NORMAL, x, y, kChamberCentre.GetPositionZ() + 15.0f, true, 40.0f);
        if (z <= INVALID_HEIGHT)
            return false;

        if (!map->isInLineOfSight(kChamberCentre.GetPositionX(), kChamberCentre.GetPositionY(), kChamberCentre.GetPositionZ() + 2.0f,
            x, y, z + 2.0f, PHASEMASK_NORMAL, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
            return false;

        result.Relocate(x, y, z + 0.5f, frand(0.0f, 2.0f * float(M_PI)));
        return true;
    };

    auto farEnough = [](Position const& pos, std::vector<Position> const& others, float distance) -> bool
    {
        if (distance <= 0.0f)
            return true;

        for (Position const& other : others)
            if (pos.GetExactDist2d(other) < distance)
                return false;

        return true;
    };

    std::vector<Position> livingPositions;
    livingPositions.reserve(roster.size());
    for (ObjectGuid guid : roster)
        if (Player const* member = ObjectAccessor::FindPlayer(guid))
            livingPositions.push_back(*member);

    std::vector<Position> cellPositions;
    cellPositions.reserve(BG_VHR_OBJECT_CELL_MAX);
    for (VhrCell const& cell : kCells)
        cellPositions.push_back(cell.release);

    // Separation from other drops is surrendered first because two runes near
    // each other is only untidy; landing on the party or in a gate actually
    // changes how the wave plays. The last rung asks for nothing at all.
    struct Relaxation
    {
        float fromDrops;
        float fromPlayers;
        float fromCells;
    };
    static Relaxation const kLadder[] =
    {
        // Rung 0 is the ideal, and the only one the header constants describe.
        { float(BG_VHR_BUFF_MIN_DROP_DISTANCE), float(BG_VHR_BUFF_MIN_PLAYER_DISTANCE), float(BG_VHR_BUFF_MIN_CELL_DISTANCE) },
        {  8.0f, 20.0f, 12.0f },
        {  4.0f, 16.0f, 12.0f },
        {  0.0f, 12.0f, 10.0f },
        {  0.0f,  6.0f,  8.0f },
        {  0.0f,  0.0f,  6.0f },
        {  0.0f,  0.0f,  0.0f }
    };

    static float const kRadii[] = { 12.0f, 18.0f, 24.0f, 30.0f, 8.0f, 34.0f };

    for (Relaxation const& rung : kLadder)
    {
        for (uint32 attempt = 0; attempt < 40; ++attempt)
        {
            float const radius = kRadii[attempt % (sizeof(kRadii) / sizeof(kRadii[0]))];
            float const angle = frand(0.0f, 2.0f * float(M_PI));

            Position candidate;
            if (!groundAt(kChamberCentre.GetPositionX() + radius * std::cos(angle),
                kChamberCentre.GetPositionY() + radius * std::sin(angle), candidate))
                continue;

            if (!farEnough(candidate, cellPositions, rung.fromCells))
                continue;
            if (!farEnough(candidate, livingPositions, rung.fromPlayers))
                continue;
            if (!farEnough(candidate, taken, rung.fromDrops))
                continue;

            out = candidate;
            return true;
        }
    }

    // Nothing in the open worked, so put it where somebody is standing. A rune
    // dropped at the party's feet is a worse reward than one across the room,
    // but it is a reward; silently skipping it is the one outcome to avoid.
    if (!livingPositions.empty())
    {
        Position const& anchor = livingPositions[urand(0, uint32(livingPositions.size()) - 1)];
        for (uint32 attempt = 0; attempt < 24; ++attempt)
        {
            float const angle = frand(0.0f, 2.0f * float(M_PI));
            float const radius = frand(3.0f, 10.0f);

            Position candidate;
            if (groundAt(anchor.GetPositionX() + radius * std::cos(angle),
                anchor.GetPositionY() + radius * std::sin(angle), candidate))
            {
                out = candidate;
                return true;
            }
        }

        // Even the ring failed - drop it exactly on them.
        out = anchor;
        return true;
    }

    // No living players at all. The wipe check is about to end the run, but
    // return a sane spot rather than a garbage one.
    out = kChamberCentre;
    return true;
}

uint32 BattlegroundVHR::SpawnWaveRewardBuffs()
{
    // One drop per three players, rounded UP - 1-3 players get one, 4-6 get
    // two, 7-9 get three, ten get four. Rounded up rather than down so a small
    // party is never left with nothing at all. Fixed to the party size the run
    // started with, so it does not shrink as people die.
    uint32 const wanted = std::min<uint32>(
        (_partySize + BG_VHR_PLAYERS_PER_BUFF - 1) / BG_VHR_PLAYERS_PER_BUFF, BG_VHR_MAX_WAVE_BUFFS);

    // Whatever runes are still lying around from the previous wave go now, so
    // the slots are free and the party never banks two waves' worth. Standing
    // boon brokers are NOT touched - they wait for a taker.
    DespawnWaveRewardBuffs();

    if (!wanted)
        return 0;

    // Speed is deliberately not in the roll - the party is not chasing anyone -
    // nor Restoration, whose health and mana the wave clear has just refilled.
    // Reset Cooldowns, Spawn a Clone of You and Mana Surge's free instant
    // spells (owner 2026-11-20: "as rare as the clones") are the strongest
    // and roll half as often as the rest. Mana Surge is for casters, so it
    // only rolls while the party has one (a caster spec, not a feral druid,
    // retribution paladin or enhancement shaman).
    struct WeightedRune
    {
        uint32 entry;
        uint32 weight;
        bool castersOnly;
    };
    static WeightedRune const kBuffEntries[] =
    {
        { BG_OBJECTID_BERSERKERBUFF_ENTRY,  2, false },
        { BG_VHR_GO_RECHARGE_BUFF,          1, false },
        { BG_VHR_GO_GLACIAL_STASIS_BUFF,    2, false },
        { BG_VHR_GO_VOLATILE_CORE_BUFF,     2, false },
        { BG_VHR_GO_BRIGHT_REFLECTION_BUFF, 1, false },
        { BG_VHR_GO_MANA_SURGE_BUFF,        1, true  }
    };
    std::vector<Player const*> party;
    CollectHumanPlayers(party);
    bool const partyHasCaster = std::any_of(party.begin(), party.end(), [](Player const* member)
    {
        return VioletHoldBoons::IsCasterSpec(member);
    });
    auto inRoll = [partyHasCaster](WeightedRune const& rune) { return !rune.castersOnly || partyHasCaster; };
    auto rollRune = [&inRoll]()
    {
        uint32 total = 0;
        for (WeightedRune const& rune : kBuffEntries)
            if (inRoll(rune))
                total += rune.weight;
        uint32 roll = urand(0, total - 1);
        for (WeightedRune const& rune : kBuffEntries)
        {
            if (!inRoll(rune))
                continue;
            if (roll < rune.weight)
                return rune.entry;
            roll -= rune.weight;
        }
        return kBuffEntries[0].entry;
    };

    // Brokers left over from earlier waves count as taken ground for the
    // placement picker, so nothing is dropped on top of one.
    std::vector<Position> placed;
    uint32 brokerSlot = FindFreeBoonBrokerSlot(placed);
    placed.reserve(placed.size() + wanted * 2 + _bonusRunesPerWave);

    // Boon of Abundance's extra runes come on top; the brokers below still
    // follow the party-size drop only.
    uint32 const runesWanted = std::min<uint32>(wanted + _bonusRunesPerWave, BG_VHR_RUNE_SLOTS);

    bool droppedRune = false;
    for (uint32 i = 0; i < runesWanted; ++i)
    {
        // Only ever false when the instance has no map, in which case nothing
        // can be spawned at all - the picker relaxes its way to an answer for
        // every other case rather than skipping a reward the party earned.
        Position spot;
        if (!PickBuffPosition(placed, spot))
            break;

        uint32 const entry = rollRune();
        if (!AddObject(BG_VHR_OBJECT_BUFF_1 + i, entry, spot, 0.0f, 0.0f,
            std::sin(spot.GetOrientation() / 2.0f), std::cos(spot.GetOrientation() / 2.0f), RESPAWN_IMMEDIATELY))
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundVHR: could not create reward powerup {} for instance {}.",
                entry, GetInstanceID());
            continue;
        }
        droppedRune = true;
        placed.push_back(spot);
    }

    // A shop run's boons are bought at the shop keeper; no broker comes.
    if (_shopMode)
    {
        if (droppedRune)
            _runesOut = true;
        SendRuneFeedIfChanged();
        return 0;
    }

    // And a boon broker PER drop, on top of the runes, never instead of one -
    // plus the Hoarder's extra ones. He waits for a taker (no timer), so a run
    // that never talks to him fills his slots; once all
    // BG_VHR_CREATURE_BOON_BROKER_MAX are standing no more come until one is
    // used.
    // A short-handed party gets one more.
    //
    // The wave scales to the party, but a boon does not: it is bought once and
    // carried by one person, so three people share the same number of offers
    // that eight would and each fight is proportionally thinner. The extra
    // broker is per wave, not per player, so it closes the gap without turning
    // a duo into the best way to play.
    uint32 const shortHandedBrokers = GetPartyStrength() < BG_VHR_SHORT_HANDED_PARTY ? 1u : 0u;

    // The other end of the same gap: one broker per three players still leaves
    // a big party with fewer offers per head than a small one. Every player
    // past the short-handed line banks a fraction of a broker each wave
    // (Centurion.VioletHold.BrokersPerExtraPlayer, live on `.reload config`);
    // each whole one banked comes out as an extra broker. At the default 0.05
    // a full ten banks 0.35 a wave, about one extra broker every three waves.
    uint32 bigPartyBrokers = 0;
    if (_partySize >= BG_VHR_SHORT_HANDED_PARTY)
    {
        float const perPlayer = sWorld->getFloatConfig(CONFIG_CENTURION_VHR_BROKERS_PER_EXTRA_PLAYER);
        _bigPartyBrokerCarry += perPlayer * float(_partySize - (BG_VHR_SHORT_HANDED_PARTY - 1));
        bigPartyBrokers = uint32(_bigPartyBrokerCarry);
        _bigPartyBrokerCarry -= float(bigPartyBrokers);
    }

    // Plus whatever a wave event earned (Gold Rush, a claimed Bounty).
    uint32 brokersWanted = wanted + _bonusBrokersPerWave + shortHandedBrokers + bigPartyBrokers + _eventBonusBrokers;

    // Before the champion, a few more; before the final wave, ten at least.
    uint32 const nextWave = _waveNumber + 1;
    if (nextWave == BG_VHR_MIDBOSS_WAVE)
        brokersWanted += BG_VHR_MIDBOSS_EXTRA_BROKERS;
    else if (nextWave == BG_VHR_FINAL_WAVE)
        brokersWanted = std::max<uint32>(brokersWanted, BG_VHR_FINALE_BROKERS);

    uint32 brokersSpawned = 0;
    if (_personalBrokerMode)
    {
        std::vector<Player const*> roster;
        CollectHumanPlayers(roster);
        for (Player const* ownerConst : roster)
        {
            Player* owner = const_cast<Player*>(ownerConst);
            if (!owner || !EnsurePersonalBrokerPhase(owner))
                continue;

            // Other players' brokers are in disjoint phases and may stand in
            // the same spots. Runes remain in the placement exclusion set.
            std::vector<Position> ownerPlaced = placed;
            uint32 const secondBrokerWave = sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_SECOND_BROKER_WAVE);
            uint32 const base = _waveNumber >= secondBrokerWave ? 2u : 1u;
            uint32 const ordinary = base + GetBonusBrokersPerWave(owner) + _eventBonusBrokers;
            uint32 const common = HasCrucible(owner) && !_humanDiedThisWave ? 1u : 0u;
            for (uint32 i = 0; i < ordinary + common && brokerSlot < BG_VHR_CREATURE_BOON_BROKER_MAX; ++i)
            {
                Position spot;
                if (!PickBuffPosition(ownerPlaced, spot))
                    break;
                if (!SpawnBoonBroker(brokerSlot, spot, i >= ordinary, owner->GetGUID()))
                    break;

                ownerPlaced.push_back(spot);
                ++brokersSpawned;
                std::vector<Position> ignored;
                brokerSlot = FindFreeBoonBrokerSlot(ignored);
            }
        }
    }
    else
        for (uint32 i = 0; i < brokersWanted && brokerSlot < BG_VHR_SHARED_BOON_BROKER_MAX; ++i)
        {
            Position spot;
            if (!PickBuffPosition(placed, spot))
                break;

            if (!SpawnBoonBroker(brokerSlot, spot))
                break;

            placed.push_back(spot);
            ++brokersSpawned;

            std::vector<Position> ignored;
            brokerSlot = FindFreeBoonBrokerSlot(ignored);
        }

    // Crucible pays for the wave just cleared, and only if the whole party
    // made it through without a death. This broker is otherwise ordinary: it
    // waits indefinitely and is consumed by one pick. Its AI asks the run for
    // this tag and rolls only weight-8-or-higher boons.
    if (!_personalBrokerMode && _hasCrucible && !_humanDiedThisWave && brokerSlot < BG_VHR_SHARED_BOON_BROKER_MAX)
    {
        Position spot;
        if (PickBuffPosition(placed, spot) && SpawnBoonBroker(brokerSlot, spot, true))
        {
            placed.push_back(spot);
            ++brokersSpawned;
        }
    }

    if (droppedRune)
        _runesOut = true;

    SendRuneFeedIfChanged();
    // The existing warning text is phrased as a number of brokers answering
    // the party. In personal mode report the base personal award, not the full
    // instance's invisible population or holder-specific Hoarder/Crucible.
    if (_personalBrokerMode)
        return _waveNumber >= uint32(sWorld->getIntConfig(CONFIG_CENTURION_VHR_PERSONAL_SECOND_BROKER_WAVE)) ? 2u : 1u;
    return brokersSpawned;
}

void BattlegroundVHR::DespawnWaveRewardBuffs()
{
    for (uint32 i = 0; i < BG_VHR_RUNE_SLOTS; ++i)
        DelObject(BG_VHR_OBJECT_BUFF_1 + i);

    _runesOut = false;
    SendRuneFeedIfChanged();
}

uint8 BattlegroundVHR::GetStandingRuneMask() const
{
    uint8 mask = 0;
    if (!_runesOut)
        return mask;

    Map* map = FindBgMap();
    if (!map)
        return mask;

    // A taken rune is despawned, not deleted (Battleground::HandleTriggerBuff),
    // so it is the spawned state that says whether it is still there.
    for (uint32 i = 0; i < BG_VHR_RUNE_SLOTS; ++i)
        if (ObjectGuid const guid = BgObjects[BG_VHR_OBJECT_BUFF_1 + i])
            if (GameObject const* rune = map->GetGameObject(guid))
                if (rune->IsInWorld() && rune->isSpawned())
                    mask |= uint8(1u << i);
    return mask;
}

std::string BattlegroundVHR::BuildRuneFeed() const
{
    uint8 const mask = GetStandingRuneMask();
    if (!mask)
        return "VHRUNE:0";

    // The number was the milliseconds runes had left when they still expired;
    // now it is 1 while they cannot be taken yet (the wave is not out), 0
    // once they can.
    Map* map = FindBgMap();
    std::string line = IsWaveLive() ? "VHRUNE:0" : "VHRUNE:1";
    for (uint32 i = 0; i < BG_VHR_RUNE_SLOTS; ++i)
    {
        if (!(mask & (1u << i)))
            continue;
        GameObject const* rune = map->GetGameObject(BgObjects[BG_VHR_OBJECT_BUFF_1 + i]);
        line += Trinity::StringFormat(";{:.1f},{:.1f},{:.1f},{}", rune->GetPositionX(), rune->GetPositionY(), rune->GetPositionZ(),
            rune->GetEntry());
    }
    return line;
}

void BattlegroundVHR::SendRuneFeed(Player* player)
{
    std::string const line = BuildRuneFeed();
    if (player)
    {
        SendSquadFeedLine(player, line);
        return;
    }

    for (auto const& itr : GetPlayers())
        if (itr.second.Team == _humanTeam)
            if (Player* member = ObjectAccessor::FindPlayer(itr.first))
                SendSquadFeedLine(member, line);
}

void BattlegroundVHR::SendBombFeed()
{
    std::vector<ObjectGuid> const roster = GetHumanRoster(true);
    std::string line = "VHBOMB";
    bool any = false;
    for (ObjectGuid guid : roster)
    {
        Player const* member = ObjectAccessor::FindPlayer(guid);
        if (!member || !member->IsInWorld() || !member->HasAura(BG_VHR_SPELL_VOLATILE_CORE))
            continue;
        line += Trinity::StringFormat(";0x{:016X},{:.1f},{:.1f},{:.1f}", guid.GetRawValue(),
            member->GetPositionX(), member->GetPositionY(), member->GetPositionZ());
        any = true;
    }

    // Nobody carrying: say so once, then stay quiet.
    if (!any && !_bombFeedSent)
        return;
    _bombFeedSent = any;

    for (ObjectGuid guid : roster)
        if (Player* member = ObjectAccessor::FindPlayer(guid))
            SendSquadFeedLine(member, line);
}

void BattlegroundVHR::UpdateRuneDisplays()
{
    Map* map = FindBgMap();
    if (!map)
        return;

    bool const locked = !IsWaveLive();
    for (uint32 i = 0; i < BG_VHR_RUNE_SLOTS; ++i)
    {
        GameObject* rune = map->GetGameObject(BgObjects[BG_VHR_OBJECT_BUFF_1 + i]);
        if (!rune)
            continue;

        uint32 const wanted = !locked ? rune->GetGOInfo()->displayId
            : rune->GetEntry() == BG_OBJECTID_BERSERKERBUFF_ENTRY ? uint32(BG_VHR_DISPLAY_BERSERKING_RUNE_LOCKED)
            : uint32(BG_VHR_DISPLAY_CRYSTAL_RUNE_LOCKED);
        if (rune->GetDisplayId() != wanted)
            rune->SetDisplayId(wanted);
    }
}

void BattlegroundVHR::SendRuneFeedIfChanged()
{
    // The runes' own look follows the lock the feed reports.
    UpdateRuneDisplays();

    uint8 const mask = GetStandingRuneMask();
    bool const locked = !IsWaveLive();
    if (mask == _runeFeedMask && (!mask || locked == _runeFeedLocked))
        return;

    _runeFeedMask = mask;
    _runeFeedLocked = locked;
    SendRuneFeed();
}

uint32 BattlegroundVHR::FindFreeBoonBrokerSlot(std::vector<Position>& occupied) const
{
    uint32 const limit = _personalBrokerMode ? BG_VHR_CREATURE_BOON_BROKER_MAX : BG_VHR_SHARED_BOON_BROKER_MAX;
    uint32 freeSlot = limit;

    Map* map = FindBgMap();
    for (uint32 slot = BG_VHR_CREATURE_BOON_BROKER_1; slot < limit; ++slot)
    {
        Creature const* broker = (map && BgCreatures[slot]) ? map->GetCreature(BgCreatures[slot]) : nullptr;
        if (broker && broker->IsInWorld())
        {
            occupied.push_back(*broker);
            continue;
        }

        if (freeSlot == limit)
            freeSlot = slot;
    }

    return freeSlot;
}

bool BattlegroundVHR::SpawnBoonBroker(uint32 slot, Position const& spot, bool commonOnly, ObjectGuid ownerGuid)
{
    // A stale guid in the slot (creature gone without ConsumeBoonBroker) is
    // just cleared; DelCreature logs if it cannot find it, which is fine.
    if (BgCreatures[slot])
    {
        _brokerOwners.erase(BgCreatures[slot]);
        _commonOnlyBrokers.erase(BgCreatures[slot]);
        DelCreature(slot);
    }

    // Face the middle of the room rather than a random wall.
    Position facing = spot;
    facing.SetOrientation(spot.GetAbsoluteAngle(kChamberCentre));

    Creature* broker = AddCreature(VioletHoldBoons::NPC_BOON_BROKER, slot, facing);
    if (!broker)
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundVHR: could not create boon broker (entry {}) for instance {}.",
            VioletHoldBoons::NPC_BOON_BROKER, GetInstanceID());
        return false;
    }

    if (commonOnly)
        _commonOnlyBrokers.insert(broker->GetGUID());
    if (ownerGuid)
    {
        auto phase = _personalBrokerPhases.find(ownerGuid);
        if (phase == _personalBrokerPhases.end())
        {
            _commonOnlyBrokers.erase(broker->GetGUID());
            DelCreature(slot);
            return false;
        }
        _brokerOwners[broker->GetGUID()] = ownerGuid;
        // The broker has only the private bit. Its owner carries normal plus
        // that bit, so the rest of the battleground remains mutually visible.
        broker->SetPhaseMask(phase->second, true);
    }

    return true;
}

uint32 BattlegroundVHR::EnsurePersonalBrokerPhase(Player* player)
{
    if (!player || !_personalBrokerMode || player->GetBGTeam() != _humanTeam)
        return 0;

    auto existing = _personalBrokerPhases.find(player->GetGUID());
    if (existing != _personalBrokerPhases.end())
    {
        if (!(player->GetPhaseMask() & existing->second))
            player->SetPhaseMask(player->GetPhaseMask() | existing->second, true);
        return existing->second;
    }

    uint32 used = PHASEMASK_NORMAL;
    for (auto const& entry : _personalBrokerPhases)
        used |= entry.second;
    for (ObjectGuid guid : GetHumanRoster(false))
        if (Player const* member = ObjectAccessor::FindPlayer(guid))
            if (member->GetPhaseMask() != uint32(PHASEMASK_ANYWHERE))
                used |= member->GetPhaseMask();

    for (int32 bit = 31; bit >= 1; --bit)
    {
        uint32 const phase = uint32(1) << bit;
        if (used & phase)
            continue;
        _personalBrokerPhases[player->GetGUID()] = phase;
        player->SetPhaseMask(player->GetPhaseMask() | phase, true);
        return phase;
    }

    TC_LOG_ERROR("bg.battleground", "BattlegroundVHR: no free phase bit for personal brokers owned by {} in instance {}.",
        player->GetGUID().ToString(), GetInstanceID());
    return 0;
}

void BattlegroundVHR::CollectHumanPlayers(std::vector<Player const*>& out) const
{
    for (ObjectGuid guid : GetHumanRoster(false))
        if (Player const* player = ObjectAccessor::FindPlayer(guid))
            out.push_back(player);
}

bool BattlegroundVHR::WasHitByOtherAlly(ObjectGuid victim, ObjectGuid holder, uint32 nowMs, uint32 windowMs) const
{
    auto const hits = _recentHits.find(victim);
    if (hits == _recentHits.end())
        return false;

    for (auto const& [attacker, atMs] : hits->second)
        if (attacker != holder && nowMs - atMs <= windowMs)
            return true;
    return false;
}

void BattlegroundVHR::ConsumeBoonBroker(ObjectGuid brokerGuid)
{
    if (!brokerGuid)
        return;

    for (uint32 slot = BG_VHR_CREATURE_BOON_BROKER_1; slot < BG_VHR_CREATURE_BOON_BROKER_MAX; ++slot)
    {
        if (BgCreatures[slot] != brokerGuid)
            continue;

        _commonOnlyBrokers.erase(brokerGuid);
        _brokerOwners.erase(brokerGuid);
        DelCreature(slot);
        return;
    }
}

ObjectGuid BattlegroundVHR::GetBoonBrokerOwner(ObjectGuid brokerGuid) const
{
    auto itr = _brokerOwners.find(brokerGuid);
    return itr != _brokerOwners.end() ? itr->second : ObjectGuid::Empty;
}

uint32 BattlegroundVHR::GetExtraPlayerPhaseMask(Player const* player) const
{
    if (!player)
        return 0;
    auto itr = _personalBrokerPhases.find(player->GetGUID());
    return itr != _personalBrokerPhases.end() ? itr->second : 0;
}

ObjectGuid BattlegroundVHR::GetShopKeeperGuid() const
{
    return BgCreatures.size() > BG_VHR_CREATURE_SHOP_KEEPER ? BgCreatures[BG_VHR_CREATURE_SHOP_KEEPER] : ObjectGuid::Empty;
}

void BattlegroundVHR::SpawnShopKeeper()
{
    if (BgCreatures[BG_VHR_CREATURE_SHOP_KEEPER])
        DelCreature(BG_VHR_CREATURE_SHOP_KEEPER);

    // Onto the landing's floor wherever the spot's height is a little off,
    // but never down onto the chamber floor below if the search misses.
    Position spot = kShopKeeperSpot;
    if (Map* map = FindBgMap())
    {
        float const z = map->GetHeight(PHASEMASK_NORMAL, spot.GetPositionX(), spot.GetPositionY(),
            spot.GetPositionZ() + 3.0f, true, 6.0f);
        if (z > INVALID_HEIGHT && std::fabs(z - kPlayerStart.GetPositionZ()) < 1.5f)
            spot.m_positionZ = z;
    }
    spot.SetOrientation(spot.GetAbsoluteAngle(kPlayerStart));

    if (!AddCreature(VioletHoldBoons::NPC_BOON_BROKER, BG_VHR_CREATURE_SHOP_KEEPER, spot))
        TC_LOG_ERROR("bg.battleground", "BattlegroundVHR: could not create the shop keeper (entry {}) for instance {}.",
            VioletHoldBoons::NPC_BOON_BROKER, GetInstanceID());
}

bool BattlegroundVHR::StartShop()
{
    if (_shopMode && _shop.IsOpen())
        return false;

    _shopMode = true;
    std::vector<Player const*> roster;
    CollectHumanPlayers(roster);
    _shop.Open(roster);
    SpawnShopKeeper();
    return true;
}

BattlegroundVHR::NextWaveCall BattlegroundVHR::GetNextWaveCall() const
{
    if (!_shopMode || GetStatus() != STATUS_IN_PROGRESS || !VioletHoldTuning::Int("Wave.ReadyToStart"))
        return NextWaveCall::None;
    if (_waveState == WaveState::Preparing && _waitingForReady)
        return NextWaveCall::Start;
    // Never on top of the last wave: what comes after it is the win.
    if (_waveState == WaveState::Fighting && _waveNumber < BG_VHR_FINAL_WAVE && VioletHoldTuning::Int("Wave.CallEarly"))
        return NextWaveCall::CallEarly;
    return NextWaveCall::None;
}

void BattlegroundVHR::StartReadyCountdown()
{
    _waitingForReady = false;
    _readyTimeoutMs = 0;
    _prepTimerMs = uint32(std::max<int32>(1, VioletHoldTuning::Int("Wave.ReadyCountdownSeconds"))) * IN_MILLISECONDS;
    _lastCountdownSecond = (_prepTimerMs / IN_MILLISECONDS) + 1;
    AnnounceWaveCountdown();
    NotifyShopChanged();
}

std::string BattlegroundVHR::StartNextWave(Player* player)
{
    if (!player)
        return std::string();

    switch (GetNextWaveCall())
    {
        case NextWaveCall::Start:
            // One player's word is enough (owner 2026-11-20).
            if (GetHumanRoster(false).size() > 1)
                SendTextToAll(Trinity::StringFormat("{} sends wave {} in.", player->GetName(), _waveNumber));
            // Everyone standing goes in full: health and mana, pets too
            // (owner 2026-12-18) - whatever the shop or a gear swap cost them.
            for (ObjectGuid guid : GetHumanRoster(false))
                if (Player* member = ObjectAccessor::FindPlayer(guid))
                    if (member->IsInWorld() && member->IsAlive())
                        RestoreHealthAndMana(member);
            for (ObjectGuid guid : _allies)
                if (Player* ally = ObjectAccessor::FindPlayer(guid))
                    if (ally->IsInWorld() && ally->IsAlive())
                        RestoreHealthAndMana(ally);
            StartReadyCountdown();
            return "Here they come.";
        case NextWaveCall::CallEarly:
            return CallNextWaveEarly(player);
        default:
            break;
    }

    if (!_shopMode || !VioletHoldTuning::Int("Wave.ReadyToStart"))
        return "The next wave comes on its own timer.";
    if (_waveState == WaveState::Fighting)
        return _waveNumber >= BG_VHR_FINAL_WAVE ? "This is the last wave. Finish it." : "Finish this wave first.";
    if (_waveState == WaveState::Preparing)
        return "The wave is already coming.";
    return "The next wave is still being seated.";
}

std::string BattlegroundVHR::CallNextWaveEarly(Player* caller)
{
    uint32 const nextWave = _waveNumber + 1;
    uint32 const standing = CountAliveEnemies();
    int32 const cap = VioletHoldTuning::Int("Wave.CallEarlyMaxEnemies");
    if (cap > 0 && standing + GetEnemyCountForWave(nextWave) > uint32(cap))
        return Trinity::StringFormat("Too many are still standing ({}). Thin them out first.", standing);

    // Everything still behind a door comes out now: the whole of this wave is
    // on the floor before the next one is seated.
    ReleaseHeldClones(VhrCloneRelease::OnEnemyDeath);
    ReleaseHeldClones(VhrCloneRelease::AfterDelay);
    _timedReleaseMs = 0;
    _staggerReleaseMs = 0;

    // Whoever is standing - this wave's, and any earlier call's - fights on
    // beside the next one. Rebuilt each call, so the dead drop out of it.
    _carriedOver.clear();
    for (auto const& itr : GetPlayers())
        if (itr.second.Team == _enemyTeam && !itr.second.OfflineRemoveTime
            && _eliminated.find(itr.first) == _eliminated.end())
            _carriedOver.insert(itr.first);

    uint32 const bonus = uint32(std::max<int32>(0, VioletHoldTuning::Int("Wave.CallEarlyShards")));
    if (bonus)
        for (ObjectGuid guid : GetHumanRoster(false))
            _shop.AddShards(guid, bonus);
    std::string const name = caller->GetName();
    SendTextToAll(bonus
        ? Trinity::StringFormat("{} calls wave {} in on top of {} still standing! +{} shards each.", name, nextWave, standing, bonus)
        : Trinity::StringFormat("{} calls wave {} in on top of {} still standing!", name, nextWave, standing));

    // This wave pays now: shards, runes, the per-wave boon charges. Raising
    // the dead and topping everyone up wait for a clear floor (CompleteWave).
    ResetPerWaveCharges();
    for (ObjectGuid guid : GetHumanRoster(false))
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            if (player->IsInWorld() && player->IsAlive())
                VioletHoldClassBoons::OnWaveRestored(player);
    PayOutWave(true);
    // Seated, it opens at once: no preparation window in the middle of a fight.
    _skipNextPrep = true;
    BeginWave();
    NotifyShopChanged();
    return "Here they come.";
}

char const* BattlegroundVHR::SkipToNextWave()
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return "The run has not started (or is over).";

    switch (_waveState)
    {
        case WaveState::Preparing:
            _waitingForReady = false;
            _readyTimeoutMs = 0;
            _prepTimerMs = 1;
            return "The gates open now.";
        case WaveState::AwaitingSpawn:
            _skipNextPrep = true;
            return "The wave is still being seated; its gates open the moment it is.";
        case WaveState::Fighting:
        {
            _skipNextPrep = true;
            // Copied first: every death edits the held-back list, and the
            // last one clears the wave.
            std::vector<ObjectGuid> enemies = _waveEnemies;
            enemies.insert(enemies.end(), _carriedOver.begin(), _carriedOver.end());
            for (ObjectGuid guid : enemies)
                if (Player* enemy = ObjectAccessor::FindPlayer(guid))
                    if (enemy->IsInWorld() && enemy->IsAlive())
                        enemy->KillSelf();
            return "The wave falls; the next one opens as soon as it is seated.";
        }
        default:
            return "Nothing to skip yet.";
    }
}

bool BattlegroundVHR::AddShopSlot()
{
    if (!_shopMode)
        return false;
    std::vector<Player const*> roster;
    CollectHumanPlayers(roster);
    bool const added = _shop.AddSlot(roster);
    NotifyShopChanged();
    return added;
}

void BattlegroundVHR::NotifyShopChanged()
{
    if (!_shopMode)
        return;
    Map* map = FindBgMap();
    Creature* keeper = map ? map->GetCreature(GetShopKeeperGuid()) : nullptr;
    if (keeper && keeper->AI())
        keeper->AI()->DoAction(BG_VHR_ACTION_SHOP_CHANGED);
}

void BattlegroundVHR::PayWaveShards(bool early)
{
    std::vector<Player const*> roster;
    CollectHumanPlayers(roster);

    for (Player const* member : roster)
    {
        if (!member)
            continue;
        uint32 const fromKills = _shop.TakeKillingBlowShards(member->GetGUID());
        uint32 interest = 0;
        uint32 const paid = _shop.PayWave(member, interest);
        if (!member->GetSession())
            continue;

        std::string line = Trinity::StringFormat("Wave {} {}: +{} shards", _waveNumber, early ? "called past" : "cleared", paid);
        if (interest)
            line += Trinity::StringFormat(" ({} of it interest)", interest);
        if (fromKills)
            line += Trinity::StringFormat(", +{} from killing blows", fromKills);
        line += Trinity::StringFormat(". You have {} shards to spend at the broker.", _shop.GetShards(member->GetGUID()));
        ChatHandler(member->GetSession()).SendSysMessage(line.c_str());
    }

    _shop.AgeBoard(roster);
    NotifyShopChanged();
}

void BattlegroundVHR::SendTextToAll(std::string const& text)
{
    // A raid boss emote shows mid-screen AND in the chat frame; a second
    // BG-system copy only printed every line twice in chat.
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID_BOSS_EMOTE, LANG_UNIVERSAL, ObjectGuid::Empty, ObjectGuid::Empty, text, 0);
    SendPacketToAll(&data);
}

// --- wave events ------------------------------------------------------------

namespace
{
struct WaveEventInfo
{
    VhrWaveEvent event;
    // Its tuning name: Event.Weight.<knob> (VioletHoldTuning).
    char const* knob;
    char const* name;
    // What the event does, as announced; brokerText (when set) replaces it in
    // a run without the shop.
    char const* text;
    char const* brokerText;
};

WaveEventInfo const kWaveEvents[] =
{
    { VhrWaveEvent::BloodMoon,   "BloodMoon",   "BLOOD MOON",   "everyone in the Hold deals more damage", nullptr },
    { VhrWaveEvent::Quicksilver, "Quicksilver", "QUICKSILVER",  "everyone moves, attacks and casts faster", nullptr },
    { VhrWaveEvent::Giants,      "Giants",      "GIANTS",       "fewer clones, but bigger and tougher", nullptr },
    { VhrWaveEvent::Swarm,       "Swarm",       "SWARM",        "more clones, each weaker", nullptr },
    { VhrWaveEvent::GoldRush,    "GoldRush",    "GOLD RUSH",    "killing blows pay extra shards", "an extra boon broker comes when this wave falls" },
    // Bounty's text is written in AnnounceWaveEvent (it names the clock and the purse).
    { VhrWaveEvent::Bounty,      "Bounty",      "BOUNTY",       "", "" },
    { VhrWaveEvent::MirrorMatch, "MirrorMatch", "MIRROR MATCH", "the whole wave is your own reflections", nullptr },
    // Its text names the party member (AnnounceWaveEvent).
    { VhrWaveEvent::Doppelganger, "Doppelganger", "DOPPELGANGER", "every clone in this wave is", nullptr },
};

WaveEventInfo const* FindWaveEvent(VhrWaveEvent event)
{
    for (WaveEventInfo const& info : kWaveEvents)
        if (info.event == event)
            return &info;
    return nullptr;
}

constexpr uint32 kWaveEventAuras[] = { BG_VHR_SPELL_BLOOD_MOON, BG_VHR_SPELL_QUICKSILVER, BG_VHR_SPELL_GIANT, BG_VHR_SPELL_BOUNTY };
}

char const* BattlegroundVHR::GetWaveEventName(VhrWaveEvent event)
{
    WaveEventInfo const* info = FindWaveEvent(event);
    return info ? info->name : "NONE";
}

bool BattlegroundVHR::HasWaveEventAura(Player const* player)
{
    if (!player)
        return false;
    for (uint32 spellId : kWaveEventAuras)
        if (player->HasAura(spellId))
            return true;
    return false;
}

void BattlegroundVHR::RemoveWaveEventAuras(Player* player)
{
    if (!player)
        return;
    for (uint32 spellId : kWaveEventAuras)
        player->RemoveAurasDueToSpell(spellId);
}

void BattlegroundVHR::RollWaveEvent(uint32 wave)
{
    _waveEvent = VhrWaveEvent::None;
    if (_forcedWaveEvent != VhrWaveEvent::None)
    {
        // A GM's pick (.vhr event) goes on whatever wave comes next.
        _waveEvent = _forcedWaveEvent;
        _forcedWaveEvent = VhrWaveEvent::None;
        return;
    }

    if (wave < uint32(VioletHoldTuning::Int("Event.FirstWave")) || wave == BG_VHR_MIDBOSS_WAVE || wave >= BG_VHR_FINAL_WAVE)
        return;
    if (!roll_chance_i(VioletHoldTuning::Int("EventChancePercent")))
        return;

    // Weighted by Event.Weight.<Name> (0 = never), never last wave's again.
    std::vector<std::pair<VhrWaveEvent, uint32>> pool;
    uint32 total = 0;
    for (WaveEventInfo const& info : kWaveEvents)
    {
        if (info.event == _lastWaveEvent)
            continue;
        uint32 const weight = uint32(std::max<int32>(0, VioletHoldTuning::Int(
            (std::string("Event.Weight.") + info.knob).c_str())));
        if (!weight)
            continue;
        pool.emplace_back(info.event, weight);
        total += weight;
    }
    if (!total)
        return;
    uint32 roll = urand(1, total);
    for (auto const& [event, weight] : pool)
    {
        if (roll <= weight)
        {
            _waveEvent = event;
            return;
        }
        roll -= weight;
    }
}

uint32 BattlegroundVHR::AdjustEnemyCountForEvent(uint32 count) const
{
    switch (_waveEvent)
    {
        case VhrWaveEvent::Giants:
            return std::max<uint32>(1, count * uint32(VioletHoldTuning::Int("Event.GiantsCountPercent")) / 100);
        case VhrWaveEvent::Swarm:
            return std::min<uint32>(BG_VHR_MAX_ENEMIES, count * uint32(VioletHoldTuning::Int("Event.SwarmCountPercent")) / 100);
        default:
            return count;
    }
}

namespace
{
// An event aura's numbers come from the tuning knobs, not the DBC row: each
// listed effect is set to its amount as the aura goes on.
void SetEventAuraAmounts(Aura* aura, std::initializer_list<std::pair<uint8, int32>> amounts)
{
    if (!aura)
        return;
    for (auto const& [index, amount] : amounts)
        if (AuraEffect* effect = aura->GetEffect(index))
            effect->ChangeAmount(amount);
}
}

void BattlegroundVHR::AnnounceWaveEvent()
{
    WaveEventInfo const* info = FindWaveEvent(_waveEvent);
    if (!info)
        return;
    char const* text = (!_shopMode && info->brokerText) ? info->brokerText : info->text;
    if (_waveEvent == VhrWaveEvent::Bounty)
    {
        int32 const seconds = VioletHoldTuning::Int("Event.BountySeconds");
        SendTextToAll(_shopMode
            ? Trinity::StringFormat("Wave {} - BOUNTY: one clone is marked with a skull - kill it within {} seconds and everyone gets {} shards, or it escapes.",
                _waveNumber, seconds, VioletHoldTuning::Int("Event.BountyShards"))
            : Trinity::StringFormat("Wave {} - BOUNTY: one clone is marked with a skull - kill it within {} seconds for an extra boon broker, or it escapes.",
                _waveNumber, seconds));
        return;
    }
    if (_waveEvent == VhrWaveEvent::Doppelganger)
    {
        SendTextToAll(Trinity::StringFormat("Wave {} - {}: {} {}.", _waveNumber, info->name, text,
            _doppelgangerName.empty() ? std::string("one of you") : _doppelgangerName));
        return;
    }
    SendTextToAll(Trinity::StringFormat("Wave {} - {}: {}.", _waveNumber, info->name, text));
}

void BattlegroundVHR::ApplyWaveEventToClones()
{
    if (_waveEvent != VhrWaveEvent::Giants)
        return;
    // At their seats, so the party watches them grow behind the doors.
    int32 const scale = VioletHoldTuning::Int("Event.GiantScalePercent");
    int32 const health = VioletHoldTuning::Int("Event.GiantHealthPercent");
    for (ObjectGuid guid : _waveEnemies)
        if (Player* enemy = ObjectAccessor::FindPlayer(guid))
        {
            SetEventAuraAmounts(enemy->AddAura(BG_VHR_SPELL_GIANT, enemy), { { 0, scale }, { 1, health } });
            enemy->SetFullHealth();
        }
}

void BattlegroundVHR::ApplyWaveEventAtGates()
{
    switch (_waveEvent)
    {
        case VhrWaveEvent::BloodMoon:
        case VhrWaveEvent::Quicksilver:
        {
            // Everybody in the Hold: the party, its allies, every clone.
            bool const bloodMoon = _waveEvent == VhrWaveEvent::BloodMoon;
            uint32 const spellId = bloodMoon ? BG_VHR_SPELL_BLOOD_MOON : BG_VHR_SPELL_QUICKSILVER;
            int32 const damage = VioletHoldTuning::Int("Event.BloodMoonDamagePercent");
            int32 const speed = VioletHoldTuning::Int("Event.QuicksilverSpeedPercent");
            int32 const haste = VioletHoldTuning::Int("Event.QuicksilverHastePercent");
            for (auto const& itr : GetPlayers())
                if (Player* player = ObjectAccessor::FindPlayer(itr.first))
                    if (player->IsInWorld())
                    {
                        Aura* aura = player->AddAura(spellId, player);
                        if (bloodMoon)
                            SetEventAuraAmounts(aura, { { 0, damage } });
                        else
                            SetEventAuraAmounts(aura, { { 0, speed }, { 1, haste }, { 2, haste } });
                    }
            break;
        }
        case VhrWaveEvent::GoldRush:
            if (!_shopMode)
                ++_eventBonusBrokers;
            break;
        case VhrWaveEvent::Bounty:
        {
            // One of the clones that walks out now, never a held-back one.
            std::vector<Player*> candidates;
            for (ObjectGuid guid : _waveEnemies)
                if (!IsHeldClone(guid))
                    if (Player* enemy = ObjectAccessor::FindPlayer(guid))
                        if (enemy->IsAlive())
                            candidates.push_back(enemy);
            if (candidates.empty())
                break;
            Player* target = Trinity::Containers::SelectRandomContainerElement(candidates);
            // The mark counts down the time the party has (the client shows
            // the aura's duration), and the bounty sprints off.
            int32 const escapeMs = VioletHoldTuning::Int("Event.BountySeconds") * int32(IN_MILLISECONDS);
            if (Aura* mark = target->AddAura(BG_VHR_SPELL_BOUNTY, target))
            {
                mark->SetMaxDuration(escapeMs);
                mark->SetDuration(escapeMs);
            }
            target->AddAura(BG_VHR_SPELL_BOUNTY_SPRINT, target);
            _bountyGuid = target->GetGUID();
            _bountyEscapeMs = uint32(escapeMs);
            SetBountyIcon(_bountyGuid);
            break;
        }
        default:
            break;
    }
}

void BattlegroundVHR::SetBountyIcon(ObjectGuid target)
{
    // The skull, for every group the party is in (Empty takes it off).
    std::set<Group*> groups;
    for (ObjectGuid guid : GetHumanRoster(false))
        if (Player* member = ObjectAccessor::FindPlayer(guid))
            if (Group* group = member->GetGroup())
                groups.insert(group);
    for (Group* group : groups)
        group->SetTargetIcon(BG_VHR_BOUNTY_RAID_ICON, ObjectGuid::Empty, target);
}

void BattlegroundVHR::BountyEscapes()
{
    ObjectGuid const guid = _bountyGuid;
    _bountyGuid.Clear();
    _bountyEscapeMs = 0;
    SetBountyIcon(ObjectGuid::Empty);

    Player* bounty = guid ? ObjectAccessor::FindPlayer(guid) : nullptr;
    if (!bounty || !bounty->IsAlive())
        return;

    SendTextToAll("The bounty got away!");
    // Back through a door it came out of, out of sight, and out of the wave.
    // The guid is already cleared, so this death pays nobody.
    bounty->RemoveAurasDueToSpell(BG_VHR_SPELL_BOUNTY);
    bounty->AddAura(SPELL_ARENA_PREPARATION, bounty);
    if (!_waveCells.empty())
    {
        Position const& cell = kCells[_waveCells.front()].release;
        bounty->NearTeleportTo(cell.GetPositionX(), cell.GetPositionY(), cell.GetPositionZ(), cell.GetOrientation());
    }
    bounty->KillSelf();
}

void BattlegroundVHR::OnWaveEventKill(Player* victim)
{
    if (!victim || !_bountyGuid || victim->GetGUID() != _bountyGuid)
        return;
    _bountyGuid.Clear();
    _bountyEscapeMs = 0;
    SetBountyIcon(ObjectGuid::Empty);

    if (_shopMode)
    {
        uint32 const purse = uint32(std::max<int32>(0, VioletHoldTuning::Int("Event.BountyShards")));
        for (ObjectGuid guid : GetHumanRoster(false))
            _shop.AddShards(guid, purse);
        SendTextToAll(Trinity::StringFormat("The bounty is claimed: {} shards each!", purse));
        NotifyShopChanged();
    }
    else
    {
        ++_eventBonusBrokers;
        SendTextToAll("The bounty is claimed: an extra boon broker will come when this wave falls!");
    }
}

void BattlegroundVHR::EndWaveEvent()
{
    if (_waveEvent == VhrWaveEvent::None)
        return;
    for (auto const& itr : GetPlayers())
        if (Player* player = ObjectAccessor::FindPlayer(itr.first))
            RemoveWaveEventAuras(player);
    _lastWaveEvent = _waveEvent;
    _waveEvent = VhrWaveEvent::None;
    _bountyGuid.Clear();
    _bountyEscapeMs = 0;
    _doppelgangerName.clear();
    _eventBonusBrokers = 0;
}

bool BattlegroundVHR::MayUseBoonBroker(Player const* player, ObjectGuid brokerGuid) const
{
    if (!player)
        return false;
    // The shop keeper serves the whole party, whatever the broker mode.
    if (IsShopKeeper(brokerGuid))
        return player->GetBGTeam() == _humanTeam && !IsAlly(player->GetGUID());
    ObjectGuid const owner = GetBoonBrokerOwner(brokerGuid);
    return !_personalBrokerMode ? !owner : owner == player->GetGUID();
}

uint8 BattlegroundVHR::GetBrokerBonusOffers(Player const* player) const
{
    return _personalBrokerMode && player ? VioletHoldBoons::GetStacks(player, VioletHoldBoons::Boon::Greed) : _brokerBonusOffers;
}

void BattlegroundVHR::AddBrokerBonusOffers(Player* /*player*/, uint8 count)
{
    if (_personalBrokerMode)
        return; // the holder's aura is the personal counter
    _brokerBonusOffers = uint8(std::min<uint32>(uint32(_brokerBonusOffers) + count, 250));
}

uint8 BattlegroundVHR::GetBonusBrokersPerWave(Player const* player) const
{
    return _personalBrokerMode && player ? VioletHoldBoons::GetStacks(player, VioletHoldBoons::Boon::Hoarder) : _bonusBrokersPerWave;
}

void BattlegroundVHR::AddBonusBrokersPerWave(Player* /*player*/, uint8 count)
{
    if (_personalBrokerMode)
        return; // the holder's aura is the personal counter
    _bonusBrokersPerWave = uint8(std::min<uint32>(uint32(_bonusBrokersPerWave) + count, BG_VHR_SHARED_BOON_BROKER_MAX));
}

void BattlegroundVHR::AddBonusRunesPerWave(uint8 count)
{
    _bonusRunesPerWave = uint8(std::min<uint32>(uint32(_bonusRunesPerWave) + count, BG_VHR_MAX_BONUS_RUNES));
}

uint8 BattlegroundVHR::GetSecondOpinionCharges(Player const* player) const
{
    if (_personalBrokerMode && player)
    {
        auto itr = _personalSecondOpinionCharges.find(player->GetGUID());
        return itr != _personalSecondOpinionCharges.end() ? itr->second : 0;
    }
    return _secondOpinionCharges;
}

void BattlegroundVHR::AddSecondOpinionCharges(Player* player, uint8 count)
{
    if (_personalBrokerMode && player)
    {
        uint8& charges = _personalSecondOpinionCharges[player->GetGUID()];
        charges = uint8(std::min<uint32>(uint32(charges) + count, 3));
        return;
    }
    _secondOpinionCharges = uint8(std::min<uint32>(uint32(_secondOpinionCharges) + count, 3));
}

bool BattlegroundVHR::SpendSecondOpinion(Player const* player)
{
    if (_personalBrokerMode && player)
    {
        auto itr = _personalSecondOpinionCharges.find(player->GetGUID());
        if (itr == _personalSecondOpinionCharges.end() || !itr->second)
            return false;
        --itr->second;
        return true;
    }
    if (!_secondOpinionCharges)
        return false;
    --_secondOpinionCharges;
    return true;
}

bool BattlegroundVHR::HasCrucible(Player const* player) const
{
    return _personalBrokerMode && player ? player->HasAura(VioletHoldBoons::SPELL_BOON_CRUCIBLE) : _hasCrucible;
}

void BattlegroundVHR::EnableCrucible(Player* /*player*/)
{
    if (!_personalBrokerMode)
        _hasCrucible = true;
}

void BattlegroundVHR::RequestAlly(Player const* requester)
{
    if (!requester)
        return;

    VhrAllyRequest request;
    request.id = ++_nextAllyRequestId;
    request.requester = requester->GetGUID();
    request.where = requester->GetPosition();

    // The party's level band, for a fair pick - the same rule BotSourced waves
    // use for their opponents.
    for (ObjectGuid guid : GetHumanRoster(true))
        if (Player const* member = ObjectAccessor::FindPlayer(guid))
        {
            uint32 const level = member->GetLevel();
            if (!request.partyMinLevel || level < request.partyMinLevel)
                request.partyMinLevel = level;
            if (level > request.partyMaxLevel)
                request.partyMaxLevel = level;
        }
    if (!request.partyMinLevel)
        request.partyMinLevel = request.partyMaxLevel = requester->GetLevel();

    _allyRequests.push_back(request);
    _allyRetryMs = 0;
}

bool BattlegroundVHR::RequestReflection(Player const* requester, std::string const& namePrefix, uint8 diminishedStacks)
{
    if (!requester || requester->GetBGTeam() != _humanTeam || IsAlly(requester->GetGUID()))
        return false;

    VhrAllyRequest request;
    request.id = ++_nextAllyRequestId;
    request.requester = requester->GetGUID();
    request.where = requester->GetPosition();
    request.partyMinLevel = request.partyMaxLevel = requester->GetLevel();
    request.source = requester->GetGUID();
    request.fleeting = true;
    request.namePrefix = namePrefix;
    request.diminishedStacks = diminishedStacks;

    _allyRequests.push_back(request);
    _allyRetryMs = 0;
    return true;
}

uint32 BattlegroundVHR::GetPendingAllyRequestCount() const
{
    return uint32(std::count_if(_allyRequests.begin(), _allyRequests.end(),
        [](VhrAllyRequest const& request) { return !request.fleeting; }));
}

std::vector<ObjectGuid> BattlegroundVHR::TakeAlliesToDismiss()
{
    std::vector<ObjectGuid> out;
    out.swap(_alliesToDismiss);
    return out;
}

void BattlegroundVHR::DismissFleetingAllies()
{
    // A reflection still waiting to be seated is not wanted any more either.
    _allyRequests.erase(std::remove_if(_allyRequests.begin(), _allyRequests.end(),
        [](VhrAllyRequest const& request) { return request.fleeting; }), _allyRequests.end());

    for (ObjectGuid guid : _fleetingAllies)
    {
        _allies.erase(guid);
        _eliminated.erase(guid);
        _alliesToDismiss.push_back(guid);
    }
    _fleetingAllies.clear();
}

void BattlegroundVHR::StartUndying(Player const* player, uint32 ms)
{
    _undying[player->GetGUID()] = ms;
}

void BattlegroundVHR::UpdateUndying(uint32 diff)
{
    std::vector<ObjectGuid> due;
    for (auto itr = _undying.begin(); itr != _undying.end(); ++itr)
    {
        if (itr->second <= diff)
            due.push_back(itr->first);
        else
            itr->second -= diff;
    }

    for (ObjectGuid guid : due)
    {
        _undying.erase(guid);

        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld() || player->GetBattleground() != this)
            continue;

        // The state goes first: it is what keeps them standing, and a
        // Phoenix rescue below would otherwise leave them immune for its
        // last second.
        player->RemoveAurasDueToSpell(VioletHoldBoons::SPELL_UNDYING_STATE);
        if (!player->IsAlive())
            continue;

        // "Then you die" - unless Phoenix is held, whose turn comes after
        // Undying's. No attacker: the clock killed them, and HandleKillPlayer
        // takes the death from here like any other.
        if (VioletHoldBoons::TryPhoenixRescue(player))
        {
            VioletHoldBoons::CompletePhoenixRescue(player);
            continue;
        }
        Unit::Kill(nullptr, player);
    }
}

void BattlegroundVHR::EndUndying(ObjectGuid only)
{
    std::vector<ObjectGuid> ending;
    if (only)
    {
        if (_undying.erase(only))
            ending.push_back(only);
    }
    else
    {
        for (auto const& entry : _undying)
            ending.push_back(entry.first);
        _undying.clear();
    }

    for (ObjectGuid guid : ending)
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            player->RemoveAurasDueToSpell(VioletHoldBoons::SPELL_UNDYING_STATE);
}

void BattlegroundVHR::NotifyAllySpawned(uint32 requestId, ObjectGuid allyGuid)
{
    bool fleeting = false;
    for (auto itr = _allyRequests.begin(); itr != _allyRequests.end(); ++itr)
    {
        if (itr->id != requestId)
            continue;

        fleeting = itr->fleeting;
        _allyRequests.erase(itr);
        break;
    }

    if (!allyGuid)
        return;

    _allies.insert(allyGuid);
    if (fleeting)
        _fleetingAllies.insert(allyGuid);
    _eliminated.erase(allyGuid);

    // The clone's Player name is an internal placeholder; the name everyone
    // sees over its head is the one registered in the character cache.
    std::string name;
    if (!sCharacterCache->GetCharacterNameByGuid(allyGuid, name))
        if (Player const* ally = ObjectAccessor::FindPlayer(allyGuid))
            name = ally->GetName();
    if (!name.empty())
        PSendMessageToAll(BG_VHR_STRING_ALLY_JOINED, CHAT_MSG_BG_SYSTEM_NEUTRAL, nullptr, name.c_str());

    UpdateScoreWorldStates();
}

void BattlegroundVHR::SummonMenagerie()
{
    for (ObjectGuid guid : GetHumanRoster(true))
    {
        Player* owner = ObjectAccessor::FindPlayer(guid);
        if (!owner)
            continue;

        uint8 const count = VioletHoldBoons::GetStacks(owner, VioletHoldBoons::Boon::Menagerie);
        if (count)
            VioletHoldBoons::SummonMenagerie(owner, count, _menagerie);
    }
}

void BattlegroundVHR::DespawnMenagerie()
{
    Map* map = FindBgMap();
    if (map)
        for (ObjectGuid guid : _menagerie)
            if (Creature* guardian = map->GetCreature(guid))
                guardian->DespawnOrUnsummon();

    _menagerie.clear();
    _menagerieTraceLast.clear();
}

// Written to find out why the scripted Menagerie guardians (the Greater Earth
// and Fire Elementals, ScriptedAI) stand idle while the PetAI ones (treants,
// wolves) fight. Every gate the owner-assist / select-victim path consults is
// printed against what the owner is fighting. Only CHANGES are logged: the
// distance is printed but left out of the comparison, or every sample would
// differ.
void BattlegroundVHR::TraceMenagerie()
{
    Map* map = FindBgMap();
    if (!map)
        return;

    for (ObjectGuid guid : _menagerie)
    {
        Creature* guardian = map->GetCreature(guid);
        if (!guardian)
            continue;

        Unit* owner = guardian->GetOwner();
        Unit* victim = guardian->GetVictim();
        // What it should be fighting: the owner's target, else whoever is on
        // the owner.
        Unit* wanted = owner ? owner->GetVictim() : nullptr;
        if (!wanted && owner)
            wanted = owner->getAttackerForHelper();

        std::string state = Trinity::StringFormat(
            "ai={} react={} engaged={} combat={} victim={} motion={} evade={} root={} stun={} casting={} pvp=0x{:X} faction={} level={}",
            guardian->GetScriptName().empty() ? std::string("PetAI") : guardian->GetScriptName(),
            uint32(guardian->GetReactState()), guardian->IsEngaged(), guardian->IsInCombat(),
            victim ? victim->GetName() : std::string("-"),
            uint32(guardian->GetMotionMaster()->GetCurrentMovementGeneratorType()),
            guardian->HasUnitState(UNIT_STATE_EVADE), guardian->HasUnitState(UNIT_STATE_ROOT),
            guardian->HasUnitState(UNIT_STATE_STUNNED), guardian->HasUnitState(UNIT_STATE_CASTING),
            uint32(guardian->GetPvpFlags()), guardian->GetFaction(), uint32(guardian->GetLevel()));

        if (wanted)
            state += Trinity::StringFormat(
                " | wanted={} valid={} friendly={}/{} hostile={}/{} acceptable={} canAttack={} startForced={} los={} canBeginCombat={} inCombatWith={}",
                wanted->GetName(), guardian->IsValidAttackTarget(wanted),
                guardian->IsFriendlyTo(wanted), wanted->IsFriendlyTo(guardian),
                guardian->IsHostileTo(wanted), wanted->IsHostileTo(guardian),
                guardian->_IsTargetAcceptable(wanted), guardian->CanCreatureAttack(wanted),
                guardian->CanStartAttack(wanted, true), guardian->IsWithinLOSInMap(wanted),
                CombatManager::CanBeginCombat(guardian, wanted), guardian->IsInCombatWith(wanted));
        else
            state += " | wanted=-";

        std::string& last = _menagerieTraceLast[guid];
        if (state == last)
            continue;
        last = state;

        TC_LOG_INFO("bg.battleground", "VHR menagerie trace: instance {} wave {} {} ({} {}) owner {} distToWanted={:.1f} distToOwner={:.1f}: {}",
            GetInstanceID(), _waveNumber, guardian->GetName(), guardian->GetEntry(), guid.GetCounter(),
            owner ? owner->GetName() : std::string("-"),
            wanted ? guardian->GetDistance(wanted) : -1.0f, owner ? guardian->GetDistance(owner) : -1.0f, state);
    }
}

void BattlegroundVHR::PostUpdateImpl(uint32 diff)
{
    // Deliberately ahead of the status gate: a fall through the floor during
    // the pre-match countdown needs putting right just as much as one
    // mid-wave, and the stock check would not notice either for seconds.
    _floorCheckTimerMs += diff;
    if (_floorCheckTimerMs >= BG_VHR_FLOOR_CHECK_INTERVAL)
    {
        _floorCheckTimerMs = 0;
        RescueFallenPlayers();
    }

    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    if (!_menagerie.empty() && sWorld->getBoolConfig(CONFIG_CENTURION_VHR_MENAGERIE_TRACE))
    {
        _menagerieTraceTimerMs += diff;
        if (_menagerieTraceTimerMs >= 500)
        {
            _menagerieTraceTimerMs = 0;
            TraceMenagerie();
        }
    }

    if (_allyRetryMs)
        _allyRetryMs = _allyRetryMs <= diff ? 0 : _allyRetryMs - diff;

    if (!_undying.empty())
        UpdateUndying(diff);

    _classBoonTimerMs += diff;
    if (_classBoonTimerMs >= 1000)
    {
        _classBoonTimerMs = 0;
        VioletHoldClassBoons::UpdateRun(this, ++_classBoonTick);
    }

    _bombFeedTimerMs += diff;
    if (_bombFeedTimerMs >= BG_VHR_BOMB_FEED_INTERVAL)
    {
        _bombFeedTimerMs = 0;
        SendBombFeed();
    }

    switch (_waveState)
    {
        case WaveState::AwaitingSpawn:
            // Waiting on the script-side driver. If the roster was empty when
            // the wave was composed there is nothing coming, so fall through to
            // the wipe check below.
            break;
        case WaveState::Preparing:
            if (_waitingForReady)
            {
                // Nobody has sent it in: only the optional timeout starts it.
                if (_readyTimeoutMs)
                {
                    if (_readyTimeoutMs <= diff)
                        StartReadyCountdown();
                    else
                        _readyTimeoutMs -= diff;
                }
                break;
            }
            if (_prepTimerMs <= diff)
            {
                _prepTimerMs = 0;
                _waveState = WaveState::Fighting;
                OpenWaveCell();
            }
            else
            {
                _prepTimerMs -= diff;
                AnnounceWaveCountdown();
            }
            break;
        case WaveState::Fighting:
            if (_timedReleaseMs)
            {
                if (_timedReleaseMs <= diff)
                {
                    _timedReleaseMs = 0;
                    ReleaseTimedBurst();
                }
                else
                    _timedReleaseMs -= diff;
            }
            else if (_staggerReleaseMs)
            {
                if (_staggerReleaseMs <= diff)
                {
                    ReleaseNextHeldClone(VhrCloneRelease::AfterDelay);
                    _staggerReleaseMs = CountHeldClones(VhrCloneRelease::AfterDelay) ? GetStaggerIntervalMs() : 0;
                }
                else
                    _staggerReleaseMs -= diff;
            }
            // The Bounty event's clock.
            if (_bountyEscapeMs)
            {
                if (_bountyEscapeMs <= diff)
                    BountyEscapes();
                else
                    _bountyEscapeMs -= diff;
            }
            break;
        default:
            break;
    }

    _stateCheckTimerMs += diff;
    if (_stateCheckTimerMs < BG_VHR_STATE_CHECK_INTERVAL)
        return;

    _stateCheckTimerMs = 0;
    CheckRunState();
    UpdateScoreWorldStates();
    // A rune taken since the last check loses its label.
    SendRuneFeedIfChanged();
}

void BattlegroundVHR::CheckRunState()
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    // The party is gone: the run is over regardless of what the wave is doing.
    if (!CountAliveHumans())
    {
        EndBattleground(_enemyTeam);
        return;
    }

    // A wave is only cleared once it is actually on the field. Checking during
    // AwaitingSpawn would see an empty enemy side and skip straight past it.
    if (_waveState != WaveState::Fighting)
        return;

    // Nobody left fighting while clones still wait on a death that cannot now
    // come - the opening group never made it into the world, or left. Let the
    // next one out as though one had died. A wave that seated normally never
    // gets here: every death has already let one out.
    if (!CountAliveEnemies(false))
        ReleaseNextHeldClone(VhrCloneRelease::OnEnemyDeath);

    // The held-back clones are still part of the wave, so the timed half keeps
    // it open until it has come out and been beaten.
    if (!CountAliveEnemies())
        CompleteWave();
}

uint32 BattlegroundVHR::CountAliveHumans() const
{
    uint32 alive = 0;
    for (auto const& itr : GetPlayers())
    {
        if (itr.second.Team != _humanTeam || itr.second.OfflineRemoveTime)
            continue;

        if (_eliminated.find(itr.first) != _eliminated.end())
            continue;

        // A Fellowship ally holds the line but is not the party: it neither
        // keeps a wiped run alive nor shows in the players-remaining count.
        if (IsAlly(itr.first))
            continue;

        ++alive;
    }

    return alive;
}

uint32 BattlegroundVHR::CountAliveEnemies(bool includeHeld) const
{
    uint32 alive = 0;
    for (auto const& itr : GetPlayers())
    {
        if (itr.second.Team != _enemyTeam || itr.second.OfflineRemoveTime)
            continue;

        if (_eliminated.find(itr.first) != _eliminated.end())
            continue;

        if (!includeHeld && IsHeldClone(itr.first))
            continue;

        ++alive;
    }

    return alive;
}

std::vector<ObjectGuid> BattlegroundVHR::GetHumanRoster(bool livingOnly) const
{
    std::vector<ObjectGuid> roster;

    for (auto const& itr : GetPlayers())
    {
        if (itr.second.Team != _humanTeam || itr.second.OfflineRemoveTime)
            continue;

        if (livingOnly && _eliminated.find(itr.first) != _eliminated.end())
            continue;

        // Clones are copied from real characters only; a clone of a clone would
        // compound any drift in the copy.
        Player const* player = ObjectAccessor::FindPlayer(itr.first);
        if (!player || !player->GetSession() || player->GetSession()->IsTransientPlayerSession())
            continue;

        roster.push_back(itr.first);
    }

    return roster;
}

void BattlegroundVHR::HandleKillPlayer(Player* victim, Player* killer)
{
    if (GetStatus() != STATUS_IN_PROGRESS || !victim)
        return;

    _eliminated.insert(victim->GetGUID());

    Battleground::HandleKillPlayer(victim, killer);

    // Boon of Inheritance: a fallen holder's stacking boons carry on in the
    // living party until the wave is over (CompleteWave takes them back).
    if (victim->GetBGTeam() == _humanTeam)
    {
        // An ally or a copy is not a party member (IsAlly).
        if (!IsAlly(victim->GetGUID()))
            _humanDiedThisWave = true;
        VioletHoldBoons::PassInheritance(this, victim, _inherited);
        // Boon of Vengeance: the fall sends nearby warriors berserk.
        VioletHoldClassBoons::OnAllyDied(victim);
    }

    // Every clone that falls lets one of the death half out of its cell. A
    // held clone cannot be hurt, but if one dies anyway it is no longer
    // waiting and counts the same.
    if (victim->GetBGTeam() == _enemyTeam)
    {
        auto const held = std::find_if(_heldClones.begin(), _heldClones.end(),
            [victim](VhrHeldClone const& clone) { return clone.guid == victim->GetGUID(); });
        if (held != _heldClones.end())
            _heldClones.erase(held);

        // A clone an early call left standing is extra on the floor: its
        // death only takes the floor back towards a normal wave's size, so it
        // lets nobody out.
        if (_waveState == WaveState::Fighting && !IsCarriedOverClone(victim->GetGUID()))
            ReleaseNextHeldClone(VhrCloneRelease::OnEnemyDeath);

        // Boon of Multitudes: the holder's killing blow (their own, or their
        // pet's - Unit::Kill credits the owner) calls a copy of them at 25%
        // for the rest of the wave. Asked before CheckRunState below, and
        // only while something is still standing: the wave's last kill
        // would only seat a copy for DismissFleetingAllies to take straight
        // back down. RequestReflection refuses clones and allies, so a copy
        // never calls copies of its own.
        if (_waveState == WaveState::Fighting && killer && killer != victim && CountAliveEnemies()
            && _multitudesThisWave < VioletHoldBoons::MULTITUDES_MAX_PER_WAVE
            && VioletHoldBoons::CallsMultitudes(killer)
            && RequestReflection(killer, "Lesser ", VioletHoldBoons::MULTITUDES_DIMINISHED_STACKS))
            ++_multitudesThisWave;

        // Shop runs pay a killing blow in shards - to a party member's own
        // blow or their pet's (credited to them), not to an ally's. Gold Rush
        // pays it several times over.
        if (_shopMode && killer && killer != victim && killer->GetBGTeam() == _humanTeam
            && !IsAlly(killer->GetGUID()) && killer->GetSession() && !killer->GetSession()->IsTransientPlayerSession())
            _shop.OnKillingBlow(killer, _waveEvent == VhrWaveEvent::GoldRush
                ? uint32(std::max<int32>(1, VioletHoldTuning::Int("Event.GoldRushMultiplier"))) : 1);

        // The Bounty event's marked clone.
        OnWaveEventKill(victim);
    }

    UpdateScoreWorldStates();
    CheckRunState();
}

// The only way back from death in this mode. Corpse reclaim is refused and no
// spirit guide exists, so a player who goes down stays down until the wave they
// died to is finished off by the survivors.
void BattlegroundVHR::RestorePartyAfterWave()
{
    // The full roster, not just the living - the dead are the entire point.
    for (ObjectGuid guid : GetHumanRoster(false))
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld())
            continue;

        if (!player->IsAlive())
        {
            // SpawnCorpseBones clears the corpse they were tethered to; without
            // it the ghost's corpse is left lying in the chamber.
            player->ResurrectPlayer(1.0f);
            player->SpawnCorpseBones(false);

            // Standing again means holding the line again, so they leave the
            // eliminated set or the next death would wipe-check the run with
            // them still fighting.
            _eliminated.erase(guid);
        }

        RestoreHealthAndMana(player);

        // Once-per-wave class boons that hand their holder a fresh charge
        // (Serenity's free, instant Tranquility).
        VioletHoldClassBoons::OnWaveRestored(player);
    }

    // Fellowship allies are transient sessions and not on the human roster,
    // but they come back with the party all the same.
    RestoreAllies();

    UpdateScoreWorldStates();
}

void BattlegroundVHR::RestoreAllies()
{
    for (ObjectGuid guid : _allies)
    {
        Player* ally = ObjectAccessor::FindPlayer(guid);
        if (!ally || !ally->IsInWorld())
            continue;

        if (!ally->IsAlive())
        {
            ally->ResurrectPlayer(1.0f);
            ally->SpawnCorpseBones(false);
            // Back into the room, on their feet, next to the middle: a bot that
            // released nowhere is still standing on the spot it died.
            ally->NearTeleportTo(kChamberCentre.GetPositionX(), kChamberCentre.GetPositionY(),
                kChamberCentre.GetPositionZ(), kChamberCentre.GetOrientation());
            _eliminated.erase(guid);
        }

        RestoreHealthAndMana(ally);
    }
}

void BattlegroundVHR::HandlePlayerResurrect(Player* player)
{
    // There are no graveyards here, but combat rezzes (soulstone, Rebirth,
    // Reincarnation) still work and are meant to. Whoever stands up is holding
    // the line again and has to leave the eliminated set, or the next death
    // would wipe-check the run with them still fighting. Symmetric on purpose:
    // a rezzed clone keeps its wave alive too.
    _eliminated.erase(player->GetGUID());
    UpdateScoreWorldStates();

    // Boon of the Relentless: death cleared Revenge's state; light it again.
    VioletHoldClassBoons::RefreshReactives(player);
}

// Denominator for the players readout. _partySize is only fixed when the gates
// open, and the top frame is populated before that - fall back to the live head
// count so the opening moments read "5 / 5" rather than "5 / 0".
uint32 BattlegroundVHR::GetPartyStrength() const
{
    return _partySize ? _partySize : CountAliveHumans();
}

void BattlegroundVHR::UpdateScoreWorldStates()
{
    UpdateWorldState(BG_VHR_WORLDSTATE_SHOW, 1);
    UpdateWorldState(BG_VHR_WORLDSTATE_PLAYERS_ALIVE, CountAliveHumans());
    UpdateWorldState(BG_VHR_WORLDSTATE_ENEMIES_ALIVE, CountAliveEnemies());
    UpdateWorldState(BG_VHR_WORLDSTATE_WAVE, _waveNumber);
    UpdateWorldState(BG_VHR_WORLDSTATE_ENEMIES_TOTAL, uint32(_waveEnemies.size()));
    UpdateWorldState(BG_VHR_WORLDSTATE_PLAYERS_TOTAL, GetPartyStrength());
}

void BattlegroundVHR::FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet)
{
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_SHOW, 1);
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_PLAYERS_ALIVE, CountAliveHumans());
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_ENEMIES_ALIVE, CountAliveEnemies());
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_WAVE, _waveNumber);
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_ENEMIES_TOTAL, uint32(_waveEnemies.size()));
    packet.Worldstates.emplace_back(BG_VHR_WORLDSTATE_PLAYERS_TOTAL, GetPartyStrength());
}

// No graveyards are defined for map 1608 and no spirit guide is placed, so this
// only ever answers the "where is my corpse" question with the start landing.
// Returning a location does not make anyone resurrectable.
WorldSafeLocsEntry const* BattlegroundVHR::GetClosestGraveyard(Player* /*player*/)
{
    return nullptr;
}

// Anyone who has clipped through the floor is put back on it. The engine's own
// under-map check - MovementHandler for real players, the playerbot lifecycle
// tick for bots - only fires at the map's MinHeight, which is hundreds of yards
// below the Hold; this catches the fall where it starts (BG_VHR_MIN_SAFE_Z),
// and catches the clones, whose server-side movement never sends the packets
// that check looks at. Same destination either way: HandlePlayerUnderMap.
void BattlegroundVHR::RescueFallenPlayers()
{
    for (auto const& itr : GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(itr.first);
        // A teleport already in flight will fix the position by itself;
        // issuing another on top of it just fights the first. A roster member
        // who is somehow on another map is not under THIS floor.
        if (!player || !player->IsInWorld() || player->IsBeingTeleported() || player->GetMapId() != GetMapId())
            continue;

        if (player->GetPositionZ() < BG_VHR_MIN_SAFE_Z)
            HandlePlayerUnderMap(player);
    }
}

Position BattlegroundVHR::GetRescuePosition(Player const* player) const
{
    // Before the gates open (and after the run is over) the only place anyone
    // belongs is where they were put down.
    if (GetStatus() != STATUS_IN_PROGRESS)
        return kPlayerStart;

    // A clone that has not been let out yet goes back behind its door - onto
    // the release point of its own cell if it is a held-back one, else of the
    // nearest cell this wave is using - rather than into the middle of the
    // room where it would be loose, immune and early. Same water seating as
    // the spawn itself, or an Ichoron clone would be put back on the pool bed
    // and start swimming under the floor again.
    auto const held = std::find_if(_heldClones.begin(), _heldClones.end(),
        [player](VhrHeldClone const& clone) { return clone.guid == player->GetGUID(); });
    if (player->GetBGTeam() == _enemyTeam && !_waveCells.empty()
        && (_waveState != WaveState::Fighting || held != _heldClones.end()))
    {
        uint32 nearest = _waveCells.front();
        float nearestDistSq = std::numeric_limits<float>::max();
        for (uint32 cellIndex : _waveCells)
        {
            float const distSq = player->GetExactDist2dSq(kCells[cellIndex].release);
            if (distSq < nearestDistSq)
            {
                nearestDistSq = distSq;
                nearest = cellIndex;
            }
        }

        if (held != _heldClones.end())
            nearest = held->cell;

        Position spot = kCells[nearest].release;
        SettleSpawnIntoWater(GetBgMap(), spot);
        return spot;
    }

    // The party, its allies, and any clone already loose: the middle of the
    // chamber floor - the same spot ClearPlayersFromSpawn uses, the furthest
    // point from every cell door and the centre of the navmesh.
    return kChamberCentre;
}

bool BattlegroundVHR::HandlePlayerUnderMap(Player* player)
{
    if (!player)
        return false;

    // A near teleport rather than a plain TeleportTo: the fall is an accident
    // of geometry, not a retreat, so combat and pets are kept as they were and
    // any spline the faller was riding is cut. Bots ack near teleports on
    // their lifecycle tick, so clones land the same way players do.
    Position const dest = GetRescuePosition(player);
    player->NearTeleportTo(dest);
    return true;
}

// Honor is the standard arena win payout, times the wave the run ended on,
// compounded ten percent per wave on top, all halved. Same wave semantics as
// the gold below: the wave *reached* - a party that dies on wave 7 is paid for
// wave 7 - and nothing before the first wave (_waveNumber 0).
uint32 BattlegroundVHR::GetHonorRewardForRun() const
{
    if (!_waveNumber)
        return 0;

    // Mirrors the arena branch of Battleground::EndBattleground so the base
    // tracks the same configuration the real arenas pay out on.
    float const arenaMultiplier = sWorld->getFloatConfig(CONFIG_CENTURION_BG_ARENA_REWARD_MULTIPLIER);
    uint32 const arenaWinHonor = uint32((sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_WINNER)
        + sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_FLAG_CAP) * 3) * arenaMultiplier);

    double const compounded = std::pow(1.0 + double(VioletHoldTuning::Int("Reward.HonorCompoundPercent")) / 100.0, double(_waveNumber) - 1.0);
    double const raw = double(arenaWinHonor) * double(_waveNumber) * compounded;

    // Divided at the end rather than inside the curve, so the shape of the
    // reward across waves is untouched and only its size moves.
    return uint32(std::lround(raw / double(std::max<int32>(1, VioletHoldTuning::Int("Reward.Divisor")))));
}

void BattlegroundVHR::ModifyEndOfMatchHonorRewards(uint32 /*winner*/, uint32 team, uint32& winnerHonor, uint32& loserHonor) const
{
    // The clones are transient sessions and are skipped by the reward loop
    // anyway; only the party is paid, and the same amount whether the run ended
    // in a wipe or the improbable clear.
    if (team != _humanTeam)
    {
        winnerHonor = 0;
        loserHonor = 0;
        return;
    }

    uint32 const reward = GetHonorRewardForRun();
    winnerHonor = reward;
    loserHonor = reward;
}

// Gold is the arena win payout, times the wave the run ended on, halved - the
// honor formula without the compounding. Wave as reached, not cleared: a party
// that dies on wave 7 is paid for wave 7. Before the first wave (_waveNumber
// 0) nothing is paid. Without this the hold paid the flat battleground
// winner/loser gold on every run, wave 1 wipe or not, which was far too much
// for what is a party-sized survival mode.
uint32 BattlegroundVHR::GetMoneyRewardForRun() const
{
    if (!_waveNumber)
        return 0;

    // Mirrors the arena branch of Battleground::EndBattleground so the base
    // tracks the same configuration the real arenas pay out on.
    float const arenaMultiplier = sWorld->getFloatConfig(CONFIG_CENTURION_BG_ARENA_REWARD_MULTIPLIER);
    double const arenaWinMoney = double(sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_MONEY_WINNER)) * double(arenaMultiplier);

    return uint32(std::lround(arenaWinMoney * double(_waveNumber) / double(std::max<int32>(1, VioletHoldTuning::Int("Reward.Divisor")))));
}

void BattlegroundVHR::ModifyEndOfMatchMoneyRewards(uint32 /*winner*/, uint32 team, uint32& winnerMoney, uint32& loserMoney) const
{
    // Same shape as the honor hook: only the party is paid, the same amount
    // whether the run ended in a wipe or the clear, and the clones nothing.
    if (team != _humanTeam)
    {
        winnerMoney = 0;
        loserMoney = 0;
        return;
    }

    uint32 const reward = GetMoneyRewardForRun();
    winnerMoney = reward;
    loserMoney = reward;
}

void BattlegroundVHR::EndBattleground(uint32 winner)
{
    UpdateScoreWorldStates();
    DespawnMenagerie();
    // Nobody dies to a clock after the run is over.
    EndUndying();

    // Borrowed levels go back BEFORE the base class pays out. Below the cap the
    // payout is experience (Player::RewardHonor), which has to be sized by and
    // added to the level the character really has - on borrowed levels it is
    // not paid at all. The run is over, so nothing is lost by it; every other
    // boon stays until the player leaves (RemovePlayer -> StripAll).
    for (ObjectGuid guid : GetHumanRoster(false))
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            VioletHoldBoons::ReturnBorrowedLevels(player);

    Battleground::EndBattleground(winner);
}
