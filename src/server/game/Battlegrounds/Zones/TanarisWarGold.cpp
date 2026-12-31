#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Chat.h"
#include "Creature.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"

#include <algorithm>
#include <cmath>

// The economy of the tech tree: gold mines, the Cores beside them and the peons
// who walk between the two. Nothing else brings gold in.

namespace
{
    constexpr float LEG_FROM = 60.0f;           // farther than this a peon goes by the flow field
    constexpr float LEG_YARDS = 45.0f;
    constexpr float LANE_AT_MINE = 0.24f;       // radians between two peons
    constexpr float LANE_AT_CORE = 0.34f;
    constexpr uint32 STUCK_MS = 1200;
    constexpr uint32 ALARM_AGAIN_MS = 25000;
    constexpr uint32 EARNED_MS = 5000;
    constexpr uint32 SWING_MS = 1250;           // from one blow of the pick to the next
    constexpr uint32 SWING_AT = 100;
    constexpr uint32 STRIKE_AT = 700;           // the pick meets the rock
    constexpr uint32 SOUND_MINING = 3782;

    // What a peon looks like with empty hands and with gold: a display of its own,
    // or the same with something else in hand.
    struct Looks { uint32 Display; uint32 MainHand; uint32 OffHand; };
    constexpr Looks LOOKS[2][2] =
    {
        { { 585, 0, 0 }, { 18040, 0, 0 } },
        { { 10038, 1910, 0 }, { 10038, 0, 12745 } }
    };

    void Dress(Creature* creature, TeamId team, bool loaded)
    {
        Looks const& looks = LOOKS[team][loaded];
        if (creature->GetDisplayId() != looks.Display)
            creature->SetDisplayId(looks.Display);
        creature->SetVirtualItem(0, looks.MainHand);
        creature->SetVirtualItem(1, looks.OffHand);
    }

    // Standing still and turned to the rock first: turning ends the walk short of
    // the rock, and the end of a movement can cut the first blow off.
    void Dig(Creature* creature, TeamId team, Position const& rock, uint32& digMs, uint32 diff)
    {
        if (!digMs)
        {
            if (creature->isMoving())
                return;
            creature->SetFacingTo(creature->GetAbsoluteAngle(rock), true);
            digMs = 1;
            return;
        }

        uint32 const before = digMs;
        digMs += diff;
        if (team == TEAM_HORDE)
        {
            if (before == 1)
                creature->SetEmoteState(EMOTE_STATE_WORK_MINING);
            return;
        }

        // The peasant's model has no work animation and would only stand there. What
        // it has is the blow it fights with, so it is told of each one.
        auto passed = [before, digMs](uint32 at)
        {
            return (before + SWING_MS - at) / SWING_MS != (digMs + SWING_MS - at) / SWING_MS;
        };
        if (passed(SWING_AT))
            creature->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK1H);
        if (passed(STRIKE_AT))
            creature->PlayDistanceSound(SOUND_MINING);
    }

    Position Around(Position const& centre, float angle, float yards)
    {
        return Position(centre.GetPositionX() + std::cos(angle) * yards, centre.GetPositionY() + std::sin(angle) * yards,
            centre.GetPositionZ(), Position::NormalizeOrientation(angle + float(M_PI)));
    }

    Position OnGround(Map* map, Position where)
    {
        where.m_positionZ = map->GetGridHeight(where.GetPositionX(), where.GetPositionY());
        return where;
    }
}

// ----------------------------------------------------------- whose Core is where

std::vector<TanarisWar::Building const*> TanarisWar::Cores(TeamId team, bool goingUp) const
{
    std::vector<Building const*> cores;
    for (Building const& building : _buildings)
        if (building.Type == BUILDING_CORE && building.Team == team && (goingUp || !building.LeftMs))
            cores.push_back(&building);
    return cores;
}

TanarisWar::Building const* TanarisWar::NearestCore(TeamId team, Position const& to, bool goingUp) const
{
    Building const* nearest = nullptr;
    for (Building const* core : Cores(team, goingUp))
        if (!nearest || core->Pos.GetExactDist2d(to) < nearest->Pos.GetExactDist2d(to))
            nearest = core;
    return nearest;
}

uint8 TanarisWar::MineAt(Position const& pos) const
{
    if (_techTree)
        for (uint8 mine = 0; mine < TRT_WAR_OBJECTIVES; ++mine)
            if (_mines[mine].Pos.GetExactDist2d(pos) <= CORE_REACH)
                return mine;
    return TRT_WAR_NO_MINE;
}

TanarisWar::Building const* TanarisWar::CoreAt(uint8 mine) const
{
    if (_techTree && mine < TRT_WAR_OBJECTIVES)
        for (Building const& building : _buildings)
            if (building.Type == BUILDING_CORE && _mines[mine].Pos.GetExactDist2d(building.Pos) <= CORE_REACH)
                return &building;
    return nullptr;
}

uint8 TanarisWar::MinePlace(uint8 mine)
{
    return mine < 2 || mine >= TRT_WAR_OBJECTIVES ? mine : uint8(TRT_WAR_OBJECTIVES + MINE_CAMP[mine - 2]);
}

bool TanarisWar::IsGuarded(uint8 mine) const
{
    return mine >= 2 && mine < TRT_WAR_OBJECTIVES && !_camps[MINE_CAMP[mine - 2]].Cleared;
}

std::string TanarisWar::Clear(BattlegroundMap* map, Player* player, uint8 mine)
{
    int32 const commander = CommanderOf(player->GetGUID());
    if (commander < 0 && !_watched)
        return "That player is not commanding.";
    if (!IsGuarded(mine))
    {
        Building const* core = CoreAt(mine);
        Creature* creature = core ? map->GetCreature(core->Guid) : nullptr;
        if (!creature)
            return "Nothing stands at a mine of that number.";
        creature->KillSelf();
        return "";
    }
    Camp& camp = _camps[MINE_CAMP[mine - 2]];
    camp.LastBlow = _commanders[std::max<int32>(commander, 0)].Team;
    for (ObjectGuid const& guid : camp.Creatures)
        if (Creature* creature = map->GetCreature(guid))
            creature->KillSelf();
    return "";
}

TeamId TanarisWar::MineOwner(uint8 mine) const
{
    Building const* core = CoreAt(mine);
    return core ? core->Team : TEAM_NEUTRAL;
}

uint8 TanarisWar::PeonsAt(TeamId team, uint8 mine, bool inTraining) const
{
    size_t count = std::count_if(_peons.begin(), _peons.end(), [team, mine](Peon const& peon) { return peon.Team == team && peon.Mine == mine; });
    if (Building const* core = inTraining ? CoreAt(mine) : nullptr; core && core->Team == team)
        count += std::count_if(core->Queue.begin(), core->Queue.end(), [](TrainJob const& job) { return job.Soldier == SOLDIER_PEON; });
    return uint8(count);
}

// The side of the mine that faces home first, then all the way round.
bool TanarisWar::PlaceForCore(BattlegroundMap* map, uint8 commander, uint8 mine, Position& place) const
{
    if (!_techTree || mine >= TRT_WAR_OBJECTIVES)
        return false;
    Position const& at = _mines[mine].Pos;
    Building const* home = NearestCore(_commanders[commander].Team, at);
    float const toHome = home ? std::atan2(home->Pos.GetPositionY() - at.GetPositionY(), home->Pos.GetPositionX() - at.GetPositionX()) : 0.0f;
    for (float yards : { 30.0f, 34.0f, 38.0f })
        for (uint8 i = 0; i < 16; ++i)
        {
            float const angle = toHome + float((i + 1) / 2) * (i % 2 ? 1.0f : -1.0f) * float(M_PI) / 8.0f;
            Position const spot(at.GetPositionX() + std::cos(angle) * yards, at.GetPositionY() + std::sin(angle) * yards, 0.0f, Position::NormalizeOrientation(angle));
            if (!CannotBuild(map, commander, BUILDING_CORE, spot).empty())
                continue;
            place = spot;
            return true;
        }
    return false;
}

// ------------------------------------------------------------------- the mines

// Its mouth toward the Core at home, elsewhere toward the middle of the field.
void TanarisWar::SetUpMines(BattlegroundTRT& bg)
{
    BattlegroundMap* map = bg.GetBgMap();
    Creature* digger = map->GetCreature(_buildings.front().Guid);
    for (uint8 i = 0; i < TRT_WAR_OBJECTIVES; ++i)
    {
        Mine& mine = _mines[i];
        bool const atHome = i < 2;
        float const x = atHome ? HOME_MINE[i][0] : GUARDED_MINE[i - 2][0], y = atHome ? HOME_MINE[i][1] : GUARDED_MINE[i - 2][1];
        float const toX = atHome ? SITES[i].X : (SITES[0].X + SITES[1].X) / 2.0f, toY = atHome ? SITES[i].Y : (SITES[0].Y + SITES[1].Y) / 2.0f;
        // Nothing moves in a part of the field that is not loaded, and until somebody comes there it is not.
        map->LoadGrid(x, y);
        mine.Pos = OnGround(map, Position(x, y, 0.0f, std::atan2(toY - y, toX - x)));
        mine.Gold = atHome ? HOME_MINE_GOLD : MINE_GOLD;
        if (GameObject* object = digger->SummonGameObject(MINE_ENTRY, mine.Pos, QuaternionData::fromEulerAnglesZYX(mine.Pos.GetOrientation(), 0.0f, 0.0f),
            0s, GO_SUMMON_TIMED_DESPAWN))
        {
            object->setActive(true);
            mine.Object = object->GetGUID();
        }
        for (std::array<MineSeen, TRT_WAR_OBJECTIVES>& seen : _mineSeen)
            seen[i] = { atHome ? TeamId(i) : TEAM_NEUTRAL, mine.Gold, 0 };
    }

    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
        for (uint8 i = 0; i < PEONS_AT_START; ++i)
        {
            Position const& core = Cores(team).front()->Pos;
            float const angle = core.GetAbsoluteAngle(_mines[team].Pos) + (float(i) - 2.0f) * LANE_AT_CORE;
            SpawnPeon(map, team, uint8(team), OnGround(map, Around(core, angle, CORE_DROP + 2.0f)));
        }
}

void TanarisWar::UpdateMines(BattlegroundTRT& bg, uint32 diff)
{
    BattlegroundMap* map = bg.GetBgMap();
    _earnedTimer += diff;
    if (_earnedTimer >= EARNED_MS)
    {
        _earnedTimer = 0;
        for (std::array<float, 6>& earned : _earned)
        {
            std::rotate(earned.rbegin(), earned.rbegin() + 1, earned.rend());
            earned[0] = 0.0f;
        }
    }

    for (uint8 i = 0; i < TRT_WAR_OBJECTIVES; ++i)
    {
        Mine& mine = _mines[i];
        TeamId const owner = MineOwner(i);
        if (i >= 2)
            _wells[i - 2].Owner = owner;
        if (mine.Gold <= 0.0f && !mine.Object.IsEmpty())
        {
            if (GameObject* object = map->GetGameObject(mine.Object))
                object->Delete();
            mine.Object.Clear();
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
                if (owner == team || Sees(team, mine.Pos))
                    Tell(bg, team, Trinity::StringFormat("There is no more gold in {}.", MINE_NAMES[i]));
        }
        for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            if (owner == team || Sees(team, mine.Pos))
            {
                MineSeen& seen = _mineSeen[team][i];
                // Gold only falls. Warn the miners once, at the same point the computer looks for another mine.
                if (owner == team && seen.Owner == team && seen.Gold >= CORE_LASTS && mine.Gold < CORE_LASTS && mine.Gold > 0.0f)
                    Tell(bg, team, Trinity::StringFormat("Only {} gold left in {}. Check the map for your next mine.",
                        uint32(std::ceil(mine.Gold)), MINE_NAMES[i]));
                seen = { owner, mine.Gold, 0 };
            }
            else
                _mineSeen[team][i].Ms += diff;
    }

    for (uint32& alarm : _peonAlarmMs)
        alarm = alarm > diff ? alarm - diff : 0;
    for (size_t i = 0; i < _peons.size();)
    {
        Creature* creature = map->GetCreature(_peons[i].Guid);
        TeamId const team = _peons[i].Team;
        bool const lost = !creature || !creature->IsAlive();
        if ((lost || creature->GetHealth() < _peons[i].LastHealth))
        {
            Alarm(team, creature ? creature->GetPosition() : _peons[i].Goal, false);
            if (!_peonAlarmMs[team])
                Tell(bg, team, "Your peons are under attack!");
            _peonAlarmMs[team] = ALARM_AGAIN_MS;
        }
        if (lost)
        {
            _peons.erase(_peons.begin() + i);
            continue;
        }
        _peons[i].LastHealth = creature->GetHealth();
        _peons[i].LastPos = creature->GetPosition();
        Work(map, _peons[i], creature, diff);
        ++i;
    }
}

// Shared like the wells' supplies are: a bigger match pays both sides more, and
// whoever commands a side divides what it earns.
void TanarisWar::Earn(TeamId team, float gold)
{
    float const heads = float(std::max<uint8>(1, std::max(PresentCommanders(TEAM_ALLIANCE), PresentCommanders(TEAM_HORDE))));
    float const all = gold * (1.0f + 0.5f * (heads - 1.0f));
    _earned[team][0] += all;
    uint8 const own = PresentCommanders(team);
    for (uint8 i = 0; i < _commanders.size(); ++i)
        if (_commanders[i].Team == team && _commanders[i].Present)
            _commanders[i].Supplies += all / float(own) * float(Upkeep(i)) / 100.0f;
}

uint8 TanarisWar::Upkeep(uint8 commander) const
{
    uint32 army = 0;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        army += CountUnits(commander, kind, false);
    uint32 const share = army * 100 / std::max<uint32>(1, UnitCap(commander));
    for (UpkeepRow const& row : UPKEEP)
        if (share > row.Army)
            return row.Keeps;
    return 100;
}

// ------------------------------------------------------------------- the peons

void TanarisWar::OutfitPeon(Creature* creature, TeamId team) const
{
    creature->SetFaction(FACTION_OF[team]);
    if (creature->GetLevel() != _level)
        creature->SetLevel(_level);
    creature->UpdateLevelDependantStats();
    creature->SetFullHealth();
    creature->SetReactState(REACT_PASSIVE);
    creature->SetWalk(true);
    // It works whether or not anybody is there to see it.
    creature->setActive(true);
}

uint8 TanarisWar::FreeLane(TeamId team, uint8 mine) const
{
    uint32 taken = 0;
    for (Peon const& peon : _peons)
        if (peon.Team == team && peon.Mine == mine)
            taken |= uint32(1) << peon.Lane;
    // From the middle outward: straight across first.
    for (uint8 lane : { 3, 4, 2, 5, 1, 6, 0, 7 })
        if (!(taken >> lane & 1))
            return lane;
    return 0;
}

bool TanarisWar::SpawnPeon(BattlegroundMap* map, TeamId team, uint8 mine, Position const& where)
{
    Building const* core = NearestCore(team, where);
    Creature* home = core ? map->GetCreature(core->Guid) : nullptr;
    Creature* creature = home ? home->SummonCreature(PEON_ENTRY[team], where, TEMPSUMMON_CORPSE_TIMED_DESPAWN, 6s) : nullptr;
    if (!creature)
        return false;
    OutfitPeon(creature, team);
    Dress(creature, team, false);

    Peon peon;
    peon.Guid = creature->GetGUID();
    peon.Id = _nextPeonId = uint16(_nextPeonId % 1295 + 1);
    peon.Team = team;
    peon.Lane = FreeLane(team, mine);
    peon.Mine = mine;
    peon.LastHealth = creature->GetHealth();
    peon.LastPos = where;
    _peons.push_back(peon);
    return true;
}

// True once it is there. Far off it goes by the flow field to its mine, which
// ends at the Core or the mine itself.
bool TanarisWar::Walk(Peon& peon, Creature* creature, Position const& to, uint32 diff) const
{
    if (creature->GetExactDist2d(&to) < 1.5f)
    {
        peon.Sent = false;
        return true;
    }
    peon.StillMs = creature->isMoving() ? 0 : peon.StillMs + diff;
    bool const far = creature->GetExactDist2d(&to) > LEG_FROM && peon.Mine != TRT_WAR_NO_MINE;
    bool const under = peon.Sent && peon.StillMs < STUCK_MS;
    if (under && (far ? creature->GetExactDist2d(&peon.Goal) > 8.0f : peon.Goal.GetExactDist2d(to) < 1.0f))
        return false;

    Position leg = to;
    if (far)
    {
        std::vector<uint16> const& next = _fields->Next[MinePlace(peon.Mine)];
        uint16 cell = _fields->Entry(MinePlace(peon.Mine), creature->GetPositionX(), creature->GetPositionY());
        while (cell != FlowFields::NONE && next[cell] != FlowFields::NONE &&
            creature->GetExactDist2d(FlowFields::CellX(cell), FlowFields::CellY(cell)) < LEG_YARDS)
            cell = next[cell];
        if (cell != FlowFields::NONE)
            leg = Position(FlowFields::CellX(cell), FlowFields::CellY(cell));
    }
    peon.Goal = OnGround(creature->GetMap(), leg);
    peon.Sent = true;
    peon.StillMs = 0;
    // Between two mines it runs; at work it walks.
    creature->SetWalk(!far);
    creature->GetMotionMaster()->MovePoint(0, peon.Goal);
    return false;
}

void TanarisWar::Work(BattlegroundMap* map, Peon& peon, Creature* creature, uint32 diff)
{
    // Its mine is empty, or its Core has fallen: to another that has room.
    Building const* core = CoreAt(peon.Mine);
    if (!core || core->Team != peon.Team || core->LeftMs || (_mines[peon.Mine].Gold <= 0.0f && peon.Load == 0.0f))
    {
        peon.Mine = TRT_WAR_NO_MINE;
        peon.WorkMs = 0;
        peon.Sent = false;
        creature->SetEmoteState(EMOTE_ONESHOT_NONE);
        float best = std::numeric_limits<float>::max();
        for (Building const* other : Cores(peon.Team))
        {
            uint8 const mine = MineAt(other->Pos);
            float const away = creature->GetExactDist2d(&other->Pos);
            if (mine == TRT_WAR_NO_MINE || _mines[mine].Gold <= 0.0f || PeonsAt(peon.Team, mine, true) >= PEONS_A_MINE || away >= best)
                continue;
            best = away;
            peon.Mine = mine;
            core = other;
        }
        if (peon.Mine == TRT_WAR_NO_MINE)
        {
            // Nothing to do: it waits by the nearest Core for one.
            if (Building const* home = NearestCore(peon.Team, creature->GetPosition()))
                Walk(peon, creature, OnGround(map, Around(home->Pos, float(peon.Guid.GetCounter() % 16) * float(M_PI) / 8.0f, CORE_DROP + 4.0f)), diff);
            return;
        }
        // Its own number is still counted at no mine, so the lane is a free one.
        uint8 const mine = peon.Mine;
        peon.Mine = TRT_WAR_NO_MINE;
        peon.Lane = FreeLane(peon.Team, mine);
        peon.Mine = mine;
    }

    Mine& mine = _mines[peon.Mine];
    float const lane = float(peon.Lane) - float(PEONS_A_MINE - 1) / 2.0f;
    if (peon.Load > 0.0f)
    {
        // The lanes cross to the other hand here, so that nobody's path crosses another's.
        if (!Walk(peon, creature, OnGround(map, Around(core->Pos, core->Pos.GetAbsoluteAngle(mine.Pos) - lane * LANE_AT_CORE, CORE_DROP)), diff))
            return;
        Earn(peon.Team, peon.Load);
        peon.Load = 0.0f;
        Dress(creature, peon.Team, false);
        return;
    }

    if (!peon.WorkMs && !Walk(peon, creature, OnGround(map, Around(mine.Pos, mine.Pos.GetAbsoluteAngle(core->Pos) + lane * LANE_AT_MINE, MINE_RADIUS)), diff))
        return;
    if (!peon.WorkMs)
        peon.DigMs = 0;
    peon.WorkMs += diff;
    if (peon.WorkMs < PEON_DIG_MS)
    {
        Dig(creature, peon.Team, mine.Pos, peon.DigMs, diff);
        return;
    }
    peon.WorkMs = 0;
    peon.Load = std::min(PEON_LOAD, mine.Gold);
    mine.Gold -= peon.Load;
    creature->SetEmoteState(EMOTE_ONESHOT_NONE);
    if (peon.Load > 0.0f)
        Dress(creature, peon.Team, true);
}

// ------------------------------------------------------------- what is told of it

// M:<x>,<y>,<gold left>,<O own, E enemy, N nobody>,<own peons>;... the mines by
//   their numbers, the enemy's and the free ones as the side last saw them
void TanarisWar::SendMines(Player* player, Commander& c) const
{
    std::string line = "M:";
    for (uint8 i = 0; i < TRT_WAR_OBJECTIVES; ++i)
    {
        MineSeen const& seen = _mineSeen[c.Team][i];
        line += Trinity::StringFormat("{}{},{},{},{},{}", i ? ";" : "", int32(_mines[i].Pos.GetPositionX()), int32(_mines[i].Pos.GetPositionY()),
            uint32(std::ceil(seen.Gold)), i >= 2 && !_camps[MINE_CAMP[i - 2]].KnownCleared[c.Team] ? 'G' : seen.Owner == TEAM_NEUTRAL ? 'N' : seen.Owner == c.Team ? 'O' : 'E', uint32(PeonsAt(c.Team, i)));
    }
    if (line == c.LastMines)
        return;
    SendLine(player, line);
    c.LastMines = line;
}

void TanarisWar::Tell(BattlegroundTRT& bg, TeamId team, std::string const& text) const
{
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, team == TEAM_ALLIANCE ? CHAT_MSG_BG_SYSTEM_ALLIANCE : CHAT_MSG_BG_SYSTEM_HORDE, LANG_UNIVERSAL,
        ObjectGuid::Empty, ObjectGuid::Empty, text, 0);
    for (auto const& entry : bg.GetPlayers())
        if (Player* player = ObjectAccessor::FindPlayer(entry.first))
            if ((player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE) == team)
                player->SendDirectMessage(&data);
}
