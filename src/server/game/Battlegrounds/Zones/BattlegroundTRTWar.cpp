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
#include "SpellHistory.h"
#include "StringConvert.h"
#include "TemporarySummon.h"
#include "Util.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <numeric>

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
    _techTree = _techTree || sConfigMgr->GetBoolDefault("Centurion.TanarisWar.TechTree", false);
    _ways = std::make_shared<Ways>(_fields);
    _armySize = uint8(std::clamp(sConfigMgr->GetIntDefault("Centurion.TanarisWar.ArmySize", 20), 1, 40));
    // Its bots are hired, not dealt in to fill empty seats.
    bg.SetBotFillRefused(true);

    _commanders.clear();
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        Commander computer;
        computer.Team = team;
        computer.Supplies = START_SUPPLIES;
        computer.Plan = TanarisWarPlan(urand(0, TRT_WAR_PLANS - 1));
        _commanders.push_back(computer);
    }

    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        Site const& site = SITES[team];
        Site const& other = SITES[Enemy(team)];
        Position pos(site.X, site.Y, map->GetGridHeight(site.X, site.Y));
        pos.SetOrientation(std::atan2(other.Y - site.Y, other.X - site.X));
        if (!SpawnBuilding(bg, BUILDING_CORE, team, uint8(team), pos, true))
        {
            TC_LOG_ERROR("bg.battleground", "TanarisWar: a Core (creature {}) could not be spawned; the match is a deathmatch.",
                team == TEAM_ALLIANCE ? TRT_WAR_ENTRY_CORE_ALLIANCE : TRT_WAR_ENTRY_CORE_HORDE);
            return false;
        }
    }

    if (_techTree)
        SetUpMines(bg);
    else
        for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
            PlantBanner(map, well);
    SpawnCamps(bg);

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
    if (!bg.IsPlayerInBattleground(guid))
        _units.erase(std::remove_if(_units.begin(), _units.end(), [guid](WarUnit const& unit) { return unit.Guid == guid; }), _units.end());
    if (int32 const index = CommanderOf(guid); index >= 0)
    {
        _commanders[index].Present = false;
        // A seat that is given up hands its army over at once. A disconnect comes
        // through here too, still on the battleground's list: it has its minute.
        if (!bg.IsPlayerInBattleground(guid))
            _commanders[index].AwayMs = AWAY_MS;
    }
}

// For the match only.
void TanarisWar::Teach(Player* player, uint32 spell)
{
    if (player->HasSpell(spell))
        return;
    player->AddTemporarySpell(spell);
    WorldPacket data(SMSG_LEARNED_SPELL, 6);
    data << uint32(spell);
    data << uint16(0);
    player->SendDirectMessage(&data);
}

void TanarisWar::Forget(Player* player, uint32 spell)
{
    if (!player->HasSpell(spell))
        return;
    player->RemoveTemporarySpell(spell);
    if (player->HasSpell(spell))
        return;
    player->GetSpellHistory()->ResetCooldown(spell, true);
    WorldPacket data(SMSG_REMOVED_SPELL, 4);
    data << uint32(spell);
    player->SendDirectMessage(&data);
}

// The rows before the spells: the console keeps the game from announcing those as learned.
void TanarisWar::Greet(Player* player, TeamId team) const
{
    std::string line = Trinity::StringFormat("ON:{}:{}:{}:{}", uint32(team), BUILDINGS[BUILDING_WORKSHOP].Spell[team],
        BUILDINGS[BUILDING_WORKSHOP].Cost, BUILDINGS[BUILDING_CANNON].Cost);
    for (uint8 soldier : { SOLDIER_MELEE, SOLDIER_RANGED, SOLDIER_HEALER })
        line += Trinity::StringFormat(":{}", SOLDIERS[soldier].Cost);
    line += Trinity::StringFormat(":{}", uint32(_techTree));
    SendLine(player, line);
    SendTables(player, team);

    for (uint8 type = 0; type < BUILDING_TYPES; ++type)
        if (uint32 const spell = IsOffered(BuildingType(type)) ? BUILDINGS[type].Spell[team] : 0)
            Teach(player, spell);
}

void TanarisWar::Dismiss(Player* player)
{
    if (IsVirtual(player))
        return;
    for (TechRow const& row : TECHS)
        if (row.Aura)
            player->RemoveAurasDueToSpell(row.Aura);
    for (BuildingRow const& row : BUILDINGS)
        for (uint32 spell : row.Spell)
            Forget(player, spell);
    for (uint8 power = 0; power < TRT_WAR_POWERS; ++power)
        Forget(player, TRT_WAR_SPELL_POWER + power);
    player->RemoveAurasDueToSpell(TRT_WAR_SPELL_HERO);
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

void TanarisWar::Announce(BattlegroundTRT& bg, TeamId team, std::string const& text, Position const* where) const
{
    ChatMsg const type = team == TEAM_ALLIANCE ? CHAT_MSG_BG_SYSTEM_ALLIANCE
        : team == TEAM_HORDE ? CHAT_MSG_BG_SYSTEM_HORDE : CHAT_MSG_BG_SYSTEM_NEUTRAL;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, type, LANG_UNIVERSAL, ObjectGuid::Empty, ObjectGuid::Empty, text, 0);
    for (auto const& entry : bg.GetPlayers())
        if (Player* player = ObjectAccessor::FindPlayer(entry.first))
            if (!where || Sees(player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE, *where))
                player->SendDirectMessage(&data);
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
            _commanders[index].LastBuildings.clear();
            _commanders[index].LastTech.clear();
            _commanders[index].LastWork.clear();
            _commanders[index].LastEnemyBuildings.clear();
            _commanders[index].LastMines.clear();
            _commanders[index].LastSoldiers = { };
            _commanders[index].LastCores.clear();
            _commanders[index].LastHero.clear();
            _commanders[index].LastCamps.clear();
        }
        return;
    }

    std::vector<std::string_view> const parts = Trinity::Tokenize(request, ':', true);
    if (parts[0] == "CHECK" && (parts.size() == 3 || parts.size() == 4))
    {
        // A building's preview is over this spot, in tenths of a yard: the
        // answer is why it cannot stand there, or nothing when it can.
        Optional<uint8> const type = parts.size() == 4 ? Trinity::StringTo<uint8>(parts[3]) : Optional<uint8>(BUILDING_WORKSHOP);
        Optional<int32> const x = Trinity::StringTo<int32>(parts[1]);
        Optional<int32> const y = Trinity::StringTo<int32>(parts[2]);
        if (!x || !y || !type || *type >= BUILDING_TYPES || player->FindMap() != bg.FindBgMap())
            return;
        SendLine(player, "P:" + CannotBuild(bg, player, BuildingType(*type), Position(float(*x) / 10.0f, float(*y) / 10.0f, 0.0f)));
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

    std::string refused;
    // Orders and powers answer with a null text when all is well.
    auto const answer = [&refused](char const* why) { if (why) refused = why; };
    if (parts[0] == "TRAIN")
        // A console from before the buildings had a bar of their own.
        refused = "Get into one of your buildings: soldiers are hired there.";
    else if (parts[0] == "TECH" && parts.size() == 2)
    {
        Optional<uint8> const tech = Trinity::StringTo<uint8>(parts[1]);
        if (!tech)
            return;
        refused = Research(commander, *tech);
    }
    else if (parts[0] == "FIT" && parts.size() == 3)
    {
        Optional<uint32> const at = Trinity::StringTo<uint32>(parts[1]);
        Optional<uint8> const addOn = Trinity::StringTo<uint8>(parts[2]);
        if (!at || !addOn)
            return;
        refused = Fit(commander, *at, *addOn);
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
        GiveOrder(commander, *mask, order, _techTree ? MinePlace(*target) : *target);
    }
    else if (parts[0] == "CMD" || parts[0] == "RALLY")
        answer(parts[0] == "CMD" ? HandleCommand(commander, parts) : HandleRally(commander, parts));
    else if (parts[0] == "WORK")
        answer(HandleWork(bg.GetBgMap(), commander, parts));
    else if (parts[0] == "LEARN" && parts.size() == 2)
    {
        Optional<uint8> const power = Trinity::StringTo<uint8>(parts[1]);
        if (!power)
            return;
        answer(Learn(commander, *power));
    }
    else if (parts[0] == "CANNON" && parts.size() == 1)
    {
        if (!player->IsAlive() || player->FindMap() != bg.FindBgMap())
            return;
        Position pos = player->GetPosition();
        pos.m_positionX += std::cos(player->GetOrientation()) * 6.0f;
        pos.m_positionY += std::sin(player->GetOrientation()) * 6.0f;
        refused = CannotBuild(bg.GetBgMap(), commander, BUILDING_CANNON, pos);
        if (refused.empty() && !PayAndBuild(bg, commander, BUILDING_CANNON, pos))
            refused = "The cannon could not be built.";
    }

    if (!refused.empty())
        player->GetSession()->SendNotification("%s", refused.c_str());
    _commanders[commander].LastState.clear();
    _commanders[commander].LastBuildings.clear();
    _commanders[commander].LastTech.clear();
    _commanders[commander].LastWork.clear();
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
                return job.Commander == commander && SOLDIERS[job.Soldier].Kind == kind;
            });
    if (queued)
        count += std::count_if(_recruits.begin(), _recruits.end(), [commander, kind](TanarisWarRecruit const& recruit)
        {
            return recruit.Commander == commander && recruit.Kind == kind;
        });
    return uint8(count);
}

uint8 TanarisWar::CountBuildings(TeamId team, BuildingType type, bool goingUp) const
{
    return uint8(std::count_if(_buildings.begin(), _buildings.end(), [team, type, goingUp](Building const& building)
    {
        return building.Team == team && building.Type == type && (goingUp || !building.LeftMs);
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
    return uint8(_armySize / std::max<uint8>(1, PresentCommanders(_commanders[commander].Team)));
}

// A side draws two supplies a second and one more for each well it holds. More
// commanders in the match raise that for both sides alike, by the larger
// side's head count, and a side's commanders split its own draw - so a side a
// player short is not outspent.
float TanarisWar::SuppliesPerSecond(uint8 commander) const
{
    TeamId const team = _commanders[commander].Team;
    // With mines it is what the peons have brought in lately.
    if (_techTree)
        return std::accumulate(_earned[team].begin(), _earned[team].end(), 0.0f) / 30.0f / float(std::max<uint8>(1, PresentCommanders(team))) *
            float(Upkeep(commander)) / 100.0f;
    uint32 const wells = uint32(std::count_if(_wells.begin(), _wells.end(), [team](Well const& w) { return w.Owner == team; }));
    float const heads = float(std::max<uint8>(1, std::max(PresentCommanders(TEAM_ALLIANCE), PresentCommanders(TEAM_HORDE))));
    float const pool = float(2 + wells) * (1.0f + 0.5f * (heads - 1.0f));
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
            StandDown();
        }
        UpdateMountSpeed(bg);
        return;
    }

    bool second = false;
    _secondTimer += diff;
    if (_secondTimer >= 1000)
    {
        UpdateMountSpeed(bg);
        UpdateCommanders(bg, _secondTimer);
        if (_techTree)
            Equip(bg);
        _secondTimer = 0;
        second = true;
    }

    if (bg.GetStatus() == STATUS_IN_PROGRESS)
    {
        // An order just given, or the way to its goal just worked out: off they go.
        if (_ways->Collect() || _ordersFresh)
        {
            _ordersFresh = false;
            UpdateUnits(bg, 0);
        }

        _thinkTimer += diff;
        if (_thinkTimer >= THINK_MS)
        {
            uint32 const elapsed = _thinkTimer;
            _thinkTimer = 0;
            _warMs += elapsed;
            UpdateBuildings(bg, elapsed);
            if (_over)
                return;
            if (_techTree)
                UpdateMines(bg, elapsed);
            else
                UpdateWells(bg, elapsed);
            UpdateSight(bg);
            UpdateCamps(bg);
            UpdateHeroes(bg, elapsed);
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
                KeepPace(uint8(team), elapsed);
            UpdateUnits(bg, elapsed);
            SendSoldiers(bg);
        }

        if (second)
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            {
                if (_commanders[team].Present)
                    UpdateGroups(bg, uint8(team), 1000);
                else
                    _commanders[team].Groups.clear();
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
        uint32 const placed = BUILDINGS[_techTree ? BUILDING_BARRACKS : BUILDING_WORKSHOP].Spell[team];
        if (!c.Greeted || !player->HasSpell(placed))
        {
            Greet(player, team);
            c.Greeted = true;
            c.LastState.clear();
            c.LastBuildings.clear();
            c.LastTech.clear();
            c.LastWork.clear();
            c.LastEnemyBuildings.clear();
            c.LastMines.clear();
            c.LastSoldiers = { };
            c.LastHero.clear();
            c.LastCamps.clear();
        }
        c.Commands = 0;
    }

    // Until the start, everything standing takes the match's level.
    if (bg.GetStatus() == STATUS_WAIT_JOIN && level && level != _level)
    {
        _level = level;
        for (Building& building : _buildings)
            if (Creature* creature = bg.GetBgMap()->GetCreature(building.Guid))
            {
                Outfit(creature, building.Type, building.Team);
                building.LastHealth = creature->GetHealth();
            }
        for (Peon& peon : _peons)
            if (Creature* creature = bg.GetBgMap()->GetCreature(peon.Guid))
            {
                OutfitPeon(creature, peon.Team);
                peon.LastHealth = creature->GetHealth();
            }
        OutfitCamps(bg.GetBgMap());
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
                Obey(unit, _commanders[heir].Orders[unit.Kind]);
                unit.Group = 0;
            }
        for (TanarisWarRecruit& recruit : _recruits)
            if (recruit.Commander == i)
                recruit.Commander = heir;
        for (Building& building : _buildings)
        {
            if (building.Commander == i)
                building.Commander = heir;
            for (TrainJob& job : building.Queue)
                if (job.Commander == i)
                    job.Commander = heir;
            if (building.TechCommander == i)
                building.TechCommander = heir;
        }
    }

    if (!_techTree && bg.GetStatus() == STATUS_IN_PROGRESS)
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
        // Whoever held it was still looking on.
        Position const where(site.X, site.Y);
        Announce(bg, team, Trinity::StringFormat("The {} has taken {}!", team == TEAM_ALLIANCE ? "Alliance" : "Horde", site.Name), &where);
    }
}

// ------------------------------------------------------------------- commands

bool TanarisWar::GrantSupplies(Player* player, float amount)
{
    // Of two computers both get it.
    if (_watched)
        for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            _commanders[team].Supplies = std::max(0.0f, _commanders[team].Supplies + amount);
    if (_watched)
        return true;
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
    std::string wells = _techTree ? "mines:" : "wells:";
    for (uint8 i = 0; i < TRT_WAR_OBJECTIVES && _techTree; ++i)
        wells += Trinity::StringFormat(" {} ({:.0f} left, {}, {} peons);", MINE_NAMES[i], _mines[i].Gold, MineOwner(i) == TEAM_ALLIANCE ? "Alliance" :
            MineOwner(i) == TEAM_HORDE ? "Horde" : "free", MineOwner(i) == TEAM_NEUTRAL ? 0 : uint32(PeonsAt(MineOwner(i), i)));
    for (uint8 i = 0; i < TRT_WAR_WELLS && !_techTree; ++i)
        wells += Trinity::StringFormat(" {}={}{}", SITES[2 + i].Name, _wells[i].Owner == TEAM_ALLIANCE ? "Alliance" : _wells[i].Owner == TEAM_HORDE ? "Horde" : "nobody",
            _wells[i].TakingMs ? " (being taken)" : "");
    lines.push_back(wells);
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        std::string peons;
        for (Peon const& peon : _peons)
            if (Creature const* creature = peon.Team == team ? map->GetCreature(peon.Guid) : nullptr)
                peons += Trinity::StringFormat(" {:.0f},{:.0f},{:.0f} {};", creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(),
                    peon.WorkMs ? "digs" : !peon.Sent ? "stands" : Trinity::StringFormat("{:.1f} yd to go{}{}", creature->GetExactDist2d(&peon.Goal),
                        peon.Load > 0.0f ? " with gold" : "", creature->isMoving() ? "" : ", still"));
        if (!peons.empty())
            lines.push_back(Trinity::StringFormat("{} peons:{}", team == TEAM_ALLIANCE ? "Alliance" : "Horde", peons));
    }
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        MarchLog const& log = _marches[team];
        lines.push_back(Trinity::StringFormat("{} marches: {:.0f} yd ridden at {:.1f} yd/s, {:.0f} walked at {:.1f}, {} s stood still, {} s off the road",
            team == TEAM_ALLIANCE ? "Alliance" : "Horde", log.RideYards, log.RideMs ? log.RideYards * 1000.0f / float(log.RideMs) : 0.0f,
            log.WalkYards, log.WalkMs ? log.WalkYards * 1000.0f / float(log.WalkMs) : 0.0f, log.StoodMs / 1000, log.LostMs / 1000));
    }
    for (size_t i = 0; i < _commanders.size(); ++i)
    {
        Commander const& c = _commanders[i];
        lines.push_back(Trinity::StringFormat("commander {} {} {}{}: {:.0f} {}, +{:.1f}/s, {}/{}/{} melee/ranged/healers, melee's order {} {}", i,
            c.Team == TEAM_ALLIANCE ? "Alliance" : "Horde", c.Guid.IsEmpty() ? "computer" : c.Guid.ToString(), c.Present ? "" : " (absent)",
            c.Supplies, Money(), SuppliesPerSecond(uint8(i)), uint32(CountUnits(uint8(i), 0, false)), uint32(CountUnits(uint8(i), 1, false)),
            uint32(CountUnits(uint8(i), 2, false)), uint32(c.Orders[0].Order), uint32(c.Orders[0].Objective)));
        if (Player const* player = c.Present ? ObjectAccessor::FindPlayer(c.Guid) : nullptr)
            lines.push_back(Trinity::StringFormat("commander {} stands at {:.1f} {:.1f} {:.1f}, runs {:.1f} yd/s{}", i, player->GetPositionX(),
                player->GetPositionY(), player->GetPositionZ(), player->GetSpeed(MOVE_RUN), player->IsMounted() ? ", mounted" : ""));
    }
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        std::vector<Player*> const enemies = Fighters(bg, Enemy(team));
        lines.push_back(Trinity::StringFormat("{} sees {} of {} cells, {} of {} enemies", team == TEAM_ALLIANCE ? "Alliance" : "Horde",
            std::count(_sight[team].begin(), _sight[team].end(), 1), _sight[team].size(),
            std::count_if(enemies.begin(), enemies.end(), [&](Player* player) { return Sees(team, player->GetPosition()); }), enemies.size()));
    }
    for (size_t i = 0; i < _commanders.size(); ++i)
        if (Player* hero = _commanders[i].Present ? HeroOf(uint8(i)) : nullptr)
        {
            Hero const& h = _commanders[i].Hero;
            lines.push_back(Trinity::StringFormat("{} hero {}: level {} +{}, powers {}{}{}{}, {} to learn, {:.0f}% of {} health at {:.0f} {:.0f}{}", _commanders[i].Team == TEAM_ALLIANCE ? "A" : "H",
                hero->GetName(), uint32(h.Level), h.Experience, uint32(h.Ranks[0]), uint32(h.Ranks[1]), uint32(h.Ranks[2]), uint32(h.Ranks[3]), uint32(Points(h)),
                hero->GetHealthPct(), hero->GetMaxHealth(), hero->GetPositionX(), hero->GetPositionY(),
                hero->IsAlive() ? "" : Trinity::StringFormat(", back in {} s", MsUntilBack(hero) / 1000)));
        }
    for (uint8 index = 0; index < TRT_WAR_CAMPS; ++index)
    {
        std::string health;
        for (ObjectGuid const& guid : _camps[index].Creatures)
            if (Creature* creature = map->GetCreature(guid); creature && creature->IsAlive())
                health += Trinity::StringFormat(" {:.0f}%/{}{}", creature->GetHealthPct(), creature->GetMaxHealth(), creature->IsInCombat() ? "!" : "");
        lines.push_back(Trinity::StringFormat("camp {} {}: {}{}", uint32(index), SITES[TRT_WAR_OBJECTIVES + index].Name, _camps[index].Cleared ? "cleared" : "stands", health));
    }
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
        if (Commander const& c = _commanders[team]; _techTree && c.Present)
            lines.push_back(Trinity::StringFormat("{} plan: {}{}, {}, new Core at {}, next raid in {} s{}", team == TEAM_ALLIANCE ? "A" : "H", PLANS[c.Plan].Name,
                c.Struck ? ", has struck" : "", c.Saves, c.NewCore == TRT_WAR_NO_MINE ? "none" : MINE_NAMES[c.NewCore], c.RaidMs / 1000,
                _baseAlarmMs[team] ? Trinity::StringFormat(", alarm at {:.0f} {:.0f}", _alarmAt[team].GetPositionX(), _alarmAt[team].GetPositionY()) : ""));
    constexpr char const* TASKS[] = { "against", "defending", "raiding", "settling at" };
    for (Commander const& c : _commanders)
        for (Group const& group : c.Groups)
            lines.push_back(Trinity::StringFormat("{} group {}: {} of {} {} {}, {} s out, {:.0f} yd to go for the last", c.Team == TEAM_ALLIANCE ? "A" : "H",
                uint32(group.Id), std::count_if(_units.begin(), _units.end(), [&](WarUnit const& unit) { return unit.Team == c.Team && unit.Group == group.Id && !unit.DeadMs; }),
                uint32(group.Sent), group.Retreating ? "falling back from" : TASKS[group.Task], SITES[group.Objective].Name, group.OnTheWayMs / 1000, group.Rear));
    for (Building const& building : _buildings)
        if (Creature* creature = map->GetCreature(building.Guid))
            lines.push_back(Trinity::StringFormat("{} {} {:.0f}% at {:.0f} {:.0f} {:.0f}, training {}{}{}", building.Team == TEAM_ALLIANCE ? "A" : "H",
                creature->GetName(), creature->GetHealthPct(), building.Pos.GetPositionX(), building.Pos.GetPositionY(), building.Pos.GetPositionZ(),
                building.Queue.size(), building.LeftMs ? Trinity::StringFormat(", stands in {} s", building.LeftMs / 1000) : "",
                building.Tech != NO_TECH ? Trinity::StringFormat(", at work on {}", TECHS[building.Tech].Name) : ""));
    for (TanarisWarRecruit const& recruit : _recruits)
        lines.push_back(Trinity::StringFormat("{} {} recruit, waiting {} s for a bot", recruit.Team == TEAM_ALLIANCE ? "A" : "H",
            SOLDIERS[recruit.Soldier].Name, recruit.WaitedMs / 1000));
    for (WarUnit const& unit : _units)
        if (Player* bot = ObjectAccessor::GetPlayer(map, unit.Guid))
        {
            Unit* target = unit.Target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*bot, unit.Target);
            lines.push_back(Trinity::StringFormat("{} #{} of {}, {} {} (class {} level {}) {:.0f}% at {:.0f} {:.0f} {:.1f}, order {} at {:.0f} {:.0f} +{}, post {:.0f} yd off{}{}{}{}",
                unit.Team == TEAM_ALLIANCE ? "A" : "H", unit.Id, unit.Commander, UNITS[unit.Kind].Name, bot->GetName(), uint32(bot->GetClass()), uint32(bot->GetLevel()),
                bot->GetHealthPct(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                uint32(unit.Current.Order), unit.Current.Place.GetPositionX(), unit.Current.Place.GetPositionY(), unit.Queue.size(), bot->GetExactDist2d(&unit.Post),
                bot->isMoving() ? " moving" : "", bot->IsMounted() ? " mounted" : "", bot->IsAlive() ? "" : " dead",
                target ? " fighting " + std::string(target->GetName()) : std::string()));
        }
    return lines;
}

// ------------------------------------------------------------- the war panel

// S:<supplies or gold>:<a minute>:<melee>:<ranged>:<healers>:<in training>:
//   <buildings that train>:<army cap>:<own Core %>:<enemy Core %>:<wells>:<being taken>
//   :<own Cores>:<enemy Cores>:<% of its gold a commander keeps, see Upkeep>
//   a letter a well: O own, E enemy, N nobody. The Core % is that of the one
//   under attack, or else the weakest.
// M: the gold mines: SendMines (TanarisWarGold.cpp)
// D:<bearing>,<yards>;... own Core, enemy Core, the wells or the mines that are not at home; the bearing in
//   hundredths of a radian, as the world counts it (0 north, counterclockwise)
// B, W, K and the tables at the start: SendBase and SendTables (TanarisWarBase.cpp)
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
        for (uint8 well = 0; well < TRT_WAR_WELLS; ++well)
        {
            wells += side(_knownOwner[c.Team][well]);
            taking += side(Sees(c.Team, Position(SITES[2 + well].X, SITES[2 + well].Y)) ? _wells[well].Taking : TEAM_NEUTRAL);
        }
        uint8 const index = uint8(i);
        uint32 training = 0;
        std::array<uint32, TRT_WAR_KINDS> units;
        for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        {
            units[kind] = CountUnits(index, kind, false);
            training += CountUnits(index, kind, true) - units[kind];
        }
        std::string const state = Trinity::StringFormat("S:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}",
            uint32(c.Supplies), uint32(std::lround(SuppliesPerSecond(index) * 60.0f)),
            units[0], units[1], units[2], training, uint32(std::count_if(_buildings.begin(), _buildings.end(), [this, &c](Building const& building)
            {
                return building.Team == c.Team && building.Type != BUILDING_CORE && !building.LeftMs && TrainsAt(building.Type);
            })), uint32(UnitCap(index)),
            uint32(_corePct[c.Team]), uint32(_corePct[Enemy(c.Team)]), wells, taking,
            uint32(CoresLeft(c.Team)), uint32(CoresLeft(Enemy(c.Team))), _techTree ? uint32(Upkeep(index)) : 100);
        if (state != c.LastState)
        {
            SendLine(player, state);
            c.LastState = state;
        }

        SendBase(player, c);
        if (_techTree)
            SendMines(player, c);

        std::string where = "D:";
        for (uint8 slot = 0; slot < TRT_WAR_OBJECTIVES; ++slot)
        {
            Site const& site = SITES[slot == 0 ? uint8(c.Team) : slot == 1 ? uint8(Enemy(c.Team)) : slot];
            bool const mine = _techTree && slot >= 2;
            float const dx = (mine ? _mines[slot].Pos.GetPositionX() : site.X) - player->GetPositionX();
            float const dy = (mine ? _mines[slot].Pos.GetPositionY() : site.Y) - player->GetPositionY();
            where += Trinity::StringFormat("{}{},{}", slot ? ";" : "", int32(std::lround(std::atan2(dy, dx) * 100.0f)),
                uint32(std::lround(std::hypot(dx, dy))));
        }
        SendLine(player, where);
        SendHero(player, index);
    }

    bg.UpdateWarWorldStates();
}
