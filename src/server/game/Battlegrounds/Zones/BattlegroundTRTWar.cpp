#include "BattlegroundTRTWar.h"

#include "BattlegroundTRT.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "Random.h"
#include "SpellDefines.h"
#include "StringConvert.h"
#include "TemporarySummon.h"
#include "Util.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <queue>

namespace
{
    // The Rift's two sides' factions: each hostile to the other and to the other
    // side's players.
    constexpr uint32 FACTION_OF[2] = { 1732, 1735 };

    struct Site { float X, Y; char const* Name; };

    // Both Cores sit 80 yards from their side's start. The wells mirror each
    // other by marching distance rather than on the map: the near pair is
    // 633/645 yards from its own Core, the far pair 1052/1030, the middle one
    // 1438/1420 from each.
    constexpr Site SITES[TRT_WAR_OBJECTIVES] =
    {
        { -9315.0f, -3010.0f, "the Alliance Core" },
        { -7246.0f, -3761.0f, "the Horde Core" },
        { -9200.0f, -3560.0f, "the southern well" },
        { -8580.0f, -2940.0f, "the western well" },
        { -8420.0f, -3740.0f, "the central well" },
        { -8100.0f, -4020.0f, "the eastern well" },
        { -7420.0f, -3240.0f, "the northern well" }
    };

    struct UnitType
    {
        uint32 Entry;
        char const* Name;
        uint32 Cost;
        uint32 TrainMs;
        float Range;            // 0: melee
        uint32 ShotMs;
        float ShotPerLevel;     // damage a shot, times its level
        float Sight;
        bool StructuresFirst;
    };

    constexpr UnitType UNITS[TRT_WAR_KINDS] =
    {
        { TRT_WAR_ENTRY_BRUISER,    "Bruiser",     50,  8000,  0.0f,    0, 0.0f, 28.0f, false },
        { TRT_WAR_ENTRY_SHREDDER,   "Shredder",   120, 15000,  0.0f,    0, 0.0f, 28.0f, false },
        { TRT_WAR_ENTRY_DEMOLISHER, "Demolisher", 200, 25000, 38.0f, 4000, 6.0f, 50.0f, true  }
    };

    constexpr float START_SUPPLIES = 300.0f;
    constexpr uint32 WORKSHOP_COST = 200;
    constexpr uint32 CANNON_COST = 150;
    constexpr uint8 TEAM_UNIT_CAP = 40;
    constexpr uint8 TEAM_WORKSHOP_CAP = 4;
    constexpr uint8 TEAM_CANNON_CAP = 8;
    constexpr uint8 QUEUE_CAP = 5;

    constexpr float WORKSHOP_GATE = 42.0f;      // the gate, ahead of its centre
    constexpr float WORKSHOP_RADIUS = 20.0f;
    constexpr float WORKSHOP_CLEARANCE = 60.0f;
    constexpr float WORKSHOP_CORE_KEEPOUT = 150.0f;
    constexpr float CANNON_CLEARANCE = 10.0f;
    constexpr float CANNON_REACH = 120.0f;      // of a building or well its side holds

    constexpr float CANNON_RANGE = 45.0f;
    constexpr uint32 CANNON_SHOT_MS = 2000;
    constexpr float CANNON_SHOT_PER_LEVEL = 4.0f;

    constexpr float WELL_RADIUS = 25.0f;
    constexpr uint32 WELL_TAKE_MS = 10000;

    constexpr uint32 THINK_MS = 400;
    constexpr uint32 COMPUTER_MS = 3000;
    constexpr uint32 AWAY_MS = 60000;           // then the units change hands
    constexpr float CHASE_LEASH = 45.0f;
    constexpr float FOLLOW_LEASH = 45.0f;

    TeamId Enemy(TeamId team) { return team == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE; }
    uint32 TeamValueOf(TeamId team) { return team == TEAM_ALLIANCE ? ALLIANCE : HORDE; }

    bool IsVirtual(Player const* player)
    {
        return !player->GetSession() || player->GetSession()->IsVirtualSession();
    }

    float Dist2d(Position const& pos, float x, float y)
    {
        return std::hypot(pos.GetPositionX() - x, pos.GetPositionY() - y);
    }
}

// ------------------------------------------------------------- the flow field

// For every objective, which way to walk from every 20-yard cell of the field:
// a shortest-path tree over the terrain, slopes costing extra and cliffs
// impassable. The terrain never changes, so one copy serves every match.
struct TanarisWar::FlowFields
{
    static constexpr float CELL = 20.0f;
    static constexpr float MIN_X = -9500.0f;
    static constexpr float MIN_Y = -4500.0f;
    static constexpr int32 NX = 131;
    static constexpr int32 NY = 111;
    static constexpr uint16 NONE = 0xFFFF;
    static constexpr float MAX_SLOPE = 0.8f;

    std::vector<float> Height;
    std::array<std::vector<uint16>, TRT_WAR_OBJECTIVES> Next;
    std::array<std::vector<float>, TRT_WAR_OBJECTIVES> Cost;

    static uint16 CellAt(float x, float y)
    {
        int32 const i = std::clamp(int32(std::lround((x - MIN_X) / CELL)), 0, NX - 1);
        int32 const j = std::clamp(int32(std::lround((y - MIN_Y) / CELL)), 0, NY - 1);
        return uint16(i * NY + j);
    }

    static float CellX(uint16 cell) { return MIN_X + float(cell / NY) * CELL; }
    static float CellY(uint16 cell) { return MIN_Y + float(cell % NY) * CELL; }

    static std::shared_ptr<FlowFields const> Get(Map* map)
    {
        static std::mutex lock;
        static std::shared_ptr<FlowFields const> shared;
        std::lock_guard<std::mutex> guard(lock);
        if (!shared)
            shared = Build(map);
        return shared;
    }

    // The nearest cell with a way to the objective, for a unit knocked onto a
    // cliff or outside the field.
    uint16 Entry(uint8 objective, float x, float y) const
    {
        uint16 const at = CellAt(x, y);
        std::vector<float> const& cost = Cost[objective];
        if (std::isfinite(cost[at]))
            return at;
        int32 const ci = at / NY, cj = at % NY;
        uint16 best = NONE;
        int32 bestD = std::numeric_limits<int32>::max();
        for (int32 di = -6; di <= 6; ++di)
            for (int32 dj = -6; dj <= 6; ++dj)
            {
                int32 const i = ci + di, j = cj + dj;
                if (i < 0 || j < 0 || i >= NX || j >= NY || !std::isfinite(cost[i * NY + j]))
                    continue;
                if (int32 const d = di * di + dj * dj; d < bestD)
                {
                    bestD = d;
                    best = uint16(i * NY + j);
                }
            }
        return best;
    }

private:
    static std::shared_ptr<FlowFields const> Build(Map* map)
    {
        auto fields = std::make_shared<FlowFields>();
        fields->Height.resize(NX * NY);
        for (int32 cell = 0; cell < NX * NY; ++cell)
            fields->Height[cell] = map->GetGridHeight(CellX(uint16(cell)), CellY(uint16(cell)));

        for (uint8 objective = 0; objective < TRT_WAR_OBJECTIVES; ++objective)
        {
            std::vector<uint16>& next = fields->Next[objective];
            std::vector<float>& cost = fields->Cost[objective];
            next.assign(NX * NY, NONE);
            cost.assign(NX * NY, std::numeric_limits<float>::infinity());

            using Step = std::pair<float, uint16>;
            std::priority_queue<Step, std::vector<Step>, std::greater<Step>> open;
            uint16 const goal = CellAt(SITES[objective].X, SITES[objective].Y);
            cost[goal] = 0.0f;
            open.emplace(0.0f, goal);
            while (!open.empty())
            {
                Step const step = open.top();
                open.pop();
                uint16 const at = step.second;
                if (step.first > cost[at])
                    continue;
                int32 const ci = at / NY, cj = at % NY;
                for (int32 di = -1; di <= 1; ++di)
                    for (int32 dj = -1; dj <= 1; ++dj)
                    {
                        int32 const i = ci + di, j = cj + dj;
                        if ((!di && !dj) || i < 0 || j < 0 || i >= NX || j >= NY)
                            continue;
                        uint16 const to = uint16(i * NY + j);
                        if (fields->Height[to] <= INVALID_HEIGHT || fields->Height[at] <= INVALID_HEIGHT)
                            continue;
                        float const run = CELL * (di && dj ? float(M_SQRT2) : 1.0f);
                        float const slope = std::fabs(fields->Height[to] - fields->Height[at]) / run;
                        if (slope > MAX_SLOPE)
                            continue;
                        float const total = step.first + run * (1.0f + 3.0f * slope);
                        if (total >= cost[to])
                            continue;
                        cost[to] = total;
                        next[to] = at;
                        open.emplace(total, to);
                    }
            }
        }
        TC_LOG_INFO("bg.battleground", "TanarisWar: flow fields built, Core to Core costs {:.0f}.",
            fields->Cost[1][CellAt(SITES[0].X, SITES[0].Y)]);
        return fields;
    }
};

// ------------------------------------------------------------------- lifetime

bool TanarisWar::IsEnabled()
{
    return sConfigMgr->GetBoolDefault("Centurion.TanarisWar.Enable", false);
}

void TanarisWar::Reset()
{
    *this = TanarisWar();
}

// The Cores and the wells stand from the warmup on. The match's level is set
// when it starts, by who is in it.
bool TanarisWar::Setup(BattlegroundTRT& bg)
{
    BattlegroundMap* map = bg.GetBgMap();
    _fields = FlowFields::Get(map);

    _commanders.clear();
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        Commander computer;
        computer.Team = team;
        computer.Supplies = START_SUPPLIES;
        _commanders.push_back(computer);
    }

    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        Site const& site = SITES[team];
        Site const& other = SITES[Enemy(team)];
        Position pos(site.X, site.Y, map->GetGridHeight(site.X, site.Y));
        pos.SetOrientation(std::atan2(other.Y - site.Y, other.X - site.X));
        if (!SpawnBuilding(bg, BUILDING_CORE, team, uint8(team), pos))
        {
            TC_LOG_ERROR("bg.battleground", "TanarisWar: a Core (creature {}) could not be spawned; the match is a deathmatch.",
                team == TEAM_ALLIANCE ? TRT_WAR_ENTRY_CORE_ALLIANCE : TRT_WAR_ENTRY_CORE_HORDE);
            return false;
        }
    }

    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
        PlantBanner(map, well);

    _active = true;
    return true;
}

// `player` is null when they are already gone from the world.
void TanarisWar::PlayerLeft(BattlegroundTRT& bg, Player* player, ObjectGuid guid)
{
    if (!_active)
        return;
    if (player)
        Dismiss(player);
    if (int32 const index = CommanderOf(guid); index >= 0)
    {
        _commanders[index].Present = false;
        // A seat that is given up hands its army over at once. A disconnect comes
        // through here too, still on the battleground's list: it has its minute.
        if (!bg.IsPlayerInBattleground(guid))
            _commanders[index].AwayMs = AWAY_MS;
    }
}

void TanarisWar::Greet(Player* player, TeamId team)
{
    if (!player->HasSpell(TRT_WAR_SPELL_WORKSHOP))
    {
        player->AddTemporarySpell(TRT_WAR_SPELL_WORKSHOP);
        WorldPacket data(SMSG_LEARNED_SPELL, 6);
        data << uint32(TRT_WAR_SPELL_WORKSHOP);
        data << uint16(0);
        player->SendDirectMessage(&data);
    }

    std::string line = Trinity::StringFormat("ON:{}:{}:{}:{}", uint32(team), uint32(TRT_WAR_SPELL_WORKSHOP), WORKSHOP_COST, CANNON_COST);
    for (UnitType const& type : UNITS)
        line += Trinity::StringFormat(":{}", type.Cost);
    SendLine(player, line);
}

void TanarisWar::Dismiss(Player* player)
{
    if (IsVirtual(player))
        return;
    bool const had = player->HasSpell(TRT_WAR_SPELL_WORKSHOP);
    player->RemoveTemporarySpell(TRT_WAR_SPELL_WORKSHOP);
    if (had && !player->HasSpell(TRT_WAR_SPELL_WORKSHOP))
    {
        WorldPacket data(SMSG_REMOVED_SPELL, 4);
        data << uint32(TRT_WAR_SPELL_WORKSHOP);
        player->SendDirectMessage(&data);
    }
    SendLine(player, "OFF");
}

void TanarisWar::SendLine(Player* player, std::string const& line)
{
    if (IsVirtual(player))
        return;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
        "CCGAME\tRTS:" + line, 0, player->GetName(), player->GetName());
    player->SendDirectMessage(&data);
}

void TanarisWar::Announce(BattlegroundTRT& bg, TeamId team, std::string const& text) const
{
    ChatMsg const type = team == TEAM_ALLIANCE ? CHAT_MSG_BG_SYSTEM_ALLIANCE
        : team == TEAM_HORDE ? CHAT_MSG_BG_SYSTEM_HORDE : CHAT_MSG_BG_SYSTEM_NEUTRAL;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, type, LANG_UNIVERSAL, ObjectGuid::Empty, ObjectGuid::Empty, text, 0);
    for (auto const& entry : bg.GetPlayers())
        if (Player* player = ObjectAccessor::FindPlayer(entry.first))
            player->SendDirectMessage(&data);
}

// ------------------------------------------------------------------- spawning

Creature* TanarisWar::Core(BattlegroundMap* map, TeamId team) const
{
    for (Building const& building : _buildings)
        if (building.Type == BUILDING_CORE && building.Team == team)
            return map->GetCreature(building.Guid);
    return nullptr;
}

void TanarisWar::Outfit(Creature* creature, TeamId team) const
{
    creature->SetFaction(FACTION_OF[team]);
    if (creature->GetLevel() != _level)
        creature->SetLevel(_level);
    creature->UpdateLevelDependantStats();
    // Two sides' armies meet far from any player, and must march there.
    creature->setActive(true);
}

Creature* TanarisWar::SpawnBuilding(BattlegroundTRT& bg, BuildingType type, TeamId team, uint8 commander, Position const& pos)
{
    uint32 const entry = type == BUILDING_WORKSHOP ? TRT_WAR_ENTRY_WORKSHOP
        : type == BUILDING_CANNON ? TRT_WAR_ENTRY_CANNON
        : team == TEAM_ALLIANCE ? TRT_WAR_ENTRY_CORE_ALLIANCE : TRT_WAR_ENTRY_CORE_HORDE;

    BattlegroundMap* map = bg.GetBgMap();
    Creature* creature = nullptr;
    // A Core is the match's anchor and stays as it fell; anything else is
    // cleared away a few seconds after it is destroyed.
    if (type == BUILDING_CORE)
        creature = map->SummonCreature(entry, pos);
    else if (Creature* core = Core(map, team))
        creature = core->SummonCreature(entry, pos, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 6s);
    if (!creature)
        return nullptr;

    Outfit(creature, team);

    Building building;
    building.Guid = creature->GetGUID();
    building.Type = type;
    building.Team = team;
    building.Commander = commander;
    building.Pos = pos;
    building.LastHealth = creature->GetHealth();
    _buildings.push_back(building);
    return creature;
}

void TanarisWar::PlantBanner(BattlegroundMap* map, uint8 well)
{
    // Core() can be gone only when the match is over.
    Creature* planter = Core(map, TEAM_ALLIANCE);
    if (!planter)
        return;

    Well& w = _wells[well];
    for (ObjectGuid* guid : { &w.Banner, &w.Aura })
    {
        if (GameObject* old = map->GetGameObject(*guid))
            old->Delete();
        guid->Clear();
    }

    uint32 const banner = w.Owner == TEAM_ALLIANCE ? 180058 : w.Owner == TEAM_HORDE ? 180060 : 180087;
    uint32 const aura = w.Owner == TEAM_ALLIANCE ? 180100 : w.Owner == TEAM_HORDE ? 180101 : 180102;
    Site const& site = SITES[2 + well];
    Position const pos(site.X, site.Y, map->GetGridHeight(site.X, site.Y), 0.0f);
    QuaternionData const upright = QuaternionData::fromEulerAnglesZYX(0.0f, 0.0f, 0.0f);
    if (GameObject* go = planter->SummonGameObject(banner, pos, upright, 0s, GO_SUMMON_TIMED_DESPAWN))
    {
        go->SetFlag(GO_FLAG_NOT_SELECTABLE);
        go->setActive(true);
        w.Banner = go->GetGUID();
    }
    if (GameObject* go = planter->SummonGameObject(aura, pos, upright, 0s, GO_SUMMON_TIMED_DESPAWN))
    {
        go->setActive(true);
        w.Aura = go->GetGUID();
    }
}

// ----------------------------------------------------------- build, train, order

char const* TanarisWar::BadGround(BattlegroundMap* map, Position const& pos, float radius, float maxStep) const
{
    if (pos.GetPositionX() < FlowFields::MIN_X || pos.GetPositionX() > FlowFields::MIN_X + FlowFields::CELL * (FlowFields::NX - 1) ||
        pos.GetPositionY() < FlowFields::MIN_Y || pos.GetPositionY() > FlowFields::MIN_Y + FlowFields::CELL * (FlowFields::NY - 1))
        return "That is too far from the battle.";

    float const z = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY());
    if (z <= INVALID_HEIGHT || !std::isfinite(_fields->Cost[0][FlowFields::CellAt(pos.GetPositionX(), pos.GetPositionY())]))
        return "Nothing could reach a building there.";
    if (map->IsInWater(PHASEMASK_NORMAL, pos.GetPositionX(), pos.GetPositionY(), z))
        return "You can't build in the water.";
    for (uint8 i = 0; i < 8; ++i)
    {
        float const angle = float(i) * float(M_PI) / 4.0f;
        float const edge = map->GetGridHeight(pos.GetPositionX() + std::cos(angle) * radius, pos.GetPositionY() + std::sin(angle) * radius);
        if (std::fabs(edge - z) > maxStep)
            return "The ground there is too steep.";
    }
    return nullptr;
}

char const* TanarisWar::CannotBuildWorkshop(BattlegroundMap* map, uint8 commander, Position const& pos) const
{
    Commander const& c = _commanders[commander];
    if (c.Supplies < float(WORKSHOP_COST))
        return "Not enough supplies for a workshop.";
    if (CountBuildings(c.Team, BUILDING_WORKSHOP) >= TEAM_WORKSHOP_CAP)
        return "Your side already has as many workshops as it can run.";
    for (Building const& building : _buildings)
    {
        bool const enemyCore = building.Type == BUILDING_CORE && building.Team != c.Team;
        float const clearance = enemyCore ? WORKSHOP_CORE_KEEPOUT : building.Type == BUILDING_CANNON ? 35.0f : WORKSHOP_CLEARANCE;
        if (building.Pos.GetExactDist2d(pos) < clearance)
            return enemyCore ? "That is too close to the enemy Core." : "That is too close to another building.";
    }
    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
        if (Dist2d(pos, SITES[2 + well].X, SITES[2 + well].Y) < WORKSHOP_CLEARANCE)
            return "That is too close to an oil well.";
    return BadGround(map, pos, WORKSHOP_RADIUS, 7.0f);
}

char const* TanarisWar::CannotBuildCannon(BattlegroundMap* map, uint8 commander, Position const& pos) const
{
    Commander const& c = _commanders[commander];
    if (c.Supplies < float(CANNON_COST))
        return "Not enough supplies for a cannon.";
    if (CountBuildings(c.Team, BUILDING_CANNON) >= TEAM_CANNON_CAP)
        return "Your side already has as many cannons as it can man.";
    bool supported = false;
    for (Building const& building : _buildings)
    {
        float const distance = building.Pos.GetExactDist2d(pos);
        if (distance < (building.Type == BUILDING_WORKSHOP ? 30.0f : CANNON_CLEARANCE))
            return "That is too close to another building.";
        if (building.Team == c.Team && building.Type != BUILDING_CANNON && distance <= CANNON_REACH)
            supported = true;
    }
    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
        if (_wells[well].Owner == c.Team && Dist2d(pos, SITES[2 + well].X, SITES[2 + well].Y) <= CANNON_REACH)
            supported = true;
    if (!supported)
        return "Cannons must be near your Core, a workshop or a well you hold.";
    return BadGround(map, pos, 4.0f, 2.5f);
}

char const* TanarisWar::CannotBuildWorkshop(BattlegroundTRT& bg, Player* player, Position const& pos) const
{
    if (bg.GetStatus() != STATUS_IN_PROGRESS)
        return "The battle has not begun.";
    int32 const commander = CommanderOf(player->GetGUID());
    if (commander < 0)
        return "You are not commanding this battle.";
    return CannotBuildWorkshop(bg.GetBgMap(), uint8(commander), pos);
}

bool TanarisWar::PayAndBuild(BattlegroundTRT& bg, uint8 commander, BuildingType type, Position const& pos)
{
    BattlegroundMap* map = bg.GetBgMap();
    Position ground = pos;
    ground.m_positionZ = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY());
    TeamId const team = _commanders[commander].Team;
    Creature* creature = SpawnBuilding(bg, type, team, commander, ground);
    if (!creature)
        return false;
    _commanders[commander].Supplies -= float(type == BUILDING_WORKSHOP ? WORKSHOP_COST : CANNON_COST);
    TC_LOG_DEBUG("bg.battleground", "TanarisWar: commander {} ({}) built {} at {}.", commander,
        team == TEAM_ALLIANCE ? "Alliance" : "Horde", creature->GetName(), ground.ToString());
    return true;
}

// The workshop faces whoever called it in, as its placement preview shows.
void TanarisWar::BuildWorkshop(BattlegroundTRT& bg, Player* player, Position const& pos)
{
    if (char const* why = CannotBuildWorkshop(bg, player, pos))
    {
        player->GetSession()->SendNotification("%s", why);
        return;
    }
    Position placed = pos;
    placed.SetOrientation(pos.GetAbsoluteAngle(player));
    if (!PayAndBuild(bg, uint8(CommanderOf(player->GetGUID())), BUILDING_WORKSHOP, placed))
        player->GetSession()->SendNotification("The workshop could not be built.");
}

// At the side's workshop with the least to do.
char const* TanarisWar::Train(uint8 commander, uint8 kind)
{
    Commander& c = _commanders[commander];
    UnitType const& type = UNITS[kind];
    if (c.Supplies < float(type.Cost))
        return "Not enough supplies.";
    uint32 own = 0;
    for (uint8 k = 0; k < TRT_WAR_KINDS; ++k)
        own += CountUnits(commander, k, true);
    if (own >= UnitCap(commander))
        return "Your army is at full strength.";

    Building* best = nullptr;
    bool any = false;
    for (Building& building : _buildings)
    {
        if (building.Type != BUILDING_WORKSHOP || building.Team != c.Team)
            continue;
        any = true;
        if (building.Queue.size() < QUEUE_CAP && (!best || building.Queue.size() < best->Queue.size()))
            best = &building;
    }
    if (!best)
        return any ? "Every workshop is busy." : "You need a Goblin Workshop first.";

    c.Supplies -= float(type.Cost);
    TrainJob job;
    job.Kind = kind;
    job.Commander = commander;
    best->Queue.push_back(job);
    return nullptr;
}

void TanarisWar::GiveOrder(uint8 commander, uint8 kindMask, TanarisWarOrder order, uint8 objective)
{
    StandingOrder standing;
    standing.Order = order;
    standing.Objective = objective;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        if (kindMask & (1 << kind))
            _commanders[commander].Orders[kind] = standing;

    for (WarUnit& unit : _units)
    {
        if (unit.Commander != commander || !(kindMask & (1 << unit.Kind)))
            continue;
        if (unit.Orders.Order == order && unit.Orders.Objective == objective && order != TRT_WAR_ORDER_HOLD)
            continue;
        unit.Orders = standing;
        unit.Anchor = unit.LastPos;     // Hold: right where it stands
        unit.OnLeg = false;
        unit.Following = false;
        unit.Reordered = true;
        // Called away from a fight, a unit goes; PickTarget finds it a new one.
        unit.Target.Clear();
        unit.StuckMs = 0;
    }
}

void TanarisWar::HandleRequest(BattlegroundTRT& bg, Player* player, std::string_view request)
{
    if (!_active || _over)
        return;
    if (request == "SYNC")
    {
        if (int32 const index = CommanderOf(player->GetGUID()); index >= 0)
        {
            Greet(player, _commanders[index].Team);
            _commanders[index].LastState.clear();
        }
        return;
    }

    int32 const index = CommanderOf(player->GetGUID());
    if (index < 0)
        return;
    uint8 const commander = uint8(index);
    if (bg.GetStatus() != STATUS_IN_PROGRESS)
    {
        player->GetSession()->SendNotification("The battle has not begun.");
        return;
    }

    std::vector<std::string_view> const parts = Trinity::Tokenize(request, ':', true);
    char const* refused = nullptr;
    if (parts[0] == "TRAIN" && parts.size() == 2)
    {
        Optional<uint8> const kind = Trinity::StringTo<uint8>(parts[1]);
        if (!kind || *kind >= TRT_WAR_KINDS)
            return;
        refused = Train(commander, *kind);
    }
    else if (parts[0] == "ORDER" && parts.size() == 4 && parts[2].size() == 1)
    {
        Optional<uint8> const mask = Trinity::StringTo<uint8>(parts[1]);
        Optional<uint8> const target = Trinity::StringTo<uint8>(parts[3]);
        if (!mask || !*mask || *mask >= (1 << TRT_WAR_KINDS) || !target || *target >= TRT_WAR_OBJECTIVES)
            return;
        TanarisWarOrder order;
        switch (parts[2][0])
        {
            case 'H': order = TRT_WAR_ORDER_HOLD; break;
            case 'F': order = TRT_WAR_ORDER_FOLLOW; break;
            case 'A': order = TRT_WAR_ORDER_ATTACK; break;
            default: return;
        }
        GiveOrder(commander, *mask, order, *target);
    }
    else if (parts[0] == "CANNON" && parts.size() == 1)
    {
        if (!player->IsAlive() || player->FindMap() != bg.FindBgMap())
            return;
        Position pos = player->GetPosition();
        pos.m_positionX += std::cos(player->GetOrientation()) * 6.0f;
        pos.m_positionY += std::sin(player->GetOrientation()) * 6.0f;
        refused = CannotBuildCannon(bg.GetBgMap(), commander, pos);
        if (!refused && !PayAndBuild(bg, commander, BUILDING_CANNON, pos))
            refused = "The cannon could not be built.";
    }

    if (refused)
        player->GetSession()->SendNotification("%s", refused);
    _commanders[commander].LastState.clear();
}

// -------------------------------------------------------------------- counting

int32 TanarisWar::CommanderOf(ObjectGuid guid) const
{
    for (size_t i = 0; i < _commanders.size(); ++i)
        if (!guid.IsEmpty() && _commanders[i].Guid == guid)
            return int32(i);
    return -1;
}

// Everyone alive and fighting on a side, bots included.
std::vector<Player*> TanarisWar::Fighters(BattlegroundTRT& bg, TeamId team) const
{
    std::vector<Player*> fighters;
    for (auto const& entry : bg.GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(entry.first);
        if (player && player->IsAlive() && !player->IsGameMaster() && player->FindMap() == bg.FindBgMap() &&
            player->GetBGTeam() == TeamValueOf(team) && !bg.IsCustomGameSpectator(player))
            fighters.push_back(player);
    }
    return fighters;
}

uint8 TanarisWar::CountUnits(TeamId team) const
{
    return uint8(std::count_if(_units.begin(), _units.end(), [team](WarUnit const& unit) { return unit.Team == team; }));
}

uint8 TanarisWar::CountUnits(uint8 commander, uint8 kind, bool queued) const
{
    size_t count = std::count_if(_units.begin(), _units.end(), [commander, kind](WarUnit const& unit)
    {
        return unit.Commander == commander && unit.Kind == kind;
    });
    if (queued)
        for (Building const& building : _buildings)
            count += std::count_if(building.Queue.begin(), building.Queue.end(), [commander, kind](TrainJob const& job)
            {
                return job.Commander == commander && job.Kind == kind;
            });
    return uint8(count);
}

uint8 TanarisWar::CountBuildings(TeamId team, BuildingType type) const
{
    return uint8(std::count_if(_buildings.begin(), _buildings.end(), [team, type](Building const& building)
    {
        return building.Team == team && building.Type == type;
    }));
}

uint8 TanarisWar::PresentCommanders(TeamId team) const
{
    return uint8(std::count_if(_commanders.begin(), _commanders.end(), [team](Commander const& c)
    {
        return c.Team == team && c.Present;
    }));
}

uint8 TanarisWar::UnitCap(uint8 commander) const
{
    return uint8(TEAM_UNIT_CAP / std::max<uint8>(1, PresentCommanders(_commanders[commander].Team)));
}

// A side draws one supply a second and one more for each well it holds. More
// commanders in the match raise that for both sides alike, by the larger
// side's head count, and a side's commanders split its own draw - so a side a
// player short is not outspent.
float TanarisWar::SuppliesPerSecond(uint8 commander) const
{
    TeamId const team = _commanders[commander].Team;
    uint32 const wells = uint32(std::count_if(_wells.begin(), _wells.end(), [team](Well const& w) { return w.Owner == team; }));
    float const heads = float(std::max<uint8>(1, std::max(PresentCommanders(TEAM_ALLIANCE), PresentCommanders(TEAM_HORDE))));
    float const pool = float(1 + wells) * (1.0f + 0.5f * (heads - 1.0f));
    return pool / float(std::max<uint8>(1, PresentCommanders(team)));
}

// --------------------------------------------------------------------- updates

void TanarisWar::Update(BattlegroundTRT& bg, uint32 diff)
{
    if (!_active)
        return;
    BattlegroundMap* map = bg.FindBgMap();
    if (!map)
        return;

    if (_over || (bg.GetStatus() != STATUS_IN_PROGRESS && bg.GetStatus() != STATUS_WAIT_JOIN))
    {
        if (!_over)
        {
            _over = true;
            StandDown(map);
        }
        return;
    }

    bool second = false;
    _secondTimer += diff;
    if (_secondTimer >= 1000)
    {
        UpdateCommanders(bg, _secondTimer);
        _secondTimer = 0;
        second = true;
    }

    if (bg.GetStatus() == STATUS_IN_PROGRESS)
    {
        _thinkTimer += diff;
        if (_thinkTimer >= THINK_MS)
        {
            uint32 const elapsed = _thinkTimer;
            _thinkTimer = 0;
            UpdateBuildings(bg, elapsed);
            if (_over)
                return;
            UpdateWells(bg, elapsed);
            UpdateUnits(bg, elapsed);
        }

        _computerTimer += diff;
        if (_computerTimer >= COMPUTER_MS)
        {
            _computerTimer = 0;
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
                if (_commanders[team].Present)
                    UpdateComputer(bg, uint8(team));
        }
    }

    if (second)
        SendStates(bg);
}

void TanarisWar::UpdateCommanders(BattlegroundTRT& bg, uint32 diff)
{
    for (size_t i = 2; i < _commanders.size(); ++i)
        _commanders[i].Present = false;

    uint8 level = 0;
    for (auto const& entry : bg.GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(entry.first);
        if (!player || player->FindMap() != bg.FindBgMap() || bg.IsCustomGameSpectator(player))
            continue;
        level = std::max<uint8>(level, player->GetLevel());
        if (IsVirtual(player) || _watched)
            continue;

        TeamId const team = player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
        int32 index = CommanderOf(player->GetGUID());
        if (index < 0)
        {
            Commander c;
            c.Guid = player->GetGUID();
            c.Supplies = START_SUPPLIES;
            for (StandingOrder& order : c.Orders)
                order.Order = TRT_WAR_ORDER_FOLLOW;
            index = int32(_commanders.size());
            _commanders.push_back(c);
        }
        Commander& c = _commanders[index];
        c.Team = team;
        c.Present = true;
        c.AwayMs = 0;
        // Again after a reconnect: a temporary spell does not survive one.
        if (!c.Greeted || !player->HasSpell(TRT_WAR_SPELL_WORKSHOP))
        {
            Greet(player, team);
            c.Greeted = true;
            c.LastState.clear();
        }
    }

    // Until the start, everything standing takes the match's level.
    if (bg.GetStatus() == STATUS_WAIT_JOIN && level && level != _level)
    {
        _level = level;
        for (Building& building : _buildings)
            if (Creature* creature = bg.GetBgMap()->GetCreature(building.Guid))
            {
                Outfit(creature, building.Team);
                building.LastHealth = creature->GetHealth();
            }
    }

    // The computer runs a side only while nobody human does.
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        _commanders[team].Present = false;
        _commanders[team].Present = PresentCommanders(team) == 0;
    }

    // An army whose commander is gone goes to someone who is there.
    for (size_t i = 0; i < _commanders.size(); ++i)
    {
        Commander& c = _commanders[i];
        if (c.Present)
            continue;
        c.AwayMs += diff;
        if (i >= 2 && c.AwayMs < AWAY_MS)
            continue;
        uint8 heir = uint8(c.Team);
        for (size_t j = 2; j < _commanders.size(); ++j)
            if (_commanders[j].Present && _commanders[j].Team == c.Team)
            {
                heir = uint8(j);
                break;
            }
        if (heir == i)
            continue;
        for (WarUnit& unit : _units)
            if (unit.Commander == i)
            {
                unit.Commander = heir;
                unit.Orders = _commanders[heir].Orders[unit.Kind];
                unit.Anchor = unit.LastPos;
                unit.OnLeg = false;
                unit.Following = false;
                unit.Reordered = true;
            }
        for (Building& building : _buildings)
        {
            if (building.Commander == i)
                building.Commander = heir;
            for (TrainJob& job : building.Queue)
                if (job.Commander == i)
                    job.Commander = heir;
        }
    }

    if (bg.GetStatus() == STATUS_IN_PROGRESS)
        for (size_t i = 0; i < _commanders.size(); ++i)
            if (_commanders[i].Present)
                _commanders[i].Supplies += SuppliesPerSecond(uint8(i)) * float(diff) / 1000.0f;
}

void TanarisWar::UpdateWells(BattlegroundTRT& bg, uint32 diff)
{
    std::array<std::vector<Player*>, 2> const fighters = { { Fighters(bg, TEAM_ALLIANCE), Fighters(bg, TEAM_HORDE) } };
    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
    {
        Well& w = _wells[well];
        Site const& site = SITES[2 + well];
        std::array<bool, 2> here = { { false, false } };
        for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            here[team] = std::any_of(fighters[team].begin(), fighters[team].end(), [&site](Player* player)
            {
                return Dist2d(player->GetPosition(), site.X, site.Y) <= WELL_RADIUS;
            });
        for (WarUnit const& unit : _units)
            if (Dist2d(unit.LastPos, site.X, site.Y) <= WELL_RADIUS)
                here[unit.Team] = true;

        if (here[TEAM_ALLIANCE] == here[TEAM_HORDE])
        {
            // fought over: the taking waits; empty: it is forgotten
            if (!here[TEAM_ALLIANCE])
            {
                w.Taking = TEAM_NEUTRAL;
                w.TakingMs = 0;
            }
            continue;
        }
        TeamId const team = here[TEAM_ALLIANCE] ? TEAM_ALLIANCE : TEAM_HORDE;
        if (w.Owner == team)
        {
            w.Taking = TEAM_NEUTRAL;
            w.TakingMs = 0;
            continue;
        }
        if (w.Taking != team)
        {
            w.Taking = team;
            w.TakingMs = 0;
        }
        w.TakingMs += diff;
        if (w.TakingMs < WELL_TAKE_MS)
            continue;
        w.Owner = team;
        w.Taking = TEAM_NEUTRAL;
        w.TakingMs = 0;
        PlantBanner(bg.GetBgMap(), well);
        Announce(bg, team, Trinity::StringFormat("The {} has taken {}!", team == TEAM_ALLIANCE ? "Alliance" : "Horde", site.Name));
    }
}

void TanarisWar::UpdateBuildings(BattlegroundTRT& bg, uint32 diff)
{
    BattlegroundMap* map = bg.GetBgMap();
    for (uint32& alarm : _baseAlarmMs)
        alarm = alarm > diff ? alarm - diff : 0;

    std::vector<Player*> const enemiesOf[2] = { Fighters(bg, TEAM_HORDE), Fighters(bg, TEAM_ALLIANCE) };

    for (size_t i = 0; i < _buildings.size();)
    {
        Creature* creature = map->GetCreature(_buildings[i].Guid);
        if (!creature || !creature->IsAlive())
        {
            Building const lost = _buildings[i];
            if (lost.Type == BUILDING_CORE)
            {
                _corePct[lost.Team] = 0;
                _over = true;
                StandDown(map);
                bg.EndBattleground(TeamValueOf(Enemy(lost.Team)));
                return;
            }
            // What was in training there is paid back.
            for (TrainJob const& job : lost.Queue)
                _commanders[job.Commander].Supplies += float(UNITS[job.Kind].Cost);
            Announce(bg, Enemy(lost.Team), Trinity::StringFormat("The {} has lost a {}!",
                lost.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", lost.Type == BUILDING_WORKSHOP ? "Goblin Workshop" : "cannon"));
            _buildings.erase(_buildings.begin() + i);
            continue;
        }

        Building& building = _buildings[i];
        uint32 const health = creature->GetHealth();
        if (health < building.LastHealth && building.Pos.GetExactDist2d(SITES[building.Team].X, SITES[building.Team].Y) < 250.0f)
            _baseAlarmMs[building.Team] = 8000;
        building.LastHealth = health;

        if (building.Type == BUILDING_CORE)
            _corePct[building.Team] = uint8(std::max(1.0f, std::ceil(creature->GetHealthPct())));

        if (building.Type == BUILDING_CANNON)
        {
            building.ShotMs += diff;
            if (building.ShotMs >= CANNON_SHOT_MS)
                if (Unit* target = PickTarget(bg, creature, building.Team, CANNON_RANGE, false, enemiesOf[building.Team]))
                {
                    building.ShotMs = 0;
                    creature->SetFacingToObject(target);
                    Shoot(creature, target, CANNON_SHOT_PER_LEVEL);
                }
        }

        if (building.Type == BUILDING_WORKSHOP && !building.Queue.empty())
        {
            building.TrainMs += diff;
            TrainJob const job = building.Queue.front();
            if (building.TrainMs >= UNITS[job.Kind].TrainMs)
            {
                float const o = building.Pos.GetOrientation();
                float const side = frand(-6.0f, 6.0f);
                float const x = building.Pos.GetPositionX() + std::cos(o) * WORKSHOP_GATE - std::sin(o) * side;
                float const y = building.Pos.GetPositionY() + std::sin(o) * WORKSHOP_GATE + std::cos(o) * side;
                Position const gate(x, y, map->GetGridHeight(x, y) + 0.5f, o);
                Creature* core = Core(map, building.Team);
                Creature* made = core ? core->SummonCreature(UNITS[job.Kind].Entry, gate, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 8s) : nullptr;
                building.TrainMs = 0;
                building.Queue.erase(building.Queue.begin());
                if (made)
                {
                    Outfit(made, building.Team);
                    made->SetReactState(REACT_DEFENSIVE);
                    WarUnit unit;
                    unit.Guid = made->GetGUID();
                    unit.Kind = job.Kind;
                    unit.Team = building.Team;
                    unit.Commander = job.Commander;
                    unit.Slot = _nextSlot++;
                    unit.Orders = _commanders[job.Commander].Orders[job.Kind];
                    unit.Anchor = gate;
                    unit.LastPos = gate;
                    _units.push_back(unit);
                }
                else
                {
                    _commanders[job.Commander].Supplies += float(UNITS[job.Kind].Cost);
                    TC_LOG_ERROR("bg.battleground", "TanarisWar: creature {} could not be spawned.", UNITS[job.Kind].Entry);
                }
            }
        }
        ++i;
    }
}

// The nearest enemy in reach, those the source prefers first: fighters for
// most, structures for a demolisher.
Unit* TanarisWar::PickTarget(BattlegroundTRT& bg, Creature* source, TeamId team, float range, bool structuresFirst,
    std::vector<Player*> const& enemies) const
{
    BattlegroundMap* map = bg.GetBgMap();
    Unit* best = nullptr;
    float bestScore = std::numeric_limits<float>::max();
    auto consider = [&](Unit* unit, bool preferred)
    {
        float const distance = source->GetDistance(unit);
        float const score = distance + (preferred ? 0.0f : 1000.0f);
        if (distance > range || score >= bestScore || !source->IsValidAttackTarget(unit))
            return;
        best = unit;
        bestScore = score;
    };

    for (WarUnit const& other : _units)
        if (other.Team != team && source->GetExactDist2d(&other.LastPos) <= range + 15.0f)
            if (Creature* creature = map->GetCreature(other.Guid); creature && creature->IsAlive())
                consider(creature, !structuresFirst);
    for (Player* player : enemies)
        if (player->IsAlive() && source->GetExactDist2d(player) <= range + 15.0f && source->CanSeeOrDetect(player))
            consider(player, !structuresFirst);
    for (Building const& building : _buildings)
        if (building.Team != team && source->GetExactDist2d(&building.Pos) <= range + 50.0f)
            if (Creature* creature = map->GetCreature(building.Guid); creature && creature->IsAlive())
                consider(creature, structuresFirst);
    return best;
}

void TanarisWar::Shoot(Creature* source, Unit* target, float damagePerLevel) const
{
    int32 const damage = std::max<int32>(1, int32(std::lround(damagePerLevel * float(source->GetLevel()) * frand(0.9f, 1.1f))));
    source->CastSpell(target, TRT_WAR_SPELL_SHOT, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(damage - 1));
}

void TanarisWar::MoveTo(WarUnit& unit, Creature* creature, Position const& pos)
{
    unit.Leg = pos;
    unit.OnLeg = true;
    unit.Following = false;
    creature->GetMotionMaster()->MovePoint(1, pos);
}

void TanarisWar::Halt(WarUnit& unit, Creature* creature) const
{
    if (!unit.OnLeg && !unit.Following)
        return;
    unit.OnLeg = false;
    unit.Following = false;
    creature->GetMotionMaster()->Clear();
    creature->StopMoving();
}

// A leg of up to three cells (60 yards) at a time, the next one given before
// the last is finished so the column never stops between them. Every unit
// keeps its own few yards off the line.
void TanarisWar::March(WarUnit& unit, Creature* creature, uint8 objective)
{
    Site const& site = SITES[objective];
    float const spread = 6.0f + float(unit.Slot % 4) * 3.0f;
    float const angle = float(unit.Slot) * 2.4f;
    float const goalX = site.X + std::cos(angle) * spread;
    float const goalY = site.Y + std::sin(angle) * spread;
    float const distance = Dist2d(creature->GetPosition(), goalX, goalY);

    if (distance <= 5.0f)
    {
        Halt(unit, creature);
        return;
    }
    if (unit.OnLeg && Dist2d(creature->GetPosition(), unit.Leg.GetPositionX(), unit.Leg.GetPositionY()) > 15.0f && creature->isMoving())
        return;

    BattlegroundMap* map = static_cast<BattlegroundMap*>(creature->GetMap());
    if (distance <= 45.0f)
    {
        if (!unit.OnLeg || Dist2d(unit.Leg, goalX, goalY) > 1.0f || !creature->isMoving())
            MoveTo(unit, creature, Position(goalX, goalY, map->GetGridHeight(goalX, goalY)));
        return;
    }

    uint16 cell = _fields->Entry(objective, creature->GetPositionX(), creature->GetPositionY());
    if (cell == FlowFields::NONE)
        return;
    for (uint8 step = 0; step < 3 && _fields->Next[objective][cell] != FlowFields::NONE; ++step)
        cell = _fields->Next[objective][cell];
    float const x = FlowFields::CellX(cell) + std::cos(angle) * spread * 0.5f;
    float const y = FlowFields::CellY(cell) + std::sin(angle) * spread * 0.5f;
    MoveTo(unit, creature, Position(x, y, map->GetGridHeight(x, y)));
}

void TanarisWar::UpdateUnits(BattlegroundTRT& bg, uint32 diff)
{
    BattlegroundMap* map = bg.GetBgMap();
    _units.erase(std::remove_if(_units.begin(), _units.end(), [map](WarUnit const& unit)
    {
        Creature* creature = map->GetCreature(unit.Guid);
        return !creature || !creature->IsAlive();
    }), _units.end());

    std::vector<Player*> const enemiesOf[2] = { Fighters(bg, TEAM_HORDE), Fighters(bg, TEAM_ALLIANCE) };

    for (WarUnit& unit : _units)
    {
        Creature* creature = map->GetCreature(unit.Guid);
        UnitType const& type = UNITS[unit.Kind];
        float const moved = creature->GetExactDist2d(&unit.LastPos);
        unit.LastPos = creature->GetPosition();
        unit.ShotMs += diff;

        if (unit.Reordered)
        {
            unit.Reordered = false;
            creature->AI()->SetGUID(ObjectGuid::Empty, 0);
            creature->GetMotionMaster()->Clear();
            if (unit.Orders.Order == TRT_WAR_ORDER_HOLD)
                creature->StopMoving();
        }

        Commander const& commander = _commanders[unit.Commander];
        Player* leader = commander.Guid.IsEmpty() ? nullptr : ObjectAccessor::GetPlayer(map, commander.Guid);
        if (leader && !leader->IsAlive())
            leader = nullptr;
        bool const follows = unit.Orders.Order == TRT_WAR_ORDER_FOLLOW;
        float const leaderDistance = leader ? creature->GetExactDist2d(leader) : 0.0f;

        // Who to fight. A fight is broken off when it leads too far away.
        Unit* target = unit.Target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*creature, unit.Target);
        if (target && (!target->IsAlive() || !creature->IsValidAttackTarget(target) ||
            creature->GetDistance(target) > std::max(CHASE_LEASH, type.Sight) ||
            (unit.Orders.Order == TRT_WAR_ORDER_HOLD && unit.Anchor.GetExactDist2d(target) > CHASE_LEASH)))
            target = nullptr;
        if (follows && leader && leaderDistance > FOLLOW_LEASH)
            target = nullptr;
        else
        {
            // What its commander is fighting comes first.
            if (follows && leader)
                if (Unit* called = leader->GetVictim(); called && called->IsAlive() && creature->IsValidAttackTarget(called) &&
                    creature->GetDistance(called) <= CHASE_LEASH)
                    target = called;
            // A structure lets a unit look up: fighters turn on whoever comes at them.
            bool const atStructure = target && target->GetTypeId() == TYPEID_UNIT && std::any_of(_buildings.begin(), _buildings.end(),
                [target](Building const& building) { return building.Guid == target->GetGUID(); });
            if (!target || (atStructure && !type.StructuresFirst))
                if (Unit* found = PickTarget(bg, creature, unit.Team, type.Sight, type.StructuresFirst, enemiesOf[unit.Team]))
                    target = found;
        }

        if (target)
        {
            bool const changed = unit.Target != target->GetGUID();
            unit.Target = target->GetGUID();
            unit.StuckMs = 0;
            if (type.Range <= 0.0f)
            {
                if (changed || creature->GetVictim() != target)
                {
                    unit.OnLeg = false;
                    unit.Following = false;
                    creature->AI()->SetGUID(unit.Target, 0);
                }
                continue;
            }
            if (creature->GetDistance(target) > type.Range)
            {
                // Closing in: a leg to the target itself, cut short once in range.
                if (!unit.OnLeg || unit.Leg.GetExactDist2d(target) > 8.0f || !creature->isMoving())
                    MoveTo(unit, creature, target->GetPosition());
                continue;
            }
            Halt(unit, creature);
            if (unit.ShotMs >= type.ShotMs)
            {
                unit.ShotMs = 0;
                creature->SetFacingToObject(target);
                Shoot(creature, target, type.ShotPerLevel);
            }
            continue;
        }

        if (!unit.Target.IsEmpty() || creature->GetVictim())
        {
            unit.Target.Clear();
            creature->AI()->SetGUID(ObjectGuid::Empty, 0);
            creature->GetMotionMaster()->Clear();
            unit.OnLeg = false;
            unit.Following = false;
        }

        // Nobody to fight: its orders.
        switch (unit.Orders.Order)
        {
            case TRT_WAR_ORDER_FOLLOW:
                if (!leader)
                {
                    Halt(unit, creature);
                    break;
                }
                if (!unit.Following)
                {
                    unit.Following = true;
                    unit.OnLeg = false;
                    // ranks of five behind the commander
                    float const file = (float(unit.Slot % 5) - 2.0f) * 0.35f;
                    creature->GetMotionMaster()->MoveFollow(leader, 4.0f + float((unit.Slot / 5) % 4) * 3.0f, ChaseAngle(float(M_PI) + file, 0.2f));
                }
                break;
            case TRT_WAR_ORDER_ATTACK:
                March(unit, creature, unit.Orders.Objective);
                break;
            case TRT_WAR_ORDER_HOLD:
            default:
                if (creature->GetExactDist2d(&unit.Anchor) > 6.0f)
                {
                    if (!unit.OnLeg || !creature->isMoving())
                        MoveTo(unit, creature, unit.Anchor);
                }
                else
                    Halt(unit, creature);
                break;
        }

        // A leg the navmesh cannot finish is given again in a straight line.
        if (unit.OnLeg && moved < 0.5f)
        {
            unit.StuckMs += diff;
            if (unit.StuckMs >= 4000)
            {
                TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} stuck at {} on its way to {}.", creature->GetName(),
                    creature->GetPosition().ToString(), unit.Leg.ToString());
                unit.StuckMs = 0;
                creature->GetMotionMaster()->MovePoint(1, unit.Leg, false);
            }
        }
        else
            unit.StuckMs = 0;
    }
}

void TanarisWar::StandDown(BattlegroundMap* map)
{
    for (WarUnit& unit : _units)
        if (Creature* creature = map->GetCreature(unit.Guid))
        {
            creature->AI()->SetGUID(ObjectGuid::Empty, 0);
            creature->CombatStop(true);
            creature->GetMotionMaster()->Clear();
            creature->StopMoving();
        }
}

// ---------------------------------------------------------- the computer's side

// Builds, trains and orders with exactly what a player has. It goes for the
// wells first, then the Core once its army is worth sending, and comes home
// when home is attacked.
void TanarisWar::UpdateComputer(BattlegroundTRT& bg, uint8 commander)
{
    BattlegroundMap* map = bg.GetBgMap();
    Commander& c = _commanders[commander];
    TeamId const team = c.Team;
    Site const& home = SITES[team];
    Site const& away = SITES[Enemy(team)];
    float const toField = std::atan2(away.Y - home.Y, away.X - home.X);

    if (!CountBuildings(team, BUILDING_WORKSHOP))
    {
        if (c.Supplies < float(WORKSHOP_COST))
            return;
        // Around the Core, the enemy's side of it first.
        for (float radius : { 75.0f, 100.0f, 130.0f })
            for (uint8 i = 0; i < 12; ++i)
            {
                float const angle = toField + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 6.0f;
                Position spot(home.X + std::cos(angle) * radius, home.Y + std::sin(angle) * radius, 0.0f, toField);
                if (CannotBuildWorkshop(map, commander, spot))
                    continue;
                PayAndBuild(bg, commander, BUILDING_WORKSHOP, spot);
                return;
            }
        TC_LOG_ERROR("bg.battleground", "TanarisWar: the computer found nowhere for a workshop.");
        return;
    }

    std::array<uint32, TRT_WAR_KINDS> have;
    uint32 army = 0;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
    {
        have[kind] = CountUnits(commander, kind, true);
        army += CountUnits(commander, kind, false);
    }

    // Four bruisers to two shredders to a demolisher; it saves up for whichever
    // it is shortest of.
    constexpr float SHARE[TRT_WAR_KINDS] = { 4.0f, 2.0f, 1.0f };
    uint8 wanted = 0;
    for (uint8 kind = 1; kind < TRT_WAR_KINDS; ++kind)
        if (float(have[kind] + 1) / SHARE[kind] < float(have[wanted] + 1) / SHARE[wanted])
            wanted = kind;
    size_t queued = 0;
    for (Building const& building : _buildings)
        if (building.Team == team)
            queued += building.Queue.size();
    if (queued < 3)
        Train(commander, wanted);

    // A pair of cannons at the Core once there is an army to spare the money.
    if (army >= 6 && c.Supplies >= float(CANNON_COST) && CountBuildings(team, BUILDING_CANNON) < 2)
        for (uint8 i = 0; i < 12; ++i)
        {
            float const angle = toField + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 6.0f;
            Position spot(home.X + std::cos(angle) * 28.0f, home.Y + std::sin(angle) * 28.0f, 0.0f, angle);
            if (CannotBuildCannon(map, commander, spot))
                continue;
            PayAndBuild(bg, commander, BUILDING_CANNON, spot);
            break;
        }

    uint8 constexpr EVERYONE = (1 << TRT_WAR_KINDS) - 1;
    if (_baseAlarmMs[team])
    {
        GiveOrder(commander, EVERYONE, TRT_WAR_ORDER_ATTACK, uint8(team));
        return;
    }

    // An assault is kept up until the army is spent, not called off by the
    // first loss.
    bool const assaulting = c.Orders[TRT_WAR_BRUISER].Order == TRT_WAR_ORDER_ATTACK && c.Orders[TRT_WAR_BRUISER].Objective == uint8(Enemy(team));
    if (army >= 14 || (assaulting && army >= 6))
    {
        GiveOrder(commander, EVERYONE, TRT_WAR_ORDER_ATTACK, uint8(Enemy(team)));
        return;
    }

    // The nearest well it does not hold; with all of them, the one nearest the enemy.
    int32 well = -1;
    float bestCost = std::numeric_limits<float>::max();
    uint16 const from = FlowFields::CellAt(home.X, home.Y);
    for (uint8 i = 0; i < TRT_WAR_WELLS; ++i)
        if (_wells[i].Owner != team && _fields->Cost[2 + i][from] < bestCost)
        {
            bestCost = _fields->Cost[2 + i][from];
            well = i;
        }
    GiveOrder(commander, EVERYONE, TRT_WAR_ORDER_ATTACK, well >= 0 ? uint8(2 + well) : uint8(Enemy(team)));
}

// ------------------------------------------------------------------- commands

bool TanarisWar::GrantSupplies(Player* player, float amount)
{
    int32 const index = CommanderOf(player->GetGUID());
    if (index < 0)
        return false;
    _commanders[index].Supplies = std::max(0.0f, _commanders[index].Supplies + amount);
    return true;
}

std::vector<std::string> TanarisWar::Describe(BattlegroundTRT& bg) const
{
    std::vector<std::string> lines;
    BattlegroundMap* map = bg.FindBgMap();
    if (!_active || !map)
        return { "No war here." };
    lines.push_back(Trinity::StringFormat("status {} after {} s, level {}, Cores {}% / {}%{}{}", uint32(bg.GetStatus()),
        bg.GetStartTime() / 1000, uint32(_level), uint32(_corePct[0]), uint32(_corePct[1]), _watched ? ", watched" : "", _over ? ", over" : ""));
    std::string wells = "wells:";
    for (uint8 i = 0; i < TRT_WAR_WELLS; ++i)
        wells += Trinity::StringFormat(" {}={}{}", SITES[2 + i].Name, _wells[i].Owner == TEAM_ALLIANCE ? "Alliance" : _wells[i].Owner == TEAM_HORDE ? "Horde" : "nobody",
            _wells[i].TakingMs ? " (being taken)" : "");
    lines.push_back(wells);
    for (size_t i = 0; i < _commanders.size(); ++i)
    {
        Commander const& c = _commanders[i];
        lines.push_back(Trinity::StringFormat("commander {} {} {}{}: {:.0f} supplies, +{:.1f}/s, units {}/{}/{}, bruisers' order {} {}", i,
            c.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", c.Guid.IsEmpty() ? "computer" : c.Guid.ToString(), c.Present ? "" : " (absent)",
            c.Supplies, SuppliesPerSecond(uint8(i)), uint32(CountUnits(uint8(i), 0, false)), uint32(CountUnits(uint8(i), 1, false)),
            uint32(CountUnits(uint8(i), 2, false)), uint32(c.Orders[0].Order), uint32(c.Orders[0].Objective)));
    }
    for (Building const& building : _buildings)
        if (Creature* creature = map->GetCreature(building.Guid))
            lines.push_back(Trinity::StringFormat("{} {} {:.0f}% at {:.0f} {:.0f} {:.0f}, training {}", building.Team == TEAM_ALLIANCE ? "A" : "H",
                creature->GetName(), creature->GetHealthPct(), building.Pos.GetPositionX(), building.Pos.GetPositionY(), building.Pos.GetPositionZ(),
                building.Queue.size()));
    for (WarUnit const& unit : _units)
        if (Creature* creature = map->GetCreature(unit.Guid))
        {
            Unit* target = unit.Target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*creature, unit.Target);
            lines.push_back(Trinity::StringFormat("{} {} {:.0f}% at {:.0f} {:.0f} {:.1f} (ground {:.1f}){}{}", unit.Team == TEAM_ALLIANCE ? "A" : "H",
                UNITS[unit.Kind].Name, creature->GetHealthPct(), creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(),
                map->GetGridHeight(creature->GetPositionX(), creature->GetPositionY()), creature->isMoving() ? " moving" : "",
                target ? " fighting " + std::string(target->GetName()) : std::string()));
        }
    return lines;
}

// ------------------------------------------------------------- the war panel

// S:<supplies>:<a minute>:<bruisers>:<shredders>:<demolishers>:<in training>:
//   <workshops>:<army cap>:<own Core %>:<enemy Core %>:<wells>:<being taken>
//   a letter a well: O own, E enemy, N nobody
// D:<bearing>,<yards>;... own Core, enemy Core, the wells; the bearing in
//   hundredths of a radian, as the world counts it (0 north, counterclockwise)
void TanarisWar::SendStates(BattlegroundTRT& bg)
{
    for (size_t i = 2; i < _commanders.size(); ++i)
    {
        Commander& c = _commanders[i];
        Player* player = c.Present ? ObjectAccessor::FindPlayer(c.Guid) : nullptr;
        if (!player)
            continue;

        auto side = [&c](TeamId owner) { return owner == TEAM_NEUTRAL ? 'N' : owner == c.Team ? 'O' : 'E'; };
        std::string wells, taking;
        for (Well const& w : _wells)
        {
            wells += side(w.Owner);
            taking += side(w.Taking);
        }
        uint8 const index = uint8(i);
        uint32 training = 0;
        std::array<uint32, TRT_WAR_KINDS> units;
        for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        {
            units[kind] = CountUnits(index, kind, false);
            training += CountUnits(index, kind, true) - units[kind];
        }
        std::string const state = Trinity::StringFormat("S:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}",
            uint32(c.Supplies), uint32(std::lround(SuppliesPerSecond(index) * 60.0f)),
            units[0], units[1], units[2], training, uint32(CountBuildings(c.Team, BUILDING_WORKSHOP)), uint32(UnitCap(index)),
            uint32(_corePct[c.Team]), uint32(_corePct[Enemy(c.Team)]), wells, taking);
        if (state != c.LastState)
        {
            SendLine(player, state);
            c.LastState = state;
        }

        std::string where = "D:";
        for (uint8 slot = 0; slot < TRT_WAR_OBJECTIVES; ++slot)
        {
            Site const& site = SITES[slot == 0 ? uint8(c.Team) : slot == 1 ? uint8(Enemy(c.Team)) : slot];
            float const dx = site.X - player->GetPositionX(), dy = site.Y - player->GetPositionY();
            where += Trinity::StringFormat("{}{},{}", slot ? ";" : "", int32(std::lround(std::atan2(dy, dx) * 100.0f)),
                uint32(std::lround(std::hypot(dx, dy))));
        }
        SendLine(player, where);
    }

    bg.UpdateWarWorldStates();
}
