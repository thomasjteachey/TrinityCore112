#include "TanarisWarCamps.h"
#include "TanarisWarField.h"


#include "BattlegroundTRT.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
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

// ---------------------------------------------------------- the computer's side

// Builds and trains with exactly what a player has. Its army is UpdateGroups'.
void TanarisWar::UpdateComputer(BattlegroundTRT& bg, uint8 commander)
{
    BattlegroundMap* map = bg.GetBgMap();
    Commander& c = _commanders[commander];
    TeamId const team = c.Team;
    Site const& home = SITES[team];
    Site const& away = SITES[Enemy(team)];
    float const toField = std::atan2(away.Y - home.Y, away.X - home.X);

    // What it lacks of these, in this order.
    BuildingType wantedBuilding = BUILDING_TYPES;
    if (!_techTree)
        wantedBuilding = CountBuildings(team, BUILDING_WORKSHOP) ? BUILDING_TYPES : BUILDING_WORKSHOP;
    else
    {
        Research(commander, Tier(team) == 1 ? TECH_CORE_2 : TECH_CORE_3);
        for (BuildingType type : { BUILDING_BARRACKS, BUILDING_LODGE, BUILDING_TEMPLE, BUILDING_SANCTUM })
            if (Tier(team) >= BUILDINGS[type].Tier && !CountBuildings(team, type))
            {
                wantedBuilding = type;
                break;
            }
    }
    if (wantedBuilding != BUILDING_TYPES && c.Supplies >= float(BUILDINGS[wantedBuilding].Cost))
    {
        // Around the Core, the enemy's side of it first.
        for (float radius : { 75.0f, 100.0f, 130.0f })
            for (uint8 i = 0; i < 12; ++i)
            {
                float const angle = toField + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 6.0f;
                Position spot(home.X + std::cos(angle) * radius, home.Y + std::sin(angle) * radius, 0.0f, toField);
                if (!CannotBuild(map, commander, wantedBuilding, spot).empty())
                    continue;
                PayAndBuild(bg, commander, wantedBuilding, spot);
                return;
            }
        TC_LOG_ERROR("bg.battleground", "TanarisWar: the computer found nowhere for a {}.", BUILDINGS[wantedBuilding].Name);
    }

    std::array<uint32, TRT_WAR_KINDS> have;
    uint32 army = 0;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
    {
        have[kind] = CountUnits(commander, kind, true);
        army += CountUnits(commander, kind, false);
    }

    // Two melee and two ranged to a healer; it hires whichever it is shortest of,
    // of those its buildings can train.
    constexpr float SHARE[TRT_WAR_KINDS] = { 2.0f, 2.0f, 1.0f };
    uint8 wanted = TRT_WAR_KINDS;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        if (SoldierOfKind(team, kind) != SOLDIERS_END && (wanted == TRT_WAR_KINDS || float(have[kind] + 1) / SHARE[kind] < float(have[wanted] + 1) / SHARE[wanted]))
            wanted = kind;
    size_t queued = 0;
    for (Building const& building : _buildings)
        if (building.Team == team)
            queued += building.Queue.size();
    if (queued < 3 && wanted != TRT_WAR_KINDS)
        Train(commander, SoldierOfKind(team, wanted));

    // A pair of cannons at the Core once there is an army to spare the money.
    if (army >= uint32(_armySize) * 3 / 10 && c.Supplies >= float(BUILDINGS[BUILDING_CANNON].Cost) && CountBuildings(team, BUILDING_CANNON) < 2)
        for (uint8 i = 0; i < 12; ++i)
        {
            float const angle = toField + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 6.0f;
            Position spot(home.X + std::cos(angle) * 28.0f, home.Y + std::sin(angle) * 28.0f, 0.0f, angle);
            if (!CannotBuild(map, commander, BUILDING_CANNON, spot).empty())
                continue;
            PayAndBuild(bg, commander, BUILDING_CANNON, spot);
            break;
        }

}

// ------------------------------------------------------- the computer's groups

float TanarisWar::WayTo(uint8 objective, Position const& from) const
{
    uint16 const cell = _fields->Entry(objective, from.GetPositionX(), from.GetPositionY());
    return cell == FlowFields::NONE ? std::numeric_limits<float>::max() : _fields->Cost[objective][cell];
}

// On the road to the enemy, out in front of the base.
Position TanarisWar::RallyPoint(TeamId team) const
{
    std::vector<uint16> const& next = _fields->Next[Enemy(team)];
    uint16 cell = FlowFields::CellAt(SITES[team].X, SITES[team].Y);
    for (float left = RALLY_YARDS; left > 0.0f && next[cell] != FlowFields::NONE; cell = next[cell])
        left -= FlowFields::Apart(cell, next[cell]);
    return Position(FlowFields::CellX(cell), FlowFields::CellY(cell));
}

// Attack-move to one of the objectives, in formation, as a player's click does it.
void TanarisWar::Send(uint8 commander, std::vector<WarUnit*> const& soldiers, uint8 objective)
{
    std::vector<uint16> ids;
    for (WarUnit const* unit : soldiers)
        if (unit->Current.Order != TRT_WAR_ORDER_ATTACK || unit->Current.Objective != objective)
            ids.push_back(unit->Id);
    UnitOrder order;
    order.Order = TRT_WAR_ORDER_ATTACK;
    order.Objective = objective;
    order.Place = Position(SITES[objective].X, SITES[objective].Y);
    Command(commander, ids, order, false);
}

// What a side has standing around a spot, in soldiers at full health, as far as
// `seenBy` can see it. A cannon is worth one and a half.
float TanarisWar::Strength(BattlegroundTRT& bg, TeamId team, TeamId seenBy, Position const& around, float radius) const
{
    float strength = 0.0f;
    for (Player* player : Fighters(bg, team))
        if (player->GetExactDist2d(&around) <= radius && (team == seenBy || Sees(seenBy, player->GetPosition())))
            strength += player->GetHealthPct() / 100.0f;
    for (Building const& building : _buildings)
        if (building.Team == team && building.Type == BUILDING_CANNON && building.Pos.GetExactDist2d(&around) <= radius && (team == seenBy || Sees(seenBy, building.Pos)))
            strength += 1.5f;
    return strength;
}

// Where so many soldiers are worth sending, or -1: the enemy's Core once there
// are enough to break it, or else the nearest well that is not held and not
// already being fetched.
int32 TanarisWar::PickObjective(BattlegroundTRT& bg, uint8 commander, uint32 soldiers, bool withHero) const
{
    Commander const& c = _commanders[commander];
    TeamId const enemy = Enemy(c.Team);
    // Helpers for an assault already under way need only be a group.
    uint32 forCore = std::max<uint32>(GROUP_ENEMY_WELL, uint32(UnitCap(commander)) * GROUP_CORE_TENTHS / 10);
    for (Group const& group : c.Groups)
        if (group.Objective == uint8(enemy) && !group.Retreating)
            forCore = GROUP_ENEMY_WELL;
    // The great camp lies half way: with enough for the Core there is enough for it.
    if (soldiers >= forCore)
        return WantsCamp(c, CAMP_GIANT, soldiers, withHero) ? int32(TRT_WAR_OBJECTIVES + CAMP_GIANT) : int32(enemy);
    // The first thing a hero does is to go for the camp beside its own Core: worth
    // waiting for one more soldier.
    if (withHero && c.Hero.Level == 1 && soldiers < CAMPS[c.Team].Needs && UnitCap(commander) >= CAMPS[c.Team].Needs && !_camps[c.Team].KnownCleared[c.Team] &&
        std::none_of(c.Groups.begin(), c.Groups.end(), [&c](Group const& group) { return group.Objective == TRT_WAR_OBJECTIVES + c.Team; }))
        return -1;

    Position const home(SITES[c.Team].X, SITES[c.Team].Y, 0.0f);
    int32 best = -1;
    float bestWay = std::numeric_limits<float>::max();
    for (uint8 camp = 0; camp < TRT_WAR_CAMPS; ++camp)
        if (float const way = WayTo(TRT_WAR_OBJECTIVES + camp, home); way < bestWay && WantsCamp(c, camp, soldiers, withHero))
        {
            best = TRT_WAR_OBJECTIVES + camp;
            bestWay = way;
        }
    // With gold mines nothing is at the wells' places.
    for (uint8 well = 0; well < TRT_WAR_WELLS && !_techTree; ++well)
    {
        uint8 const objective = 2 + well;
        if (_knownOwner[c.Team][well] == c.Team ||
            std::any_of(c.Groups.begin(), c.Groups.end(), [objective](Group const& group) { return group.Objective == objective && !group.Retreating; }))
            continue;
        float const there = Strength(bg, enemy, c.Team, Position(SITES[objective].X, SITES[objective].Y, 0.0f), GROUP_FIGHT_RADIUS);
        float const needs = std::max(float(_knownOwner[c.Team][well] == enemy ? GROUP_ENEMY_WELL : GROUP_FREE_WELL), there * GROUP_ODDS);
        float const way = WayTo(objective, home);
        if (float(soldiers) < needs || way >= bestWay)
            continue;
        best = objective;
        bestWay = way;
    }
    return best;
}

void TanarisWar::SendHome(uint8 commander, Group& group)
{
    group.Retreating = true;
    std::vector<uint16> ids;
    for (WarUnit& unit : _units)
        if (unit.Commander == commander && unit.Group == group.Id)
        {
            unit.Waits = false;
            ids.push_back(unit.Id);
        }
    UnitOrder order;
    order.Order = TRT_WAR_ORDER_MOVE;
    order.Place = RallyPoint(_commanders[commander].Team);
    Command(commander, ids, order, false);
}

// New hires gather at the rally point until there are enough for something, and
// set out together. A group that has done its work goes on to the next thing its
// numbers allow, or home to wait for more; one that is losing goes home at once.
void TanarisWar::UpdateGroups(BattlegroundTRT& bg, uint8 commander, uint32 diff)
{
    Map* map = bg.GetBgMap();
    Commander& c = _commanders[commander];
    TeamId const team = c.Team;
    bool const alarm = _baseAlarmMs[team] > 0;
    Position const home = RallyPoint(team);
    float const rallyWay = WayTo(uint8(team), home);

    for (size_t i = 0; i < c.Groups.size();)
    {
        Group& group = c.Groups[i];
        group.OnTheWayMs += diff;
        std::vector<WarUnit*> members;
        float x = 0.0f, y = 0.0f;
        for (WarUnit& unit : _units)
            if (unit.Commander == commander && unit.Group == group.Id && !unit.DeadMs)
            {
                members.push_back(&unit);
                x += unit.LastPos.GetPositionX();
                y += unit.LastPos.GetPositionY();
            }
        if (members.empty())
        {
            c.Groups.erase(c.Groups.begin() + i);
            continue;
        }
        Position const middle(x / float(members.size()), y / float(members.size()), 0.0f);

        // Whoever gets home is one of the gathered again.
        if (group.Retreating)
        {
            for (WarUnit* unit : members)
                if (WayTo(uint8(team), unit->LastPos) <= rallyWay + 40.0f)
                    unit->Group = 0;
            ++i;
            continue;
        }

        float theirs = Strength(bg, Enemy(team), team, middle, GROUP_FIGHT_RADIUS);
        bool const defending = group.Objective == uint8(team);
        int32 const camp = int32(group.Objective) - TRT_WAR_OBJECTIVES;
        if (camp >= 0 && WayTo(group.Objective, middle) <= GROUP_FIGHT_RADIUS)
            theirs += CampStrength(bg.GetBgMap(), uint8(camp));
        if (!defending && theirs > 0.0f)
        {
            float const ours = Strength(bg, team, team, middle, GROUP_FIGHT_RADIUS);
            if (ours < theirs * GROUP_LOSING || (members.size() * 3 <= size_t(group.Sent) && ours < theirs))
            {
                TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} group {} falls back, {} of {} left, {:.1f} against {:.1f}.",
                    team == TEAM_ALLIANCE ? "Alliance" : "Horde", uint32(group.Id), members.size(), uint32(group.Sent), ours, theirs);
                SendHome(commander, group);
                ++i;
                continue;
            }
        }

        // Home is attacked: whoever is nearer to it than to the enemy's Core goes.
        if (alarm && !defending && WayTo(uint8(team), middle) < WayTo(uint8(Enemy(team)), middle))
        {
            group.Objective = uint8(team);
            Send(commander, members, group.Objective);
        }

        bool const done = theirs <= 0.0f &&
            (camp >= 0 ? _camps[camp].Cleared : group.Objective == uint8(team) ? !alarm : group.Objective >= 2 && _wells[group.Objective - 2].Owner == team);
        if (done)
        {
            // The wounded go home to be made whole.
            uint32 const fit = uint32(std::count_if(members.begin(), members.end(), [map](WarUnit const* unit)
            {
                Player* bot = ObjectAccessor::GetPlayer(map, unit->Guid);
                return bot && bot->GetHealthPct() >= 60.0f;
            }));
            int32 const next = PickObjective(bg, commander, fit,
                std::any_of(members.begin(), members.end(), [&c](WarUnit const* unit) { return unit->Guid == c.Hero.Guid; }));
            if (next < 0)
                SendHome(commander, group);
            else
            {
                group.Objective = uint8(next);
                group.Sent = uint8(members.size());
                Send(commander, members, group.Objective);
            }
        }
        ++i;
    }

    // Everybody else gathers, or defends while there is something to defend.
    std::vector<WarUnit*> gathered, defenders;
    std::vector<uint16> strays;
    for (WarUnit& unit : _units)
    {
        if (unit.Commander != commander || unit.DeadMs)
            continue;
        if (unit.Group && std::none_of(c.Groups.begin(), c.Groups.end(), [&unit](Group const& group) { return group.Id == unit.Group; }))
            unit.Group = 0;
        if (unit.Group)
            continue;
        unit.Waits = false;
        if (alarm)
        {
            defenders.push_back(&unit);
            continue;
        }
        bool const near = unit.LastPos.GetExactDist2d(&home) <= RALLY_NEAR;
        bool const coming = (unit.Current.Order == TRT_WAR_ORDER_ATTACK || unit.Current.Order == TRT_WAR_ORDER_MOVE) &&
            unit.Current.Place.GetExactDist2d(&home) <= RALLY_NEAR;
        if (!near && !coming)
            strays.push_back(unit.Id);
        Player* bot = ObjectAccessor::GetPlayer(map, unit.Guid);
        if (near && bot && !bot->IsInCombat() && unit.Target.IsEmpty() && bot->GetHealthPct() >= 60.0f)
            gathered.push_back(&unit);
    }
    Send(commander, defenders, uint8(team));
    // From far off they come home without looking for a fight.
    for (bool far : { false, true })
    {
        std::vector<uint16> some;
        for (WarUnit const& unit : _units)
            if (std::find(strays.begin(), strays.end(), unit.Id) != strays.end() && far == (WayTo(uint8(team), unit.LastPos) > rallyWay + 60.0f))
                some.push_back(unit.Id);
        UnitOrder order;
        order.Order = far ? TRT_WAR_ORDER_MOVE : TRT_WAR_ORDER_ATTACK;
        order.Place = home;
        Command(commander, some, order, false);
    }
    if (alarm || gathered.empty())
        return;
    int32 const objective = PickObjective(bg, commander, uint32(gathered.size()),
        std::any_of(gathered.begin(), gathered.end(), [&c](WarUnit const* unit) { return unit->Guid == c.Hero.Guid; }));
    if (objective < 0)
        return;

    Group group;
    group.Id = c.NextGroup;
    c.NextGroup = c.NextGroup == 255 ? 1 : c.NextGroup + 1;
    group.Objective = uint8(objective);
    group.Sent = uint8(gathered.size());
    c.Groups.push_back(group);
    for (WarUnit* unit : gathered)
        unit->Group = group.Id;
    Send(commander, gathered, group.Objective);
    TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} group {} of {} sets out against {}.", team == TEAM_ALLIANCE ? "Alliance" : "Horde",
        uint32(group.Id), uint32(group.Sent), SITES[group.Objective].Name);
}

// The front of a marching group waits when the rear falls too far behind. One
// that never closes up is left to make its own way home.
void TanarisWar::KeepPace(uint8 commander, uint32 diff)
{
    // Riders cover the length of a marching column in a second or two: what is
    // strung out on foot is close together for them.
    float const spread = std::max(GROUP_SPREAD, _mountSpeed * 4.0f);
    float const closedUp = std::max(GROUP_CLOSED_UP, _mountSpeed * 2.0f);
    for (Group& group : _commanders[commander].Groups)
    {
        if (group.Retreating)
            continue;
        std::vector<std::pair<float, WarUnit*>> marching;
        float front = std::numeric_limits<float>::max();
        bool fighting = false;
        group.Rear = 0.0f;
        for (WarUnit& unit : _units)
        {
            if (unit.Commander != commander || unit.Group != group.Id || unit.DeadMs)
                continue;
            if (!unit.Target.IsEmpty())
                fighting = true;
            else
            {
                float const way = WayTo(group.Objective, unit.LastPos);
                marching.emplace_back(way, &unit);
                group.Rear = std::max(group.Rear, way);
                front = std::min(front, way);
            }
        }
        // Once some of them fight, or the goal is near, everybody comes up.
        if (marching.empty() || fighting || front < GROUP_NO_MORE_WAITING)
        {
            for (auto const& entry : marching)
                entry.second->Waits = false;
            group.WaitMs = 0;
            continue;
        }

        bool const waited = std::any_of(marching.begin(), marching.end(), [](auto const& entry) { return entry.second->Waits; });
        bool const strung = group.Rear - front > (waited ? closedUp : spread);
        group.WaitMs = strung ? group.WaitMs + diff : 0;
        bool const enough = group.WaitMs >= GROUP_PATIENCE_MS;
        for (auto const& [way, unit] : marching)
        {
            unit->Waits = strung && !enough && way < group.Rear - closedUp;
            if (enough && way > front + spread)
                unit->Group = 0;
        }
        if (enough)
            group.WaitMs = 0;
    }
}

Unit* TanarisWar::GroupTarget(WarUnit const& unit, Player* bot) const
{
    Unit* best = nullptr;
    float bestDistance = GROUP_FIGHT_RADIUS;
    for (WarUnit const& other : _units)
        if (other.Commander == unit.Commander && other.Group == unit.Group && !other.Target.IsEmpty() && other.Guid != unit.Guid)
            if (Unit* target = ObjectAccessor::GetUnit(*bot, other.Target); target && target->IsAlive() && target->GetTypeId() == TYPEID_PLAYER &&
                bot->IsValidAttackTarget(target) && bot->GetDistance(target) < bestDistance)
            {
                best = target;
                bestDistance = bot->GetDistance(target);
            }
    return best;
}
