#include "BattlegroundBLT.h"
#include "BattlegroundBLTData.h"
#include "Chat.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GridDefines.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr uint32 kObjectCount = uint32(std::size(kBltObjects));

// creature_template entries (gen_creatures_sql.py, blt_creature_entries.json)
enum BltEntries : uint32
{
    BLT_NPC_URUK           = 924000, // N00M
    BLT_NPC_RAIDER         = 924019, // n00J
    BLT_NPC_WOLF_RIDER     = 924020, // n00K
    BLT_NPC_STUNBOW        = 924021, // n00L
    BLT_NPC_ASSASSIN       = 924035, // n029
    BLT_NPC_GOBLIN_RIPPER  = 924036, // n02C
    BLT_NPC_HARADRIM       = 924037, // n02G
    BLT_NPC_SPEARTHROWER   = 924039, // nC16
    BLT_NPC_REAVER         = 924040, // nC17
    BLT_NPC_SLAYER         = 924058, // oC10
    BLT_NPC_GOBLIN         = 924061, // uC09
    BLT_NPC_SLASHER        = 924062, // uC11
    BLT_NPC_BOOKSHELF      = 924107  // a loot destructable's twin; crates and barrels follow it
};

// The checkpoints (gameplay_analysis 2.4): entering one with most of the
// party moves where the dead stand back up. The first is the tomb itself,
// "reached" when the Cave Troll dies.
constexpr uint16 kCheckpoints[] = { BLT_RECT_eC, BLT_RECT_ed, BLT_RECT_eD, BLT_RECT_ee, BLT_RECT_eE, BLT_RECT_ef };
constexpr uint32 kCheckpointCount = uint32(std::size(kCheckpoints));

// Siege spawn corridors (bF[1..3]).
constexpr uint16 kSiegeSpawns[] = { BLT_RECT_c3, BLT_RECT_c4, BLT_RECT_c5 };
// Outdoor raid entries (gameplay_analysis 2.7), with the WC3 first-raid weight.
struct RaidEntry { uint16 rect; uint8 weight; };
constexpr RaidEntry kRaidEntries[] = { { BLT_RECT_Di, 1 }, { BLT_RECT_DI, 1 }, { BLT_RECT_DH, 1 },
                                       { BLT_RECT_Dg, 2 }, { BLT_RECT_DG, 2 }, { BLT_RECT_Dh, 1 } };

enum BltEvents : uint32
{
    EVENT_SIEGE_STAGE = 1,   // the next siege stage (WC3 timers av[0..12])
    EVENT_SIEGE_BATCH,       // the next queued squad batch
    EVENT_ARASHGUL_OPEN,     // 40 s after Arashgul's second death
    EVENT_RAID,              // the next outdoor raid
    EVENT_BOSS_TIMER,        // "Boss arrives:" (A8 = 5 + 20 * heroes seconds)
    EVENT_CORPSE_SWEEP       // despawn corpses, recount the foes awake
};

// Siege stages (gameplay_analysis 2.3, Normal difficulty). Delay is from the
// previous stage's start, as the WC3 timers chain; squads come in batches
// 4-7 seconds apart from a random corridor.
enum SiegeSpecial : uint8
{
    SIEGE_WAVES = 0,
    SIEGE_BREACH,      // the battleground starts: gate kG broken, the blockers behind it gone
    SIEGE_TROLL,       // the Cave Troll and his gate-breakers
    SIEGE_TROLL_GATE,  // gate kI breaks, the troll comes in
    SIEGE_REPEAT       // more rounds every 25 s while the troll lives
};

struct SiegeStage
{
    uint32 delayMs;
    uint8 special;
    uint8 batches;
    uint8 squads;
    uint8 pool;        // bit per SquadKind
    bool archers;
};

constexpr uint8 P_GOB = 1 << 0, P_SLA = 1 << 1, P_SLY = 1 << 2, P_REA = 1 << 3;

constexpr SiegeStage kSiege[] =
{
    {     0, SIEGE_BREACH,     0, 0, 0,                         false },
    {  5000, SIEGE_WAVES,      1, 4, P_GOB | P_SLA,             false },
    {  8000, SIEGE_WAVES,      5, 3, P_GOB | P_SLA,             false },
    { 21000, SIEGE_WAVES,      6, 3, P_GOB | P_SLA | P_SLY,     true  },
    { 26000, SIEGE_WAVES,      5, 3, P_SLA | P_SLY,             true  },
    { 31000, SIEGE_WAVES,      5, 3, P_GOB | P_SLA | P_SLY | P_REA, true },
    { 33000, SIEGE_WAVES,      4, 4, P_SLY | P_REA,             true  },
    { 34000, SIEGE_WAVES,      9, 3, P_SLA | P_SLY | P_REA,     true  },
    { 60000, SIEGE_WAVES,      8, 2, P_SLA | P_SLY | P_REA,     false },
    { 22000, SIEGE_TROLL,      0, 0, 0,                         false },
    {  8000, SIEGE_TROLL_GATE, 0, 0, 0,                         false },
    { 20000, SIEGE_REPEAT,     6, 2, P_SLA | P_SLY | P_REA,     true  },
};
constexpr uint8 kSiegeStages = uint8(std::size(kSiege));
constexpr uint32 kSiegeRepeatMs = 25000;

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

bool VarIs(BltObject const& obj, char const* var)
{
    return obj.var && std::strcmp(obj.var, var) == 0;
}

// WC3 gates never vanish: ModifyGateBJ opens one (its "death alternate", the
// doors swung aside) or destroys one ("death", as KillDestructable does), and a
// dead destructable lies as it fell. Their game objects are doors (GO type 0)
// whose models carry Close/Closed, Open/Opened and Destroy/Destroyed, so the
// gate is a GO state; the blocker shells (no var) just go.
bool IsWc3Gate(BltObject const& obj)
{
    return obj.kind == BLT_OBJ_GATE && obj.var && obj.var[0];
}

// How a WC3 gate looks once its barrier opens.
GOState OpenedGateState(BltObject const& obj)
{
    for (char const* var : { "kG", "kg", "kI", "kr" })
        if (VarIs(obj, var))
            return GO_STATE_DESTROYED;
    return GO_STATE_ACTIVE;
}

// A broken gate's creature twin stays as its wreck (the model's held Dead pose);
// fallen rocks crumble into the floor and go.
bool LeavesWreck(BltObject const& obj)
{
    if (obj.kind != BLT_OBJ_BREAKABLE)
        return false;
    for (char const* var : { "kU", "kP", "ku", "kV" })
        if (VarIs(obj, var))
            return false;
    return true;
}
}

void BattlegroundBLTScore::BuildObjectivesBlock(WorldPacket& data)
{
    data << uint32(0); // no extra scoreboard columns
}

BattlegroundBLT::BattlegroundBLT() : _humanTeam(ALLIANCE)
{
    BgObjects.resize(kObjectCount);
    BgCreatures.resize(kObjectCount);

    // Arena-style countdown: the whole party arrives together from one queue
    // group, so there is nobody to wait for.
    StartDelayTimes[BG_STARTING_EVENT_FIRST]  = BG_START_DELAY_30S;
    StartDelayTimes[BG_STARTING_EVENT_SECOND] = BG_START_DELAY_15S;
    StartDelayTimes[BG_STARTING_EVENT_THIRD]  = BG_START_DELAY_10S;
    StartDelayTimes[BG_STARTING_EVENT_FOURTH] = BG_START_DELAY_NONE;
    // The countdown's own words ("one minute" would be wrong here).
    StartMessageIds[BG_STARTING_EVENT_FIRST]  = BG_TEXT_START_HALF_MINUTE;
    StartMessageIds[BG_STARTING_EVENT_SECOND] = BG_TEXT_START_FIFTEEN_SEC;
    StartMessageIds[BG_STARTING_EVENT_THIRD]  = 0;

    _phase = Phase::Siege;
    _partySize = 0;
    _partyLevel = 1;
    _stateCheckTimer = 0;
    _huntTimer = 0;
    _checkpoint = 0;
    _checkpointsReached = 0;
    _sidePaths = 0;
    _deathMeter = 0;
    _boardTimer = 0;
    _siegeStage = 0;
    _opened = false;
    _gateSquad = 0;
    _outsideAnnounced = false;
    _arashgulRisen = false;
    _angmarAwake = false;
    _cdceRemovedForGood = false;
    _uglukGreeted = false;
    _captainsGreeted = false;
    _woodsWarned = false;
    _arashgulWait = 0;
    _raidCount = 0;
    _barrierOpen.assign(BLT_BARRIER_COUNT, false);
    _zoneSpawned.assign(kBltZoneCount, false);
    _objects.assign(kObjectCount, ObjectState());
    _namedGuids.assign(BLT_VAR_COUNT, ObjectGuid::Empty);
    _namedDead.assign(BLT_VAR_COUNT, false);
}

BltHeroLayer* BattlegroundBLT::Heroes() const
{
    if (!_heroSlot.layer)
        _heroSlot.layer = std::make_unique<BltHeroLayer>(const_cast<BattlegroundBLT*>(this));
    return _heroSlot.layer.get();
}

BltFoes* BattlegroundBLT::Foes() const
{
    if (!_foeSlot.layer)
        _foeSlot.layer = std::make_unique<BltFoes>(const_cast<BattlegroundBLT*>(this));
    return _foeSlot.layer.get();
}

BltFog* BattlegroundBLT::Fog() const
{
    if (!_fogSlot.layer)
        _fogSlot.layer = std::make_unique<BltFog>(const_cast<BattlegroundBLT*>(this));
    return _fogSlot.layer.get();
}

void BattlegroundBLT::AddPlayer(Player* player)
{
    bool const isInBattleground = IsPlayerInBattleground(player->GetGUID());
    Battleground::AddPlayer(player);
    // Into the start chamber as nobody yet: the heroes stand there to be picked.
    Heroes()->OnPlayerAdded(player);

    if (!isInBattleground)
        PlayerScores[player->GetGUID().GetCounter()] = new BattlegroundBLTScore(player->GetGUID());

    UpdateScoreWorldStates();
}

void BattlegroundBLT::RemovePlayer(Player* /*player*/, ObjectGuid guid, uint32 /*team*/)
{
    Fog()->Forget(guid);
    // A logout comes here too, with the player still on the battleground's list for
    // the offline grace time: their hero, tries and place in the run wait for them.
    // (A real leave takes them off the list first.)
    if (IsPlayerInBattleground(guid))
    {
        _dead.erase(guid);
        Heroes()->OnPlayerRemoved(guid, false);
        UpdateScoreWorldStates();
        return;
    }

    // WC3: a leaving player takes one death's worth off the meter (ca drops too).
    if (GetStatus() == STATUS_IN_PROGRESS && !_eliminated.count(guid))
        _deathMeter = _deathMeter > BG_BLT_DEATH_METER ? _deathMeter - BG_BLT_DEATH_METER : 0;
    _eliminated.erase(guid);
    _dead.erase(guid);
    Heroes()->OnPlayerRemoved(guid, true);
    UpdateScoreWorldStates();
    if (GetStatus() == STATUS_IN_PROGRESS)
        CheckRunState();
}

void BattlegroundBLT::Reset()
{
    Battleground::Reset();
    Heroes()->Reset();
    Foes()->Reset();
    Fog()->Reset();
    _phase = Phase::Siege;
    _partySize = 0;
    _partyLevel = 1;
    _stateCheckTimer = 0;
    _huntTimer = 0;
    _events.Reset();
    _barrierOpen.assign(BLT_BARRIER_COUNT, false);
    _zoneSpawned.assign(kBltZoneCount, false);
    _objects.assign(kObjectCount, ObjectState());
    _namedGuids.assign(BLT_VAR_COUNT, ObjectGuid::Empty);
    _namedDead.assign(BLT_VAR_COUNT, false);
    _spawnedFlagGroups.clear();
    _creatures.clear();
    _hunters.clear();
    _checkpoint = 0;
    _checkpointsReached = 0;
    _sidePaths = 0;
    _checkpointsSeen.clear();
    _dead.clear();
    _deathMeter = 0;
    _triesUsed.clear();
    _eliminated.clear();
    _boardTimer = 0;
    _siegeQueue.clear();
    _lines.clear();
    _siegeStage = 0;
    _opened = false;
    _gateSquad = 0;
    _outsideAnnounced = false;
    _arashgulRisen = false;
    _angmarAwake = false;
    _cdceRemovedForGood = false;
    _uglukGreeted = false;
    _captainsGreeted = false;
    _woodsWarned = false;
    _arashgulWait = 0;
    _raidCount = 0;
}

// --- setup --------------------------------------------------------------------

bool BattlegroundBLT::SetupBattleground()
{
    Map* map = FindBgMap();
    if (!map)
        return false;

    // The run spawns creatures all over the island and keeps track of them by
    // guid: keep every grid of the map loaded, so a garrison far from the party
    // is never unloaded (and its summons deleted) under it.
    for (float x = -400.0f; x <= 400.0f; x += 200.0f)
        for (float y = -400.0f; y <= 400.0f; y += 200.0f)
        {
            map->LoadGrid(x, y);
            map->SetUnloadLock(Trinity::ComputeGridCoord(x, y), true);
        }

    for (uint8 b = 0; b < BLT_BARRIER_COUNT; ++b)
        _barrierOpen[b] = kBltBarrierOpenAtStart[b];

    SpawnObjects();
    // The nine heroes and the Random Hero wait in the start chamber.
    Heroes()->SpawnPickUnits();
    // The shops and the items lying about (BattlegroundBLTItems.cpp).
    Heroes()->SpawnItemsAndShops();

    // No spirit guide and no graveyards: the dead stand back up at the last
    // checkpoint (CheckRevives).
    return true;
}

void BattlegroundBLT::SpawnObjects()
{
    for (uint32 i = 0; i < kObjectCount; ++i)
    {
        BltObject const& obj = kBltObjects[i];
        ObjectState& state = _objects[i];
        state = ObjectState();

        // A barrier open at the start has nothing blocking yet: the Cd/Ce
        // blockers come only once the troll dies.
        bool const openAtStart = obj.barrier < BLT_BARRIER_COUNT && _barrierOpen[obj.barrier];
        if (openAtStart && !IsWc3Gate(obj))
        {
            state.removed = true;
            continue;
        }

        float const half = obj.o * 0.5f;
        uint32 const goEntry = obj.kind == BLT_OBJ_BREAKABLE ? obj.shellEntry : obj.goEntry;
        // Loot destructables (crates, barrels, bookshelves) are a twin alone: nothing to collide with.
        if (obj.kind == BLT_OBJ_BREAKABLE && !obj.shellEntry)
        {
            if (Creature* twin = AddCreature(obj.creatureEntry, i, obj.x, obj.y, obj.z, obj.o, TEAM_NEUTRAL, RESPAWN_ONE_DAY))
            {
                state.twin = twin->GetGUID();
                if (BltObjectDrop const* loot = LootOf(i))
                    twin->SetObjectScale(loot->scale);
            }
            else
                TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: failed to spawn loot destructable {} (creature {}).", i, obj.creatureEntry);
            continue;
        }
        // Respawn time 0: AddObject with a respawn time leaves the object despawned
        // (invisible, no collision) until SpawnBGObject, which this BG never calls.
        if (!AddObject(i, goEntry, obj.x, obj.y, obj.z, obj.o, 0.0f, 0.0f, std::sin(half), std::cos(half), RESPAWN_IMMEDIATELY))
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: failed to spawn object {} (entry {}, {}).", i, goEntry, obj.var);
            continue;
        }
        if (GameObject* go = GetBGObject(i))
        {
            state.go = go->GetGUID();
            if (openAtStart)
                go->SetGoState(GO_STATE_ACTIVE);
        }

        if (obj.kind == BLT_OBJ_BREAKABLE)
        {
            if (Creature* twin = AddCreature(obj.creatureEntry, i, obj.x, obj.y, obj.z, obj.o, TEAM_NEUTRAL, RESPAWN_ONE_DAY))
            {
                state.twin = twin->GetGUID();
                if (LeavesWreck(obj))
                    twin->SetCorpseDelay(DAY, true);
                // kV, the rocks the first lever loosens, cannot be hit before.
                if (VarIs(obj, "kV") && !_barrierOpen[BLT_BARRIER_LEVER_KS])
                    twin->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
            }
            else
                TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: failed to spawn breakable {} (creature {}).", obj.var, obj.creatureEntry);
        }
    }
}

void BattlegroundBLT::StartingEventCloseDoors()
{
}

// WC3's first half minute, played while the party still picks its heroes: they
// stand in the tomb, gate kG is shut in front of them and the first wave hammers on
// it. It breaks when the battleground starts (StartingEventOpenDoors).
void BattlegroundBLT::StartOpening()
{
    if (_opened)
        return;
    _opened = true;
    _partySize = std::max<uint32>(1, CountAliveHumans());
    HeroYells(BLT_HERO_GANDALF, "Drums... drums in the deep...", 500);
    HeroYells(BLT_HERO_LEGOLAS, "ORCS!", 2500);
    HeroYells(BLT_HERO_ARAGORN, "Get back! Shut the gate!", 4000);
    HeroYells(BLT_HERO_ARAGORN, "Stay close to Gandalf!", 9000);
    HeroYells(BLT_HERO_GIMLI, "Let them come! There is one dwarf yet in Moria who still draws breath!", 14000);
    Heroes()->FaceGate();
    _gateSquad = SquadSize();
    SpawnGateWave(0, _gateSquad);
}

// The first wave, held behind gate kG until it breaks: members from..to of its six squads.
void BattlegroundBLT::SpawnGateWave(uint32 from, uint32 to)
{
    int32 const gate = FindObjectByVar("kG");
    BltRect const& eG = kBltRects[BLT_RECT_eG];
    for (uint32 entry : { BLT_NPC_GOBLIN, BLT_NPC_GOBLIN, BLT_NPC_SLASHER, BLT_NPC_GOBLIN, BLT_NPC_SLASHER, BLT_NPC_SPEARTHROWER })
        for (uint32 n = from; n < to; ++n)
        {
            Position const pos = RandomPointIn(BLT_RECT_eG);
            TempSummon* creature = SpawnUnit(entry, pos.GetPositionX(), pos.GetPositionY(), eG.z, pos.GetOrientation(), false);
            if (!creature)
                continue;
            // A creature would walk through a closed gate object, and nobody fights
            // before the battleground starts.
            creature->SetReactState(REACT_PASSIVE);
            creature->SetImmuneToAll(true);
            if (gate >= 0)
                creature->GetMotionMaster()->MovePoint(0, kBltObjects[gate].x + frand(-4.0f, 4.0f),
                    kBltObjects[gate].y - frand(3.0f, 7.0f), kBltObjects[gate].z);
            _hunters.push_back(creature->GetGUID());
            Heroes()->MarkSiegeUnit(creature->GetGUID());
        }
}

void BattlegroundBLT::StartingEventOpenDoors()
{
    StartOpening();
    _partySize = std::max<uint32>(1, CountAliveHumans());

    // The horde is levelled once, to the strongest member who made it in.
    _partyLevel = 1;
    for (ObjectGuid guid : GetHumanRoster())
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            _partyLevel = std::max<uint8>(_partyLevel, player->GetLevel());

    // The breakable gates take the party's level too.
    if (Map* map = FindBgMap())
        for (ObjectState const& state : _objects)
            if (Creature* twin = map->GetCreature(state.twin))
            {
                // WC3's own hit points (the hero layer); the party's level otherwise.
                if (Heroes()->ApplyCreatureStats(twin))
                    continue;
                twin->SetLevel(_partyLevel);
                twin->UpdateLevelDependantStats();
                twin->SetStatPctModifier(UNIT_MOD_HEALTH, TOTAL_PCT, HealthScale());
                twin->UpdateMaxHealth();
                twin->SetFullHealth();
            }

    // Picks close: the unpicked get a random hero, the heroes left fight beside them.
    Heroes()->OnDoorsOpen();

    // The heroes were picked in the tomb itself; whoever is not there is brought in.
    Position const start = GetCheckpoint();
    for (ObjectGuid guid : GetHumanRoster())
        if (Player* player = ObjectAccessor::FindPlayer(guid))
        {
            if (player->GetExactDist2d(&start) > 40.0f)
                player->NearTeleportTo(start.GetPositionX() + frand(-3.0f, 3.0f), start.GetPositionY() + frand(-3.0f, 3.0f),
                start.GetPositionZ(), start.GetOrientation());
            RestoreHealthAndMana(player);
        }

    // Every region the party can walk to from the tomb wakes now.
    for (uint32 zone = 0; zone < kBltZoneCount; ++zone)
        if (kBltZoneOpenAtStart[zone])
            SpawnZone(zone);

    // Whoever came after the opening began has his orcs at the gate too.
    if (_gateSquad < SquadSize())
        SpawnGateWave(_gateSquad, SquadSize());

    // And the gate breaks.
    _phase = Phase::Siege;
    _siegeStage = 0;
    HandleEvent(EVENT_SIEGE_STAGE);
    _events.ScheduleEvent(EVENT_CORPSE_SWEEP, 5s);
    UpdateScoreWorldStates();
}

// --- spawning -------------------------------------------------------------------

float BattlegroundBLT::HealthScale() const
{
    // WC3 tuned the horde for 4-9 heroes; one hero meets half of it, ten 1.6 times.
    return std::clamp(0.4f + 0.12f * float(_partySize), 0.5f, 1.6f);
}

uint32 BattlegroundBLT::SquadSize() const
{
    // WC3 squads are 5 strong for a full party.
    return std::clamp<uint32>(1 + _partySize / 2, 1, 5);
}

uint32 BattlegroundBLT::HunterCap() const
{
    return 6 + 4 * _partySize;
}

TempSummon* BattlegroundBLT::SpawnUnit(uint32 entry, float x, float y, float z, float o, bool boss)
{
    Map* map = FindBgMap();
    if (!map)
        return nullptr;

    // The generated z is the WC3 ground; stand on whatever the map has there.
    float const ground = map->GetHeight(x, y, z + 4.0f, true, 40.0f);
    if (ground > INVALID_HEIGHT)
        z = ground;

    // The fog holds it back until it knows it for a foe (OnSpawn): a client that is shown a unit for one
    // instant asks for its name, gets the answer when the unit is gone, and calls it Unknown ever after.
    Foes()->SetArriving(true);
    TempSummon* creature = map->SummonCreature(entry, Position(x, y, z, o));
    Foes()->SetArriving(false);
    if (!creature)
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: could not summon creature {} at {} {} {}.", entry, x, y, z);
        return nullptr;
    }

    creature->SetHomePosition(x, y, z, o);
    // Every unit on the map fights by WC3's numbers (BattlegroundBLTHero.h);
    // the party-level scaling is only for a unit the WC3 data does not know.
    if (!Heroes()->ApplyCreatureStats(creature))
    {
        uint8 const rank = uint8(creature->GetCreatureTemplate()->rank);
        creature->SetLevel(std::min<uint8>(DEFAULT_MAX_LEVEL + 3, _partyLevel + (boss || rank == CREATURE_ELITE_WORLDBOSS ? 2 : rank ? 1 : 0)));
        creature->UpdateLevelDependantStats();
        creature->SetStatPctModifier(UNIT_MOD_HEALTH, TOTAL_PCT, HealthScale());
        creature->UpdateMaxHealth();
        creature->SetFullHealth();
    }
    _creatures.push_back(creature->GetGUID());
    Foes()->OnSpawn(creature, true);
    return creature;
}

void BattlegroundBLT::SpawnZone(uint32 zone)
{
    if (zone >= kBltZoneCount || _zoneSpawned[zone])
        return;
    _zoneSpawned[zone] = true;

    // The army, the frozen K[4]/L[3] groups and the bosses wait for their own events.
    uint8 constexpr waiting = BLT_UNIT_EAST | BLT_UNIT_K4 | BLT_UNIT_L3 | BLT_UNIT_DEFERRED;
    uint32 count = 0;
    for (BltUnit const& unit : kBltUnits)
    {
        if (unit.zone != zone || (unit.flags & waiting))
            continue;
        if (TempSummon* creature = SpawnUnit(unit.entry, unit.x, unit.y, unit.z, unit.o, false))
        {
            // Arashgul leaves nothing the first time he falls.
            if (unit.var != BLT_VAR_Jh)
                Heroes()->RegisterUnitDrop(creature->GetGUID(), uint32(&unit - kBltUnits));
            Foes()->OnTableUnit(creature, unit);
            ++count;
            if (unit.var != BLT_VAR_NONE)
                _namedGuids[unit.var] = creature->GetGUID();
        }
    }
    TC_LOG_DEBUG("bg.battleground", "BattlegroundBLT: region {} awake, {} creatures.", zone, count);
}

void BattlegroundBLT::SpawnUnitsWith(uint8 flag)
{
    if (!_spawnedFlagGroups.insert(flag).second)
        return;

    for (BltUnit const& unit : kBltUnits)
    {
        if (!(unit.flags & flag) || (unit.flags & BLT_UNIT_DEFERRED))
            continue;
        // Freed groups still belong to their region: one already awake keeps them.
        if (flag != BLT_UNIT_EAST && (unit.flags & BLT_UNIT_EAST))
            continue;
        float x = unit.x, y = unit.y, z = unit.z, o = unit.o;
        if (unit.var == BLT_VAR_JJ)
        {
            // Ugluk takes his throne, dd, facing the way in (WC3: facing 270).
            BltRect const& dd = kBltRects[BLT_RECT_dd];
            x = (dd.minX + dd.maxX) * 0.5f;
            y = (dd.minY + dd.maxY) * 0.5f;
            z = dd.z;
            o = float(M_PI);
        }
        if (TempSummon* creature = SpawnUnit(unit.entry, x, y, z, o, unit.var == BLT_VAR_JJ))
        {
            Heroes()->RegisterUnitDrop(creature->GetGUID(), uint32(&unit - kBltUnits));
            Foes()->OnTableUnit(creature, unit);
            if (unit.var != BLT_VAR_NONE)
                _namedGuids[unit.var] = creature->GetGUID();
        }
    }
}

TempSummon* BattlegroundBLT::SpawnNamed(uint8 var, float x, float y, float z, float o)
{
    for (BltUnit const& unit : kBltUnits)
    {
        if (unit.var != var)
            continue;
        TempSummon* creature = SpawnUnit(unit.entry, x, y, z, o, true);
        if (creature)
        {
            Heroes()->RegisterUnitDrop(creature->GetGUID(), uint32(&unit - kBltUnits));
            _namedGuids[var] = creature->GetGUID();
            _namedDead[var] = false;
        }
        return creature;
    }
    return nullptr;
}

Creature* BattlegroundBLT::GetNamed(uint8 var) const
{
    Map* map = FindBgMap();
    if (!map || var >= _namedGuids.size() || _namedGuids[var].IsEmpty())
        return nullptr;
    return map->GetCreature(_namedGuids[var]);
}

Position BattlegroundBLT::RandomPointIn(uint16 rect) const
{
    BltRect const& r = kBltRects[rect];
    return Position(frand(r.minX, r.maxX), frand(r.minY, r.maxY), r.z, frand(0.0f, 2.0f * float(M_PI)));
}

bool BattlegroundBLT::InRect(uint16 rect, WorldObject const* obj) const
{
    BltRect const& r = kBltRects[rect];
    float const x = obj->GetPositionX(), y = obj->GetPositionY();
    return x >= r.minX && x <= r.maxX && y >= r.minY && y <= r.maxY;
}

void BattlegroundBLT::Hunt(Creature* creature)
{
    if (!creature || !creature->IsAlive())
        return;
    creature->SetReactState(REACT_AGGRESSIVE);
    if (Player* target = NearestLiving(creature))
        creature->EngageWithTarget(target);
}

void BattlegroundBLT::SpawnHunters(uint32 entry, uint16 rect, uint32 count)
{
    for (uint32 i = 0; i < count; ++i)
    {
        Position const pos = RandomPointIn(rect);
        if (TempSummon* creature = SpawnUnit(entry, pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation(), false))
        {
            _hunters.push_back(creature->GetGUID());
            if (_phase == Phase::Siege)
                Heroes()->MarkSiegeUnit(creature->GetGUID());
            Hunt(creature);
        }
    }
}

// --- barriers -------------------------------------------------------------------

int32 BattlegroundBLT::FindObjectByVar(char const* var) const
{
    for (uint32 i = 0; i < kObjectCount; ++i)
        if (VarIs(kBltObjects[i], var))
            return int32(i);
    return -1;
}

void BattlegroundBLT::RemoveObject(uint32 index)
{
    ObjectState& state = _objects[index];
    if (state.removed)
        return;
    state.removed = true;

    DelObject(index);
    if (Map* map = FindBgMap())
        if (Creature* twin = map->GetCreature(state.twin))
            twin->DespawnOrUnsummon(Milliseconds(twin->IsAlive() ? 0 : 3000));
    // BgCreatures[index] points at the twin; DelCreature would delete it a
    // second time, so forget it here.
    BgCreatures[index].Clear();
    state.go.Clear();
    state.twin.Clear();
}

void BattlegroundBLT::WreckObject(uint32 index)
{
    ObjectState& state = _objects[index];
    if (state.removed)
        return;
    state.removed = true;

    // The collision shell goes; the twin falls (its partner too, as WC3's
    // ModifyGateBJ destroys the pair) and its corpse stays until the run ends,
    // when the battleground deletes it with the rest of BgCreatures.
    DelObject(index);
    state.go.Clear();
    if (Map* map = FindBgMap())
        if (Creature* twin = map->GetCreature(state.twin))
            if (twin->IsAlive())
                twin->KillSelf(false);
}

void BattlegroundBLT::OpenBarrier(uint8 barrier, bool spawnZones)
{
    if (barrier >= BLT_BARRIER_COUNT || _barrierOpen[barrier])
        return;
    _barrierOpen[barrier] = true;

    for (uint32 i = 0; i < kObjectCount; ++i)
    {
        BltObject const& obj = kBltObjects[i];
        if (obj.barrier != barrier || obj.kind == BLT_OBJ_LEVER)
            continue;
        if (IsWc3Gate(obj))
        {
            if (GameObject* go = GetBGObject(i))
                go->SetGoState(OpenedGateState(obj));
            continue;
        }
        if (LeavesWreck(obj))
        {
            WreckObject(i);
            continue;
        }
        RemoveObject(i);
    }

    if (spawnZones)
        for (BltBarrierZone const& link : kBltBarrierZones)
            if (link.barrier == barrier)
                SpawnZone(link.zone);

    switch (barrier)
    {
        case BLT_BARRIER_KLKM:
            // Behind the doors (K[4]) wake; the Cd/Ce blockers go for good (Xq).
            SpawnUnitsWith(BLT_UNIT_K4);
            _cdceRemovedForGood = true;
            OpenBarrier(BLT_BARRIER_CDCE);
            Foes()->StartPatrol(BltFoes::PATROL_DEEPS);
            SendTextToAll("The great doors give way!");
            break;
        case BLT_BARRIER_LEVER_KS:
        {
            // The lever also loosens the fallen rocks kV.
            int32 const kv = FindObjectByVar("kV");
            if (kv >= 0)
                if (Map* map = FindBgMap())
                    if (Creature* twin = map->GetCreature(_objects[kv].twin))
                        twin->RemoveUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
            SendTextToAll("Somewhere, heavy doors grind open . . .");
            break;
        }
        case BLT_BARRIER_LEVER_KO:
            SendTextToAll("A door opens near the exit of Moria . . .");
            break;
        case BLT_BARRIER_ROCKS:
            FoeYells(BLT_VAR_j6, "None will survive...");
            break;
        default:
            break;
    }
}

void BattlegroundBLT::CloseBarrier(uint8 barrier)
{
    if (barrier >= BLT_BARRIER_COUNT || !_barrierOpen[barrier])
        return;
    _barrierOpen[barrier] = false;

    for (uint32 i = 0; i < kObjectCount; ++i)
    {
        BltObject const& obj = kBltObjects[i];
        if (obj.barrier != barrier || obj.kind == BLT_OBJ_BREAKABLE || obj.kind == BLT_OBJ_LEVER)
            continue;
        ObjectState& state = _objects[i];
        if (IsWc3Gate(obj) && !state.removed)
        {
            // Swings shut (Close, then Closed) and blocks again.
            if (GameObject* go = GetBGObject(i))
                go->SetGoState(GO_STATE_READY);
            continue;
        }
        if (!state.removed)
            continue;
        float const half = obj.o * 0.5f;
        if (AddObject(i, obj.goEntry, obj.x, obj.y, obj.z, obj.o, 0.0f, 0.0f, std::sin(half), std::cos(half), RESPAWN_IMMEDIATELY))
        {
            state.removed = false;
            if (GameObject* go = GetBGObject(i))
                state.go = go->GetGUID();
        }
    }
}

// --- the run --------------------------------------------------------------------

void BattlegroundBLT::SpawnSquads(uint8 squads, std::vector<SquadKind> const& pool)
{
    static constexpr uint32 kEntries[SQUAD_KIND_COUNT] = { BLT_NPC_GOBLIN, BLT_NPC_SLASHER, BLT_NPC_SLAYER,
        BLT_NPC_REAVER, BLT_NPC_SPEARTHROWER, BLT_NPC_GOBLIN_RIPPER };
    if (pool.empty())
        return;
    for (uint8 s = 0; s < squads; ++s)
    {
        SquadKind const kind = pool[urand(0, uint32(pool.size()) - 1)];
        uint16 const rect = kSiegeSpawns[urand(0, uint32(std::size(kSiegeSpawns)) - 1)];
        SpawnHunters(kEntries[kind], rect, SquadSize());
    }
}

void BattlegroundBLT::HandleEvent(uint32 eventId)
{
    switch (eventId)
    {
        case EVENT_SIEGE_STAGE:
        {
            if (_phase != Phase::Siege || _siegeStage >= kSiegeStages)
                break;
            SiegeStage const& stage = kSiege[_siegeStage];
            switch (stage.special)
            {
                case SIEGE_BREACH:
                {
                    OpenBarrier(BLT_BARRIER_KG);
                    OpenBarrier(BLT_BARRIER_BREACH);
                    HeroYells(BLT_HERO_BOROMIR, "The gate is broken! They are in!");
                    if (Map* map = FindBgMap())
                        for (ObjectGuid guid : _hunters)
                            if (Creature* creature = map->GetCreature(guid))
                            {
                                creature->SetImmuneToAll(false);
                                Hunt(creature);
                            }
                    SpawnSquads(2, { SQUAD_SLASHER });
                    break;
                }
                case SIEGE_TROLL:
                {
                    // The Cave Troll and his gate-breakers come at gate kI.
                    BltUnit const* trollUnit = nullptr;
                    for (BltUnit const& unit : kBltUnits)
                        if (unit.var == BLT_VAR_j4)
                            trollUnit = &unit;
                    if (trollUnit)
                        if (TempSummon* troll = SpawnNamed(BLT_VAR_j4, trollUnit->x, trollUnit->y, trollUnit->z, trollUnit->o))
                        {
                            troll->SetReactState(REACT_PASSIVE);
                            _hunters.push_back(troll->GetGUID());
                        }
                    for (uint32 n = 0; n < 2 * SquadSize(); ++n)
                    {
                        Position const pos = RandomPointIn(BLT_RECT_CW);
                        if (TempSummon* ripper = SpawnUnit(BLT_NPC_GOBLIN_RIPPER, pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation(), false))
                        {
                            ripper->SetReactState(REACT_PASSIVE);
                            _hunters.push_back(ripper->GetGUID());
                            Heroes()->MarkSiegeUnit(ripper->GetGUID());
                        }
                    }
                    SendTextToAll("The walls shake. Something huge is pounding on the far gate!");
                    break;
                }
                case SIEGE_TROLL_GATE:
                    OpenBarrier(BLT_BARRIER_KI);
                    HeroYells(BLT_HERO_BOROMIR, "They have a cave troll!");
                    if (Map* map = FindBgMap())
                        for (ObjectGuid guid : _hunters)
                            if (Creature* creature = map->GetCreature(guid))
                                Hunt(creature);
                    break;
                default:
                    break;
            }

            if (stage.batches)
            {
                // Queue the stage's batches; EVENT_SIEGE_BATCH works them off.
                _siegeQueue.reserve(_siegeQueue.size() + stage.batches);
                for (uint8 b = 0; b < stage.batches; ++b)
                    _siegeQueue.push_back({ stage.squads, stage.pool, stage.archers && b == 0 });
                _events.ScheduleEvent(EVENT_SIEGE_BATCH, 1s);
            }

            if (stage.special == SIEGE_REPEAT)
                _events.ScheduleEvent(EVENT_SIEGE_STAGE, Milliseconds(kSiegeRepeatMs)); // stays on this stage
            else if (++_siegeStage < kSiegeStages)
                _events.ScheduleEvent(EVENT_SIEGE_STAGE, Milliseconds(kSiege[_siegeStage].delayMs));
            break;
        }
        case EVENT_SIEGE_BATCH:
        {
            if (_phase != Phase::Siege || _siegeQueue.empty())
                break;
            // Too many already on the party: hold the next batch back.
            if (_hunters.size() >= HunterCap())
            {
                _events.ScheduleEvent(EVENT_SIEGE_BATCH, 3s);
                break;
            }
            SiegeBatch const batch = _siegeQueue.front();
            _siegeQueue.erase(_siegeQueue.begin());
            std::vector<SquadKind> pool;
            for (uint8 k = 0; k < 4; ++k)
                if (batch.pool & (1 << k))
                    pool.push_back(SquadKind(k));
            SpawnSquads(batch.squads, pool);
            if (batch.archers)
                SpawnSquads(1, { SQUAD_SPEARTHROWER });
            if (!_siegeQueue.empty())
                _events.ScheduleEvent(EVENT_SIEGE_BATCH, 4s, 7s);
            break;
        }
        case EVENT_ARASHGUL_OPEN:
            // Twenty seconds on, the way opens as soon as half the party has gathered; after a minute in any case.
            if (!IsBarrierOpen(BLT_BARRIER_ARASHGUL))
            {
                if (_arashgulWait < 40 && !PartyInRect(BLT_RECT_C0, true))
                {
                    if (!_arashgulWait++)
                        SendTextToAll("The fires before the bridge burn on . . . gather at the fallen ogre to pass sooner.");
                    _events.ScheduleEvent(EVENT_ARASHGUL_OPEN, 1s);
                    break;
                }
                OpenBarrier(BLT_BARRIER_ARASHGUL);
                SendTextToAll("The fires before the Bridge of Khazad-dum die down. The way is open.");
            }
            break;
        case EVENT_RAID:
            RaidWave();
            if (_phase == Phase::Raid || _phase == Phase::Ugluk)
                _events.ScheduleEvent(EVENT_RAID, _phase == Phase::Ugluk ? Milliseconds(urand(40000, 50000)) : Milliseconds(urand(25000, 35000)));
            break;
        case EVENT_BOSS_TIMER:
            ReleaseArmy();
            break;
        case EVENT_CORPSE_SWEEP:
        {
            if (Map* map = FindBgMap())
            {
                GuidVector alive;
                alive.reserve(_creatures.size());
                for (ObjectGuid guid : _creatures)
                {
                    Creature* creature = map->GetCreature(guid);
                    if (!creature)
                        continue;
                    if (creature->IsAlive())
                        alive.push_back(guid);
                    else
                        creature->DespawnOrUnsummon(Milliseconds(BG_BLT_CORPSE_DESPAWN));
                }
                _creatures.swap(alive);
            }
            UpdateScoreWorldStates();
            _events.ScheduleEvent(EVENT_CORPSE_SWEEP, 5s);
            break;
        }
        default:
            break;
    }
}

void BattlegroundBLT::RefreshHunters()
{
    Map* map = FindBgMap();
    if (!map)
        return;
    GuidVector alive;
    for (ObjectGuid guid : _hunters)
    {
        Creature* creature = map->GetCreature(guid);
        if (!creature || !creature->IsAlive())
            continue;
        alive.push_back(guid);
        if (creature->GetReactState() != REACT_PASSIVE && !creature->IsInCombat())
            Hunt(creature);
    }
    _hunters.swap(alive);
}

void BattlegroundBLT::CheckNamedUnits()
{
    Map* map = FindBgMap();
    if (!map)
        return;
    for (uint8 var = 1; var < BLT_VAR_COUNT; ++var)
    {
        if (_namedGuids[var].IsEmpty() || _namedDead[var])
            continue;
        Creature* creature = map->GetCreature(_namedGuids[var]);
        // A missing creature is not a dead one: grids are locked, so only a
        // despawn (which the run does itself) removes one.
        if (!creature || creature->IsAlive())
            continue;
        _namedDead[var] = true;
        OnNamedDeath(var, creature);
        if (GetStatus() != STATUS_IN_PROGRESS)
            return;
    }

    // Glarug or Ghol attacked: the rocks in dC fall and the wolves come (Ia).
    if (!IsBarrierOpen(BLT_BARRIER_GLARUG))
        for (uint8 var : { uint8(BLT_VAR_j6), uint8(BLT_VAR_j8) })
            if (Creature* boss = GetNamed(var))
                if (boss->IsInCombat())
                {
                    OpenBarrier(BLT_BARRIER_GLARUG);
                    Foes()->OnDenAttacked();
                    break;
                }

    // Ugluk attacked for the first time (his calls and storms: BltFoes::UpdateUgluk).
    CheckUgluk();
}

void BattlegroundBLT::OnNamedDeath(uint8 var, Creature* creature)
{
    auto sidePath = [this](char const* what) { ClearSidePath(Trinity::StringFormat("{} been slain!", what)); };

    // The bosses' gold (shared by the party; outdoors twice as much, to the heroes near).
    auto bossGold = [this, creature](uint32 amount)
    {
        if (creature)
            Heroes()->BossGold(amount, creature->GetPosition(), _phase >= Phase::Outside);
    };
    switch (var)
    {
        case BLT_VAR_j4: bossGold(2000); break;
        case BLT_VAR_j9: bossGold(3000); break;
        case BLT_VAR_j7: bossGold(5000); break;
        case BLT_VAR_JI: bossGold(10000); break;
        case BLT_VAR_Jc: bossGold(10000); break;
        case BLT_VAR_Jh: if (_arashgulRisen) bossGold(10000); break;
        case BLT_VAR_Jg: bossGold(40000); break;
        case BLT_VAR_j6:
        case BLT_VAR_j8:
            if (_namedDead[BLT_VAR_j6] && _namedDead[BLT_VAR_j8])
                bossGold(5000);
            break;
        default:
            break;
    }
    if (creature)
        Foes()->OnBossDown(var, creature->GetPosition());

    switch (var)
    {
        case BLT_VAR_j4: // the Cave Troll: checkpoint 1, Moria opens (aGM)
            _phase = Phase::Moria;
            _events.CancelEvent(EVENT_SIEGE_STAGE);
            _events.CancelEvent(EVENT_SIEGE_BATCH);
            _siegeQueue.clear();
            SendTextToAll("The Cave Troll has been slain! Checkpoint 1 reached!");
            ReachCheckpoint(0);
            OpenBarrier(BLT_BARRIER_TROLL);
            // The Cd/Ce blockers stand again until gates kL/km fall (aGk/aGl).
            if (!_cdceRemovedForGood)
                CloseBarrier(BLT_BARRIER_CDCE);
            HeroYells(BLT_HERO_LEGOLAS, "We must move on, we cannot linger!", 15000);
            Foes()->OnTrollDown(creature->GetPosition());
            Heroes()->DismissCompanions();
            break;
        case BLT_VAR_j5: // the Banished Spirit of Angmar (XC)
            OpenBarrier(BLT_BARRIER_ANGMAR);
            SpawnUnitsWith(BLT_UNIT_L3);
            SendTextToAll("With the dying shriek of the guardian, you faintly hear passages opening . . .");
            break;
        case BLT_VAR_j9: // Shuluk (ahV)
            OpenBarrier(BLT_BARRIER_SHULUK);
            SendTextToAll("Shuluk has been slain! His gate falls.");
            break;
        case BLT_VAR_Jh: // Arashgul: two lives (Reincarnation, aio), then the way to the bridge (ais)
            if (!_arashgulRisen)
            {
                _arashgulRisen = true;
                SendTextToAll("Arashgul falls . . . but his body stirs. His guards charge!");
                Foes()->OnArashgulFell(creature->GetPosition());
                creature->DespawnOrUnsummon(10s);
                // His guards (group h) charge in.
                if (Map* map = FindBgMap())
                    for (ObjectGuid guid : _creatures)
                        if (Creature* guard = map->GetCreature(guid))
                            if (guard->IsAlive() && InRect(BLT_RECT_cT, guard))
                            {
                                _hunters.push_back(guid);
                                Hunt(guard);
                            }
                break;
            }
            SendTextToAll("Arashgul has been slain!");
            _events.ScheduleEvent(EVENT_ARASHGUL_OPEN, 20s);
            break;
        case BLT_VAR_Jg: // the Balrog (akA)
            _phase = Phase::Outside;
            Heroes()->OnOutdoors();
            Foes()->OnOutside();
            Fog()->Explore(BLT_RECT_Du);
            OpenBarrier(BLT_BARRIER_BALROG);
            SendTextToAll("The Balrog of Morgoth has been slain!! You can now escape the mines!");
            break;
        case BLT_VAR_JI: // the Watcher in the Water (ahJ)
            OpenBarrier(BLT_BARRIER_WATCHER);
            sidePath("The Watcher in the Water has");
            break;
        case BLT_VAR_j7:
            sidePath("The Malice of Sauron has");
            break;
        case BLT_VAR_Jc:
            sidePath("Ukharros has");
            break;
        case BLT_VAR_JD:
            sidePath("The Brood Mother has");
            break;
        case BLT_VAR_JT:
            sidePath("The Cavern Spitter has");
            break;
        case BLT_VAR_JS:
            sidePath("The Raider of the crystal hall has");
            break;
        case BLT_VAR_j6:
        case BLT_VAR_j8:
            if (_namedDead[BLT_VAR_j6] && _namedDead[BLT_VAR_j8])
                sidePath("Glarug and Ghol have");
            break;
        case BLT_VAR_Jq:
        case BLT_VAR_Ju:
        case BLT_VAR_JQ:
            if (_namedDead[BLT_VAR_Jq] && _namedDead[BLT_VAR_Ju] && _namedDead[BLT_VAR_JQ])
                sidePath("The last Dire Timber Wolf has");
            break;
        case BLT_VAR_JJ: // Ugluk: victory (am4)
            Yell(creature, "How... how can this be? NOOO!!");
            HeroYells(-1, "We've escaped them at last! L\xC3\xB3rien will be safe from raids, hurry to the woods, it's not much further now!");
            SendTextToAll(Trinity::StringFormat("Ugluk has fallen! The Fellowship escapes to the woods of Lothlorien with {} of 10 side paths cleared!", _sidePaths));
            UpdateScoreWorldStates();
            EndBattleground(_humanTeam);
            break;
        default:
            break;
    }
}

// Ten in all: eight bosses' lairs, the Hall of Azir and the ledge of Khunbizal (WC3 BQ).
void BattlegroundBLT::ClearSidePath(std::string const& text)
{
    ++_sidePaths;
    SendTextToAll(Trinity::StringFormat("{} ({} of 10 side paths cleared)", text, _sidePaths));
}

void BattlegroundBLT::CheckBreakables()
{
    Map* map = FindBgMap();
    if (!map)
        return;
    for (uint32 i = 0; i < kObjectCount; ++i)
    {
        BltObject const& obj = kBltObjects[i];
        ObjectState const& state = _objects[i];
        if (obj.kind != BLT_OBJ_BREAKABLE || state.removed || state.twin.IsEmpty())
            continue;
        Creature* twin = map->GetCreature(state.twin);
        if (twin && twin->IsAlive())
            continue;
        // A crate, barrel or bookshelf: its drop table (WC3's destructable death trigger).
        if (obj.barrier >= BLT_BARRIER_COUNT)
        {
            _objects[i].removed = true;
            if (BltObjectDrop const* loot = LootOf(i))
                Heroes()->DropTable(loot->dropTable, obj.x, obj.y, twin ? twin->GetPositionZ() : obj.z);
            if (obj.creatureEntry != BLT_NPC_BOOKSHELF)
                Foes()->OnCrateBroken(Position(obj.x, obj.y, twin ? twin->GetPositionZ() : obj.z));
            continue;
        }
        // One of a pair breaking smashes the other (XG, XU): the whole barrier opens.
        OpenBarrier(obj.barrier);
    }
}

BltObjectDrop const* BattlegroundBLT::LootOf(uint32 objectIndex)
{
    for (BltObjectDrop const& loot : kBltObjectDrops)
        if (loot.object == objectIndex)
            return &loot;
    return nullptr;
}

void BattlegroundBLT::CheckRects()
{
    // Checkpoints: entered by most of the living party (or the only one).
    for (uint32 c = 1; c < kCheckpointCount; ++c)
        if (!_checkpointsSeen.count(c) && PartyInRect(kCheckpoints[c], true))
        {
            SendTextToAll(Trinity::StringFormat("Checkpoint {} reached!", c + 1));
            ReachCheckpoint(c);
        }

    if (!_cdceRemovedForGood && _phase != Phase::Siege && PartyInRect(BLT_RECT_eT, false))
    {
        _cdceRemovedForGood = true;
        OpenBarrier(BLT_BARRIER_CDCE);
    }

    if (!_angmarAwake && PartyInRect(BLT_RECT_ej, false))
    {
        _angmarAwake = true;
        for (BltUnit const& unit : kBltUnits)
            if (unit.var == BLT_VAR_j5)
                if (TempSummon* angmar = SpawnNamed(BLT_VAR_j5, unit.x, unit.y, unit.z, unit.o))
                    Hunt(angmar);
        SendTextToAll("A cold wind rises. The Banished Spirit of Angmar awakens!");
    }

    if (_phase == Phase::Moria && _namedGuids[BLT_VAR_Jg].IsEmpty() && PartyInRect(BLT_RECT_eg, false))
        StartBalrog();

    if (_phase == Phase::Outside && !_outsideAnnounced && PartyInRect(BLT_RECT_DU, false))
        StartOutside();

    if (_phase >= Phase::Outside && !_woodsWarned && PartyInRect(BLT_RECT_eo, false))
    {
        _woodsWarned = true;
        HeroYells(-1, "Stick together, these woods are dangerous!");
    }

    if (_phase == Phase::Outside && PartyInRect(BLT_RECT_eu, true))
        StartAmbush();

    CheckPads();
}

// The stairs WC3 bridges with a jump (triggers hv, hV, hw, hW): onto one end, out at the other.
void BattlegroundBLT::CheckPads()
{
    static constexpr struct { uint16 from, to; } kPads[] = { { BLT_RECT_Cj, BLT_RECT_Cl }, { BLT_RECT_CJ, BLT_RECT_Ck },
        { BLT_RECT_Cp, BLT_RECT_Cr }, { BLT_RECT_CP, BLT_RECT_Cq } };
    for (Player* player : GetLivingParty())
        for (auto const& pad : kPads)
            if (InRect(pad.from, player))
            {
                BltRect const& to = kBltRects[pad.to];
                player->NearTeleportTo((to.minX + to.maxX) * 0.5f, (to.minY + to.maxY) * 0.5f, to.z + 0.5f, player->GetOrientation());
                break;
            }
}

void BattlegroundBLT::ReachCheckpoint(uint32 index)
{
    if (!_checkpointsSeen.insert(index).second)
        return;
    // A checkpoint skipped and touched later never moves the respawn point back.
    _checkpoint = std::max(_checkpoint, index);
    _checkpointsReached = uint32(_checkpointsSeen.size());
    // The shops upgrade at WC3's checkpoints 2-4 (index 0 is checkpoint 1).
    Heroes()->OnCheckpoint(index + 1);
    // Everyone stands up there and is restored, as the WC3 checkpoints did.
    for (ObjectGuid guid : GetHumanRoster())
        if (Player* player = ObjectAccessor::FindPlayer(guid))
        {
            if (!player->IsAlive())
                RevivePlayer(player);
            else
                RestoreHealthAndMana(player);
        }
    UpdateScoreWorldStates();
}

void BattlegroundBLT::StartBalrog()
{
    _phase = Phase::Balrog;
    // The bridge is known, and the chasm before it stays in sight (aIB).
    BltRect const& bridge = kBltRects[BLT_RECT_Cb];
    Fog()->Explore(BLT_RECT_DX);
    Fog()->Explore(BLT_RECT_Dy);
    Fog()->Reveal(BLT_RECT_Ca);
    Fog()->RevealCircle(Position((bridge.minX + bridge.maxX) * 0.5f, (bridge.minY + bridge.maxY) * 0.5f, bridge.z), 2250.0f * kBltWc3ToYards);
    // The far blockers the bridge cinematic removes (c7, CA: aIB, aiV).
    OpenBarrier(BLT_BARRIER_BALROG_EVENT);
    BltRect const& ds = kBltRects[BLT_RECT_Ds];
    if (TempSummon* balrog = SpawnNamed(BLT_VAR_Jg, (ds.minX + ds.maxX) * 0.5f, (ds.minY + ds.maxY) * 0.5f, ds.z, 0.0f))
    {
        _hunters.push_back(balrog->GetGUID());
        Hunt(balrog);
    }
    SendTextToAll("The earth shakes . . .");
    HeroYells(BLT_HERO_GANDALF, "A Balrog... a demon of the ancient world!");
    HeroYells(BLT_HERO_GANDALF, "Stand and fight!", 4000);
}

void BattlegroundBLT::StartOutside()
{
    _outsideAnnounced = true;
    HeroYells(BLT_HERO_ARAGORN, "By nightfall these hills will be swarming with orcs; we must reach the woods of Lothl\xC3\xB3rien!");
}

void BattlegroundBLT::StartAmbush()
{
    _phase = Phase::Raid;
    Foes()->OnAmbush();
    HeroYells(-1, "The orcs have cut us off! Group up... quickly!");
    if (Map* map = FindBgMap())
        for (ObjectGuid guid : _creatures)
            if (Creature* creature = map->GetCreature(guid))
                if (creature->IsAlive() && InRect(BLT_RECT_eu, creature))
                {
                    _hunters.push_back(guid);
                    Hunt(creature);
                }

    uint32 const bossSeconds = 5 + 20 * _partySize;
    SendTextToAll(Trinity::StringFormat("Ugluk, commander of the Dol Guldur raiders, arrives in {} seconds!", bossSeconds));
    _events.ScheduleEvent(EVENT_BOSS_TIMER, Seconds(bossSeconds));
    _events.ScheduleEvent(EVENT_RAID, 10s);
}

void BattlegroundBLT::RaidWave()
{
    if (_hunters.size() >= HunterCap())
        return;
    ++_raidCount;
    uint32 const squad = SquadSize();
    if (_raidCount == 1)
    {
        // The first raid comes from every side (aKe).
        for (RaidEntry const& entry : kRaidEntries)
        {
            SpawnHunters(BLT_NPC_RAIDER, entry.rect, std::max<uint32>(1, squad * entry.weight / 2));
            SpawnHunters(BLT_NPC_ASSASSIN, entry.rect, std::max<uint32>(1, entry.weight * squad / 4));
        }
        return;
    }
    // Then raids from two random entries (alO): raiders and wolf riders, now and
    // then a Haradrim Emissary.
    for (uint8 n = 0; n < 2; ++n)
    {
        RaidEntry const& entry = kRaidEntries[urand(0, uint32(std::size(kRaidEntries)) - 1)];
        SpawnHunters(BLT_NPC_RAIDER, entry.rect, std::max<uint32>(1, squad / 2));
        SpawnHunters(BLT_NPC_WOLF_RIDER, entry.rect, std::max<uint32>(1, squad / 3));
        if (urand(0, 1))
            SpawnHunters(BLT_NPC_ASSASSIN, entry.rect, urand(0, std::max<uint32>(1, squad / 2)));
    }
    if (roll_chance_i(25))
        SpawnHunters(BLT_NPC_HARADRIM, BLT_RECT_Di, 1);
}

void BattlegroundBLT::ReleaseArmy()
{
    if (_phase == Phase::Ugluk)
        return;
    _phase = Phase::Ugluk;
    SpawnUnitsWith(BLT_UNIT_EAST);
    Heroes()->OnArmyReleased();
    Foes()->OnArmyReleased();
    // Where the commander and his captains gather stays in sight (aKN).
    auto light = [this](uint8 var, float units)
    {
        if (Creature* captain = GetNamed(var))
            Fog()->RevealCircle(captain->GetPosition(), units * kBltWc3ToYards);
    };
    light(BLT_VAR_JJ, 900.0f);
    light(BLT_VAR_JK, 700.0f);
    for (uint8 var : { BLT_VAR_JL, BLT_VAR_JN, BLT_VAR_Jn, BLT_VAR_Jl })
        light(var, 512.0f);
    Fog()->Reveal(BLT_RECT_Dw);
    // Uruks of Dol Guldur and their stunbows come down the roads (aKN).
    for (uint16 rect : { BLT_RECT_Dg, BLT_RECT_DH, BLT_RECT_Dh, BLT_RECT_DG })
        SpawnHunters(BLT_NPC_URUK, rect, 1);
    for (uint16 rect : { BLT_RECT_Dg, BLT_RECT_DH })
        SpawnHunters(BLT_NPC_STUNBOW, rect, std::max<uint32>(1, SquadSize() / 2));
    FoeYells(BLT_VAR_JJ, "Let none survive!");
    HeroYells(-1, "We've got to kill that commander of the goblin attacks before he can organize a raiding party to follow us into L\xC3\xB3rien!", 10000);
}

void BattlegroundBLT::CheckUgluk()
{
    Creature* ugluk = GetNamed(BLT_VAR_JJ);
    if (!ugluk || !ugluk->IsAlive())
        return;
    if (!_uglukGreeted && ugluk->IsInCombat())
    {
        _uglukGreeted = true;
        FoeYells(BLT_VAR_JJ, "This one... is mine!");
    }
    // The first blow against one of his captains (aLn).
    if (!_captainsGreeted && !_uglukGreeted && _phase == Phase::Ugluk)
        for (uint8 var : { BLT_VAR_jm, BLT_VAR_JM, BLT_VAR_Jo, BLT_VAR_Jk, BLT_VAR_jM })
            if (Creature* captain = GetNamed(var))
                if (captain->IsAlive() && captain->IsInCombat())
                {
                    _captainsGreeted = true;
                    FoeYells(BLT_VAR_JJ, "All your One Ring are belong to us.");
                    FoeYells(BLT_VAR_JJ, "You are on the way to destruction.", 3000);
                    HeroYells(-1, "What you say?!", 5000);
                    FoeYells(BLT_VAR_JJ, "You have no chance to survive make your time.", 9000);
                    HeroYells(-1, "For great justice!", 11000);
                    break;
                }
}

// --- party ----------------------------------------------------------------------

Position BattlegroundBLT::GetCheckpoint() const
{
    BltRect const& r = kBltRects[kCheckpoints[std::min(_checkpoint, kCheckpointCount - 1)]];
    return Position((r.minX + r.maxX) * 0.5f, (r.minY + r.maxY) * 0.5f, r.z + 1.0f, 0.0f);
}

void BattlegroundBLT::RevivePlayer(Player* player)
{
    if (!player || !player->IsInWorld())
        return;
    Position const pos = GetCheckpoint();
    player->ResurrectPlayer(1.0f);
    player->SpawnCorpseBones(false);
    player->NearTeleportTo(pos.GetPositionX() + frand(-3.0f, 3.0f), pos.GetPositionY() + frand(-3.0f, 3.0f), pos.GetPositionZ(), pos.GetOrientation());
    RestoreHealthAndMana(player);
    _dead.erase(player->GetGUID());
    // After the siege a revived hero is invulnerable 30 s, 60 s in the east half (Bd).
    if (_phase != Phase::Siege)
    {
        BltRect const& bd = kBltRects[BLT_RECT_Bd];
        bool const east = pos.GetPositionX() >= bd.minX && pos.GetPositionX() <= bd.maxX &&
            pos.GetPositionY() >= bd.minY && pos.GetPositionY() <= bd.maxY;
        Heroes()->OnRunRevive(player, east ? 60.0f : 30.0f);
    }
}

void BattlegroundBLT::CheckRevives(uint32 diff)
{
    for (ObjectGuid guid : GetHumanRoster())
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsInWorld())
            continue;
        if (player->IsAlive())
        {
            _dead.erase(guid);
            continue;
        }
        if (_eliminated.count(guid))
            continue;
        DeathRecord& record = _dead[guid];
        record.elapsed += diff;
        if (record.elapsed >= BG_BLT_REVIVE_DELAY)
            RevivePlayer(player);
    }
}

void BattlegroundBLT::CheckRunState()
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    // Losses come from the death meter and Frodo (OnHeroDeath); the run only ends
    // here when nobody is left in it to play.
    if (!ActiveHeroes())
    {
        SendTextToAll("The Fellowship has fallen, all hope is lost!");
        EndBattleground(HORDE);
    }
}

uint32 BattlegroundBLT::ActiveHeroes() const
{
    // Whoever is only offline is still in the run until the battleground drops them.
    uint32 count = 0;
    for (auto const& itr : GetPlayers())
        if (itr.second.Team == _humanTeam && !_eliminated.count(itr.first))
            ++count;
    return count;
}

void BattlegroundBLT::OnHeroDeath(Player* victim)
{
    ObjectGuid const guid = victim->GetGUID();
    // The Ringbearer's death (an Extra Life, Mithril Vest or charged Orb of Mandos
    // would have saved him: those never reach here).
    if (Heroes()->IsRingbearer(guid))
    {
        SendTextToAll("The Ringbearer has been slain, all hope is lost!");
        EndBattleground(HORDE);
        return;
    }

    // Team death meter (WC3 gm/t2): each death adds B8 to timer B7; the run is
    // lost when remaining / B8 + 1 > ca, with a warning at 2 * remaining / B8 + 1 > ca.
    uint32 const active = ActiveHeroes();
    _deathMeter += BG_BLT_DEATH_METER;
    float const outstanding = float(_deathMeter) / float(BG_BLT_DEATH_METER);
    if (outstanding + 1.0f > float(active))
    {
        SendTextToAll("The Fellowship has fallen, all hope is lost!");
        EndBattleground(HORDE);
        return;
    }
    if (2.0f * outstanding + 1.0f > float(active))
        SendTextToAll("|cffff0000Warning:|r Team dying quickly! If deaths continue soon, the game is lost!");

    // Extra tries (WC3 aW/aw): a party of one has none.
    auto const tries = _triesUsed.try_emplace(guid, uint8(active <= 1 ? BG_BLT_RETRIES : 0)).first;
    if (tries->second >= BG_BLT_RETRIES)
    {
        _eliminated.insert(guid);
        _dead.erase(guid);
        ChatHandler(victim->GetSession()).SendSysMessage("You have been killed by the forces of darkness! You have used your extra tries... better luck next time! You can stay and watch if you wish.");
        Heroes()->Eliminate(victim);
        return;
    }
    ++tries->second;
    ChatHandler(victim->GetSession()).PSendSysMessage("Extra tries left: %u.", uint32(BG_BLT_RETRIES - tries->second));
}

void BattlegroundBLT::SendBoard()
{
    // The WC3 multiboard "Points from Kills, XP, Gold" and leaderboard: one BOARD
    // line (checkpoints, side paths, death rate, the boss bar), then a BROW line
    // per player (each line stays under the addon message limit).
    uint32 const active = std::max<uint32>(1, ActiveHeroes());
    uint32 const deathRate = std::min<uint32>(100, uint32(100.0f * float(_deathMeter) / float(BG_BLT_DEATH_METER) / float(active)));
    std::string boss;
    uint32 bossPct = 0;
    auto bar = [&](uint8 var, char const* name)
    {
        if (Creature* unit = GetNamed(var))
            if (unit->IsAlive() && unit->GetMaxHealth())
            {
                boss = name;
                bossPct = uint32(std::ceil(100.0f * float(unit->GetHealth()) / float(unit->GetMaxHealth())));
            }
    };
    if (_phase == Phase::Balrog)
        bar(BLT_VAR_Jg, "Balrog of Ud\xC3\xBB" "n");
    else if (_phase == Phase::Ugluk || _uglukGreeted)
        bar(BLT_VAR_JJ, "Ugl\xC3\xBAk of Dol Guldur");
    Heroes()->SendToAll(Trinity::StringFormat("BOARD:{}:{}:{}:{}:{}:{}:{}", _checkpointsReached, kCheckpointCount,
        _sidePaths, 10, deathRate, bossPct, boss));
    GuidVector const roster = GetHumanRoster();
    for (size_t i = 0; i < roster.size(); ++i)
    {
        Player* player = ObjectAccessor::FindPlayer(roster[i]);
        if (!player)
            continue;
        auto const tries = _triesUsed.find(roster[i]);
        uint32 used = tries != _triesUsed.end() ? tries->second : (roster.size() <= 1 ? uint32(BG_BLT_RETRIES) : 0u);
        int32 const left = _eliminated.count(roster[i]) ? -1 : int32(BG_BLT_RETRIES) - int32(used);
        Heroes()->SendToAll(Trinity::StringFormat("BROW:{}:{}:{}:{}:{}", i + 1, roster.size(), player->GetName(), left,
            Heroes()->BoardRow(roster[i])));
    }
}

void BattlegroundBLT::PostUpdateImpl(uint32 diff)
{
    // The heroes live through the pick (before the doors open) too.
    if (GetStatus() == STATUS_WAIT_JOIN || GetStatus() == STATUS_IN_PROGRESS)
    {
        Heroes()->Update(diff);
        Fog()->Update(diff);
        // The opening does not wait for the countdown: it starts with the first player in.
        if (!_opened && GetStatus() == STATUS_WAIT_JOIN && GetPlayersSize())
            StartOpening();
        UpdateLines(diff);
    }

    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    _events.Update(diff);
    while (uint32 eventId = _events.ExecuteEvent())
    {
        HandleEvent(eventId);
        if (GetStatus() != STATUS_IN_PROGRESS)
            return;
    }

    Foes()->Update(diff);
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    _deathMeter = _deathMeter > diff ? _deathMeter - diff : 0;
    _boardTimer += diff;
    if (_boardTimer >= BG_BLT_BOARD_REFRESH)
    {
        _boardTimer = 0;
        SendBoard();
    }

    _huntTimer += diff;
    if (_huntTimer >= BG_BLT_HUNT_REFRESH)
    {
        _huntTimer = 0;
        RefreshHunters();
    }

    _stateCheckTimer += diff;
    if (_stateCheckTimer < BG_BLT_STATE_CHECK_TIME)
        return;
    uint32 const elapsed = _stateCheckTimer;
    _stateCheckTimer = 0;

    CheckNamedUnits();
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;
    CheckBreakables();
    CheckRects();
    CheckRevives(elapsed);
    CheckRunState();
}

void BattlegroundBLT::HandleKillPlayer(Player* victim, Player* killer)
{
    if (GetStatus() != STATUS_IN_PROGRESS || !victim)
        return;

    _dead[victim->GetGUID()] = DeathRecord();
    Heroes()->OnPlayerDied(victim);
    Battleground::HandleKillPlayer(victim, killer);
    UpdateScoreWorldStates();
    OnHeroDeath(victim);
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;
    CheckRunState();
}

void BattlegroundBLT::HandleKillUnit(Creature* /*creature*/, Player* /*killer*/)
{
}

void BattlegroundBLT::HandlePlayerResurrect(Player* player)
{
    // Combat rezzes (soulstone, Rebirth, Reincarnation) work and are meant to.
    _dead.erase(player->GetGUID());
    // The same hero at 85%, or the picker (the death dialog's answer).
    Heroes()->OnPlayerRevived(player);
    UpdateScoreWorldStates();
}

void BattlegroundBLT::EventPlayerClickedOnFlag(Player* player, GameObject* target)
{
    // Items and shops work from the start chamber on (shopping before the doors open).
    if (Heroes()->HandleObjectClick(player, target))
        return;
    if (GetStatus() != STATUS_IN_PROGRESS || !player || !target)
        return;

    for (uint32 i = 0; i < kObjectCount; ++i)
    {
        BltObject const& obj = kBltObjects[i];
        if (obj.kind != BLT_OBJ_LEVER || _objects[i].go != target->GetGUID())
            continue;
        uint8 const barrier = VarIs(obj, "ks") ? uint8(BLT_BARRIER_LEVER_KS) : uint8(BLT_BARRIER_LEVER_KO);
        if (IsBarrierOpen(barrier))
            return;
        target->SetGoState(GO_STATE_ACTIVE);
        target->SetFlag(GO_FLAG_NOT_SELECTABLE);
        SendTextToAll(Trinity::StringFormat("{} pulls the lever.", player->GetName()));
        OpenBarrier(barrier);
        return;
    }
}

WorldSafeLocsEntry const* BattlegroundBLT::GetClosestGraveyard(Player* /*player*/)
{
    return nullptr;
}

bool BattlegroundBLT::HandlePlayerUnderMap(Player* player)
{
    if (!player)
        return false;

    Position const pos = GetCheckpoint();
    player->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation());
    return true;
}

uint32 BattlegroundBLT::CountAliveHumans() const
{
    uint32 alive = 0;
    for (auto const& itr : GetPlayers())
    {
        if (itr.second.Team != _humanTeam || itr.second.OfflineRemoveTime)
            continue;
        if (Player* player = ObjectAccessor::FindPlayer(itr.first))
            if (player->IsInWorld() && player->IsAlive())
                ++alive;
    }
    return alive;
}

uint32 BattlegroundBLT::CountFoesAwake() const
{
    return uint32(_creatures.size());
}

GuidVector BattlegroundBLT::GetHumanRoster() const
{
    GuidVector roster;
    for (auto const& itr : GetPlayers())
        if (itr.second.Team == _humanTeam && !itr.second.OfflineRemoveTime)
            roster.push_back(itr.first);
    return roster;
}

std::vector<Player*> BattlegroundBLT::GetLivingParty() const
{
    std::vector<Player*> party;
    Map* map = FindBgMap();
    for (ObjectGuid guid : GetHumanRoster())
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            if (player->IsInWorld() && player->IsAlive() && player->GetMap() == map)
                party.push_back(player);
    return party;
}

Player* BattlegroundBLT::NearestLiving(WorldObject const* from) const
{
    Player* nearest = nullptr;
    float best = 0.0f;
    for (Player* player : GetLivingParty())
    {
        float const d = from->GetExactDist2dSq(player);
        if (!nearest || d < best)
            nearest = player, best = d;
    }
    return nearest;
}

bool BattlegroundBLT::PartyInRect(uint16 rect, bool majority) const
{
    std::vector<Player*> const party = GetLivingParty();
    uint32 inside = 0;
    for (Player* player : party)
        if (InRect(rect, player))
            ++inside;
    if (!majority)
        return inside > 0;
    return inside > 0 && (inside * 2 > party.size() || party.size() == 1);
}

void BattlegroundBLT::UpdateScoreWorldStates()
{
    UpdateWorldState(BG_BLT_WORLDSTATE_SHOW, 1);
    UpdateWorldState(BG_BLT_WORLDSTATE_PLAYERS_ALIVE, CountAliveHumans());
    UpdateWorldState(BG_BLT_WORLDSTATE_PLAYERS_TOTAL, _partySize ? _partySize : CountAliveHumans());
    UpdateWorldState(BG_BLT_WORLDSTATE_CHECKPOINTS, _checkpointsReached);
    UpdateWorldState(BG_BLT_WORLDSTATE_CHECKPOINTS_TOTAL, kCheckpointCount);
    UpdateWorldState(BG_BLT_WORLDSTATE_FOES_AWAKE, CountFoesAwake());
}

void BattlegroundBLT::FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet)
{
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_SHOW, 1);
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_PLAYERS_ALIVE, CountAliveHumans());
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_PLAYERS_TOTAL, _partySize ? _partySize : CountAliveHumans());
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_CHECKPOINTS, _checkpointsReached);
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_CHECKPOINTS_TOTAL, kCheckpointCount);
    packet.Worldstates.emplace_back(BG_BLT_WORLDSTATE_FOES_AWAKE, CountFoesAwake());
}

void BattlegroundBLT::SendTextToAll(std::string const& text)
{
    // A raid boss emote shows mid-screen AND in the chat frame; a second
    // BG-system copy only printed every line twice in chat.
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID_BOSS_EMOTE, LANG_UNIVERSAL, ObjectGuid::Empty, ObjectGuid::Empty, text, 0);
    SendPacketToAll(&data);
}

void BattlegroundBLT::Yell(Unit* speaker, std::string const& text)
{
    if (!speaker)
        return;
    // As /yell looks: a player's own yell, or a creature's.
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, speaker->IsPlayer() ? CHAT_MSG_YELL : CHAT_MSG_MONSTER_YELL, LANG_UNIVERSAL,
        speaker, speaker->IsPlayer() ? speaker : nullptr, text);
    SendPacketToAll(&data);
    TC_LOG_DEBUG("bg.battleground", "BattlegroundBLT: {} yells: {}", speaker->GetName(), text);
}

void BattlegroundBLT::HeroYells(int32 hero, std::string text, uint32 delayMs /*= 0*/)
{
    SpokenLine line{ delayMs, hero, BLT_VAR_NONE, std::move(text) };
    if (delayMs)
        _lines.push_back(std::move(line));
    else
        Speak(line);
}

void BattlegroundBLT::FoeYells(uint8 var, std::string text, uint32 delayMs /*= 0*/)
{
    SpokenLine line{ delayMs, -1, var, std::move(text) };
    if (delayMs)
        _lines.push_back(std::move(line));
    else
        Speak(line);
}

void BattlegroundBLT::Speak(SpokenLine const& line)
{
    if (line.var == BLT_VAR_NONE)
        Yell(Heroes()->Speaker(line.hero), line.text);
    else if (Creature* foe = GetNamed(line.var))
        if (foe->IsAlive())
            Yell(foe, line.text);
}

void BattlegroundBLT::UpdateLines(uint32 diff)
{
    for (std::size_t i = 0; i < _lines.size();)
    {
        if (_lines[i].wait > diff)
        {
            _lines[i++].wait -= diff;
            continue;
        }
        SpokenLine const line = std::move(_lines[i]);
        _lines.erase(_lines.begin() + i);
        Speak(line);
    }
}

void BattlegroundBLT::DespawnAllCreatures()
{
    Map* map = FindBgMap();
    if (!map)
        return;

    for (ObjectGuid guid : _creatures)
        if (Creature* creature = map->GetCreature(guid))
            creature->DespawnOrUnsummon();
    _creatures.clear();
    _hunters.clear();
}

// Honor and gold: the arena win payout per checkpoint reached, over the
// checkpoint count, and half as much again for the win. Only the party is paid.
void BattlegroundBLT::ModifyEndOfMatchHonorRewards(uint32 winner, uint32 team, uint32& winnerHonor, uint32& loserHonor) const
{
    uint32 reward = 0;
    if (team == _humanTeam)
    {
        float const arenaMultiplier = sWorld->getFloatConfig(CONFIG_CENTURION_BG_ARENA_REWARD_MULTIPLIER);
        uint32 const arenaWinHonor = uint32((sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_WINNER)
            + sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_FLAG_CAP) * 3) * arenaMultiplier);
        double const share = double(_checkpointsReached) / kCheckpointCount + (winner == _humanTeam ? 0.5 : 0.0);
        reward = uint32(std::lround(double(arenaWinHonor) * share));
    }
    winnerHonor = reward;
    loserHonor = reward;
}

void BattlegroundBLT::ModifyEndOfMatchMoneyRewards(uint32 winner, uint32 team, uint32& winnerMoney, uint32& loserMoney) const
{
    uint32 reward = 0;
    if (team == _humanTeam)
    {
        float const arenaMultiplier = sWorld->getFloatConfig(CONFIG_CENTURION_BG_ARENA_REWARD_MULTIPLIER);
        double const arenaWinMoney = double(sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_MONEY_WINNER)) * double(arenaMultiplier);
        double const share = double(_checkpointsReached) / kCheckpointCount + (winner == _humanTeam ? 0.5 : 0.0);
        reward = uint32(std::lround(arenaWinMoney * share));
    }
    winnerMoney = reward;
    loserMoney = reward;
}

void BattlegroundBLT::EndBattleground(uint32 winner)
{
    _events.Reset();
    Heroes()->OnEnd();
    Foes()->OnEnd();
    UpdateScoreWorldStates();
    DespawnAllCreatures();
    Fog()->OnEnd();
    // The board of the last moment: without it the fallen boss keeps his bar at the last tenth it was sent.
    SendBoard();
    Battleground::EndBattleground(winner);
}

// --- looking in from outside (.balin) -----------------------------------------

std::vector<std::string> BattlegroundBLT::Describe(Player const* player) const
{
    static constexpr char const* kPhases[] = { "siege", "moria", "balrog", "outside", "raid", "ugluk" };
    std::vector<std::string> lines;
    lines.push_back(Trinity::StringFormat("status {}, {} (siege stage {}), party {} at level {}, checkpoint {}, {} side paths, {} foes awake, {} hunting",
        uint32(GetStatus()), kPhases[uint32(_phase)], _siegeStage, _partySize, _partyLevel, _checkpoint, _sidePaths, CountFoesAwake(), _hunters.size()));

    std::string open;
    for (std::size_t i = 0; i < _barrierOpen.size(); ++i)
        if (_barrierOpen[i])
            open += " " + std::to_string(i);
    lines.push_back(Trinity::StringFormat("open barriers:{}; {}", open, Fog()->Describe()));

    lines.push_back(Trinity::StringFormat("{}: {}/{} health, at {:.1f} {:.1f} {:.1f}, {}, {}", player->GetName(), player->GetHealth(), player->GetMaxHealth(),
        player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(), player->IsAlive() ? "alive" : "dead", Heroes()->BoardRow(player->GetGUID())));

    lines.push_back(Heroes()->Describe());

    Map* map = FindBgMap();
    std::vector<std::pair<float, Creature*>> near;
    uint32 alive = 0, hidden = 0;
    if (map)
        for (ObjectGuid guid : _creatures)
            if (Creature* creature = map->GetCreature(guid))
                if (creature->IsAlive())
                {
                    ++alive;
                    hidden += Foes()->HiddenByFog(guid);
                    near.emplace_back(player->GetDistance(creature), creature);
                }
    std::sort(near.begin(), near.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    lines.push_back(Trinity::StringFormat("{} creatures alive, {} hidden by the fog; nearest:", alive, hidden));
    for (std::size_t i = 0; i < near.size() && i < 8; ++i)
    {
        Creature* creature = near[i].second;
        bool const hides = Foes()->HiddenByFog(creature->GetGUID());
        lines.push_back(Trinity::StringFormat("  {} ({}) {:.0f} yd, {}/{} health, {:.0f} {:.0f} {:.0f}{}{}{}", creature->GetName(), creature->GetEntry(), near[i].first,
            creature->GetHealth(), creature->GetMaxHealth(), creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(),
            hides ? ", hidden" : "", player->CanSeeOrDetect(creature) ? "" : ", not visible", creature->GetVictim() ? ", fighting" : ""));
    }
    for (std::size_t var = 0; var < _namedGuids.size(); ++var)
        if (Creature* named = GetNamed(uint8(var)))
            lines.push_back(Trinity::StringFormat("  named {}: {} {}, {}/{} health, {:.0f} {:.0f}{}", var, named->GetName(), named->IsAlive() ? "alive" : "dead",
                named->GetHealth(), named->GetMaxHealth(), named->GetPositionX(), named->GetPositionY(), _namedDead[var] ? ", done" : ""));
    return lines;
}

void BattlegroundBLT::Hurry(uint32 seconds)
{
    UpdateLines(seconds * IN_MILLISECONDS);
    if (GetStatus() == STATUS_WAIT_JOIN)
        SetStartDelayTime(std::max<int32>(0, GetStartDelayTime() - int32(seconds * IN_MILLISECONDS)));
    else
        _events.Update(seconds * IN_MILLISECONDS);
}

bool BattlegroundBLT::OpenGate(uint8 barrier)
{
    if (barrier >= BLT_BARRIER_COUNT || _barrierOpen[barrier])
        return false;
    OpenBarrier(barrier);
    return true;
}

uint32 BattlegroundBLT::KillNear(Player* player, float yards)
{
    Map* map = FindBgMap();
    uint32 killed = 0;
    if (map)
        for (ObjectGuid guid : GuidVector(_creatures))
            if (Creature* creature = map->GetCreature(guid))
                if (creature->IsAlive() && creature->IsWithinDist(player, yards) && creature->IsHostileTo(player))
                {
                    creature->SetImmuneToAll(false);
                    Unit::DealDamage(player, creature, creature->GetHealth(), nullptr, DIRECT_DAMAGE, SPELL_SCHOOL_MASK_NORMAL, nullptr, false);
                    ++killed;
                }
    return killed;
}
