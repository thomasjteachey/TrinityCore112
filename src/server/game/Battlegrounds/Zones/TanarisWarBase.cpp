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

// How far into a slope the workshop must stand for its base to meet the ground
// all the way round. Set at the height of its centre, the downhill side hung in
// the air and one could walk in under it.
float TanarisWar::WorkshopSink(BattlegroundMap* map, Position const& pos) const
{
    float const base = map->GetGridHeight(pos.GetPositionX(), pos.GetPositionY()) - WORKSHOP_UNDERSIDE;
    float sink = 0.0f;
    for (uint8 i = 0; i < 12; ++i)
    {
        float const angle = float(i) * float(M_PI) / 6.0f;
        sink = std::max(sink, base - map->GetGridHeight(pos.GetPositionX() + std::cos(angle) * WORKSHOP_WALLS,
            pos.GetPositionY() + std::sin(angle) * WORKSHOP_WALLS));
    }
    return sink;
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
    return BadGround(map, pos, WORKSHOP_WALLS, WORKSHOP_MAX_RISE);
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
    if (type == BUILDING_WORKSHOP)
        ground.m_positionZ -= WorkshopSink(map, ground);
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

TanarisWar::Building* TanarisWar::WorkshopAround(BattlegroundTRT& bg, TeamId team, Player const* player)
{
    if (!player->IsAlive() || player->FindMap() != bg.FindBgMap())
        return nullptr;
    for (Building& building : _buildings)
    {
        if (building.Type != BUILDING_WORKSHOP || building.Team != team)
            continue;
        float const dx = player->GetPositionX() - building.Pos.GetPositionX();
        float const dy = player->GetPositionY() - building.Pos.GetPositionY();
        float const o = building.Pos.GetOrientation();
        float const ahead = dx * std::cos(o) + dy * std::sin(o);
        float const side = dy * std::cos(o) - dx * std::sin(o);
        float const up = player->GetPositionZ() - building.Pos.GetPositionZ();
        if (ahead <= WORKSHOP_HALL_AHEAD && ahead >= -WORKSHOP_HALL_BACK && std::fabs(side) <= WORKSHOP_HALL_SIDE &&
            up >= -WORKSHOP_UNDERSIDE && up <= WORKSHOP_HALL_HEIGHT)
            return &building;
    }
    return nullptr;
}

char const* TanarisWar::Train(uint8 commander, uint8 kind, Building* at)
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
        if (at && &building != at)
            continue;
        if (building.Queue.size() < QUEUE_CAP && (!best || building.Queue.size() < best->Queue.size()))
            best = &building;
    }
    if (!best)
        return at ? "This workshop is busy." : any ? "Every workshop is busy." : "You need a Goblin Workshop first.";

    c.Supplies -= float(type.Cost);
    TrainJob job;
    job.Kind = kind;
    job.Commander = commander;
    best->Queue.push_back(job);
    return nullptr;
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
                if (Unit* target = PickTarget(bg, creature, building.Team, CANNON_RANGE, enemiesOf[building.Team]))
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
                // A few yards apart, so they do not stand in one another.
                float const o = building.Pos.GetOrientation();
                float const ahead = WORKSHOP_GATE + frand(0.0f, 8.0f);
                float const side = frand(-8.0f, 8.0f);
                float const x = building.Pos.GetPositionX() + std::cos(o) * ahead - std::sin(o) * side;
                float const y = building.Pos.GetPositionY() + std::sin(o) * ahead + std::cos(o) * side;
                TanarisWarRecruit recruit;
                recruit.Id = _nextRecruit++;
                recruit.Kind = job.Kind;
                recruit.Team = building.Team;
                recruit.Commander = job.Commander;
                recruit.Where = Position(x, y, map->GetGridHeight(x, y) + 0.5f, o);
                _recruits.push_back(recruit);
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
        TC_LOG_ERROR("bg.battleground", "TanarisWar: no bot came for a {} soldier; its price is paid back.", UNITS[_recruits[i].Kind].Name);
        _commanders[_recruits[i].Commander].Supplies += float(UNITS[_recruits[i].Kind].Cost);
        _recruits.erase(_recruits.begin() + i);
    }
}
