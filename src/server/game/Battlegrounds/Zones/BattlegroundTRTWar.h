/*
 * The RTS layer of the Tanaris battleground (type 104, map 1620).
 *
 * Each side has a Core; destroying the enemy's wins the match. Five oil wells
 * across the zone pay their owner supplies. Every player is a commander with
 * their own supplies: they summon a Goblin Workshop (spell 90216), train
 * bruisers, shredders and demolishers at it, and order them to follow, hold or
 * attack an objective. A side with no human on it is run by the computer,
 * through the same build, train and order calls.
 *
 * On when Centurion.TanarisWar.Enable is 1; otherwise the battleground is the
 * plain deathmatch it was.
 *
 * The battleground, not the creatures, does the thinking: units run the puppet
 * AI npc_rts_unit (rts_building.cpp), which attacks what SetGUID names.
 * Long marches follow a flow field over the terrain, a leg at a time, because
 * the two Cores are far beyond what one navmesh path can span.
 */

#ifndef __BATTLEGROUNDTRTWAR_H
#define __BATTLEGROUNDTRTWAR_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"
#include "SharedDefines.h"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class BattlegroundMap;
class BattlegroundTRT;
class Creature;
class Player;
class Unit;

enum TanarisWarCreatures
{
    TRT_WAR_ENTRY_WORKSHOP      = 900116,
    TRT_WAR_ENTRY_CORE_ALLIANCE = 900120,
    TRT_WAR_ENTRY_CORE_HORDE    = 900121,
    TRT_WAR_ENTRY_CANNON        = 900122,
    TRT_WAR_ENTRY_BRUISER       = 900123,
    TRT_WAR_ENTRY_SHREDDER      = 900124,
    TRT_WAR_ENTRY_DEMOLISHER    = 900125
};

enum TanarisWarSpells
{
    TRT_WAR_SPELL_WORKSHOP = 90216, // Summon Goblin Workshop
    TRT_WAR_SPELL_SHOT     = 94144  // "Turret Shot", Fireball's missile
};

enum TanarisWarKind : uint8
{
    TRT_WAR_BRUISER = 0,
    TRT_WAR_SHREDDER,
    TRT_WAR_DEMOLISHER,
    TRT_WAR_KINDS
};

enum TanarisWarOrder : uint8
{
    TRT_WAR_ORDER_HOLD = 0,
    TRT_WAR_ORDER_FOLLOW,
    TRT_WAR_ORDER_ATTACK
};

// What an attack order names: the two Cores, then the wells.
constexpr uint8 TRT_WAR_WELLS = 5;
constexpr uint8 TRT_WAR_OBJECTIVES = 2 + TRT_WAR_WELLS;

class TC_GAME_API TanarisWar
{
public:
    static bool IsEnabled();

    void Reset();
    bool Setup(BattlegroundTRT& bg);
    void Update(BattlegroundTRT& bg, uint32 diff);
    void PlayerLeft(BattlegroundTRT& bg, Player* player, ObjectGuid guid);

    bool IsActive() const { return _active; }
    uint8 CoreHealthPct(TeamId team) const { return _corePct[team]; }

    // Why the player cannot build a workshop there, or nullptr when they can.
    char const* CannotBuildWorkshop(BattlegroundTRT& bg, Player* player, Position const& pos) const;
    void BuildWorkshop(BattlegroundTRT& bg, Player* player, Position const& pos);

    // "TRAIN:<kind>", "ORDER:<kind mask>:<H|F|A>:<objective>", "CANNON", "SYNC"
    void HandleRequest(BattlegroundTRT& bg, Player* player, std::string_view request);

    // For the .rts commands.
    std::vector<std::string> Describe(BattlegroundTRT& bg) const;
    bool GrantSupplies(Player* player, float amount);
    // Nobody commands: the computer runs both sides and the players look on.
    void SetWatched(bool watched) { _watched = watched; }
    bool IsWatched() const { return _watched; }

    struct FlowFields;

private:
    enum BuildingType : uint8 { BUILDING_CORE, BUILDING_WORKSHOP, BUILDING_CANNON };

    struct StandingOrder
    {
        TanarisWarOrder Order = TRT_WAR_ORDER_HOLD;
        uint8 Objective = 0;
    };

    struct Commander
    {
        ObjectGuid Guid;            // empty: the computer
        TeamId Team = TEAM_ALLIANCE;
        float Supplies = 0.0f;
        bool Present = false;
        bool Greeted = false;
        uint32 AwayMs = 0;
        std::array<StandingOrder, TRT_WAR_KINDS> Orders;
        std::string LastState;
    };

    struct TrainJob
    {
        uint8 Kind = 0;
        uint8 Commander = 0;
    };

    struct Building
    {
        ObjectGuid Guid;
        BuildingType Type = BUILDING_CORE;
        TeamId Team = TEAM_ALLIANCE;
        uint8 Commander = 0;
        Position Pos;
        std::vector<TrainJob> Queue;
        uint32 TrainMs = 0;
        uint32 ShotMs = 0;
        uint32 LastHealth = 0;
    };

    struct WarUnit
    {
        ObjectGuid Guid;
        uint8 Kind = 0;
        TeamId Team = TEAM_ALLIANCE;
        uint8 Commander = 0;
        uint8 Slot = 0;             // its place in the formation
        StandingOrder Orders;
        Position Anchor;            // where Hold keeps it
        Position Leg;
        bool OnLeg = false;
        bool Following = false;
        bool Reordered = false;     // whatever it was doing ends first
        ObjectGuid Target;
        uint32 ShotMs = 0;
        Position LastPos;
        uint32 StuckMs = 0;
    };

    struct Well
    {
        TeamId Owner = TEAM_NEUTRAL;
        TeamId Taking = TEAM_NEUTRAL;
        uint32 TakingMs = 0;
        ObjectGuid Banner;
        ObjectGuid Aura;
    };

    Creature* Core(BattlegroundMap* map, TeamId team) const;
    Creature* SpawnBuilding(BattlegroundTRT& bg, BuildingType type, TeamId team, uint8 commander, Position const& pos);
    void Outfit(Creature* creature, TeamId team) const;
    void PlantBanner(BattlegroundMap* map, uint8 well);
    char const* BadGround(BattlegroundMap* map, Position const& pos, float radius, float maxStep) const;
    char const* CannotBuildWorkshop(BattlegroundMap* map, uint8 commander, Position const& pos) const;
    char const* CannotBuildCannon(BattlegroundMap* map, uint8 commander, Position const& pos) const;
    bool PayAndBuild(BattlegroundTRT& bg, uint8 commander, BuildingType type, Position const& pos);
    char const* Train(uint8 commander, uint8 kind);
    void GiveOrder(uint8 commander, uint8 kindMask, TanarisWarOrder order, uint8 objective);

    int32 CommanderOf(ObjectGuid guid) const;
    std::vector<Player*> Fighters(BattlegroundTRT& bg, TeamId team) const;
    uint8 CountUnits(TeamId team) const;
    uint8 CountUnits(uint8 commander, uint8 kind, bool queued) const;
    uint8 CountBuildings(TeamId team, BuildingType type) const;
    uint8 UnitCap(uint8 commander) const;
    uint8 PresentCommanders(TeamId team) const;
    float SuppliesPerSecond(uint8 commander) const;

    void UpdateCommanders(BattlegroundTRT& bg, uint32 diff);
    void UpdateWells(BattlegroundTRT& bg, uint32 diff);
    void UpdateBuildings(BattlegroundTRT& bg, uint32 diff);
    void UpdateUnits(BattlegroundTRT& bg, uint32 diff);
    void UpdateComputer(BattlegroundTRT& bg, uint8 commander);
    void SendStates(BattlegroundTRT& bg);
    void StandDown(BattlegroundMap* map);

    Unit* PickTarget(BattlegroundTRT& bg, Creature* source, TeamId team, float range, bool structuresFirst,
        std::vector<Player*> const& enemies) const;
    void March(WarUnit& unit, Creature* creature, uint8 objective);
    void MoveTo(WarUnit& unit, Creature* creature, Position const& pos);
    void Halt(WarUnit& unit, Creature* creature) const;
    void Shoot(Creature* source, Unit* target, float damagePerLevel) const;

    static void Greet(Player* player, TeamId team);
    static void Dismiss(Player* player);
    static void SendLine(Player* player, std::string const& line);
    void Announce(BattlegroundTRT& bg, TeamId team, std::string const& text) const;

    bool _active = false;
    bool _over = false;
    bool _watched = false;
    uint8 _level = 60;
    uint8 _nextSlot = 0;
    uint32 _secondTimer = 0;
    uint32 _thinkTimer = 0;
    uint32 _computerTimer = 0;
    std::array<uint8, 2> _corePct = { { 100, 100 } };
    std::array<uint32, 2> _baseAlarmMs = { { 0, 0 } };
    std::vector<Commander> _commanders;
    std::vector<Building> _buildings;
    std::vector<WarUnit> _units;
    std::array<Well, TRT_WAR_WELLS> _wells;
    std::shared_ptr<FlowFields const> _fields;
};

#endif
