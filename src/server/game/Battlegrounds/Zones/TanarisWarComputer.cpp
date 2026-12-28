#include "TanarisWarCamps.h"
#include "TanarisWarField.h"
#include "TanarisWarPlans.h"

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
#include <limits>

// ---------------------------------------------------------- the computer's side

// The first spot that will do around a place, the enemy's side of it first.
bool TanarisWar::PlaceAround(BattlegroundMap* map, uint8 commander, BuildingType type, Position const& centre, std::vector<float> const& yards, Position& place) const
{
    Site const& away = SITES[Enemy(_commanders[commander].Team)];
    float const toField = std::atan2(away.Y - centre.GetPositionY(), away.X - centre.GetPositionX());
    for (float radius : yards)
        for (uint8 i = 0; i < 12; ++i)
        {
            float const angle = toField + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 6.0f;
            place = Position(centre.GetPositionX() + std::cos(angle) * radius, centre.GetPositionY() + std::sin(angle) * radius, 0.0f,
                type == BUILDING_CANNON ? angle : toField);
            if (CannotBuild(map, commander, type, place).empty())
                return true;
        }
    return false;
}

// Builds and trains with exactly what a player has. Its army is UpdateGroups'.
void TanarisWar::UpdateComputer(BattlegroundTRT& bg, uint8 commander)
{
    if (_techTree)
    {
        FollowPlan(bg, commander);
        return;
    }

    BattlegroundMap* map = bg.GetBgMap();
    Commander& c = _commanders[commander];
    TeamId const team = c.Team;
    Position const home(SITES[team].X, SITES[team].Y);
    Position spot;
    if (!CountBuildings(team, BUILDING_WORKSHOP) && c.Supplies >= float(BUILDINGS[BUILDING_WORKSHOP].Cost))
    {
        if (PlaceAround(map, commander, BUILDING_WORKSHOP, home, { 75.0f, 100.0f, 130.0f }, spot))
        {
            PayAndBuild(bg, commander, BUILDING_WORKSHOP, spot);
            return;
        }
        TC_LOG_ERROR("bg.battleground", "TanarisWar: the computer found nowhere for a {}.", BUILDINGS[BUILDING_WORKSHOP].Name);
    }

    size_t queued = 0;
    for (Building const& building : _buildings)
        if (building.Team == team)
            queued += building.Queue.size();
    if (queued < 3)
        TrainArmy(commander);

    // A pair of cannons at the Core once there is an army to spare the money.
    uint32 army = 0;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        army += CountUnits(commander, kind, false);
    if (army >= uint32(_armySize) * 3 / 10 && c.Supplies >= float(BUILDINGS[BUILDING_CANNON].Cost) && CountBuildings(team, BUILDING_CANNON) < 2 &&
        PlaceAround(map, commander, BUILDING_CANNON, home, { 28.0f }, spot))
        PayAndBuild(bg, commander, BUILDING_CANNON, spot);
}

// One more soldier, of the kind the army is shortest of among those that can be
// trained: two melee and two ranged to a healer. With the tech tree a building
// that already has as much to do as it can do at once is let be.
TanarisWar::Taken TanarisWar::TrainArmy(uint8 commander)
{
    constexpr float SHARE[TRT_WAR_KINDS] = { 2.0f, 2.0f, 1.0f };
    Commander const& c = _commanders[commander];
    std::array<float, TRT_WAR_KINDS> have;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        have[kind] = float(CountUnits(commander, kind, true) + 1) / SHARE[kind];

    uint8 best = SOLDIERS_END;
    uint32 where = 0;
    for (Building const& building : _buildings)
    {
        if (building.Team != c.Team || building.Type == BUILDING_CORE || building.LeftMs || building.FitMs ||
            (_techTree && building.Queue.size() >= (building.AddOn == ADDON_YARD ? 2u : 1u)))
            continue;
        for (uint8 step = 0; step < SOLDIERS_END; ++step)
        {
            // Of several as good as each other whoever's turn it is.
            uint8 const soldier = uint8((_nextRecruit + step) % SOLDIERS_END);
            SoldierRow const& row = SOLDIERS[soldier];
            if (!(TrainsAt(building.Type) & TrainsBit(soldier)) || row.Kind >= TRT_WAR_KINDS || (row.Elite && building.AddOn != ADDON_ELITE))
                continue;
            if (best != SOLDIERS_END && have[row.Kind] >= have[SOLDIERS[best].Kind] && !(row.Elite && !SOLDIERS[best].Elite && row.Kind == SOLDIERS[best].Kind))
                continue;
            best = soldier;
            where = building.Guid.GetCounter();
        }
    }
    if (best == SOLDIERS_END)
        return Taken::GoOn;
    if (c.Supplies < float(SOLDIERS[best].Cost))
        return Taken::Saves;
    return Train(commander, best, where).empty() ? Taken::Bought : Taken::GoOn;
}

// ----------------------------------------------------- its plan (tech tree)

void TanarisWar::SetPlan(Player* player, bool enemy, TanarisWarPlan plan)
{
    TeamId const own = player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
    _commanders[enemy ? Enemy(own) : own].Plan = plan;
}

void TanarisWar::FollowPlan(BattlegroundTRT& bg, uint8 commander)
{
    Commander& c = _commanders[commander];
    c.RaidMs = c.RaidMs > COMPUTER_MS ? c.RaidMs - COMPUTER_MS : 0;
    // The mine it wanted is taken, or not worth having any more.
    if (c.NewCore != TRT_WAR_NO_MINE && (_mineSeen[c.Team][c.NewCore].Owner != TEAM_NEUTRAL || _mineSeen[c.Team][c.NewCore].Gold < CORE_LASTS))
        c.NewCore = TRT_WAR_NO_MINE;

    auto const follow = [&](Step const* first, Step const* last)
    {
        for (Step const* step = first; step != last && step->Count; ++step)
            if (Taken const taken = TakeStep(bg, commander, *step); taken != Taken::GoOn)
            {
                constexpr char const* KINDS[] = { "peons", "soldiers", "building", "cannons", "Cores", "tech", "add-on" };
                c.Saves = Trinity::StringFormat("{} {} {}{}", taken == Taken::Saves ? "saves for" : "has bought", KINDS[step->Kind], uint32(step->Count),
                    step->Kind == STEP_BUILD ? std::string(" ") + BUILDINGS[step->What].Name : step->Kind == STEP_TECH ? std::string(" ") + TECHS[step->What].Name : "");
                return true;
            }
        return false;
    };
    if (!follow(std::begin(PLANS[c.Plan].Steps), std::end(PLANS[c.Plan].Steps)) && !follow(std::begin(LATER), std::end(LATER)))
        c.Saves = "has all it can use";
}

// GoOn: it has that already, it is on its way, or it cannot be had now for
// another reason than gold.
TanarisWar::Taken TanarisWar::TakeStep(BattlegroundTRT& bg, uint8 commander, Step const& step)
{
    BattlegroundMap* map = bg.GetBgMap();
    Commander& c = _commanders[commander];
    TeamId const team = c.Team;
    std::vector<Building const*> const cores = Cores(team);
    if (cores.empty())
        return Taken::GoOn;
    auto const lacks = [&c](uint32 cost) { return c.Supplies < float(cost); };
    auto const put = [&](BuildingType type, Position const& spot) { return PayAndBuild(bg, commander, type, spot) ? Taken::Bought : Taken::GoOn; };
    Position spot;

    switch (step.Kind)
    {
        case STEP_PEONS:
        {
            // None is sent out to those who are killing them.
            if (_peonAlarmMs[team])
                return Taken::GoOn;
            uint32 all = 0;
            Building const* fewest = nullptr;
            for (Building const* core : cores)
            {
                uint8 const mine = MineAt(core->Pos);
                if (mine == TRT_WAR_NO_MINE)
                    continue;
                uint8 const here = PeonsAt(team, mine, true);
                all += here;
                if (_mines[mine].Gold > 0.0f && here < PEONS_A_MINE && core->Queue.empty() && core->Tech == NO_TECH &&
                    (!fewest || here < PeonsAt(team, MineAt(fewest->Pos), true)))
                    fewest = core;
            }
            if (all >= step.Count || !fewest)
                return Taken::GoOn;
            if (lacks(SOLDIERS[SOLDIER_PEON].Cost))
                return Taken::Saves;
            return Train(commander, SOLDIER_PEON, fewest->Guid.GetCounter()).empty() ? Taken::Bought : Taken::GoOn;
        }
        case STEP_SOLDIERS:
        {
            uint32 all = 0;
            for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
                all += CountUnits(commander, kind, true);
            return all * 100 >= uint32(UnitCap(commander)) * step.Count ? Taken::GoOn : TrainArmy(commander);
        }
        case STEP_BUILD:
        {
            BuildingType const type = BuildingType(step.What);
            if (CountBuildings(team, type) >= step.Count || Tier(team) < BUILDINGS[type].Tier)
                return Taken::GoOn;
            if (lacks(BUILDINGS[type].Cost))
                return Taken::Saves;
            for (Building const* core : cores)
                if (PlaceAround(map, commander, type, core->Pos, { 75.0f, 100.0f, 130.0f }, spot))
                    return put(type, spot);
            TC_LOG_DEBUG("bg.battleground", "TanarisWar: the computer found nowhere for a {}.", BUILDINGS[type].Name);
            return Taken::GoOn;
        }
        case STEP_CANNONS:
            for (Building const* core : cores)
            {
                if (std::count_if(_buildings.begin(), _buildings.end(), [&](Building const& building)
                    { return building.Type == BUILDING_CANNON && building.Team == team && building.Pos.GetExactDist2d(core->Pos) < 60.0f; }) >= step.Count)
                    continue;
                if (CountBuildings(team, BUILDING_CANNON) >= BUILDINGS[BUILDING_CANNON].SideCap)
                    return Taken::GoOn;
                if (lacks(BUILDINGS[BUILDING_CANNON].Cost))
                    return Taken::Saves;
                if (PlaceAround(map, commander, BUILDING_CANNON, core->Pos, { 28.0f, 36.0f }, spot))
                    return put(BUILDING_CANNON, spot);
            }
            return Taken::GoOn;
        case STEP_CORES:
        {
            std::vector<Building const*> const all = Cores(team, true);
            if (std::count_if(all.begin(), all.end(), [this](Building const* core)
                { uint8 const mine = MineAt(core->Pos); return mine != TRT_WAR_NO_MINE && _mines[mine].Gold >= CORE_LASTS; }) >= step.Count)
            {
                c.NewCore = TRT_WAR_NO_MINE;
                return Taken::GoOn;
            }
            if (c.NewCore == TRT_WAR_NO_MINE)
                c.NewCore = PickMine(commander);
            // Its camp has to fall, and somebody to stand there: PickTask sees to both.
            if (c.NewCore == TRT_WAR_NO_MINE || IsGuarded(c.NewCore) || !Sees(team, _mines[c.NewCore].Pos))
                return Taken::GoOn;
            if (lacks(BUILDINGS[BUILDING_CORE].Cost))
                return Taken::Saves;
            return PlaceForCore(map, commander, c.NewCore, spot) ? put(BUILDING_CORE, spot) : Taken::GoOn;
        }
        case STEP_TECH:
        {
            TechRow const& row = TECHS[step.What];
            if (_techs[team] >> step.What & 1 || Tier(team) < row.Tier || (row.After != NO_TECH && !(_techs[team] >> row.After & 1)) ||
                std::none_of(_buildings.begin(), _buildings.end(), [&](Building const& building)
                { return building.Team == team && building.Type == row.At && !building.LeftMs && building.Tech == NO_TECH; }) ||
                std::any_of(_buildings.begin(), _buildings.end(), [&](Building const& building) { return building.Team == team && building.Tech == step.What; }))
                return Taken::GoOn;
            if (lacks(row.Cost))
                return Taken::Saves;
            return Research(commander, step.What).empty() ? Taken::Bought : Taken::GoOn;
        }
        case STEP_ADD_ON:
        {
            AddOnRow const& row = ADDONS[step.What];
            uint32 has = 0, at = 0;
            for (Building const& building : _buildings)
            {
                if (building.Team != team || building.Type == BUILDING_CORE || !TrainsAt(building.Type))
                    continue;
                if (building.AddOn == step.What)
                    ++has;
                else if (building.AddOn == ADDON_NONE && !building.LeftMs && Tier(team) >= BUILDINGS[building.Type].Tier + row.TierAbove &&
                    (step.What != ADDON_ELITE || TrainsElite(building.Type)))
                    at = building.Guid.GetCounter();
            }
            if (has >= step.Count || !at)
                return Taken::GoOn;
            if (lacks(row.Cost))
                return Taken::Saves;
            return Fit(commander, at, step.What).empty() ? Taken::Bought : Taken::GoOn;
        }
    }
    return Taken::GoOn;
}

// The free mine nearest to its own Cores by road, as far as it knows, and rather
// one on its own side of the field.
uint8 TanarisWar::PickMine(uint8 commander) const
{
    TeamId const team = _commanders[commander].Team;
    uint8 best = TRT_WAR_NO_MINE;
    float bestWay = std::numeric_limits<float>::max();
    for (uint8 mine = 0; mine < TRT_WAR_OBJECTIVES; ++mine)
    {
        MineSeen const& seen = _mineSeen[team][mine];
        if (seen.Owner != TEAM_NEUTRAL || seen.Gold < CORE_LASTS)
            continue;
        uint8 const place = MinePlace(mine);
        float const theirs = WayTo(place, Position(SITES[Enemy(team)].X, SITES[Enemy(team)].Y));
        for (Building const* core : Cores(team))
            if (float const way = WayTo(place, core->Pos) + (theirs < WayTo(place, Position(SITES[team].X, SITES[team].Y)) ? 2000.0f : 0.0f); way < bestWay)
            {
                best = mine;
                bestWay = way;
            }
    }
    return best;
}

// ------------------------------------------------------- the computer's groups

float TanarisWar::WayTo(uint8 objective, Position const& from) const
{
    uint16 const cell = _fields->Entry(objective, from.GetPositionX(), from.GetPositionY());
    return cell == FlowFields::NONE ? std::numeric_limits<float>::max() : _fields->Cost[objective][cell];
}

uint8 TanarisWar::MineOfPlace(uint8 place)
{
    for (uint8 mine = 0; mine < TRT_WAR_OBJECTIVES; ++mine)
        if (MinePlace(mine) == place)
            return mine;
    return TRT_WAR_NO_MINE;
}

uint8 TanarisWar::Home(TeamId team) const
{
    std::vector<Building const*> const cores = Cores(team);
    uint8 const mine = cores.empty() ? uint8(TRT_WAR_NO_MINE) : MineAt(cores.front()->Pos);
    return mine == TRT_WAR_NO_MINE ? uint8(team) : MinePlace(mine);
}

// While one lasts, only a Core draws it elsewhere.
void TanarisWar::Alarm(TeamId team, Position const& at, bool core)
{
    if (!_baseAlarmMs[team] || core || _alarmAt[team].GetExactDist2d(at) < GROUP_FIGHT_RADIUS)
        _alarmAt[team] = at;
    _baseAlarmMs[team] = 8000;
}

// On the road to the enemy, out in front of the base.
Position TanarisWar::RallyPoint(TeamId team) const
{
    std::vector<uint16> const& next = _fields->Next[Enemy(team)];
    uint16 cell = FlowFields::CellAt(SITES[Home(team)].X, SITES[Home(team)].Y);
    for (float left = RALLY_YARDS; left > 0.0f && next[cell] != FlowFields::NONE; cell = next[cell])
        left -= FlowFields::Apart(cell, next[cell]);
    return Position(FlowFields::CellX(cell), FlowFields::CellY(cell));
}

// Attack-move there, in formation, as a player's click does it. Those already at it are let be.
void TanarisWar::Send(uint8 commander, std::vector<WarUnit*> const& soldiers, uint8 objective, Position const& place)
{
    std::vector<uint16> ids;
    for (WarUnit const* unit : soldiers)
        if (unit->Current.Order != TRT_WAR_ORDER_ATTACK || unit->Current.Objective != objective || unit->Current.Place.GetExactDist2d(&place) > 60.0f)
            ids.push_back(unit->Id);
    UnitOrder order;
    order.Order = TRT_WAR_ORDER_ATTACK;
    order.Objective = objective;
    order.Place = place;
    Command(commander, ids, order, false);
}

// Where exactly a group goes for its task.
Position TanarisWar::TaskPlace(uint8 commander, Group const& group) const
{
    TeamId const team = _commanders[commander].Team;
    if (group.Task == TASK_DEFEND)
        return _techTree ? _alarmAt[team] : Position(SITES[team].X, SITES[team].Y);
    Position const site(SITES[group.Objective].X, SITES[group.Objective].Y);
    uint8 const mine = _techTree ? MineOfPlace(group.Objective) : uint8(TRT_WAR_NO_MINE);
    if (mine == TRT_WAR_NO_MINE)
        return site;
    if (group.Task != TASK_ATTACK)
        return _mines[mine].Pos;
    // A camp stands on the site itself; a Core beside the mine.
    if (mine >= 2 && !_camps[MINE_CAMP[mine - 2]].KnownCleared[team])
        return site;
    Building const* core = _mineSeen[team][mine].Owner == Enemy(team) ? CoreAt(mine) : nullptr;
    return core ? core->Pos : _mines[mine].Pos;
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

// The last one decides, so it goes for all of them, the nearest first. Knowing of
// none it looks where it has not been of late, from the enemy's start outwards.
uint8 TanarisWar::PickCore(uint8 commander) const
{
    TeamId const team = _commanders[commander].Team;
    Position const home(SITES[Home(team)].X, SITES[Home(team)].Y);
    uint8 known = TRT_WAR_NO_MINE, unseen = TRT_WAR_NO_MINE;
    for (uint8 mine = 0; mine < TRT_WAR_OBJECTIVES; ++mine)
    {
        MineSeen const& seen = _mineSeen[team][mine];
        if (seen.Owner == Enemy(team) && (known == TRT_WAR_NO_MINE || WayTo(MinePlace(mine), home) < WayTo(MinePlace(known), home)))
            known = mine;
        if (seen.Owner != TEAM_NEUTRAL)
            continue;
        MineSeen const* other = unseen == TRT_WAR_NO_MINE ? nullptr : &_mineSeen[team][unseen];
        bool const longAgo = seen.Ms >= SEEN_OF_LATE_MS;
        Position const theirs(SITES[Enemy(team)].X, SITES[Enemy(team)].Y);
        if (!other || (longAgo && other->Ms >= SEEN_OF_LATE_MS ? WayTo(MinePlace(mine), theirs) < WayTo(MinePlace(unseen), theirs) : seen.Ms > other->Ms))
            unseen = mine;
    }
    return known != TRT_WAR_NO_MINE ? known : unseen;
}

// The enemy's Cores once there are enough to break them, a camp for the hero, a
// new mine, a raid; without the tech tree the nearest well that is not held and
// not already being fetched.
bool TanarisWar::PickTask(BattlegroundTRT& bg, uint8 commander, uint32 soldiers, bool withHero, Group& group) const
{
    Commander const& c = _commanders[commander];
    TeamId const enemy = Enemy(c.Team);
    PlanRow const& plan = PLANS[c.Plan];
    uint32 const cap = UnitCap(commander);
    auto const take = [&group](GroupTask task, uint8 objective, uint8 most = 0)
    {
        group.Task = task;
        group.Objective = objective;
        group.Most = most;
        group.Assault = false;
        return true;
    };
    bool const pressesOn = group.Assault;
    auto const underWay = [&c](GroupTask task, int32 objective = -1)
    {
        return std::any_of(c.Groups.begin(), c.Groups.end(), [=](Group const& other)
            { return other.Task == task && !other.Retreating && (objective < 0 || other.Objective == objective); });
    };

    uint8 const target = _techTree ? PickCore(commander) : uint8(enemy);
    uint8 const targetPlace = _techTree ? target == TRT_WAR_NO_MINE ? uint8(enemy) : MinePlace(target) : uint8(enemy);
    uint32 forCore = std::max<uint32>(GROUP_ENEMY_WELL, cap * GROUP_CORE_TENTHS / 10);
    bool const opening = _techTree && !c.Struck && _warMs < plan.LatestMs;
    if (opening)
        forCore = std::max<uint32>(GROUP_ENEMY_WELL, cap * plan.Strike / 100);
    // Helpers for an assault already under way need only be a group; where buildings
    // train new defenders all the time a handful after the other only feeds them.
    // Those who have broken one Core go on to the next with as few.
    if (pressesOn || underWay(TASK_ATTACK, targetPlace))
        forCore = _techTree ? std::max<uint32>(GROUP_ENEMY_WELL, (forCore + 1) / 2) : uint32(GROUP_ENEMY_WELL);
    uint32 army = 0, settlers = 0;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        army += CountUnits(commander, kind, false);
    for (Group const& other : c.Groups)
        settlers += other.Task == TASK_SETTLE ? other.Sent : 0;
    // The great camp lies half way: with enough for the Core there is enough for it.
    // The opening's strike is about the time it comes, and goes past.
    bool const ready = !opening || plan.Tech == NO_TECH || (_techs[c.Team] >> plan.Tech & 1);
    if (soldiers >= forCore && ready)
    {
        if (!opening && !pressesOn && WantsCamp(c, CAMP_GIANT, soldiers, withHero))
            return take(TASK_ATTACK, TRT_WAR_OBJECTIVES + CAMP_GIANT);
        take(TASK_ATTACK, targetPlace);
        group.Assault = _techTree;
        return true;
    }
    // Enough for it, only not together: before it nobody goes elsewhere.
    if (opening && (!plan.Camps || (ready && army >= forCore + settlers)))
        return false;
    // The first thing a hero does is to go for the camp beside its own Core: worth
    // waiting for one more soldier.
    if (withHero && c.Hero.Level == 1 && soldiers < CAMPS[c.Team].Needs && cap >= CAMPS[c.Team].Needs && !_camps[c.Team].KnownCleared[c.Team] &&
        !underWay(TASK_ATTACK, TRT_WAR_OBJECTIVES + c.Team))
        return false;

    // The next mine: its camp first, then a few who stand there while the Core goes up.
    if (c.NewCore != TRT_WAR_NO_MINE)
    {
        uint8 const place = MinePlace(c.NewCore);
        int32 const camp = int32(place) - TRT_WAR_OBJECTIVES;
        if (camp >= 0 && !_camps[camp].KnownCleared[c.Team])
        {
            if (soldiers >= CAMPS[camp].Needs && !underWay(TASK_ATTACK, place))
                return take(TASK_ATTACK, place);
        }
        else if (soldiers >= SETTLERS_LEAST && !underWay(TASK_SETTLE))
            return take(TASK_SETTLE, place, SETTLERS_MOST);
    }

    Position const home(SITES[Home(c.Team)].X, SITES[Home(c.Team)].Y);
    int32 best = -1;
    float bestWay = std::numeric_limits<float>::max();
    for (uint8 camp = 0; camp < TRT_WAR_CAMPS; ++camp)
        if (float const way = WayTo(TRT_WAR_OBJECTIVES + camp, home); way < bestWay && WantsCamp(c, camp, soldiers, withHero))
        {
            best = TRT_WAR_OBJECTIVES + camp;
            bestWay = way;
        }

    if (_techTree)
    {
        // Later a new mine goes before that, a camp or a raid does not.
        if (ready && army >= forCore + settlers)
            return false;
        if (best >= 0)
            return take(TASK_ATTACK, uint8(best));
        // Peons it knows of, where it sees nobody it could not deal with.
        if (soldiers < RAID_SIZE || army < RAID_ARMY || c.RaidMs || _warMs < plan.RaidsFromMs || underWay(TASK_RAID))
            return false;
        for (uint8 mine = 0; mine < TRT_WAR_OBJECTIVES; ++mine)
            if (float const way = WayTo(MinePlace(mine), home); _mineSeen[c.Team][mine].Owner == enemy && way < bestWay &&
                Strength(bg, enemy, c.Team, _mines[mine].Pos, GROUP_FIGHT_RADIUS) * GROUP_ODDS <= float(RAID_SIZE))
            {
                best = MinePlace(mine);
                bestWay = way;
            }
        return best >= 0 && take(TASK_RAID, uint8(best), RAID_SIZE);
    }

    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
    {
        uint8 const objective = 2 + well;
        if (_knownOwner[c.Team][well] == c.Team || underWay(TASK_ATTACK, objective))
            continue;
        float const there = Strength(bg, enemy, c.Team, Position(SITES[objective].X, SITES[objective].Y, 0.0f), GROUP_FIGHT_RADIUS);
        float const needs = std::max(float(_knownOwner[c.Team][well] == enemy ? GROUP_ENEMY_WELL : GROUP_FREE_WELL), there * GROUP_ODDS);
        float const way = WayTo(objective, home);
        if (float(soldiers) < needs || way >= bestWay)
            continue;
        best = objective;
        bestWay = way;
    }
    return best >= 0 && take(TASK_ATTACK, uint8(best));
}

// Nobody is left to fight there: is there anything else for the group to do?
bool TanarisWar::IsDone(BattlegroundMap* map, uint8 commander, Group const& group, Position const& middle) const
{
    Commander const& c = _commanders[commander];
    TeamId const team = c.Team;
    int32 const camp = int32(group.Objective) - TRT_WAR_OBJECTIVES;
    if (group.Task == TASK_DEFEND)
        return !_baseAlarmMs[team];
    if (!_techTree)
        return camp >= 0 ? _camps[camp].Cleared : group.Objective >= 2 && _wells[group.Objective - 2].Owner == team;

    uint8 const mine = MineOfPlace(group.Objective);
    if (group.Task == TASK_SETTLE)
        return c.NewCore == TRT_WAR_NO_MINE || c.NewCore != mine;
    if (group.Task == TASK_RAID && (_mineSeen[team][mine].Owner != Enemy(team) || group.OnTheWayMs > RAID_LONGEST_MS))
        return true;
    Position const place = TaskPlace(commander, group);
    if (!Sees(team, place) || middle.GetExactDist2d(&place) > GROUP_FIGHT_RADIUS)
        return false;
    if (group.Task == TASK_RAID)
        return std::none_of(_peons.begin(), _peons.end(), [&](Peon const& peon)
        {
            Creature* creature = peon.Team != team ? map->GetCreature(peon.Guid) : nullptr;
            return creature && creature->IsAlive() && creature->GetExactDist2d(&place) <= GROUP_FIGHT_RADIUS;
        });
    return (camp < 0 || group.Assault || _camps[camp].Cleared) && (mine == TRT_WAR_NO_MINE || _mineSeen[team][mine].Owner != Enemy(team));
}

void TanarisWar::SendHome(uint8 commander, Group& group)
{
    group.Retreating = true;
    std::vector<uint16> ids;
    for (WarUnit& unit : _units)
        if (unit.Commander == commander && unit.Group == group.Id)
        {
            unit.Waits = false;
            unit.Hits = HITS_ALL;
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
    uint8 const base = Home(team);
    float const rallyWay = WayTo(base, home);
    // Those at home see to it themselves, unless there are too many for them.
    Position const alarmAt = _techTree ? _alarmAt[team] : Position(SITES[team].X, SITES[team].Y);
    bool const needsHelp = alarm && (!_techTree || Strength(bg, team, team, alarmAt, ALARM_HELP) < Strength(bg, Enemy(team), team, alarmAt, GROUP_FIGHT_RADIUS) * GROUP_ODDS);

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
                if (WayTo(base, unit->LastPos) <= rallyWay + 40.0f)
                    unit->Group = 0;
            ++i;
            continue;
        }

        float theirs = Strength(bg, Enemy(team), team, middle, GROUP_FIGHT_RADIUS);
        bool const defending = group.Task == TASK_DEFEND;
        int32 const camp = int32(group.Objective) - TRT_WAR_OBJECTIVES;
        if (camp >= 0 && !group.Assault && WayTo(group.Objective, middle) <= GROUP_FIGHT_RADIUS)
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
        if (needsHelp && !defending && WayTo(base, middle) < WayTo(uint8(Enemy(team)), middle))
        {
            group.Task = TASK_DEFEND;
            group.Objective = base;
        }

        if (theirs <= 0.0f && IsDone(bg.GetBgMap(), commander, group, middle))
        {
            // The wounded go home to be made whole.
            uint32 const fit = uint32(std::count_if(members.begin(), members.end(), [map](WarUnit const* unit)
            {
                Player* bot = ObjectAccessor::GetPlayer(map, unit->Guid);
                return bot && bot->GetHealthPct() >= 60.0f;
            }));
            // Something for fewer than they are is picked from among those at home.
            Group next = group;
            if (!PickTask(bg, commander, fit, std::any_of(members.begin(), members.end(), [&c](WarUnit const* unit) { return unit->Guid == c.Hero.Guid; }), next) ||
                (next.Most && members.size() > next.Most))
            {
                SendHome(commander, group);
                ++i;
                continue;
            }
            group = next;
            group.Sent = uint8(members.size());
            group.OnTheWayMs = 0;
            SetsOut(commander, group);
        }
        for (WarUnit* unit : members)
            unit->Hits = HitsOf(group);
        Send(commander, members, group.Objective, TaskPlace(commander, group));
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
        unit.Hits = HITS_ALL;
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
    Send(commander, defenders, base, alarmAt);
    // From far off they come home without looking for a fight.
    for (bool far : { false, true })
    {
        std::vector<uint16> some;
        for (WarUnit const& unit : _units)
            if (std::find(strays.begin(), strays.end(), unit.Id) != strays.end() && far == (WayTo(base, unit.LastPos) > rallyWay + 60.0f))
                some.push_back(unit.Id);
        UnitOrder order;
        order.Order = far ? TRT_WAR_ORDER_MOVE : TRT_WAR_ORDER_ATTACK;
        order.Place = home;
        Command(commander, some, order, false);
    }
    if (alarm || gathered.empty())
        return;
    auto const isHero = [&c](WarUnit const* unit) { return unit->Guid == c.Hero.Guid; };
    Group group;
    if (!PickTask(bg, commander, uint32(gathered.size()), std::any_of(gathered.begin(), gathered.end(), isHero), group))
        return;
    // For less than all of them those go who are quickest at it, and the hero last.
    if (group.Most && gathered.size() > group.Most)
    {
        std::stable_sort(gathered.begin(), gathered.end(), [&isHero](WarUnit const* a, WarUnit const* b)
        {
            auto const slow = [&isHero](WarUnit const* unit)
            {
                uint8 const playerClass = SOLDIERS[unit->Soldier].Class;
                return isHero(unit) ? 2 : playerClass == CLASS_ROGUE || playerClass == CLASS_HUNTER ? 0 : 1;
            };
            return slow(a) < slow(b);
        });
        gathered.resize(group.Most);
    }

    group.Id = c.NextGroup;
    c.NextGroup = c.NextGroup == 255 ? 1 : c.NextGroup + 1;
    group.Sent = uint8(gathered.size());
    c.Groups.push_back(group);
    for (WarUnit* unit : gathered)
    {
        unit->Group = group.Id;
        unit->Hits = HitsOf(group);
    }
    SetsOut(commander, group);
    Send(commander, gathered, group.Objective, TaskPlace(commander, group));
    TC_LOG_DEBUG("bg.battleground", "TanarisWar: {} group {} of {} sets out for {}, task {}.", team == TEAM_ALLIANCE ? "Alliance" : "Horde",
        uint32(group.Id), uint32(group.Sent), SITES[group.Objective].Name, uint32(group.Task));
}

// A raid is after peons. An assault breaks the Core it came for and what shoots
// at it there, and does not stop at the first barracks on the way.
TanarisWar::BuildingsHit TanarisWar::HitsOf(Group const& group) const
{
    if (group.Task == TASK_RAID)
        return HITS_NONE;
    return group.Assault ? HITS_CORE : HITS_ALL;
}

void TanarisWar::SetsOut(uint8 commander, Group const& group)
{
    Commander& c = _commanders[commander];
    if (group.Task == TASK_RAID)
        c.RaidMs = RAID_EVERY_MS;
    uint8 const mine = _techTree ? MineOfPlace(group.Objective) : uint8(TRT_WAR_NO_MINE);
    if (group.Task == TASK_ATTACK && mine != TRT_WAR_NO_MINE && _mineSeen[c.Team][mine].Owner == Enemy(c.Team))
        c.Struck = true;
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
