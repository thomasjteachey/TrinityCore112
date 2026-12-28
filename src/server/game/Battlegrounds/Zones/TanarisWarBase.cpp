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

// The row's health at this level. The template's own modifier is taken out, so
// the first buildings' rows and the new ones are read the same way.
uint32 TanarisWar::FullHealth(Creature const* creature, BuildingType type, TeamId team) const
{
    float const times = _techTree && type == BUILDING_CORE ? CORE_HEALTH_TECH : BUILDINGS[type].Health;
    float health = float(creature->GetCreateHealth()) / std::max(0.01f, creature->GetCreatureTemplate()->ModHealth) * times;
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
    if (type == BUILDING_CORE)
        creature->SetObjectScale(creature->GetNativeObjectScale() * (1.0f + CORE_SIZE_PER_TIER * float(Tier(team) - 1)));
    // Two sides' armies meet far from any player, and must march there.
    creature->setActive(true);
}

Creature* TanarisWar::SpawnBuilding(BattlegroundTRT& bg, BuildingType type, TeamId team, uint8 commander, Position const& pos, bool finished)
{
    uint32 const entry = BUILDINGS[type].Entry[team];
    BattlegroundMap* map = bg.GetBgMap();
    // Whatever is put up during the match is cleared away a few seconds after its
    // fall. One can climb into a Core only where there are peons to train.
    bool const peons = _techTree && type == BUILDING_CORE;
    TempSummon* creature = map->SummonCreature(entry, pos, nullptr, 6 * IN_MILLISECONDS, nullptr, 0, peons ? CORE_VEHICLE : 0);
    if (!creature)
        return nullptr;
    creature->SetTempSummonType(finished ? TEMPSUMMON_MANUAL_DESPAWN : TEMPSUMMON_CORPSE_TIMED_DESPAWN);
    if (peons)
        creature->SetNpcFlag(UNIT_NPC_FLAG_SPELLCLICK);

    Outfit(creature, type, team);

    Building building;
    building.Guid = creature->GetGUID();
    building.Type = type;
    building.Team = team;
    building.Commander = commander;
    building.Pos = pos;
    if (_techTree && !finished && BUILDINGS[type].BuildMs)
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
    // It is gone only when the match is over.
    std::vector<Building const*> const cores = Cores(TEAM_ALLIANCE);
    Creature* planter = cores.empty() ? nullptr : map->GetCreature(cores.front()->Guid);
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
        return Trinity::StringFormat("Not enough {} for a {}: it costs {}.", Money(), row.Name, row.Cost);
    if (CountBuildings(c.Team, type) >= row.SideCap)
        return row.SideCap == 1 ? Trinity::StringFormat("Your side already has a {}.", row.Name)
            : Trinity::StringFormat("Your side already has {} of these: {}.", uint32(row.SideCap), row.Name);

    if (type == BUILDING_CORE)
    {
        uint8 const mine = MineAt(pos);
        if (mine == TRT_WAR_NO_MINE)
            return "A Core must stand beside a gold mine.";
        if (Building const* core = CoreAt(mine))
            return core->Team == c.Team ? "Your side has a Core at that mine already." : "The enemy has a Core at that mine.";
        if (_mines[mine].Gold <= 0.0f)
            return "There is no gold left in that mine.";
        if (IsGuarded(mine))
            return "The camp that guards this mine has to fall first.";
    }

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
    if (_techTree)
        for (Mine const& mine : _mines)
            if (mine.Pos.GetExactDist2d(pos) < row.Radius + MINE_RADIUS + BUILDING_GAP)
                return "That is too close to the gold mine.";
    for (uint8 well = 0; well < TRT_WAR_WELLS && !_techTree; ++well)
    {
        float const distance = Dist2d(pos, SITES[2 + well].X, SITES[2 + well].Y);
        if (row.NearOwn == 0.0f && distance < row.Radius + WELL_KEEPOUT)
            return "That is too close to an oil well.";
        if (_wells[well].Owner == c.Team && distance <= row.NearOwn)
            supported = true;
    }
    if (!supported)
        return Trinity::StringFormat("A {} must be near {}.", row.Name, _techTree ? "a Core or another building of yours" : "your Core, another building or a well you hold");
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
            for (uint8 soldier = 0; soldier < SOLDIERS_END; ++soldier)
                if (!SOLDIERS[soldier].Elite || (building.AddOn == ADDON_ELITE && !building.FitMs))
                    can |= TrainsAt(building.Type) & TrainsBit(soldier);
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
    bool any = false, going = false, plain = false;
    char const* noPeon = nullptr;
    // The one with the least to do; a peon goes to the Core that has the fewest.
    auto const busy = [this, soldier](Building const& building)
    {
        return soldier == SOLDIER_PEON ? size_t(PeonsAt(building.Team, MineAt(building.Pos), true)) : building.Queue.size();
    };
    for (Building& building : _buildings)
    {
        if (building.Team != c.Team || !(TrainsAt(building.Type) & TrainsBit(soldier)) || (at && building.Guid.GetCounter() != at))
            continue;
        any = true;
        if (building.LeftMs)
            going = true;
        else if (row.Elite && (building.AddOn != ADDON_ELITE || building.FitMs))
            plain = true;
        else if (char const* why = soldier == SOLDIER_PEON ? NoWorkAt(building) : nullptr)
            noPeon = why;
        else if (building.Queue.size() < QUEUE_CAP && (!best || busy(building) < busy(*best)))
            best = &building;
    }
    if (!any)
    {
        for (uint8 type = 0; type < BUILDING_TYPES; ++type)
            if (IsOffered(BuildingType(type)) && (TrainsAt(BuildingType(type)) & TrainsBit(soldier)))
                return Trinity::StringFormat("You need a {} first.", BUILDINGS[type].Name);
        return "There is no such soldier.";
    }
    if (!best && noPeon)
        return noPeon;
    if (!best && plain)
        return Trinity::StringFormat("{}: that building needs the {} first.", row.Name, ADDONS[ADDON_ELITE].Name);
    if (!best)
        return going ? "That building is not finished yet." : "Five are waiting there already.";
    if (c.Supplies < float(row.Cost))
        return Trinity::StringFormat("Not enough {}.", Money());
    uint32 own = 0;
    for (uint8 k = 0; k < TRT_WAR_KINDS; ++k)
        own += CountUnits(commander, k, true);
    if (soldier != SOLDIER_PEON && own >= UnitCap(commander))
        return "Your army is at full strength.";

    c.Supplies -= float(row.Cost);
    TrainJob job;
    job.Soldier = soldier;
    job.Commander = commander;
    best->Queue.push_back(job);
    return "";
}

// Why one more peon at that Core would have nothing to do, or null.
char const* TanarisWar::NoWorkAt(Building const& core) const
{
    uint8 const mine = MineAt(core.Pos);
    if (mine == TRT_WAR_NO_MINE || _mines[mine].Gold <= 0.0f)
        return "There is no gold left in this Core's mine.";
    return PeonsAt(core.Team, mine, true) >= PEONS_A_MINE ? "Eight peons work at that mine: there is no room for more." : nullptr;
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

// Trained: a bot is asked for, to appear at the building's door. A peon needs none.
void TanarisWar::HireOut(BattlegroundMap* map, Building const& building, TrainJob const& job)
{
    if (job.Soldier == SOLDIER_PEON)
    {
        SpawnPeon(map, building.Team, MineAt(building.Pos), DoorSpot(map, building, BUILDINGS[building.Type].Front));
        return;
    }
    TanarisWarRecruit recruit;
    recruit.Id = _nextRecruit++;
    recruit.Soldier = job.Soldier;
    recruit.Kind = SOLDIERS[job.Soldier].Kind;
    recruit.Class = SOLDIERS[job.Soldier].Class;
    recruit.Team = building.Team;
    recruit.Commander = job.Commander;
    recruit.Where = DoorSpot(map, building, BUILDINGS[building.Type].Front);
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
    if (row.After != NO_TECH && !(_techs[c.Team] >> row.After & 1))
        return Trinity::StringFormat("Your side needs {} first.", TECHS[row.After].Name);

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
        return Trinity::StringFormat("Not enough {}.", Money());
    c.Supplies -= float(row.Cost);
    where->Tech = tech;
    where->TechMs = 0;
    where->TechCommander = commander;
    return "";
}

bool TanarisWar::TrainsElite(BuildingType type) const
{
    for (uint8 soldier = 0; soldier < SOLDIERS_END; ++soldier)
        if (SOLDIERS[soldier].Elite && (TrainsAt(type) & TrainsBit(soldier)))
            return true;
    return false;
}

// An add-on for that building of theirs.
std::string TanarisWar::Fit(uint8 commander, uint32 at, uint8 addOn)
{
    Commander& c = _commanders[commander];
    auto const building = std::find_if(_buildings.begin(), _buildings.end(), [&](Building const& b) { return b.Team == c.Team && b.Guid.GetCounter() == at; });
    if (!_techTree || addOn == ADDON_NONE || addOn >= ADDONS_END || building == _buildings.end() || building->Type == BUILDING_CORE || !TrainsAt(building->Type))
        return "That can't be added there.";
    AddOnRow const& row = ADDONS[addOn];
    uint8 const tier = BUILDINGS[building->Type].Tier + row.TierAbove;
    if (building->LeftMs)
        return "That building is not finished yet.";
    if (building->AddOn != ADDON_NONE)
        return Trinity::StringFormat("That building has its add-on already: {}.", ADDONS[building->AddOn].Name);
    if (addOn == ADDON_ELITE && !TrainsElite(building->Type))
        return "Nobody better can be trained there.";
    if (Tier(c.Team) < tier)
        return Trinity::StringFormat("Your Core must reach its {} tier first.", tier == 2 ? "second" : "third");
    if (c.Supplies < float(row.Cost))
        return Trinity::StringFormat("Not enough {}.", Money());
    c.Supplies -= float(row.Cost);
    building->Commander = commander;
    building->AddOn = addOn;
    building->FitMs = row.Ms;
    return "";
}

void TanarisWar::UpdateResearch(BattlegroundTRT& bg, Building& building, uint32 diff)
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
        // Every Core of the side keeps the share of its health it had, and stands taller for all to see.
        for (Building& core : _buildings)
            if (Creature* crystal = core.Type == BUILDING_CORE && core.Team == building.Team ? bg.GetBgMap()->GetCreature(core.Guid) : nullptr)
            {
                float const share = crystal->GetHealthPct() / 100.0f;
                Outfit(crystal, BUILDING_CORE, core.Team);
                crystal->SetHealth(std::max<uint32>(1, uint32(float(crystal->GetMaxHealth()) * share)));
                core.LastHealth = crystal->GetHealth();
            }
        Announce(bg, building.Team, Trinity::StringFormat("The {} has reached its {} tier!",
            building.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", Tier(building.Team) == 2 ? "second" : "third"));
    }
    else
        Announce(bg, building.Team, Trinity::StringFormat("The {} has finished: {}.", building.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", row.Name));
}

void TanarisWar::Equip(BattlegroundTRT& bg) const
{
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
        for (Player* player : Fighters(bg, team))
        {
            for (uint8 tech = 0; tech < TECHS_END; ++tech)
            {
                if (!TECHS[tech].Aura)
                    continue;
                bool const last = std::none_of(std::begin(TECHS), std::end(TECHS), [&](TechRow const& next)
                {
                    return next.After == tech && (_techs[team] >> (&next - TECHS) & 1);
                });
                bool const wanted = last && (_techs[team] >> tech & 1);
                if (wanted == player->HasAura(TECHS[tech].Aura))
                    continue;
                if (wanted)
                    player->AddAura(TECHS[tech].Aura, player);
                else
                    player->RemoveAurasDueToSpell(TECHS[tech].Aura);
            }
            auto const unit = std::find_if(_units.begin(), _units.end(), [player](WarUnit const& u) { return u.Guid == player->GetGUID(); });
            if (uint32 const aura = unit != _units.end() ? SOLDIERS[unit->Soldier].Aura : 0; aura && !player->HasAura(aura) && player->AddAura(aura, player))
                player->SetFullHealth();
            if (IsSoldier(player->GetGUID()))
                for (CounterRow const& row : COUNTERS)
                    if ((row.Classes & player->GetClassMask()) && !player->HasAura(row.Aura))
                        player->AddAura(row.Aura, player);
        }
}

float TanarisWar::CounterDamage(Unit const* attacker, Unit const* target)
{
    if (!attacker || !target)
        return 1.0f;
    // A hunter's beast and a warlock's demon fight as their owner does.
    Player const* fighter = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
    if (target->GetTypeId() != TYPEID_PLAYER)
        return fighter && fighter->HasAura(SIEGE_AURA) && std::any_of(std::begin(BUILDINGS), std::end(BUILDINGS), [target](BuildingRow const& row)
            { return row.Entry[0] == target->GetEntry() || row.Entry[1] == target->GetEntry(); }) ? SIEGE_DAMAGE : 1.0f;
    if (fighter)
        for (CounterRow const& row : COUNTERS)
            if ((row.Against & target->GetClassMask()) && fighter->HasAura(row.Aura))
                return COUNTER_DAMAGE;
    return 1.0f;
}

void TanarisWar::Hurry(BattlegroundMap* map)
{
    for (Building& building : _buildings)
    {
        // It gets the health the time would have brought it.
        if (Creature* creature = building.LeftMs ? map->GetCreature(building.Guid) : nullptr)
        {
            creature->SetHealth(std::min<uint32>(creature->GetMaxHealth(), creature->GetHealth() + uint32(float(creature->GetMaxHealth()) *
                (1.0f - HEALTH_AT_START) * float(building.LeftMs) / float(BUILDINGS[building.Type].BuildMs))));
            building.LastHealth = creature->GetHealth();
        }
        building.LeftMs = std::min<uint32>(building.LeftMs, 1);
        building.FitMs = std::min<uint32>(building.FitMs, 1);
        for (TrainJob& job : building.Queue)
            job.Ms = SOLDIERS[job.Soldier].TrainMs;
        if (building.Tech != NO_TECH)
            building.TechMs = TECHS[building.Tech].Ms;
    }
}

void TanarisWar::UpdateBuildings(BattlegroundTRT& bg, uint32 diff)
{
    BattlegroundMap* map = bg.GetBgMap();
    for (uint32& alarm : _baseAlarmMs)
        alarm = alarm > diff ? alarm - diff : 0;
    for (uint32& alarm : _coreAlarmMs)
        alarm = alarm > diff ? alarm - diff : 0;

    std::vector<Player*> const enemiesOf[2] = { Fighters(bg, TEAM_HORDE), Fighters(bg, TEAM_ALLIANCE) };

    for (size_t i = 0; i < _buildings.size();)
    {
        Creature* creature = map->GetCreature(_buildings[i].Guid);
        if (!creature || !creature->IsAlive())
        {
            Building const lost = _buildings[i];
            _buildings.erase(_buildings.begin() + i);
            // The last that stands decides it; one still going up does not count.
            if (lost.Type == BUILDING_CORE && !CoresLeft(lost.Team))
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
            if (lost.FitMs)
                _commanders[lost.Commander].Supplies += float(ADDONS[lost.AddOn].Cost);
            Announce(bg, Enemy(lost.Team), Trinity::StringFormat("The {} has lost a {}!",
                lost.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", BUILDINGS[lost.Type].Name), &lost.Pos);
            if (creature && lost.Type == BUILDING_CORE)
                creature->DespawnOrUnsummon(6s);
            continue;
        }

        Building& building = _buildings[i];
        uint32 const health = creature->GetHealth();
        building.HotMs = health < building.LastHealth ? 10000 : building.HotMs > diff ? building.HotMs - diff : 0;
        if (health < building.LastHealth)
        {
            if (Building const* core = NearestCore(building.Team, building.Pos); core && core->Pos.GetExactDist2d(building.Pos) < 250.0f)
                _baseAlarmMs[building.Team] = 8000;
            if (_techTree && building.Type == BUILDING_CORE)
            {
                if (!_coreAlarmMs[building.Team])
                    Tell(bg, building.Team, Trinity::StringFormat("Your Core at {} is under attack!", MINE_NAMES[std::min<uint8>(MineAt(building.Pos), TRT_WAR_OBJECTIVES - 1)]));
                _coreAlarmMs[building.Team] = 25000;
            }
        }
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

        UpdateResearch(bg, building, diff);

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

        if (building.FitMs)
            building.FitMs -= std::min(building.FitMs, diff);
        else
        {
            size_t const atOnce = std::min<size_t>(building.Queue.size(), building.AddOn == ADDON_YARD ? 2 : 1);
            for (size_t n = 0; n < atOnce; ++n)
                building.Queue[n].Ms += diff;
            // At most one at a time leaves by the door.
            for (size_t n = 0; n < atOnce; ++n)
                if (building.Queue[n].Ms >= SOLDIERS[building.Queue[n].Soldier].TrainMs)
                {
                    HireOut(map, building, building.Queue[n]);
                    building.Queue.erase(building.Queue.begin() + n);
                    break;
                }
        }
        ++i;
    }

    // Of several Cores, the one under attack is shown, or else the weakest.
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        bool hot = false;
        _corePct[team] = 100;
        for (Building const* core : Cores(team))
            if (Creature* creature = map->GetCreature(core->Guid); creature && (core->HotMs || !hot))
            {
                uint8 const percent = uint8(std::max(1.0f, std::ceil(creature->GetHealthPct())));
                _corePct[team] = core->HotMs && !hot ? percent : std::min(_corePct[team], percent);
                hot = hot || core->HotMs;
            }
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
    for (uint8 type = BUILDING_CORE; type < BUILDING_TYPES; ++type)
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
            SendLine(player, Trinity::StringFormat("H:{}:{}:{}:{}:{}:{}:{}:{}", uint32(soldier), uint32(row.Kind), row.Cost, row.TrainMs / 1000, row.Elite ? 1 : 0,
                row.Name, row.Icon, row.About));
        }
    if (_techTree)
        for (uint8 addOn = ADDON_NONE + 1; addOn < ADDONS_END; ++addOn)
        {
            AddOnRow const& row = ADDONS[addOn];
            SendLine(player, Trinity::StringFormat("A:{}:{}:{}:{}:{}:{}:{}", uint32(addOn), uint32(row.TierAbove), row.Cost, row.Ms / 1000, row.Name, row.Icon, row.About));
        }
    if (_techTree)
        for (uint8 tech = 0; tech < TECHS_END; ++tech)
        {
            TechRow const& row = TECHS[tech];
            SendLine(player, Trinity::StringFormat("R:{}:{}:{}:{}:{}:{}:{}:{}:{}", uint32(tech), uint32(row.At), uint32(row.Tier),
                row.After == NO_TECH ? "-" : Trinity::StringFormat("{}", uint32(row.After)), row.Cost, row.Ms / 1000,
                row.Name, row.Icon, row.About));
        }
}

// B: what the side has built, for the map and the pages; its Cores only with the
// tech tree. W: what goes on in each. K: the side's tier and techs, and the Core
// that is at work on the next one, or its oldest. Each only when it has changed.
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
            if (tech || (core.empty() && !building.LeftMs))
                core = Trinity::StringFormat("K:{}:{}:{}:{}:{}", uint32(Tier(c.Team)), _techs[c.Team], id, tech, percent);
            if (!_techTree)
                continue;
        }
        BuildingRow const& row = BUILDINGS[building.Type];
        built += Trinity::StringFormat("{}{},{},{},{}", built.empty() ? "" : ";", row.Letter, int32(building.Pos.GetPositionX()),
            int32(building.Pos.GetPositionY()), id);
        for (auto const& [of, where] : c.Rallies)
            if (of == id)
                built += Trinity::StringFormat(",{},{}", int32(where.GetPositionX()), int32(where.GetPositionY()));
        if (!building.LeftMs && building.Queue.empty() && !tech && !building.AddOn)
            continue;
        std::string queue;
        for (TrainJob const& job : building.Queue)
            queue += Trinity::StringFormat("{}{}", queue.empty() ? "" : ".", uint32(job.Soldier));
        work += Trinity::StringFormat("{}{},{},{},{},{},{},{},{}", work.empty() ? "" : ";", id, building.LeftMs ? 100 - building.LeftMs * 100 / row.BuildMs : 100,
            queue.empty() ? "-" : queue, building.Queue.empty() ? 0 : std::min<uint32>(100, building.Queue.front().Ms * 100 / SOLDIERS[building.Queue.front().Soldier].TrainMs), tech, percent,
            uint32(building.AddOn), building.FitMs ? 100 - building.FitMs * 100 / ADDONS[building.AddOn].Ms : 100);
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
