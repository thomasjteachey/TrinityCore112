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

// ------------------------------------------------------------------- spawning

Creature* TanarisWar::Core(BattlegroundMap* map, TeamId team) const
{
    for (Building const& building : _buildings)
        if (building.Type == BUILDING_CORE && building.Team == team)
            return map->GetCreature(building.Guid);
    return nullptr;
}

// The row's health at this level. The template's own modifier is taken out, so
// the first buildings' rows and the new ones are read the same way.
uint32 TanarisWar::FullHealth(Creature const* creature, BuildingType type, TeamId team) const
{
    float health = float(creature->GetCreateHealth()) / std::max(0.01f, creature->GetCreatureTemplate()->ModHealth) * BUILDINGS[type].Health;
    if (type == BUILDING_CORE)
        health *= 1.0f + CORE_HEALTH_PER_TIER * float(Tier(team) - 1);
    return std::max<uint32>(1, uint32(health));
}

void TanarisWar::Outfit(Creature* creature, BuildingType type, TeamId team) const
{
    creature->SetFaction(FACTION_OF[team]);
    if (creature->GetLevel() != _level)
        creature->SetLevel(_level);
    creature->UpdateLevelDependantStats();
    uint32 const health = FullHealth(creature, type, team);
    creature->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, float(health));
    creature->SetMaxHealth(health);
    creature->SetHealth(health);
    // Two sides' armies meet far from any player, and must march there.
    creature->setActive(true);
}

Creature* TanarisWar::SpawnBuilding(BattlegroundTRT& bg, BuildingType type, TeamId team, uint8 commander, Position const& pos)
{
    uint32 const entry = BUILDINGS[type].Entry[team];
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

    Outfit(creature, type, team);

    Building building;
    building.Guid = creature->GetGUID();
    building.Type = type;
    building.Team = team;
    building.Commander = commander;
    building.Pos = pos;
    if (_techTree && type != BUILDING_CORE && BUILDINGS[type].BuildMs)
    {
        building.LeftMs = BUILDINGS[type].BuildMs;
        creature->SetHealth(std::max<uint32>(1, uint32(float(creature->GetMaxHealth()) * HEALTH_AT_START)));
    }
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

char const* TanarisWar::BadGround(BattlegroundMap* map, Position const& pos, float radius, float maxRise) const
{
    if (pos.GetPositionX() < FlowFields::MIN_X || pos.GetPositionX() > FlowFields::MIN_X + FlowFields::CELL * (FlowFields::NX - 1) ||
        pos.GetPositionY() < FlowFields::MIN_Y || pos.GetPositionY() > FlowFields::MIN_Y + FlowFields::CELL * (FlowFields::NY - 1))
        return "That is too far from the battle.";

    float const z = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY());
    if (z <= INVALID_HEIGHT || !std::isfinite(_fields->Cost[0][FlowFields::CellAt(pos.GetPositionX(), pos.GetPositionY())]))
        return "Nothing could reach a building there.";
    if (map->IsInWater(PHASEMASK_NORMAL, pos.GetPositionX(), pos.GetPositionY(), z))
        return "You can't build in the water.";

    // All the ground it covers, not only its rim: a hump or a gully in the
    // middle is as bad as a slope.
    float low = z, high = z;
    for (uint8 ring = 1; ring <= 3; ++ring)
        for (uint8 i = 0; i < 12; ++i)
        {
            float const angle = float(i) * float(M_PI) / 6.0f;
            float const out = radius * float(ring) / 3.0f;
            float const ground = map->GetGridHeight(pos.GetPositionX() + std::cos(angle) * out, pos.GetPositionY() + std::sin(angle) * out);
            low = std::min(low, ground);
            high = std::max(high, ground);
        }
    return high - low > maxRise ? "The ground there is too steep." : nullptr;
}

// How far into a slope a building must stand for its base to meet the ground
// all the way round. Set at the height of its centre, the downhill side hung in
// the air and one could walk in under it.
float TanarisWar::Sink(BattlegroundMap* map, BuildingType type, Position const& pos) const
{
    BuildingRow const& row = BUILDINGS[type];
    if (!row.Shell)
        return 0.0f;
    float const base = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY()) - row.Under;
    float sink = 0.0f;
    for (uint8 i = 0; i < 12; ++i)
    {
        float const angle = float(i) * float(M_PI) / 6.0f;
        sink = std::max(sink, base - map->GetGridHeight(pos.GetPositionX() + std::cos(angle) * row.Radius,
            pos.GetPositionY() + std::sin(angle) * row.Radius));
    }
    return sink;
}

TanarisWarBuilding TanarisWar::BuildingOf(uint32 spellId)
{
    for (uint8 type = 0; type < BUILDING_TYPES; ++type)
        if (spellId && (BUILDINGS[type].Spell[0] == spellId || BUILDINGS[type].Spell[1] == spellId))
            return TanarisWarBuilding(type);
    return BUILDING_TYPES;
}

uint32 TanarisWar::ShellOf(uint32 creatureEntry)
{
    for (BuildingRow const& row : BUILDINGS)
        if (row.Entry[0] == creatureEntry || row.Entry[1] == creatureEntry)
            return row.Shell;
    return 0;
}

bool TanarisWar::IsOffered(BuildingType type) const
{
    return type < BUILDING_TYPES && (BUILDINGS[type].Rules & (_techTree ? RULES_TECH : RULES_FIRST));
}

uint32 TanarisWar::TrainsAt(BuildingType type) const
{
    return BUILDINGS[type].Trains[_techTree ? 1 : 0];
}

uint8 TanarisWar::Tier(TeamId team) const
{
    return 1 + (_techs[team] >> TECH_CORE_2 & 1) + (_techs[team] >> TECH_CORE_3 & 1);
}

std::string TanarisWar::CannotBuild(BattlegroundMap* map, uint8 commander, BuildingType type, Position const& pos) const
{
    if (!IsOffered(type))
        return "That can't be built here.";
    BuildingRow const& row = BUILDINGS[type];
    Commander const& c = _commanders[commander];
    if (_techTree && Tier(c.Team) < row.Tier)
        return Trinity::StringFormat("Your Core must reach its {} tier first.", row.Tier == 2 ? "second" : "third");
    if (c.Supplies < float(row.Cost))
        return Trinity::StringFormat("Not enough supplies for a {}: it costs {}.", row.Name, row.Cost);
    if (CountBuildings(c.Team, type) >= row.SideCap)
        return row.SideCap == 1 ? Trinity::StringFormat("Your side already has a {}.", row.Name)
            : Trinity::StringFormat("Your side already has {} of these: {}.", uint32(row.SideCap), row.Name);

    bool supported = row.NearOwn == 0.0f;
    for (Building const& building : _buildings)
    {
        float const distance = building.Pos.GetExactDist2d(pos);
        if (building.Type == BUILDING_CORE && building.Team != c.Team && distance < ENEMY_CORE_KEEPOUT)
            return "That is too close to the enemy Core.";
        if (distance < BUILDINGS[building.Type].Radius + row.Radius + BUILDING_GAP)
            return Trinity::StringFormat("That is too close to a {}.", BUILDINGS[building.Type].Name);
        // Its soldiers must get out: nothing goes up right before a door.
        if (building.Type != BUILDING_CANNON && TrainsAt(building.Type))
        {
            float const o = building.Pos.GetOrientation(), front = BUILDINGS[building.Type].Front + 6.0f;
            if (Dist2d(pos, building.Pos.GetPositionX() + std::cos(o) * front, building.Pos.GetPositionY() + std::sin(o) * front) < row.Radius)
                return Trinity::StringFormat("That would block the door of a {}.", BUILDINGS[building.Type].Name);
        }
        if (building.Team == c.Team && building.Type != type && distance <= row.NearOwn)
            supported = true;
    }
    for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
    {
        float const distance = Dist2d(pos, SITES[2 + well].X, SITES[2 + well].Y);
        if (row.NearOwn == 0.0f && distance < row.Radius + WELL_KEEPOUT)
            return "That is too close to an oil well.";
        if (_wells[well].Owner == c.Team && distance <= row.NearOwn)
            supported = true;
    }
    if (!supported)
        return Trinity::StringFormat("A {} must be near your Core, another building or a well you hold.", row.Name);
    char const* ground = BadGround(map, pos, row.Radius, row.MaxRise);
    return ground ? ground : "";
}

std::string TanarisWar::CannotBuild(BattlegroundTRT& bg, Player* player, TanarisWarBuilding type, Position const& pos) const
{
    if (bg.GetStatus() != STATUS_IN_PROGRESS)
        return "The battle has not begun.";
    int32 const commander = CommanderOf(player->GetGUID());
    if (commander < 0)
        return "You are not commanding this battle.";
    return CannotBuild(bg.GetBgMap(), uint8(commander), type, pos);
}

bool TanarisWar::PayAndBuild(BattlegroundTRT& bg, uint8 commander, BuildingType type, Position const& pos)
{
    BattlegroundMap* map = bg.GetBgMap();
    Position ground = pos;
    ground.m_positionZ = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY());
    ground.m_positionZ -= Sink(map, type, ground);
    TeamId const team = _commanders[commander].Team;
    Creature* creature = SpawnBuilding(bg, type, team, commander, ground);
    if (!creature)
        return false;
    _commanders[commander].Supplies -= float(BUILDINGS[type].Cost);
    TC_LOG_DEBUG("bg.battleground", "TanarisWar: commander {} ({}) built {} at {}.", commander,
        team == TEAM_ALLIANCE ? "Alliance" : "Horde", creature->GetName(), ground.ToString());
    return true;
}

// A building faces whoever called it in, as its placement preview shows.
void TanarisWar::Build(BattlegroundTRT& bg, Player* player, TanarisWarBuilding type, Position const& pos)
{
    std::string why = CannotBuild(bg, player, type, pos);
    if (why.empty())
    {
        Position placed = pos;
        placed.SetOrientation(pos.GetAbsoluteAngle(player));
        if (!PayAndBuild(bg, uint8(CommanderOf(player->GetGUID())), type, placed))
            why = Trinity::StringFormat("The {} could not be built.", BUILDINGS[type].Name);
    }
    if (!why.empty())
        player->GetSession()->SendNotification("%s", why.c_str());
}

// ------------------------------------------------------------------- training

uint8 TanarisWar::SoldierOfKind(TeamId team, uint8 kind) const
{
    uint32 can = 0;
    for (Building const& building : _buildings)
        if (building.Team == team && !building.LeftMs)
            can |= TrainsAt(building.Type);
    // Of several, the one the side has least of: _nextRecruit only breaks the tie.
    uint8 best = SOLDIERS_END;
    for (uint8 step = 0; step < SOLDIERS_END; ++step)
    {
        uint8 const soldier = uint8((_nextRecruit + step) % SOLDIERS_END);
        if (SOLDIERS[soldier].Kind == kind && (can & TrainsBit(soldier)))
            best = soldier;
    }
    return best;
}

std::string TanarisWar::Train(uint8 commander, uint8 soldier, uint32 at)
{
    Commander& c = _commanders[commander];
    if (soldier >= SOLDIERS_END)
        return "There is no such soldier.";
    SoldierRow const& row = SOLDIERS[soldier];

    Building* best = nullptr;
    bool any = false, going = false;
    for (Building& building : _buildings)
    {
        if (building.Team != c.Team || !(TrainsAt(building.Type) & TrainsBit(soldier)) || (at && building.Guid.GetCounter() != at))
            continue;
        any = true;
        if (building.LeftMs)
            going = true;
        else if (building.Queue.size() < QUEUE_CAP && (!best || building.Queue.size() < best->Queue.size()))
            best = &building;
    }
    if (!any)
    {
        for (uint8 type = 0; type < BUILDING_TYPES; ++type)
            if (IsOffered(BuildingType(type)) && (TrainsAt(BuildingType(type)) & TrainsBit(soldier)))
                return Trinity::StringFormat("You need a {} first.", BUILDINGS[type].Name);
        return "There is no such soldier.";
    }
    if (!best)
        return going ? "That building is not finished yet." : "Five are waiting there already.";
    if (c.Supplies < float(row.Cost))
        return "Not enough supplies.";
    uint32 own = 0;
    for (uint8 k = 0; k < TRT_WAR_KINDS; ++k)
        own += CountUnits(commander, k, true);
    if (own >= UnitCap(commander))
        return "Your army is at full strength.";

    c.Supplies -= float(row.Cost);
    TrainJob job;
    job.Soldier = soldier;
    job.Commander = commander;
    best->Queue.push_back(job);
    return "";
}

// The garrisoned commander pressed one of the building's own buttons: it is a
// vehicle whose seat gives its bar and nothing else (npc_rts_building).
void TanarisWar::Hire(BattlegroundTRT& bg, Player* player, Creature const* building, uint32 spellId)
{
    int32 const commander = CommanderOf(player->GetGUID());
    if (commander < 0 || bg.GetStatus() != STATUS_IN_PROGRESS || building->GetFaction() != FACTION_OF[_commanders[commander].Team])
        return;
    for (uint8 soldier = 0; soldier < SOLDIERS_END; ++soldier)
        if (SOLDIERS[soldier].Spell == spellId)
        {
            std::string const refused = Train(uint8(commander), soldier, building->GetGUID().GetCounter());
            if (!refused.empty())
                player->GetSession()->SendNotification("%s", refused.c_str());
            return;
        }
}

std::string TanarisWar::TrainFor(Player* player, uint8 soldier)
{
    int32 const commander = CommanderOf(player->GetGUID());
    return commander < 0 ? "That player is not commanding." : Train(uint8(commander), soldier);
}

// Trained: a bot is asked for, to appear at the building's door.
void TanarisWar::HireOut(BattlegroundMap* map, Building const& building, TrainJob const& job)
{
    // A few yards apart, so they do not stand in one another.
    float const o = building.Pos.GetOrientation();
    float const ahead = BUILDINGS[building.Type].Front + frand(0.0f, 8.0f);
    float const side = frand(-8.0f, 8.0f);
    float const x = building.Pos.GetPositionX() + std::cos(o) * ahead - std::sin(o) * side;
    float const y = building.Pos.GetPositionY() + std::sin(o) * ahead + std::cos(o) * side;
    TanarisWarRecruit recruit;
    recruit.Id = _nextRecruit++;
    recruit.Soldier = job.Soldier;
    recruit.Kind = SOLDIERS[job.Soldier].Kind;
    recruit.Class = SOLDIERS[job.Soldier].Class;
    recruit.Team = building.Team;
    recruit.Commander = job.Commander;
    recruit.Where = Position(x, y, map->GetGridHeight(x, y) + 0.5f, o);
    _recruits.push_back(recruit);
}

// ------------------------------------------------------------------- research

std::string TanarisWar::Research(uint8 commander, uint8 tech)
{
    if (!_techTree || tech >= TECHS_END)
        return "That can't be researched here.";
    TechRow const& row = TECHS[tech];
    Commander& c = _commanders[commander];
    if (_techs[c.Team] >> tech & 1)
        return "Your side has that already.";
    if (Tier(c.Team) < row.Tier)
        return Trinity::StringFormat("Your Core must reach its {} tier first.", row.Tier == 2 ? "second" : "third");

    Building* where = nullptr;
    bool any = false;
    for (Building& building : _buildings)
        if (building.Team == c.Team && building.Tech == tech)
            return "Your side is working on that already.";
        else if (building.Team == c.Team && building.Type == row.At)
        {
            any = true;
            if (!building.LeftMs && building.Tech == NO_TECH)
                where = &building;
        }
    if (!where)
        return any ? Trinity::StringFormat("Your {} is busy.", BUILDINGS[row.At].Name) : Trinity::StringFormat("You need a {} first.", BUILDINGS[row.At].Name);
    if (c.Supplies < float(row.Cost))
        return "Not enough supplies.";
    c.Supplies -= float(row.Cost);
    where->Tech = tech;
    where->TechMs = 0;
    where->TechCommander = commander;
    return "";
}

void TanarisWar::UpdateResearch(BattlegroundTRT& bg, Building& building, Creature* creature, uint32 diff)
{
    if (building.Tech == NO_TECH)
        return;
    building.TechMs += diff;
    TechRow const& row = TECHS[building.Tech];
    if (building.TechMs < row.Ms)
        return;
    _techs[building.Team] |= uint32(1) << building.Tech;
    building.Tech = NO_TECH;
    building.TechMs = 0;
    if (building.Type == BUILDING_CORE)
    {
        // It keeps the share of its health it had, and stands taller for all to see.
        float const share = creature->GetHealthPct() / 100.0f;
        uint32 const health = FullHealth(creature, building.Type, building.Team);
        creature->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, float(health));
        creature->SetMaxHealth(health);
        creature->SetHealth(std::max<uint32>(1, uint32(float(health) * share)));
        building.LastHealth = creature->GetHealth();
        creature->SetObjectScale(creature->GetNativeObjectScale() * (1.0f + CORE_SIZE_PER_TIER * float(Tier(building.Team) - 1)));
        Announce(bg, building.Team, Trinity::StringFormat("The {} Core has reached its {} tier!",
            building.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", Tier(building.Team) == 2 ? "second" : "third"));
    }
    else
        Announce(bg, building.Team, Trinity::StringFormat("The {} has finished: {}.", building.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", row.Name));
}

void TanarisWar::Hurry()
{
    for (Building& building : _buildings)
    {
        building.LeftMs = std::min<uint32>(building.LeftMs, 1);
        if (!building.Queue.empty())
            building.TrainMs = SOLDIERS[building.Queue.front().Soldier].TrainMs;
        if (building.Tech != NO_TECH)
            building.TechMs = TECHS[building.Tech].Ms;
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
                StandDown();
                bg.EndBattleground(TeamValueOf(Enemy(lost.Team)));
                return;
            }
            // What was in training there is paid back.
            for (TrainJob const& job : lost.Queue)
                _commanders[job.Commander].Supplies += float(SOLDIERS[job.Soldier].Cost);
            if (lost.Tech != NO_TECH)
                _commanders[lost.TechCommander].Supplies += float(TECHS[lost.Tech].Cost);
            Announce(bg, Enemy(lost.Team), Trinity::StringFormat("The {} has lost a {}!",
                lost.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", BUILDINGS[lost.Type].Name));
            _buildings.erase(_buildings.begin() + i);
            continue;
        }

        Building& building = _buildings[i];
        uint32 const health = creature->GetHealth();
        if (health < building.LastHealth && building.Pos.GetExactDist2d(SITES[building.Team].X, SITES[building.Team].Y) < 250.0f)
            _baseAlarmMs[building.Team] = 8000;
        building.LastHealth = health;

        if (building.LeftMs)
        {
            // It grows to what it would have been, less whatever is knocked off it.
            uint32 const step = std::min(building.LeftMs, diff);
            float const grown = float(creature->GetMaxHealth()) * (1.0f - HEALTH_AT_START) * float(step) / float(BUILDINGS[building.Type].BuildMs);
            building.LeftMs -= step;
            creature->SetHealth(std::min(creature->GetMaxHealth(), health + uint32(std::ceil(grown))));
            building.LastHealth = creature->GetHealth();
            ++i;
            continue;
        }

        UpdateResearch(bg, building, creature, diff);

        if (building.Type == BUILDING_CORE)
            _corePct[building.Team] = uint8(std::max(1.0f, std::ceil(creature->GetHealthPct())));

        if (building.Type == BUILDING_CANNON)
        {
            building.ShotMs += diff;
            if (building.ShotMs >= CANNON_SHOT_MS)
                if (Unit* target = PickTarget(bg, creature, building.Team, CANNON_RANGE, enemiesOf[building.Team]))
                {
                    building.ShotMs = 0;
                    creature->SetFacingToObject(target);
                    Shoot(creature, target, CANNON_SHOT_PER_LEVEL);
                }
        }

        if (!building.Queue.empty())
        {
            building.TrainMs += diff;
            TrainJob const job = building.Queue.front();
            if (building.TrainMs >= SOLDIERS[job.Soldier].TrainMs)
            {
                HireOut(map, building, job);
                building.TrainMs = 0;
                building.Queue.erase(building.Queue.begin());
            }
        }
        ++i;
    }

    for (size_t i = 0; i < _recruits.size();)
    {
        _recruits[i].WaitedMs += diff;
        if (_recruits[i].WaitedMs < RECRUIT_MS)
        {
            ++i;
            continue;
        }
        TC_LOG_ERROR("bg.battleground", "TanarisWar: no bot came for a {} soldier; its price is paid back.", SOLDIERS[_recruits[i].Soldier].Name);
        _commanders[_recruits[i].Commander].Supplies += float(SOLDIERS[_recruits[i].Soldier].Cost);
        _recruits.erase(_recruits.begin() + i);
    }
}

// ------------------------------------------------------ what the console is told

// Every row the match is played with, once: the console knows none of them itself.
void TanarisWar::SendTables(Player* player, TeamId team) const
{
    uint32 soldiers = 0;
    for (uint8 type = BUILDING_WORKSHOP; type < BUILDING_TYPES; ++type)
    {
        if (!IsOffered(BuildingType(type)))
            continue;
        BuildingRow const& row = BUILDINGS[type];
        uint32 const trains = TrainsAt(BuildingType(type));
        soldiers |= trains;
        SendLine(player, Trinity::StringFormat("T:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}", uint32(type), row.Letter, uint32(row.Tier), row.Cost,
            _techTree ? row.BuildMs / 1000 : 0, uint32(row.SideCap), row.Spell[team], trains, row.Name, row.Icon, row.About));
    }
    for (uint8 soldier = 0; soldier < SOLDIERS_END; ++soldier)
        if (soldiers & TrainsBit(soldier))
        {
            SoldierRow const& row = SOLDIERS[soldier];
            SendLine(player, Trinity::StringFormat("H:{}:{}:{}:{}:{}:{}:{}", uint32(soldier), uint32(row.Kind), row.Cost, row.TrainMs / 1000,
                row.Name, row.Icon, row.About));
        }
    if (_techTree)
        for (uint8 tech = 0; tech < TECHS_END; ++tech)
        {
            TechRow const& row = TECHS[tech];
            SendLine(player, Trinity::StringFormat("R:{}:{}:{}:{}:{}:{}:{}:{}", uint32(tech), uint32(row.At), uint32(row.Tier), row.Cost, row.Ms / 1000,
                row.Name, row.Icon, row.About));
        }
}

// B: what the side has built, for the map and the pages. W: what goes on in each.
// K: its Core. Each only when it has changed.
void TanarisWar::SendBase(Player* player, Commander& c) const
{
    std::string built, work, core;
    for (Building const& building : _buildings)
    {
        if (building.Team != c.Team)
            continue;
        uint32 const id = building.Guid.GetCounter();
        uint32 const percent = building.Tech == NO_TECH ? 0 : building.TechMs * 100 / TECHS[building.Tech].Ms;
        uint32 const tech = building.Tech == NO_TECH ? 0 : building.Tech + 1;
        if (building.Type == BUILDING_CORE)
        {
            core = Trinity::StringFormat("K:{}:{}:{}:{}:{}", uint32(Tier(c.Team)), _techs[c.Team], id, tech, percent);
            continue;
        }
        BuildingRow const& row = BUILDINGS[building.Type];
        built += Trinity::StringFormat("{}{},{},{},{}", built.empty() ? "" : ";", row.Letter, int32(building.Pos.GetPositionX()),
            int32(building.Pos.GetPositionY()), id);
        if (!building.LeftMs && building.Queue.empty() && !tech)
            continue;
        std::string queue;
        for (TrainJob const& job : building.Queue)
            queue += Trinity::StringFormat("{}{}", queue.empty() ? "" : ".", uint32(job.Soldier));
        work += Trinity::StringFormat("{}{},{},{},{},{},{}", work.empty() ? "" : ";", id, building.LeftMs ? 100 - building.LeftMs * 100 / row.BuildMs : 100,
            queue.empty() ? "-" : queue, building.Queue.empty() ? 0 : building.TrainMs * 100 / SOLDIERS[building.Queue.front().Soldier].TrainMs, tech, percent);
    }
    auto const send = [player](std::string const& line, std::string& last)
    {
        if (line != last)
            SendLine(player, line);
        last = line;
    };
    send("B:" + built, c.LastBuildings);
    if (_techTree)
    {
        send("W:" + work, c.LastWork);
        send(core, c.LastTech);
    }
}
