/*
 * The RTS layer of the Tanaris battleground (type 104, map 1620).
 *
 * Each side has a Core; destroying the enemy's wins the match. Five oil wells
 * across the zone pay their owner supplies. With the tech tree there are gold
 * mines instead, a side may build more Cores beside them, its peons carry the
 * gold home, and it loses with its last Core (TanarisWarGold.cpp). Every player is a commander with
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
#include <unordered_map>
#include <vector>

class BattlegroundMap;
class BattlegroundTRT;
class Creature;
class Player;
class Unit;

enum TanarisWarCreatures
{
    TRT_WAR_ENTRY_CORE_ALLIANCE = 900120,
    TRT_WAR_ENTRY_CORE_HORDE    = 900121
};

enum TanarisWarSpells
{
    TRT_WAR_SPELL_SHOT     = 94144  // "Turret Shot", Fireball's missile
};

// Everything about each is its row in BUILDINGS (TanarisWarTech.h).
enum TanarisWarBuilding : uint8
{
    BUILDING_CORE = 0,
    BUILDING_WORKSHOP,
    BUILDING_CANNON,
    BUILDING_BARRACKS,
    BUILDING_LODGE,
    BUILDING_SANCTUM,
    BUILDING_TEMPLE,
    BUILDING_FORGE,
    BUILDING_SIEGE,             // the Goblin Workshop of the tech tree
    BUILDING_TYPES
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
    TRT_WAR_ORDER_HOLD = 0,     // never leaves its spot, fights what comes in reach
    TRT_WAR_ORDER_FOLLOW,       // stays with its commander
    TRT_WAR_ORDER_ATTACK,       // attack-move: marches there, fights what it meets
    TRT_WAR_ORDER_MOVE,         // goes there without fighting, then stops
    TRT_WAR_ORDER_TARGET,       // hunts one enemy down, then stops
    TRT_WAR_ORDER_STOP,         // guards where it stands, and comes back to it
    TRT_WAR_ORDER_PATROL        // attack-moves to and fro
};

// What an attack order names: the two Cores, then the wells. With the tech tree
// a gold mine is at each of them, by the same numbers.
constexpr uint8 TRT_WAR_WELLS = 5;
constexpr uint8 TRT_WAR_OBJECTIVES = 2 + TRT_WAR_WELLS;
constexpr uint8 TRT_WAR_NO_MINE = 0xFF;
// The neutral camps come after those: soldiers find the way to them the same way.
constexpr uint8 TRT_WAR_CAMPS = 7;
constexpr uint8 TRT_WAR_PLACES = TRT_WAR_OBJECTIVES + TRT_WAR_CAMPS;

// How the computer opens, with the tech tree: PLANS (TanarisWarPlans.h).
enum TanarisWarPlan : uint8
{
    TRT_WAR_PLAN_RUSH = 0,
    TRT_WAR_PLAN_TIMING,
    TRT_WAR_PLAN_TURTLE,
    TRT_WAR_PLANS
};

// What a commander, the hero of the side, can learn (TanarisWarHero.cpp). The
// spells are 95550 and on in this order: tools/tanaris/redesign/field.
enum TanarisWarPower : uint8
{
    TRT_WAR_POWER_CRY = 0,      // Battle Cry
    TRT_WAR_POWER_BANNER,       // War Banner
    TRT_WAR_POWER_BOMBARD,      // Bombardment
    TRT_WAR_POWER_RECALL,       // Recall: comes by itself with the last level
    TRT_WAR_POWERS
};

enum TanarisWarHeroSpells : uint32
{
    TRT_WAR_SPELL_POWER = 95550,        // + TanarisWarPower
    TRT_WAR_SPELL_SHELL = 95554,        // one shell of a bombardment
    TRT_WAR_SPELL_HERO = 95555          // on the hero, a stack a level
};

// A soldier paid for and trained, waiting for its bot.
struct TanarisWarRecruit
{
    uint32 Id = 0;
    uint8 Soldier = 0;          // its row in SOLDIERS
    uint8 Kind = 0;
    uint8 Class = 0;            // 0: any with the right talents
    TeamId Team = TEAM_ALLIANCE;
    uint8 Commander = 0;
    Position Where;
    uint32 WaitedMs = 0;
};

namespace TanarisWarData { struct Step; }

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
    // Yards a second on any mount while the war runs, 0 when it does not.
    float MountSpeed() const { return _mountSpeed; }

    // The building a spell places (BUILDING_TYPES: none), and the solid object
    // that stands in a building's creature (0: none).
    static TanarisWarBuilding BuildingOf(uint32 spellId);
    static uint32 ShellOf(uint32 creatureEntry);
    // From the bar of the building the player sits in: the soldier that button is.
    void Hire(BattlegroundTRT& bg, Player* player, Creature const* building, uint32 spellId);
    // Why the player cannot build that there, or nothing when they can.
    std::string CannotBuild(BattlegroundTRT& bg, Player* player, TanarisWarBuilding type, Position const& pos) const;
    void Build(BattlegroundTRT& bg, Player* player, TanarisWarBuilding type, Position const& pos);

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

    // The hero's side of it (TanarisWarHero.cpp): what the powers' spells ask and do.
    // The rank a player has of one, 0 when it is not theirs to use.
    uint8 PowerRank(ObjectGuid guid, TanarisWarPower power) const;
    void PlantWarBanner(Player* hero);
    void Bombard(Player* hero, Position const& where);
    void RecallHome(BattlegroundTRT& bg, Player* hero);
    void FighterFell(BattlegroundTRT& bg, Player* victim);
    bool IsBuilding(ObjectGuid guid) const;
    // How long until the war puts that fallen fighter back on its feet.
    uint32 MsUntilBack(Player const* player) const;
    Position BesideCore(BattlegroundTRT& bg, TeamId team, Position const& from) const;
    // Neutral camps (TanarisWarCamps.cpp).
    void CampCreatureFell(Creature* creature, Player* killer);

    // What a soldier does this moment; false for a bot that is not one.
    bool GetOrders(Player* bot, BattlegroundBotOrders& orders) const;

    // How much more an attacker's buff makes its damage to that target: 1 for none.
    static float CounterDamage(Unit const* attacker, Unit const* target);

    // Whether a side can see that spot (TanarisWarScouting.cpp).
    bool Sees(TeamId team, Position const& pos) const;

    // The console's requests: the header of CENTURION_TanarisWar.lua lists them.
    void HandleRequest(BattlegroundTRT& bg, Player* player, std::string_view request);

    // For the .rts commands.
    std::vector<std::string> Describe(BattlegroundTRT& bg) const;
    bool GrantSupplies(Player* player, float amount);
    // This match has the tech tree, whatever the realm is set to. Before Setup.
    void ForceTechTree() { _techTree = true; }
    // What is being built, trained and researched is finished at the next look.
    void Hurry(BattlegroundMap* map);
    // For tests: what stands at that mine falls, its camp first and then a Core there.
    std::string Clear(BattlegroundMap* map, Player* player, uint8 mine);
    // A soldier (its row in SOLDIERS) wherever it can be trained; why not, or nothing.
    std::string TrainFor(Player* player, uint8 soldier);
    // Soldiers of a kind for nothing, at once, for the player or for whoever
    // commands the other side.
    void Reinforce(Player* player, bool enemy, uint8 kind, uint8 count, Position const& where);
    bool GrantExperience(Player* player, bool enemy, uint32 amount);
    // The computer's opening on the player's side or the other.
    void SetPlan(Player* player, bool enemy, TanarisWarPlan plan);
    // Nobody commands: the computer runs both sides and the players look on.
    void SetWatched(bool watched) { _watched = watched; }
    bool IsWatched() const { return _watched; }

    struct FlowFields;
    struct Ways;

private:
    using BuildingType = TanarisWarBuilding;

    struct StandingOrder
    {
        TanarisWarOrder Order = TRT_WAR_ORDER_HOLD;
        uint8 Objective = 0;
    };

    // Soldiers the computer has sent out together. They march at the pace of
    // the slowest, fight together, and go home together when they are losing.
    enum BuildingsHit : uint8       // which buildings a soldier turns on by itself
    {
        HITS_ALL = 0,
        HITS_NONE,
        HITS_CORE                   // Cores, and the cannons beside them
    };

    enum GroupTask : uint8
    {
        TASK_ATTACK = 0,            // whatever stands at its objective, or to see what does
        TASK_DEFEND,                // while there is an alarm
        TASK_RAID,                  // the enemy's peons, and gone again
        TASK_SETTLE                 // stands at a free mine until its side's Core goes up
    };

    struct Group
    {
        uint8 Id = 0;
        GroupTask Task = TASK_ATTACK;
        uint8 Objective = 0;        // among SITES
        uint8 Most = 0;             // takes no more than these along; 0: all
        uint8 Sent = 0;             // how many set out
        bool Retreating = false;
        bool Assault = false;       // after the enemy's Cores, from one to the next
        uint32 WaitMs = 0;          // how long the front has waited for the rear
        float Rear = 0.0f;          // the way the last of them has still to go
        uint32 OnTheWayMs = 0;
    };

    // What one soldier has been told. The place is its own spot in the formation.
    struct UnitOrder
    {
        TanarisWarOrder Order = TRT_WAR_ORDER_STOP;
        Position Place;             // Stop, Hold: where it stands
        Position Back;              // Patrol: the other end
        uint16 Cell = 0;            // the flow field to follow, by its goal
        uint8 Objective = 0xFF;     // Attack: the objective this is, if it is one
        ObjectGuid Target;
    };

    // Whoever leads: a commander, or the warrior the computer has picked.
    struct Hero
    {
        ObjectGuid Guid;            // the computer's; a commander is the hero
        uint8 Level = 1;
        uint32 Experience = 0;      // since the last level
        std::array<uint8, TRT_WAR_POWERS> Ranks = { };
        bool Recalls = false;       // the computer's hero is to go home now
    };

    // A shell bombardment on its way down.
    struct Strike
    {
        ObjectGuid Hero;
        Position Where;
        uint8 Rank = 1;
        uint8 Shells = 0;           // still to come
        uint32 Ms = 0;              // until the next
    };

    struct Camp
    {
        std::vector<ObjectGuid> Creatures;
        TeamId LastBlow = TEAM_NEUTRAL;
        bool Cleared = false;
        std::array<bool, 2> KnownCleared = { { false, false } };    // what each side has seen
    };

    struct Commander
    {
        TanarisWar::Hero Hero;
        ObjectGuid Guid;            // empty: the computer
        TeamId Team = TEAM_ALLIANCE;
        float Supplies = 0.0f;      // with the tech tree the players know it as gold
        bool Present = false;
        bool Greeted = false;
        uint32 AwayMs = 0;
        std::array<StandingOrder, TRT_WAR_KINDS> Orders;
        std::vector<Group> Groups;  // the computer's
        uint8 NextGroup = 1;
        TanarisWarPlan Plan = TRT_WAR_PLAN_TIMING;
        bool Struck = false;        // has set out for the enemy's Cores once
        uint8 NewCore = TRT_WAR_NO_MINE;    // the mine it wants next
        uint32 RaidMs = 0;          // until it spares a few for another raid
        std::string Saves;          // what for, for `.rts state`
        std::string LastState;
        std::string LastBuildings;
        std::string LastTech;
        std::string LastWork;
        std::string LastEnemyBuildings;
        std::string LastMines;
        std::string LastHero;
        std::string LastCamps;
        std::array<std::string, 5> LastSoldiers;
        std::string LastCores;
        std::vector<std::pair<uint32, Position>> Rallies;   // by building (its spawn's counter)
        uint32 Commands = 0;        // this second
    };

    struct TrainJob
    {
        uint8 Soldier = 0;
        uint8 Commander = 0;
        uint32 Ms = 0;
    };

    struct Building
    {
        ObjectGuid Guid;
        BuildingType Type = BUILDING_CORE;
        TeamId Team = TEAM_ALLIANCE;
        uint8 Commander = 0;
        Position Pos;
        uint32 LeftMs = 0;          // until it stands; till then it does nothing
        std::vector<TrainJob> Queue;
        uint8 AddOn = 0;            // AddOn, TanarisWarTech.h
        uint32 FitMs = 0;           // until it is there
        uint8 Tech = 0xFF;          // what is being researched in it, a row in TECHS
        uint8 TechCommander = 0;
        uint32 TechMs = 0;
        uint32 ShotMs = 0;
        uint32 LastHealth = 0;
        uint32 CoreAlarmMs = 0;     // attacks at other Cores still need their own warnings
        uint32 HotMs = 0;           // was hit, and counts as under attack this much longer
    };

    // Gold, with the tech tree (TanarisWarGold.cpp). One at each objective.
    struct Mine
    {
        Position Pos;
        float Gold = 0.0f;          // left in it
        ObjectGuid Object;
    };

    // What a side knows of a mine: what it last saw there.
    struct MineSeen
    {
        TeamId Owner = TEAM_NEUTRAL;
        float Gold = 0.0f;
        uint32 Ms = 0;              // since then
    };

    // Works between a mine and the Core beside it. A plain creature: it does not
    // fight, and is no part of the army.
    struct Peon
    {
        ObjectGuid Guid;
        uint16 Id = 0;              // what the consoles call it
        TeamId Team = TEAM_ALLIANCE;
        uint8 Mine = TRT_WAR_NO_MINE;   // where it works; none: it stands about
        uint8 Lane = 0;             // its own way between the two, 0 to PEONS_A_MINE - 1
        uint32 WorkMs = 0;          // at the rock
        uint32 DigMs = 0;           // of that, standing still and turned to it
        float Load = 0.0f;          // on its way home with this
        Position LastPos;
        Position Goal;
        bool Sent = false;          // on its way to Goal
        uint32 StillMs = 0;
        uint32 LastHealth = 0;
    };

    struct WarUnit
    {
        ObjectGuid Guid;
        uint16 Id = 0;              // what the consoles call it
        uint8 Kind = 0;
        TeamId Team = TEAM_ALLIANCE;
        uint8 Commander = 0;
        uint8 Slot = 0;             // its place behind the commander and in a column
        bool Hired = true;          // gone for good when it falls
        uint8 Soldier = 0;          // its row in SOLDIERS
        UnitOrder Current;
        std::vector<UnitOrder> Queue;
        bool Hurry = false;         // walks, whatever happens around it
        bool Ride = false;          // far to go: worth a mount
        uint32 IdleMs = 0;          // stands still near its goal
        Position Post;              // where it is sent this moment
        bool OnLeg = false;         // Post is a leg of a march
        bool Waits = false;         // for the rest of its group
        BuildingsHit Hits = HITS_ALL;
        uint8 Group = 0;            // of its commander's Groups, 0 for none
        ObjectGuid Target;
        Position LastPos;
        uint32 DeadMs = 0;
        uint32 StillMs = 0;
    };

    // How a side's marches have gone, for `.rts state`.
    struct MarchLog
    {
        float RideYards = 0.0f;
        float WalkYards = 0.0f;
        uint32 RideMs = 0;
        uint32 WalkMs = 0;
        uint32 StoodMs = 0;         // on a leg, and not a yard further
        uint32 LostMs = 0;          // where the flow field has no way: a cliff, or outside it
    };

    struct Well
    {
        TeamId Owner = TEAM_NEUTRAL;
        TeamId Taking = TEAM_NEUTRAL;
        uint32 TakingMs = 0;
        ObjectGuid Banner;
        ObjectGuid Aura;
    };

    // The Cores of a side that stand, or also those going up, the oldest first.
    // The pointers are good until something is built or lost.
    std::vector<Building const*> Cores(TeamId team, bool goingUp = false) const;
    uint8 CoresLeft(TeamId team) const { return uint8(Cores(team).size()); }    // none: it has lost
    Building const* NearestCore(TeamId team, Position const& to, bool goingUp = false) const;
    // By mine, 0 to TRT_WAR_OBJECTIVES - 1; only with the tech tree. A mine belongs
    // to whoever has the Core beside it, standing or going up.
    Building const* CoreAt(uint8 mine) const;
    TeamId MineOwner(uint8 mine) const;
    // Its place among SITES, and so its flow field: the Core of the start, or the camp that guards it.
    static uint8 MinePlace(uint8 mine);
    bool IsGuarded(uint8 mine) const;           // that camp still stands
    uint8 MineAt(Position const& pos) const;    // the one a Core there would use, or TRT_WAR_NO_MINE
    uint8 PeonsAt(TeamId team, uint8 mine, bool inTraining = false) const;
    // Where the commander can put a Core at that mine now; false: nowhere, or not yet.
    bool PlaceForCore(BattlegroundMap* map, uint8 commander, uint8 mine, Position& place) const;

    void SetUpMines(BattlegroundTRT& bg);
    void UpdateMines(BattlegroundTRT& bg, uint32 diff);
    bool SpawnPeon(BattlegroundMap* map, TeamId team, uint8 mine, Position const& where);
    void OutfitPeon(Creature* creature, TeamId team) const;
    void Work(BattlegroundMap* map, Peon& peon, Creature* creature, uint32 diff);
    bool Walk(Peon& peon, Creature* creature, Position const& to, uint32 diff) const;
    // The Forge's work and the counters, as buffs on whoever they are for.
    void Equip(BattlegroundTRT& bg) const;
    char const* NoWorkAt(Building const& core) const;
    uint8 FreeLane(TeamId team, uint8 mine) const;
    void Earn(TeamId team, float gold);
    // What is left of a commander's gold, in percent, when their army has been paid.
    uint8 Upkeep(uint8 commander) const;
    void SendMines(Player* player, Commander& c) const;
    char const* Money() const { return _techTree ? "gold" : "supplies"; }
    // To that side alone.
    void Tell(BattlegroundTRT& bg, TeamId team, std::string const& text) const;

    Creature* SpawnBuilding(BattlegroundTRT& bg, BuildingType type, TeamId team, uint8 commander, Position const& pos, bool finished = false);
    void Outfit(Creature* creature, BuildingType type, TeamId team) const;
    uint32 FullHealth(Creature const* creature, BuildingType type, TeamId team) const;
    void PlantBanner(BattlegroundMap* map, uint8 well);
    char const* BadGround(BattlegroundMap* map, Position const& pos, float radius, float maxRise) const;
    float Sink(BattlegroundMap* map, BuildingType type, Position const& pos) const;
    // In the rules being played, whether or not the side may build it yet.
    bool IsOffered(BuildingType type) const;
    uint32 TrainsAt(BuildingType type) const;
    uint8 Tier(TeamId team) const;
    std::string CannotBuild(BattlegroundMap* map, uint8 commander, BuildingType type, Position const& pos) const;
    bool PayAndBuild(BattlegroundTRT& bg, uint8 commander, BuildingType type, Position const& pos);
    // `at`: the building's number, or 0 for the one with the least to do. Why not, or nothing.
    std::string Train(uint8 commander, uint8 soldier, uint32 at = 0);
    std::string Research(uint8 commander, uint8 tech);
    std::string Fit(uint8 commander, uint32 at, uint8 addOn);
    bool TrainsElite(BuildingType type) const;
    void UpdateResearch(BattlegroundTRT& bg, Building& building, uint32 diff);
    void HireOut(BattlegroundMap* map, Building const& building, TrainJob const& job);
    void SendTables(Player* player, TeamId team) const;
    void SendBase(Player* player, Commander& c) const;
    // Orders. A squad's standing order, for whoever joins it later too:
    void GiveOrder(uint8 commander, uint8 kindMask, TanarisWarOrder order, uint8 objective);
    // or one for these soldiers. Its Place is where the player clicked: each gets
    // its own spot around it. Queued: once they have done what they are doing.
    void Command(uint8 commander, std::vector<uint16> const& soldiers, UnitOrder order, bool queued);
    char const* HandleCommand(uint8 commander, std::vector<std::string_view> const& parts);
    char const* HandleRally(uint8 commander, std::vector<std::string_view> const& parts);
    char const* HandleWork(BattlegroundMap* map, uint8 commander, std::vector<std::string_view> const& parts);
    bool GroundAt(float x, float y, Position& place, uint16& cell) const;
    std::vector<Position> Formation(std::vector<WarUnit const*> const& units, UnitOrder const& order) const;
    Position ClearOfBuildings(Position place) const;
    void Obey(WarUnit& unit, StandingOrder const& standing) const;
    static void Begin(WarUnit& unit, UnitOrder const& order);
    static void NextOrder(WarUnit& unit);
    static bool IsThere(WarUnit& unit, Player* bot, uint32 diff);

    int32 CommanderOf(ObjectGuid guid) const;
    std::vector<Player*> Fighters(BattlegroundTRT& bg, TeamId team) const;
    uint8 CountUnits(TeamId team) const;
    uint8 CountUnits(uint8 commander, uint8 kind, bool queued) const;
    // Standing, or also those still going up.
    uint8 CountBuildings(TeamId team, BuildingType type, bool goingUp = true) const;
    uint8 UnitCap(uint8 commander) const;
    uint8 PresentCommanders(TeamId team) const;
    float SuppliesPerSecond(uint8 commander) const;

    void UpdateCommanders(BattlegroundTRT& bg, uint32 diff);
    void UpdateWells(BattlegroundTRT& bg, uint32 diff);
    void UpdateBuildings(BattlegroundTRT& bg, uint32 diff);
    void UpdateUnits(BattlegroundTRT& bg, uint32 diff);
    void UpdateComputer(BattlegroundTRT& bg, uint8 commander);
    void FollowPlan(BattlegroundTRT& bg, uint8 commander);
    enum class Taken : uint8 { GoOn, Saves, Bought };
    Taken TakeStep(BattlegroundTRT& bg, uint8 commander, TanarisWarData::Step const& step);
    Taken TrainArmy(uint8 commander);
    uint8 PickMine(uint8 commander) const;
    bool PlaceAround(BattlegroundMap* map, uint8 commander, BuildingType type, Position const& centre, std::vector<float> const& yards, Position& place) const;
    void UpdateGroups(BattlegroundTRT& bg, uint8 commander, uint32 diff);
    void KeepPace(uint8 commander, uint32 diff);
    void UpdateSight(BattlegroundTRT& bg);
    Unit* GroupTarget(WarUnit const& unit, Player* bot) const;
    void Send(uint8 commander, std::vector<WarUnit*> const& soldiers, uint8 objective, Position const& place);
    // Something of that side's is being hit there.
    void Alarm(TeamId team, Position const& at, bool core);
    uint8 Home(TeamId team) const;              // among SITES: where its oldest Core stands
    static uint8 MineOfPlace(uint8 place);      // the other way round than MinePlace
    uint8 PickCore(uint8 commander) const;      // the mine whose Core is the next to go for, or where to look for one
    Position TaskPlace(uint8 commander, Group const& group) const;
    bool IsDone(BattlegroundMap* map, uint8 commander, Group const& group, Position const& middle) const;
    void SendHome(uint8 commander, Group& group);
    BuildingsHit HitsOf(Group const& group) const;
    void SetsOut(uint8 commander, Group const& group);
    float Strength(BattlegroundTRT& bg, TeamId team, TeamId seenBy, Position const& around, float radius) const;
    // What so many soldiers are worth sending for: fills in the group's task, objective and size.
    bool PickTask(BattlegroundTRT& bg, uint8 commander, uint32 soldiers, bool withHero, Group& group) const;

    // Heroes.
    Player* HeroOf(uint8 commander) const;
    static uint8 Points(Hero const& hero);
    void GainExperience(BattlegroundTRT& bg, TeamId team, Position const& where, uint32 amount);
    void GiveExperience(uint8 commander, uint32 amount);
    char const* Learn(uint8 commander, uint8 power);
    void GivePowers(Player* player, Hero const& hero) const;
    void UpdateHeroes(BattlegroundTRT& bg, uint32 diff);
    void UseComputerPowers(BattlegroundTRT& bg, uint8 commander, Player* hero);
    void UpdateStrikes(BattlegroundTRT& bg, uint32 diff);
    void RaiseFallen(BattlegroundTRT& bg, uint32 diff);

    // Camps.
    void SendHero(Player* player, uint8 commander);
    static void Teach(Player* player, uint32 spell);
    static void Forget(Player* player, uint32 spell);
    void SpawnCamps(BattlegroundTRT& bg);
    void OutfitCamps(BattlegroundMap* map) const;
    void UpdateCamps(BattlegroundTRT& bg);
    float CampStrength(BattlegroundMap* map, uint8 camp) const;
    bool WantsCamp(Commander const& commander, uint8 camp, uint32 soldiers, bool withHero) const;
    Unit* PickCampTarget(BattlegroundMap* map, WarUnit const& unit, Player* bot, float range) const;
    Position RallyPoint(TeamId team) const;
    Position DoorSpot(BattlegroundMap* map, Building const& building, float ahead) const;
    float WayTo(uint8 objective, Position const& from) const;
    void SendStates(BattlegroundTRT& bg);
    void StandDown();

    Unit* PickTarget(BattlegroundTRT& bg, Unit* source, TeamId team, float range, std::vector<Player*> const& enemies, BuildingsHit hits = HITS_ALL) const;
    void March(WarUnit& unit, Player* bot) const;
    void SendSoldiers(BattlegroundTRT& bg);
    static char LetterOf(BuildingType type);
    void UpdateMountSpeed(BattlegroundTRT& bg);
    static float LegLength(Player const* bot);
    static float NextLegAt(Player const* bot);
    void NoteMarch(WarUnit& unit, Player const* bot, uint32 diff);
    void Muster(Player* bot, uint8 kind, uint8 commander, bool hired);
    void Shoot(Creature* source, Unit* target, float damagePerLevel) const;

    void Greet(Player* player, TeamId team) const;
    static void Dismiss(Player* player);
    static void SendLine(Player* player, std::string const& line);
    // With a place, only to those whose side sees it.
    void Announce(BattlegroundTRT& bg, TeamId team, std::string const& text, Position const* where = nullptr) const;

    bool _active = false;
    bool _over = false;
    bool _watched = false;
    bool _techTree = false;     // Centurion.TanarisWar.TechTree
    std::array<uint32, 2> _techs = { { 0, 0 } };    // a bit a row of TECHS
    uint8 _level = 60;
    uint8 _nextSlot = 0;
    uint16 _nextId = 0;
    uint16 _nextPeonId = 0;
    bool _ordersFresh = false;          // somebody waits to be sent off
    uint8 _armySize = 20;
    float _mountSpeed = 0.0f;
    std::array<MarchLog, 2> _marches;
    uint32 _nextRecruit = 1;
    uint32 _secondTimer = 0;
    uint32 _thinkTimer = 0;
    uint32 _computerTimer = 0;
    std::array<uint8, 2> _corePct = { { 100, 100 } };
    std::array<uint32, 2> _baseAlarmMs = { { 0, 0 } };
    std::array<Position, 2> _alarmAt;
    uint32 _warMs = 0;                          // since the start
    std::vector<Commander> _commanders;
    std::vector<Building> _buildings;
    std::vector<WarUnit> _units;
    std::vector<TanarisWarRecruit> _recruits;
    std::vector<ObjectGuid> _fallen;
    std::array<Well, TRT_WAR_WELLS> _wells;     // with the tech tree only Owner, which is the mine's
    std::array<Mine, TRT_WAR_OBJECTIVES> _mines;
    std::array<std::array<MineSeen, TRT_WAR_OBJECTIVES>, 2> _mineSeen;
    std::vector<Peon> _peons;
    std::array<std::array<float, 6>, 2> _earned = { };     // the last half minute, five seconds each
    uint32 _earnedTimer = 0;
    std::array<uint32, 2> _peonAlarmMs = { { 0, 0 } };
    std::array<Camp, TRT_WAR_CAMPS> _camps;
    std::vector<Strike> _strikes;
    std::unordered_map<ObjectGuid, uint32> _deadFor;    // everyone who comes back, in ms
    // What each side sees now, by the flow field's cells, and whose wells it
    // believes them to be (what it last saw).
    std::array<std::vector<uint8>, 2> _sight;
    std::array<std::array<TeamId, TRT_WAR_WELLS>, 2> _knownOwner = { { { { TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL } },
        { { TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL, TEAM_NEUTRAL } } } };
    std::shared_ptr<FlowFields const> _fields;
    std::shared_ptr<Ways> _ways;
};

#endif
