/*
 * The RTS layer of the Tanaris battleground (type 104, map 1620).
 *
 * Each side has a Core; destroying the enemy's wins the match. Five oil wells
 * across the zone pay their owner supplies. Every player is a commander with
 * their own supplies: they summon a Goblin Workshop (spell 90216), hire
 * playerbots at it - melee, ranged or healers - and order them to follow, hold
 * or attack an objective. A side with no human on it is run by the computer,
 * through the same build, hire and order calls.
 *
 * On when Centurion.TanarisWar.Enable is 1; otherwise the battleground is the
 * plain deathmatch it was.
 *
 * A soldier is a playerbot: a copy of one of the realm's bot characters, seated
 * at the workshop's gate, playing its own class. The bots live in the scripts
 * library, so a finished hire waits in Recruits() until PlayerbotTanarisWarDriver
 * seats one. The war says only where a soldier goes and what it fights
 * (Battleground::GetBotOrders); how it fights is the bot's own business.
 * Long marches follow a flow field over the terrain, a leg at a time, because
 * the two Cores are far beyond what one navmesh path can span.
 */

#ifndef __BATTLEGROUNDTRTWAR_H
#define __BATTLEGROUNDTRTWAR_H

#include "Battleground.h"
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
    TRT_WAR_ENTRY_CANNON        = 900122
};

enum TanarisWarSpells
{
    TRT_WAR_SPELL_WORKSHOP = 90216, // Summon Goblin Workshop
    TRT_WAR_SPELL_HIRE = 95520,     // on the workshop's own bar: melee, 95521 ranged, 95522 healer
    TRT_WAR_SPELL_SHOT     = 94144  // "Turret Shot", Fireball's missile
};

// What a soldier is hired as. The bot that comes has talents to match.
enum TanarisWarKind : uint8
{
    TRT_WAR_MELEE = 0,
    TRT_WAR_RANGED,
    TRT_WAR_HEALER,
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

// A soldier paid for and trained, waiting for its bot.
struct TanarisWarRecruit
{
    uint32 Id = 0;
    uint8 Kind = 0;
    TeamId Team = TEAM_ALLIANCE;
    uint8 Commander = 0;
    Position Where;
    uint32 WaitedMs = 0;
};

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
    // From the bar of the workshop the player sits in.
    void Hire(BattlegroundTRT& bg, Player* player, Creature const* workshop, uint8 kind);

    // The bots' side of it (PlayerbotTanarisWarDriver), all on the world thread.
    std::vector<TanarisWarRecruit> const& Recruits() const { return _recruits; }
    void RecruitArrived(uint32 id, Player* bot);
    // A bot that came some other way, seated from a private game's roster: it
    // joins its side's army, and comes back when it falls, as a player does.
    void Enlist(Player* bot, uint8 kind);
    bool IsSoldier(ObjectGuid guid) const;
    // Hired soldiers that have lain dead long enough to be taken off the field.
    std::vector<ObjectGuid> TakeFallen();
    uint8 Level() const { return _level; }

    // What a soldier does this moment; false for a bot that is not one.
    bool GetOrders(Player* bot, BattlegroundBotOrders& orders) const;

    // Whether a side can see that spot (TanarisWarScouting.cpp).
    bool Sees(TeamId team, Position const& pos) const;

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
        std::string LastBuildings;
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
        bool Hired = true;          // gone for good when it falls
        StandingOrder Orders;
        Position Anchor;            // where Hold keeps it
        Position Post;              // where it is sent this moment
        bool OnLeg = false;         // Post is a leg of a march
        ObjectGuid Target;
        Position LastPos;
        uint32 DeadMs = 0;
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
    char const* BadGround(BattlegroundMap* map, Position const& pos, float radius, float maxRise) const;
    float WorkshopSink(BattlegroundMap* map, Position const& pos) const;
    char const* CannotBuildWorkshop(BattlegroundMap* map, uint8 commander, Position const& pos) const;
    char const* CannotBuildCannon(BattlegroundMap* map, uint8 commander, Position const& pos) const;
    bool PayAndBuild(BattlegroundTRT& bg, uint8 commander, BuildingType type, Position const& pos);
    // At that workshop; without one, at the side's workshop with the least to do (the computer, which has no body).
    char const* Train(uint8 commander, uint8 kind, Building* at = nullptr);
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
    void StandDown();

    Unit* PickTarget(BattlegroundTRT& bg, Unit* source, TeamId team, float range, std::vector<Player*> const& enemies) const;
    void March(WarUnit& unit, Player* bot, uint8 objective) const;
    void Muster(Player* bot, uint8 kind, uint8 commander, bool hired);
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
    uint8 _armySize = 20;
    uint32 _nextRecruit = 1;
    uint32 _secondTimer = 0;
    uint32 _thinkTimer = 0;
    uint32 _computerTimer = 0;
    std::array<uint8, 2> _corePct = { { 100, 100 } };
    std::array<uint32, 2> _baseAlarmMs = { { 0, 0 } };
    std::vector<Commander> _commanders;
    std::vector<Building> _buildings;
    std::vector<WarUnit> _units;
    std::vector<TanarisWarRecruit> _recruits;
    std::vector<ObjectGuid> _fallen;
    std::array<Well, TRT_WAR_WELLS> _wells;
    std::shared_ptr<FlowFields const> _fields;
};

#endif
