/*
 * Balin's Tomb
 * Custom TrinityCore 3.3.5 battleground type 109 on map 1691 (BalinsTomb), the
 * Warcraft III map "Balin's Tomb 2.8" (Thalassicus) rebuilt with its own
 * classic models (wow/import/balin). One party (1-10, every member on the
 * Alliance side whatever their faction) plays the WC3 map's run, in its order:
 *
 *  1. The siege. The party starts in Balin's tomb; drums, then staged waves of
 *     goblins and orcs pour in from three corridors, the chamber gate is shut
 *     and then broken in, and at last the Cave Troll breaks the far gate.
 *     Killing the troll is checkpoint 1 and opens the gate into Moria.
 *  2. Moria. Every region of the halls holds its WC3 garrison. Gates open as
 *     their trigger does: the Banished Spirit of Angmar and Shuluk open locked
 *     gates, the party breaks the breakable gates, doors and rocks (a creature
 *     twin wearing the gate model plus an invisible collision object, the
 *     Rift's structure pattern), and two levers open their doors. Arashgul,
 *     who stands up once after his first death, opens the way to the bridge.
 *  3. The Balrog, at the Bridge of Khazad-dum (WC3's "fight together" branch):
 *     its death opens the gates out of Moria.
 *  4. Outside: crossing into the dale springs the ambush; raiders come from
 *     every side until a timer runs out, then Ugluk's army is released and
 *     Ugluk himself calls reinforcements at 75, 50 and 25 percent. His death
 *     wins the run.
 *
 * The layout (rects, units, gates, blockers, the pathing regions) is generated
 * from the WC3 map into BattlegroundBLTData.h (gen_blt_data.py). A region's
 * garrison only spawns when a barrier touching it opens: a WoW creature walks
 * through closed gate objects, so a garrison standing behind a shut gate would
 * chase the party through it.
 *
 * Death: the dead stand back up at the last checkpoint reached after a short
 * wait (arena death rules otherwise: no spirit guide, no corpse run). The run
 * is lost when the whole party is down at the same moment.
 */

#ifndef __BATTLEGROUNDBLT_H
#define __BATTLEGROUNDBLT_H

#include "Common.h"
#include "Battleground.h"
#include "BattlegroundScore.h"
#include "EventMap.h"
#include "Position.h"
#include "BattlegroundBLTFoes.h"
#include "BattlegroundBLTFog.h"
#include "BattlegroundBLTHero.h"
#include <memory>

#include <map>
#include <set>
#include <vector>

class Creature;
class TempSummon;

enum BG_BLT_WorldStates
{
    // StateVariable of the WorldStateUI rows: 1 shows them.
    BG_BLT_WORLDSTATE_SHOW              = 9700,
    BG_BLT_WORLDSTATE_PLAYERS_ALIVE     = 9701,
    BG_BLT_WORLDSTATE_PLAYERS_TOTAL     = 9702,
    BG_BLT_WORLDSTATE_CHECKPOINTS       = 9703,
    BG_BLT_WORLDSTATE_CHECKPOINTS_TOTAL = 9704,
    BG_BLT_WORLDSTATE_FOES_AWAKE        = 9705
};

enum BG_BLT_Constants
{
    // WorldSafeLocs.dbc: Balin's tomb, where the party arrives and picks its heroes.
    BG_BLT_SAFELOC_START       = 52712,
    BG_BLT_SAFELOC_ENEMY       = 52713,
    BG_BLT_STATE_CHECK_TIME    = 500,
    // The dead stand back up at the last checkpoint after this long.
    BG_BLT_REVIVE_DELAY        = 30 * IN_MILLISECONDS,
    BG_BLT_CORPSE_DESPAWN      = 30 * IN_MILLISECONDS,
    // How often hunting creatures (waves, raids) look for the party again.
    BG_BLT_HUNT_REFRESH        = 5 * IN_MILLISECONDS,
    // Team death meter (WC3 B8, Normal): each unsaved hero death adds this much.
    BG_BLT_DEATH_METER         = 180 * IN_MILLISECONDS,
    // Extra tries per player (WC3 aW); a party of one has none.
    BG_BLT_RETRIES             = 5,
    // The addon's scoreboard (the WC3 multiboard) is refreshed this often.
    BG_BLT_BOARD_REFRESH       = 3 * IN_MILLISECONDS
};

// --- Generated data shapes (BattlegroundBLTData.h) ---------------------------

// A WC3 rect as a WoW box, with the ground height at its centre.
struct BltRect
{
    char const* name;
    float minX, minY, maxX, maxY;
    float z;
};

// Region `zone` spawns its garrison when `barrier` opens.
struct BltBarrierZone
{
    uint8 barrier;
    uint16 zone;
};

enum BltUnitFlags : uint8
{
    BLT_UNIT_EAST      = 0x01, // Ugluk's army (WC3 group bk): released when the boss timer runs out
    BLT_UNIT_K4        = 0x02, // behind gates kL/km (group K[4]): freed when they fall
    BLT_UNIT_L3        = 0x04, // hidden in dz (group L[3]) until Angmar dies
    BLT_UNIT_GUARD_H   = 0x08, // Arashgul's guards (group h): charge when he first falls
    BLT_UNIT_DEFERRED  = 0x10, // a boss the engine places at its own event
    BLT_UNIT_AMBUSH    = 0x20, // waiting in eu: springs the outdoor ambush
    BLT_UNIT_BURROWED  = 0x40  // Burrowed Cave Beasts (groups J[1], J[2])
};

struct BltUnit
{
    uint32 entry;
    float x, y, z, o;
    uint16 zone;
    uint8 var;
    uint8 flags;
};

enum BltObjectKind : uint8
{
    BLT_OBJ_GATE      = 0, // a game object that stands until its barrier opens
    BLT_OBJ_BREAKABLE = 1, // creature twin + collision shell: the party breaks it
    BLT_OBJ_LEVER     = 2, // clicked (lockless flag stand): opens its barrier
    BLT_OBJ_DECOR     = 3  // permanent: closed side gates, cages, floor switches
};

struct BltObject
{
    uint8 kind;
    uint8 barrier;          // BLT_BARRIER_COUNT: none
    uint32 goEntry;         // the visible object (gates, levers, decor, rubble, blocker shells)
    uint32 creatureEntry;   // breakable: the twin creature
    uint32 shellEntry;      // breakable: its invisible collision object
    float x, y, z, o;
    char const* var;        // the WC3 variable ("kL"), empty when unnamed
};

struct BltObjectDrop;    // BattlegroundBLTData.h

struct BattlegroundBLTScore final : public BattlegroundScore
{
    explicit BattlegroundBLTScore(ObjectGuid playerGuid) : BattlegroundScore(playerGuid) { }

protected:
    void BuildObjectivesBlock(WorldPacket& data) final override;
};

class BattlegroundBLT : public Battleground
{
public:
    BattlegroundBLT();
    ~BattlegroundBLT() override = default;

    void AddPlayer(Player* player) override;
    void RemovePlayer(Player* player, ObjectGuid guid, uint32 team) override;
    void Reset() override;
    bool SetupBattleground() override;
    void PostUpdateImpl(uint32 diff) override;

    void StartingEventCloseDoors() override;
    void StartingEventOpenDoors() override;

    WorldSafeLocsEntry const* GetClosestGraveyard(Player* player) override;
    void HandleKillPlayer(Player* victim, Player* killer) override;
    void HandleKillUnit(Creature* creature, Player* killer) override;
    void HandlePlayerResurrect(Player* player) override;
    bool HandlePlayerUnderMap(Player* player) override;
    void EventPlayerClickedOnFlag(Player* player, GameObject* target) override;
    void FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet) override;
    void EndBattleground(uint32 winner) override;

    // The WC3 hero layer (BattlegroundBLTHero.h).
    BltHeroLayer* GetHeroLayer() const { return Heroes(); }
    // What the enemies do besides swinging (BattlegroundBLTFoes.h).
    BltFoes* GetFoes() const { return Foes(); }
    // What the party sees (BattlegroundBLTFog.h).
    BltFog* GetFog() const { return Fog(); }
    bool UsesArenaDeathRules() const override { return true; }
    bool AllowsCorpseReclaim() const override { return false; }
    // The enemy side is never players; an empty Horde must not end the run.
    bool AllowsPrematureFinish() const override { return false; }

    // Narration: a warning in the middle of the screen and a battleground line.
    void SendTextToAll(std::string const& text);
    // What somebody says is that somebody's /yell, bubble and all: the whole run
    // hears it. A hero's line comes from whoever plays that hero (BltHeroIndex; -1
    // any hero), a foe's from the named creature. delayMs waits a while first.
    void HeroYells(int32 hero, std::string text, uint32 delayMs = 0);
    void FoeYells(uint8 var, std::string text, uint32 delayMs = 0);
    void Yell(Unit* speaker, std::string const& text);

    // Looking into a run and hurrying it along (.balin, balin_heroes.cpp).
    std::vector<std::string> Describe(Player const* player) const;
    void Hurry(uint32 seconds);
    bool OpenGate(uint8 barrier);
    uint32 KillNear(Player* player, float yards);

    void ModifyEndOfMatchHonorRewards(uint32 winner, uint32 team, uint32& winnerHonor, uint32& loserHonor) const override;
    void ModifyEndOfMatchMoneyRewards(uint32 winner, uint32 team, uint32& winnerMoney, uint32& loserMoney) const override;

private:
    friend class BltFoes;
    friend class BltFog;

    enum class Phase : uint8
    {
        Siege,      // waves until the Cave Troll dies
        Moria,      // the halls
        Balrog,     // the Balrog is up
        Outside,    // past the Balrog: the dale
        Raid,       // ambushed: raids until the boss timer runs out
        Ugluk       // the army is released
    };

    struct ObjectState
    {
        ObjectGuid go;       // visible object
        ObjectGuid twin;     // breakable: the creature
        ObjectGuid shell;    // breakable: the collision object
        bool removed = false;
    };

    struct DeathRecord
    {
        uint32 elapsed = 0;
    };

    // Siege squads come in these kinds (WC3 roll results).
    enum SquadKind : uint8
    {
        SQUAD_GOBLIN,       // uC09
        SQUAD_SLASHER,      // uC11
        SQUAD_SLAYER,       // oC10
        SQUAD_REAVER,       // nC17
        SQUAD_SPEARTHROWER, // nC16
        SQUAD_RIPPER,       // n02C
        SQUAD_KIND_COUNT
    };

    // A spoken line that still has to be said.
    struct SpokenLine
    {
        uint32 wait;
        int32 hero;
        uint8 var;           // BLT_VAR_NONE: the hero's
        std::string text;
    };

    // setup and spawning
    void SpawnObjects();
    TempSummon* SpawnUnit(uint32 entry, float x, float y, float z, float o, bool boss);
    void SpawnZone(uint32 zone);
    void SpawnUnitsWith(uint8 flag);
    TempSummon* SpawnNamed(uint8 var, float x, float y, float z, float o);
    Position RandomPointIn(uint16 rect) const;
    bool InRect(uint16 rect, WorldObject const* obj) const;
    void Hunt(Creature* creature);
    void SpawnHunters(uint32 entry, uint16 rect, uint32 count);

    // barriers
    void OpenBarrier(uint8 barrier, bool spawnZones = true);
    void CloseBarrier(uint8 barrier);
    bool IsBarrierOpen(uint8 barrier) const { return _barrierOpen[barrier]; }
    void RemoveObject(uint32 index);
    void WreckObject(uint32 index);
    int32 FindObjectByVar(char const* var) const;

    // the run
    void StartOpening();
    void SpawnGateWave(uint32 from, uint32 to);
    void UpdateLines(uint32 diff);
    void Speak(SpokenLine const& line);
    void HandleEvent(uint32 eventId);
    void SpawnSquads(uint8 squads, std::vector<SquadKind> const& pool);
    void CheckNamedUnits();
    void CheckBreakables();
    void CheckRects();
    void CheckRevives(uint32 diff);
    void CheckRunState();
    void CheckUgluk();
    uint32 ActiveHeroes() const;          // WC3 ca: the players still in the run (not out of tries)
    void OnHeroDeath(Player* victim);     // Frodo, the death meter and the tries
    void SendBoard();
    static BltObjectDrop const* LootOf(uint32 objectIndex);   // a loot destructable's drop table and scale
    void RefreshHunters();
    void ReachCheckpoint(uint32 index);
    void OnNamedDeath(uint8 var, Creature* creature);
    void ClearSidePath(std::string const& text);
    void CheckPads();
    void StartBalrog();
    void StartOutside();
    void StartAmbush();
    void ReleaseArmy();
    void RaidWave();

    // party
    uint32 CountAliveHumans() const;
    uint32 CountFoesAwake() const;
    GuidVector GetHumanRoster() const;
    std::vector<Player*> GetLivingParty() const;
    Player* NearestLiving(WorldObject const* from) const;
    bool PartyInRect(uint16 rect, bool majority) const;
    Position GetCheckpoint() const;
    void RevivePlayer(Player* player);
    float HealthScale() const;
    uint32 SquadSize() const;
    uint32 HunterCap() const;
    void UpdateScoreWorldStates();
    void DespawnAllCreatures();
    Creature* GetNamed(uint8 var) const;

    uint32 const _humanTeam;
    Phase _phase;
    uint32 _partySize;
    uint8 _partyLevel;
    uint32 _stateCheckTimer;
    uint32 _huntTimer;
    EventMap _events;

    std::vector<bool> _barrierOpen;
    std::vector<bool> _zoneSpawned;
    std::vector<ObjectState> _objects;
    std::vector<ObjectGuid> _namedGuids;  // by BltUnitVar
    std::vector<bool> _namedDead;
    std::set<uint8> _spawnedFlagGroups;
    GuidVector _creatures;                // everything the run spawned
    GuidVector _hunters;                  // waves and raids: keep coming for the party

    uint32 _checkpoint;                   // index into the checkpoint list; 0 = the tomb
    uint32 _checkpointsReached;
    uint32 _sidePaths;
    std::set<uint32> _checkpointsSeen;
    std::map<ObjectGuid, DeathRecord> _dead;
    uint32 _deathMeter;                   // ms left on WC3 timer B7
    std::map<ObjectGuid, uint8> _triesUsed;
    std::set<ObjectGuid> _eliminated;     // out of tries: they watch
    uint32 _boardTimer;

    // the run's own state
    struct SiegeBatch
    {
        uint8 squads;
        uint8 pool;      // bit per SquadKind
        bool archers;    // a squad of spearthrowers with it
    };
    std::vector<SiegeBatch> _siegeQueue;
    uint8 _siegeStage;
    bool _opened;                         // the opening has begun: drums, the shut gate, the first wave behind it
    uint32 _gateSquad;                    // how strong that wave's squads are
    std::vector<SpokenLine> _lines;
    bool _outsideAnnounced;
    bool _arashgulRisen;
    bool _angmarAwake;
    bool _cdceRemovedForGood;
    bool _uglukGreeted;                   // he has been attacked: his health bar is up
    bool _captainsGreeted;                // one of his captains has
    bool _woodsWarned;
    uint8 _arashgulWait;                  // seconds the fires before the bridge have burned on
    uint32 _raidCount;
    // BattlegroundMgr copies the template BG for every instance, so the slot is
    // copyable: a copy starts empty and Heroes() builds that copy's own layer.
    template <class Layer>
    struct LayerSlot
    {
        LayerSlot() = default;
        LayerSlot(LayerSlot const&) { }
        LayerSlot& operator=(LayerSlot const&) { return *this; }
        std::unique_ptr<Layer> layer;
    };
    mutable LayerSlot<BltHeroLayer> _heroSlot;
    mutable LayerSlot<BltFoes> _foeSlot;
    mutable LayerSlot<BltFog> _fogSlot;
    BltHeroLayer* Heroes() const;
    BltFoes* Foes() const;
    BltFog* Fog() const;
};

#endif
