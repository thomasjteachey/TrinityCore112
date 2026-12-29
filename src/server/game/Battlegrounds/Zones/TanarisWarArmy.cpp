#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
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

namespace
{
    // Two digits of 36 name a soldier in the consoles' lines; from here on they
    // name a human player instead, by their place among the commanders.
    constexpr uint16 HUMAN_ID = 34 * 36;
}

// --------------------------------------------------------------------- orders

// The spot itself and the cell its flow field leads to; ground no soldier can
// reach gives the nearest that one can. False when there is none about.
bool TanarisWar::GroundAt(float x, float y, Position& place, uint16& cell) const
{
    x = std::clamp(x, FlowFields::MIN_X, FlowFields::MIN_X + FlowFields::CELL * float(FlowFields::NX - 1));
    y = std::clamp(y, FlowFields::MIN_Y, FlowFields::MIN_Y + FlowFields::CELL * float(FlowFields::NY - 1));
    cell = _fields->Entry(0, x, y);
    if (cell == FlowFields::NONE)
        return false;
    bool const reachable = cell == FlowFields::CellAt(x, y);
    place = reachable ? Position(x, y) : Position(FlowFields::CellX(cell), FlowFields::CellY(cell));
    return true;
}

// Outside every building's walls and off a mine's rock: nobody is told to stand in one.
Position TanarisWar::ClearOfBuildings(Position place) const
{
    auto const clear = [&place](Position const& of, float room)
    {
        float const away = of.GetExactDist2d(&place);
        if (away >= room)
            return;
        float const angle = away > 0.1f ? of.GetAbsoluteAngle(&place) : of.GetOrientation();
        place.m_positionX = of.GetPositionX() + std::cos(angle) * room;
        place.m_positionY = of.GetPositionY() + std::sin(angle) * room;
    };
    if (_techTree)
        for (Mine const& mine : _mines)
            if (mine.Gold > 0.0f)
                clear(mine.Pos, MINE_RADIUS + 2.0f);
    for (Building const& building : _buildings)
        clear(building.Pos, BUILDINGS[building.Type].Radius + (building.Type == BUILDING_CORE || building.Type == BUILDING_CANNON ? 0.0f : 2.0f));
    return place;
}

// A spot for each around the place they are sent to: ranks across the way they
// come, fighters in front, healers behind, and within a rank whoever is on the
// left now stays on the left, so they do not cross.
std::vector<Position> TanarisWar::Formation(std::vector<WarUnit const*> const& units, UnitOrder const& order) const
{
    std::vector<Position> from, spots(units.size(), order.Place);
    float fromX = 0.0f, fromY = 0.0f;
    for (WarUnit const* unit : units)
    {
        // where it will be by then: its last order's place, if that is one
        UnitOrder const& last = unit->Queue.empty() ? unit->Current : unit->Queue.back();
        from.push_back(unit->Queue.empty() || last.Order == TRT_WAR_ORDER_FOLLOW || last.Order == TRT_WAR_ORDER_TARGET ? unit->LastPos : last.Place);
        fromX += from.back().GetPositionX() / float(units.size());
        fromY += from.back().GetPositionY() / float(units.size());
    }
    float const facing = std::atan2(order.Place.GetPositionY() - fromY, order.Place.GetPositionX() - fromX);
    float const aheadX = std::cos(facing), aheadY = std::sin(facing);
    auto left = [&](size_t i) { return -(from[i].GetPositionX() - fromX) * aheadY + (from[i].GetPositionY() - fromY) * aheadX; };

    std::vector<size_t> file(units.size());
    for (size_t i = 0; i < file.size(); ++i)
        file[i] = i;
    std::stable_sort(file.begin(), file.end(), [&units](size_t a, size_t b) { return units[a]->Kind < units[b]->Kind; });
    size_t const wide = std::clamp<size_t>(size_t(std::ceil(std::sqrt(float(units.size()) * 2.0f))), 1, 8);
    size_t const ranks = (units.size() + wide - 1) / wide;
    for (size_t rank = 0; rank < ranks; ++rank)
    {
        size_t const first = rank * wide, last = std::min(first + wide, file.size());
        std::sort(file.begin() + first, file.begin() + last, [&left](size_t a, size_t b) { return left(a) > left(b); });
        for (size_t i = first; i < last; ++i)
        {
            float const ahead = (float(ranks - 1) / 2.0f - float(rank)) * RANK_SPACING;
            float const side = (float(last - first - 1) / 2.0f - float(i - first)) * RANK_SPACING;
            Position spot(order.Place.GetPositionX() + aheadX * ahead - aheadY * side, order.Place.GetPositionY() + aheadY * ahead + aheadX * side);
            // on a cliff's edge the rank closes up instead
            uint16 cell;
            Position ground;
            if (!GroundAt(spot.GetPositionX(), spot.GetPositionY(), ground, cell) || ground.GetExactDist2d(&spot) > 1.0f)
                spot.Relocate((spot.GetPositionX() + order.Place.GetPositionX() * 3.0f) / 4.0f, (spot.GetPositionY() + order.Place.GetPositionY() * 3.0f) / 4.0f);
            spots[file[i]] = ClearOfBuildings(spot);
        }
    }
    return spots;
}

void TanarisWar::Begin(WarUnit& unit, UnitOrder const& order)
{
    unit.Current = order;
    unit.OnLeg = false;
    unit.IdleMs = 0;
    // Called away from a fight, a soldier goes; PickTarget finds it a new one.
    unit.Target.Clear();
    Player* bot = ObjectAccessor::FindPlayer(unit.Guid);
    if (bot && bot->IsAlive())
        unit.LastPos = bot->GetPosition();
    unit.Post = unit.LastPos;
    if (order.Order == TRT_WAR_ORDER_PATROL)
        unit.Current.Back = unit.LastPos;
    if (order.Order != TRT_WAR_ORDER_STOP && order.Order != TRT_WAR_ORDER_HOLD)
        return;
    unit.Current.Place = unit.LastPos;
    if (bot && bot->IsAlive() && !bot->HasUnitState(UNIT_STATE_CONTROLLED | UNIT_STATE_CHARGING | UNIT_STATE_JUMPING))
    {
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        // no client of its own to say that it has stopped
        bot->RemoveUnitMovementFlag(MOVEMENTFLAG_MASK_MOVING);
    }
}

// What it was doing is done.
void TanarisWar::NextOrder(WarUnit& unit)
{
    UnitOrder next;
    if (!unit.Queue.empty())
    {
        next = unit.Queue.front();
        unit.Queue.erase(unit.Queue.begin());
    }
    Begin(unit, next);
}

void TanarisWar::Command(uint8 commander, std::vector<uint16> const& soldiers, UnitOrder order, bool queued)
{
    std::vector<WarUnit*> units;
    for (WarUnit& unit : _units)
        if (unit.Commander == commander && std::find(soldiers.begin(), soldiers.end(), unit.Id) != soldiers.end())
            units.push_back(&unit);
    if (units.empty())
        return;

    bool const goes = order.Order == TRT_WAR_ORDER_MOVE || order.Order == TRT_WAR_ORDER_ATTACK || order.Order == TRT_WAR_ORDER_PATROL;
    std::vector<Position> spots;
    if (goes)
    {
        if (!GroundAt(order.Place.GetPositionX(), order.Place.GetPositionY(), order.Place, order.Cell))
            return;
        spots = Formation(std::vector<WarUnit const*>(units.begin(), units.end()), order);
    }
    for (size_t i = 0; i < units.size(); ++i)
    {
        UnitOrder own = order;
        if (goes)
            own.Place = spots[i];
        WarUnit& unit = *units[i];
        if (!queued)
            unit.Queue.clear();
        // Nothing to finish first: these last until something else is said.
        bool const endless = unit.Current.Order == TRT_WAR_ORDER_STOP || unit.Current.Order == TRT_WAR_ORDER_HOLD ||
            unit.Current.Order == TRT_WAR_ORDER_FOLLOW || unit.Current.Order == TRT_WAR_ORDER_PATROL;
        if (!queued || (endless && unit.Queue.empty()))
            Begin(unit, own);
        else if (unit.Queue.size() < ORDER_QUEUE_CAP)
            unit.Queue.push_back(own);
    }
    _ordersFresh = true;
}

// A squad's standing order, for one soldier.
void TanarisWar::Obey(WarUnit& unit, StandingOrder const& standing) const
{
    UnitOrder order;
    order.Order = standing.Order;
    if (standing.Order == TRT_WAR_ORDER_ATTACK)
    {
        order.Objective = standing.Objective;
        Site const& site = SITES[standing.Objective];
        float const angle = float(unit.Slot) * 2.4f, spread = 6.0f + float(unit.Slot % 4) * 3.0f;
        GroundAt(site.X + std::cos(angle) * spread, site.Y + std::sin(angle) * spread, order.Place, order.Cell);
        order.Cell = FlowFields::CellAt(site.X, site.Y);
        order.Place = ClearOfBuildings(order.Place);
    }
    unit.Queue.clear();
    Begin(unit, order);
}

void TanarisWar::GiveOrder(uint8 commander, uint8 kindMask, TanarisWarOrder order, uint8 objective)
{
    StandingOrder standing;
    standing.Order = order;
    standing.Objective = objective;
    for (uint8 kind = 0; kind < TRT_WAR_KINDS; ++kind)
        if (kindMask & (1 << kind))
            _commanders[commander].Orders[kind] = standing;

    // Those already at it are left alone, so that an order can be repeated.
    std::vector<uint16> soldiers;
    for (WarUnit const& unit : _units)
        if (unit.Commander == commander && (kindMask & (1 << unit.Kind)) &&
            (unit.Current.Order != order || (order == TRT_WAR_ORDER_ATTACK && unit.Current.Objective != objective)))
            soldiers.push_back(unit.Id);
    UnitOrder given;
    given.Order = order;
    if (order == TRT_WAR_ORDER_ATTACK)
    {
        given.Objective = objective;
        given.Place = Position(SITES[objective].X, SITES[objective].Y);
    }
    Command(commander, soldiers, given, false);
}

// ----------------------------------------------------- what the consoles say

namespace
{
    std::string Digits36(uint32 value, uint8 digits)
    {
        std::string text(digits, '0');
        for (uint8 i = digits; i-- > 0; value /= 36)
            text[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[value % 36];
        return text;
    }

    Optional<uint32> FromDigits36(std::string_view text)
    {
        uint32 value = 0;
        for (char const c : text)
        {
            if (c >= '0' && c <= '9')
                value = value * 36 + uint32(c - '0');
            else if (c >= 'A' && c <= 'Z')
                value = value * 36 + uint32(c - 'A') + 10;
            else
                return {};
        }
        return value;
    }

    // Two yards a step from the field's south-east corner.
    std::string PlaceCode(Position const& pos)
    {
        return Digits36(uint32(std::clamp((pos.GetPositionX() + 9600.0f) / 2.0f, 0.0f, 1295.0f)), 2) +
            Digits36(uint32(std::clamp((pos.GetPositionY() + 4700.0f) / 2.0f, 0.0f, 1295.0f)), 2);
    }

    std::string HealthCode(Unit const* unit)
    {
        return Digits36(unit->IsAlive() ? std::min<uint32>(uint32(std::ceil(std::max(1.0f, unit->GetHealthPct()) * 0.35f)), 35) : 0, 1);
    }

    // What it was hired as and its class in one digit, then its health.
    std::string LooksCode(Player const* player, uint8 kind)
    {
        return Digits36(kind * 12 + player->GetClass(), 1) + HealthCode(player);
    }
}

// CMD:<order>:<1 queued | 0>:<x>:<y>:<target>:<soldiers, two digits each>
//   orders: M move, A attack-move, T attack the target, H hold, S stop,
//   P patrol, F follow; targets: e<soldier or player>, p<peon>, b<building>,
//   k the enemy Core where each side has only one. Nothing in it is taken on trust: the soldiers must be the
//   commander's, the place on the field and the target in sight.
char const* TanarisWar::HandleCommand(uint8 commander, std::vector<std::string_view> const& parts)
{
    if (parts.size() != 7 || parts[1].size() != 1 || parts[6].empty() || parts[6].size() % 2 || ++_commanders[commander].Commands > COMMANDS_A_SECOND)
        return nullptr;

    UnitOrder order;
    switch (parts[1][0])
    {
        case 'M': order.Order = TRT_WAR_ORDER_MOVE; break;
        case 'A': order.Order = TRT_WAR_ORDER_ATTACK; break;
        case 'T': order.Order = TRT_WAR_ORDER_TARGET; break;
        case 'H': order.Order = TRT_WAR_ORDER_HOLD; break;
        case 'S': order.Order = TRT_WAR_ORDER_STOP; break;
        case 'P': order.Order = TRT_WAR_ORDER_PATROL; break;
        case 'F': order.Order = TRT_WAR_ORDER_FOLLOW; break;
        default: return nullptr;
    }

    if (order.Order == TRT_WAR_ORDER_MOVE || order.Order == TRT_WAR_ORDER_ATTACK || order.Order == TRT_WAR_ORDER_PATROL)
    {
        Optional<int32> const x = Trinity::StringTo<int32>(parts[3]);
        Optional<int32> const y = Trinity::StringTo<int32>(parts[4]);
        if (!x || !y)
            return nullptr;
        if (!GroundAt(float(*x), float(*y), order.Place, order.Cell))
            return "Your soldiers cannot get there.";
    }
    else if (order.Order == TRT_WAR_ORDER_TARGET)
    {
        TeamId const team = _commanders[commander].Team;
        std::string_view const what = parts[5];
        if (what.empty())
            return nullptr;
        if (what[0] == 'e')
        {
            Optional<uint32> const id = FromDigits36(what.substr(1));
            if (!id)
                return nullptr;
            for (WarUnit const& unit : _units)
                if (unit.Id == *id && unit.Team != team && *id < HUMAN_ID)
                    order.Target = unit.Guid;
            if (*id >= HUMAN_ID && *id - HUMAN_ID < _commanders.size() && _commanders[*id - HUMAN_ID].Team != team)
                order.Target = _commanders[*id - HUMAN_ID].Guid;
            Player* enemy = order.Target.IsEmpty() ? nullptr : ObjectAccessor::FindPlayer(order.Target);
            if (!enemy || !enemy->IsAlive() || enemy->HasStealthAura() || enemy->HasInvisibilityAura() || !Sees(team, enemy->GetPosition()))
                return "That enemy is out of sight.";
            order.Place = enemy->GetPosition();
        }
        else if (what[0] == 'p')
        {
            Optional<uint32> const id = FromDigits36(what.substr(1));
            auto const peon = std::find_if(_peons.begin(), _peons.end(), [&id, team](Peon const& other) { return id && other.Id == *id && other.Team != team; });
            if (peon == _peons.end() || !Sees(team, peon->LastPos))
                return "That peon is out of sight.";
            order.Target = peon->Guid;
            order.Place = peon->LastPos;
        }
        else
        {
            Optional<uint32> const id = what == "k" ? Optional<uint32>(0) : what[0] == 'b' ? Trinity::StringTo<uint32>(what.substr(1)) : Optional<uint32>();
            for (Building const& building : _buildings)
                if (id && building.Team != team && (*id ? building.Guid.GetCounter() == *id : building.Type == BUILDING_CORE))
                {
                    order.Target = building.Guid;
                    order.Place = building.Pos;
                }
            if (order.Target.IsEmpty())
                return nullptr;
        }
        order.Cell = _fields->Entry(0, order.Place.GetPositionX(), order.Place.GetPositionY());
    }

    std::vector<uint16> soldiers;
    for (size_t i = 0; i + 1 < parts[6].size(); i += 2)
        if (Optional<uint32> const id = FromDigits36(parts[6].substr(i, 2)))
            soldiers.push_back(uint16(*id));
    Command(commander, soldiers, order, parts[2] == "1");
    return nullptr;
}

// RALLY:<building>:<x>:<y> new soldiers from there gather here; RALLY:<building>
// they come to their commander again.
char const* TanarisWar::HandleRally(uint8 commander, std::vector<std::string_view> const& parts)
{
    Commander& c = _commanders[commander];
    Optional<uint32> const id = parts.size() == 2 || parts.size() == 4 ? Trinity::StringTo<uint32>(parts[1]) : Optional<uint32>();
    if (!id || ++c.Commands > COMMANDS_A_SECOND || std::none_of(_buildings.begin(), _buildings.end(), [&](Building const& building)
        {
            return building.Team == c.Team && building.Type != BUILDING_CORE && building.Guid.GetCounter() == *id;
        }))
        return nullptr;

    Position where;
    if (parts.size() == 4)
    {
        Optional<int32> const x = Trinity::StringTo<int32>(parts[2]);
        Optional<int32> const y = Trinity::StringTo<int32>(parts[3]);
        uint16 cell;
        if (!x || !y)
            return nullptr;
        if (!GroundAt(float(*x), float(*y), where, cell))
            return "Your soldiers cannot get there.";
    }
    c.Rallies.erase(std::remove_if(c.Rallies.begin(), c.Rallies.end(), [&id](auto const& rally) { return rally.first == *id; }), c.Rallies.end());
    if (parts.size() == 4)
        c.Rallies.emplace_back(*id, where);
    return nullptr;
}

// WORK:<mine>:<peons, two digits each>   they dig there from now on. What one
// carries it takes along. Any commander of the side may send them.
char const* TanarisWar::HandleWork(BattlegroundMap* map, uint8 commander, std::vector<std::string_view> const& parts)
{
    if (!_techTree || parts.size() != 3 || parts[2].size() % 2 || ++_commanders[commander].Commands > COMMANDS_A_SECOND)
        return nullptr;
    TeamId const team = _commanders[commander].Team;
    Optional<uint8> const mine = Trinity::StringTo<uint8>(parts[1]);
    if (!mine || *mine >= TRT_WAR_OBJECTIVES)
        return nullptr;

    std::vector<Peon*> sent;
    for (size_t i = 0; i + 1 < parts[2].size(); i += 2)
        if (Optional<uint32> const id = FromDigits36(parts[2].substr(i, 2)))
            for (Peon& peon : _peons)
                if (peon.Id == *id && peon.Team == team && peon.Mine != *mine && std::find(sent.begin(), sent.end(), &peon) == sent.end())
                    sent.push_back(&peon);
    if (sent.empty())
        return nullptr;

    Building const* core = CoreAt(*mine);
    if (!core || core->Team != team)
        return "Peons bring their gold to a Core beside the mine. Build one there first.";
    if (core->LeftMs)
        return "The Core at that mine is not finished yet.";
    if (_mines[*mine].Gold <= 0.0f)
        return "There is no gold left in that mine.";

    uint8 there = PeonsAt(team, *mine, true);
    for (Peon* peon : sent)
    {
        if (there++ >= PEONS_A_MINE)
            return peon == sent.front() ? "Eight peons work at that mine: there is no room for more."
                : "Eight peons can work at one mine: the others stay where they are.";
        peon->Lane = FreeLane(team, *mine);
        peon->Mine = *mine;
        peon->WorkMs = 0;
        peon->Sent = false;
        if (Creature* creature = map->GetCreature(peon->Guid))
            creature->SetEmoteState(EMOTE_ONESHOT_NONE);
    }
    return nullptr;
}

char TanarisWar::LetterOf(BuildingType type)
{
    return BUILDINGS[type].Letter;
}

// U:<part><parts>:<soldier>... their commander's soldiers, nine letters each: its
//   name (two digits of 36), the place (two and two, in steps of two yards from
//   -9600 -4700), kind * 12 + class, health in 35ths, its order's letter, small
//   when it fights
// V:, E: likewise the side's other soldiers and players, and the enemy's that the
//   side sees; eight letters, without the order
// Y:, Z: likewise the side's peons and the enemy's that it sees; eight letters,
//   and for kind and class: its mine, 11 for none, and 12 more when it carries gold
// G: the enemy's buildings the side sees, as in B:
// C:<id>,<health %>,<0 | 1 under attack | 2 going up>;... the Cores, the
//   enemy's as far as the side sees them; only with the tech tree
void TanarisWar::SendSoldiers(BattlegroundTRT& bg)
{
    struct Figure { TeamId Team; uint8 Commander; Player* Who; std::string Text; std::string Doing; };
    std::vector<Figure> figures;
    BattlegroundMap* map = bg.GetBgMap();
    for (WarUnit const& unit : _units)
    {
        Player* bot = ObjectAccessor::GetPlayer(map, unit.Guid);
        if (!bot || (unit.Hired && unit.DeadMs))
            continue;
        char letter = "HFAMTSP"[unit.Current.Order];
        if (!unit.Target.IsEmpty())
            letter += 'a' - 'A';
        figures.push_back({ unit.Team, unit.Commander, bot, Digits36(unit.Id, 2) + PlaceCode(bot->GetPosition()) + LooksCode(bot, unit.Kind), std::string(1, letter) });
    }
    for (size_t i = 2; i < _commanders.size(); ++i)
        if (Player* player = _commanders[i].Present ? ObjectAccessor::GetPlayer(map, _commanders[i].Guid) : nullptr)
            figures.push_back({ _commanders[i].Team, uint8(i), player, Digits36(HUMAN_ID + uint32(i), 2) + PlaceCode(player->GetPosition()) + LooksCode(player, 0), "" });

    std::vector<std::string> peons;
    for (Peon const& peon : _peons)
    {
        Creature* creature = map->GetCreature(peon.Guid);
        peons.push_back(!creature ? "" : Digits36(peon.Id, 2) + PlaceCode(peon.LastPos) +
            Digits36((peon.Mine == TRT_WAR_NO_MINE ? 11 : peon.Mine) + (peon.Load > 0.0f ? 12 : 0), 1) + HealthCode(creature));
    }

    for (size_t i = 2; i < _commanders.size(); ++i)
    {
        Commander& c = _commanders[i];
        Player* player = c.Present ? ObjectAccessor::FindPlayer(c.Guid) : nullptr;
        if (!player)
            continue;

        std::array<std::vector<std::string>, 5> lines;
        for (size_t n = 0; n < peons.size(); ++n)
            if (!peons[n].empty() && (_peons[n].Team == c.Team || Sees(c.Team, _peons[n].LastPos)))
                lines[_peons[n].Team == c.Team ? 3 : 4].push_back(peons[n]);
        for (Figure const& figure : figures)
        {
            if (figure.Who == player)
                continue;
            if (figure.Team != c.Team)
            {
                if (figure.Who->IsAlive() && !figure.Who->HasStealthAura() && !figure.Who->HasInvisibilityAura() && Sees(c.Team, figure.Who->GetPosition()))
                    lines[2].push_back(figure.Text);
            }
            else if (figure.Commander == i && !figure.Doing.empty())
                lines[0].push_back(figure.Text + figure.Doing);
            else
                lines[1].push_back(figure.Text);
        }
        for (size_t kind = 0; kind < lines.size(); ++kind)
        {
            std::string all;
            for (std::string const& figure : lines[kind])
                all += figure;
            if (all == c.LastSoldiers[kind])
                continue;
            // an addon message holds some 250 letters; an empty list is sent once
            size_t const each = 24, parts = std::min<size_t>(9, std::max<size_t>(1, (lines[kind].size() + each - 1) / each));
            for (size_t part = 0; part < parts; ++part)
            {
                std::string line = Trinity::StringFormat("{}:{}{}:", "UVEYZ"[kind], part + 1, parts);
                for (size_t n = part * each; n < std::min((part + 1) * each, lines[kind].size()); ++n)
                    line += lines[kind][n];
                SendLine(player, line);
            }
            c.LastSoldiers[kind] = all.empty() ? std::string(1, '-') : all;
        }

        std::string built = "G:";
        for (Building const& building : _buildings)
            if (building.Team != c.Team && (_techTree || building.Type != BUILDING_CORE) && Sees(c.Team, building.Pos))
                built += Trinity::StringFormat("{}{},{},{},{}", built.size() > 2 ? ";" : "", LetterOf(building.Type),
                    int32(building.Pos.GetPositionX()), int32(building.Pos.GetPositionY()), building.Guid.GetCounter());
        if (built != c.LastEnemyBuildings)
        {
            SendLine(player, built);
            c.LastEnemyBuildings = built;
        }

        if (!_techTree)
            continue;
        std::string cores = "C:";
        for (Building const& building : _buildings)
            if (Creature const* core = building.Type == BUILDING_CORE && (building.Team == c.Team || Sees(c.Team, building.Pos)) ? map->GetCreature(building.Guid) : nullptr)
                cores += Trinity::StringFormat("{}{},{},{}", cores.size() > 2 ? ";" : "", building.Guid.GetCounter(), uint32(std::ceil(core->GetHealthPct())),
                    building.LeftMs ? 2 : building.HotMs ? 1 : 0);
        if (cores != c.LastCores)
        {
            SendLine(player, cores);
            c.LastCores = cores;
        }
    }
}

// ------------------------------------------------------------------ fighting

// The nearest enemy fighter in reach; with none, the nearest peon, then the nearest structure.
Unit* TanarisWar::PickTarget(BattlegroundTRT& bg, Unit* source, TeamId team, float range, std::vector<Player*> const& enemies, BuildingsHit hits) const
{
    Unit* best = nullptr;
    float bestDistance = range;
    auto consider = [&](Unit* unit)
    {
        float const distance = source->GetDistance(unit);
        if (distance > bestDistance || !source->IsValidAttackTarget(unit))
            return;
        best = unit;
        bestDistance = distance;
    };

    for (Player* player : enemies)
        if (source->GetExactDist2d(player) <= range + 15.0f && source->CanSeeOrDetect(player))
            consider(player);
    if (best)
        return best;
    BattlegroundMap* map = bg.GetBgMap();
    auto const peons = [&]()
    {
        for (Peon const& peon : _peons)
            if (peon.Team != team)
                if (Creature* creature = map->GetCreature(peon.Guid); creature && creature->IsAlive() && source->GetExactDist2d(creature) <= range + 5.0f)
                    consider(creature);
    };
    // Whoever came for the Core sees to the peons once it can do nothing about that.
    if (hits != HITS_CORE)
        peons();
    if (best || hits == HITS_NONE)
        return best;
    for (Building const& building : _buildings)
        if (building.Team != team && (hits == HITS_ALL || building.Type == BUILDING_CORE || building.Type == BUILDING_CANNON) && source->GetExactDist2d(&building.Pos) <= range + 50.0f)
            if (Creature* creature = map->GetCreature(building.Guid); creature && creature->IsAlive())
                consider(creature);
    if (!best && hits == HITS_CORE)
        peons();
    return best;
}

void TanarisWar::Shoot(Creature* source, Unit* target, float damagePerLevel) const
{
    int32 const damage = std::max<int32>(1, int32(std::lround(damagePerLevel * float(source->GetLevel()) * frand(0.9f, 1.1f))));
    source->CastSpell(target, TRT_WAR_SPELL_SHOT, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(damage - 1));
}

// ------------------------------------------------------------------- soldiers

void TanarisWar::Muster(Player* bot, uint8 kind, uint8 commander, bool hired)
{
    WarUnit unit;
    unit.Guid = bot->GetGUID();
    unit.Kind = kind;
    unit.Team = _commanders[commander].Team;
    unit.Commander = commander;
    unit.Slot = _nextSlot++;
    unit.Hired = hired;
    unit.LastPos = bot->GetPosition();
    do
        unit.Id = _nextId = uint16(_nextId % (HUMAN_ID - 1) + 1);
    while (std::any_of(_units.begin(), _units.end(), [&unit](WarUnit const& other) { return other.Id == unit.Id; }));
    Obey(unit, _commanders[commander].Orders[kind]);
    _units.push_back(unit);
    _ordersFresh = true;
}

void TanarisWar::RecruitArrived(uint32 id, Player* bot)
{
    auto const itr = std::find_if(_recruits.begin(), _recruits.end(), [id](TanarisWarRecruit const& recruit) { return recruit.Id == id; });
    if (itr == _recruits.end())
        return;
    TanarisWarRecruit const recruit = *itr;
    _recruits.erase(itr);
    Muster(bot, recruit.Kind, recruit.Commander, true);
    _units.back().Soldier = recruit.Soldier;

    // Off to the rally point of the building it came out of, if it has one.
    Building const* from = nullptr;
    for (Building const& building : _buildings)
        if (building.Team == recruit.Team && building.Type != BUILDING_CORE &&
            (!from || building.Pos.GetExactDist2d(&recruit.Where) < from->Pos.GetExactDist2d(&recruit.Where)))
            from = &building;
    if (from)
        for (auto const& [of, where] : _commanders[recruit.Commander].Rallies)
            if (of == from->Guid.GetCounter())
            {
                WarUnit& unit = _units.back();
                UnitOrder order;
                order.Order = TRT_WAR_ORDER_ATTACK;
                if (GroundAt(where.GetPositionX() + std::cos(unit.Slot * 2.4f) * (2.0f + float(unit.Slot % 8) * 1.5f),
                    where.GetPositionY() + std::sin(unit.Slot * 2.4f) * (2.0f + float(unit.Slot % 8) * 1.5f), order.Place, order.Cell))
                    Begin(unit, order);
            }
}

void TanarisWar::Enlist(Player* bot, uint8 kind)
{
    TeamId const team = bot->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE;
    uint8 commander = uint8(team);
    for (size_t i = 2; i < _commanders.size(); ++i)
        if (_commanders[i].Present && _commanders[i].Team == team)
        {
            commander = uint8(i);
            break;
        }
    Muster(bot, kind, commander, false);
}

void TanarisWar::Reinforce(Player* player, bool enemy, uint8 kind, uint8 count, Position const& where)
{
    // Of a bot that only stands there, the computer that plays its side.
    int32 const index = _watched ? int32(player->GetBGTeam() == HORDE ? TEAM_HORDE : TEAM_ALLIANCE) : CommanderOf(player->GetGUID());
    if (index < 0)
        return;
    TeamId const team = enemy ? Enemy(_commanders[index].Team) : _commanders[index].Team;
    for (; count; --count)
    {
        TanarisWarRecruit recruit;
        recruit.Id = _nextRecruit++;
        recruit.Soldier = kind;     // the first three rows are the kinds themselves
        recruit.Kind = kind;
        recruit.Team = team;
        recruit.Commander = enemy ? uint8(team) : uint8(index);
        recruit.Where = where;
        recruit.Where.m_positionX += frand(-8.0f, 8.0f);
        recruit.Where.m_positionY += frand(-8.0f, 8.0f);
        recruit.Where.m_positionZ = player->GetMap()->GetGridHeight(recruit.Where.GetPositionX(), recruit.Where.GetPositionY()) + 0.5f;
        _recruits.push_back(recruit);
    }
}

bool TanarisWar::IsSoldier(ObjectGuid guid) const
{
    return std::any_of(_units.begin(), _units.end(), [guid](WarUnit const& unit) { return unit.Guid == guid; });
}

std::vector<ObjectGuid> TanarisWar::TakeFallen()
{
    std::vector<ObjectGuid> fallen;
    fallen.swap(_fallen);
    return fallen;
}

bool TanarisWar::GetOrders(Player* bot, BattlegroundBotOrders& orders) const
{
    if (!_active || _over)
        return false;
    auto const itr = std::find_if(_units.begin(), _units.end(), [bot](WarUnit const& unit) { return unit.Guid == bot->GetGUID(); });
    if (itr == _units.end())
        return false;
    orders = BattlegroundBotOrders();
    orders.Post = itr->Post;
    orders.Target = itr->Target;
    orders.Retreat = itr->Hurry;
    orders.Ride = itr->Ride;
    Commander const& computer = _commanders[itr->Team];
    if (computer.Hero.Recalls && computer.Hero.Guid == itr->Guid)
        orders.RecallSpell = TRT_WAR_SPELL_POWER + TRT_WAR_POWER_RECALL;
    return true;
}

// A leg at a time, the next one given well before the last is finished so the
// column never stops between them, mounted or not (LegLength, NextLegAt). Every
// soldier keeps its own few yards off the line.
void TanarisWar::March(WarUnit& unit, Player* bot) const
{
    UnitOrder const& order = unit.Current;
    Map* map = bot->GetMap();
    float const goalX = order.Place.GetPositionX(), goalY = order.Place.GetPositionY();
    if (Dist2d(bot->GetPosition(), goalX, goalY) <= 45.0f)
    {
        unit.Post = Position(goalX, goalY, map->GetGridHeight(goalX, goalY));
        unit.OnLeg = false;
        return;
    }
    if (unit.OnLeg && bot->GetExactDist2d(&unit.Post) > NextLegAt(bot))
        return;

    Ways::Way const* way = _ways->To(order.Cell);
    uint16 cell = _fields->Entry(0, bot->GetPositionX(), bot->GetPositionY());
    if (!way || cell == FlowFields::NONE)
        return;
    // Measured along the way, so a leg around a bend ends nearer.
    for (float left = LegLength(bot); left > 0.0f && (*way)[cell] != FlowFields::NONE; cell = (*way)[cell])
        left -= FlowFields::Apart(cell, (*way)[cell]);
    float const spread = 3.0f + float(unit.Slot % 4) * 1.5f, angle = float(unit.Slot) * 2.4f;
    float const x = FlowFields::CellX(cell) + std::cos(angle) * spread;
    float const y = FlowFields::CellY(cell) + std::sin(angle) * spread;
    unit.Post = Position(x, y, map->GetGridHeight(x, y));
    unit.OnLeg = true;
}

bool TanarisWar::IsThere(WarUnit& unit, Player* bot, uint32 diff)
{
    float const away = bot->GetExactDist2d(&unit.Current.Place);
    // On the way to somewhere else it does not stop at the corner.
    if (away <= (unit.Queue.empty() ? 4.0f : 15.0f))
        return true;
    // Something may stand on its spot: near it and no longer walking is there too.
    unit.IdleMs = away <= 25.0f && !bot->isMoving() ? unit.IdleMs + diff : 0;
    return unit.IdleMs >= 2000;
}

// Where every soldier goes and what it fights, for GetOrders to hand out until
// the next pass.
void TanarisWar::UpdateUnits(BattlegroundTRT& bg, uint32 diff)
{
    BattlegroundMap* map = bg.GetBgMap();
    std::vector<Player*> const enemiesOf[2] = { Fighters(bg, TEAM_HORDE), Fighters(bg, TEAM_ALLIANCE) };

    for (size_t i = 0; i < _units.size();)
    {
        WarUnit& unit = _units[i];
        Player* bot = ObjectAccessor::GetPlayer(map, unit.Guid);
        if (!bot || (unit.Hired && unit.DeadMs >= BODY_MS))
        {
            if (bot)
                _fallen.push_back(unit.Guid);
            _units.erase(_units.begin() + i);
            continue;
        }
        ++i;
        unit.Hurry = unit.Ride = false;
        // A hired soldier that has fallen is done, though a spirit healer should
        // raise it before it is taken off the field.
        if (!bot->IsAlive() || (unit.Hired && unit.DeadMs))
        {
            unit.DeadMs += diff;
            unit.Target.Clear();
            unit.OnLeg = false;
            continue;
        }
        if (unit.DeadMs)
        {
            // Back on its feet beside the Core: its post is wherever it is now.
            unit.DeadMs = 0;
            unit.Group = 0;
            unit.Post = bot->GetPosition();
        }
        NoteMarch(unit, bot, diff);
        unit.LastPos = bot->GetPosition();

        Commander const& commander = _commanders[unit.Commander];
        Player* leader = commander.Guid.IsEmpty() ? nullptr : ObjectAccessor::GetPlayer(map, commander.Guid);
        if (leader && !leader->IsAlive())
            leader = nullptr;

        UnitOrder& order = unit.Current;
        // The enemy it hunts: gone means done, and one that has slipped out of
        // sight is looked for where it was last seen.
        Unit* prey = nullptr;
        if (order.Order == TRT_WAR_ORDER_TARGET)
        {
            prey = ObjectAccessor::GetUnit(*bot, order.Target);
            if (!prey || !prey->IsAlive())
            {
                NextOrder(unit);
                prey = nullptr;
            }
            else if (!IsBuilding(prey->GetGUID()) && (!Sees(unit.Team, prey->GetPosition()) || prey->HasStealthAura() || prey->HasInvisibilityAura()) &&
                !bot->CanSeeOrDetect(prey))
            {
                order.Order = TRT_WAR_ORDER_ATTACK;
                prey = nullptr;
            }
            else
            {
                order.Place = prey->GetPosition();
                // a new way only once it is well off the old one's end
                if (Dist2d(order.Place, FlowFields::CellX(order.Cell), FlowFields::CellY(order.Cell)) > 40.0f)
                    order.Cell = _fields->Entry(0, order.Place.GetPositionX(), order.Place.GetPositionY());
            }
        }

        bool const goes = order.Order == TRT_WAR_ORDER_MOVE || order.Order == TRT_WAR_ORDER_ATTACK || order.Order == TRT_WAR_ORDER_PATROL;
        if (goes && IsThere(unit, bot, diff))
        {
            // An attack ends in guarding the place, until something else is said.
            if (order.Order == TRT_WAR_ORDER_PATROL && unit.Queue.empty())
            {
                std::swap(order.Place, order.Back);
                order.Cell = _fields->Entry(0, order.Place.GetPositionX(), order.Place.GetPositionY());
                unit.OnLeg = false;
                unit.IdleMs = 0;
            }
            else if (order.Order == TRT_WAR_ORDER_MOVE || !unit.Queue.empty())
                NextOrder(unit);
        }

        bool const follows = order.Order == TRT_WAR_ORDER_FOLLOW;
        bool const holds = order.Order == TRT_WAR_ORDER_HOLD;
        float const reach = holds ? HOLD_REACH[unit.Kind] : UNITS[unit.Kind].Sight;

        // Who to fight. A fight is broken off when it leads too far away.
        Unit* target = unit.Target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*bot, unit.Target);
        if (target && (!target->IsAlive() || !bot->IsValidAttackTarget(target) || !bot->CanSeeOrDetect(target) ||
            bot->GetDistance(target) > (holds ? reach + 3.0f : CHASE_LEASH) ||
            (order.Order == TRT_WAR_ORDER_STOP && order.Place.GetExactDist2d(target) > CHASE_LEASH + 15.0f)))
            target = nullptr;
        if (order.Order == TRT_WAR_ORDER_MOVE || (follows && leader && bot->GetExactDist2d(leader) > FOLLOW_LEASH) ||
            (holds && bot->GetExactDist2d(&order.Place) > 8.0f))
            target = nullptr;
        else if (prey)
            target = bot->IsValidAttackTarget(prey) && bot->CanSeeOrDetect(prey) && bot->GetDistance(prey) <= CHASE_LEASH ? prey : nullptr;
        else
        {
            // What its commander is fighting comes first.
            Unit* called = follows && leader ? leader->GetVictim() : nullptr;
            if (called && called->IsAlive() && bot->IsValidAttackTarget(called) && bot->GetDistance(called) <= CHASE_LEASH)
                target = called;
            // A structure lets a soldier look up: it turns on whoever comes at it.
            else if (!target || target->GetTypeId() != TYPEID_PLAYER)
            {
                if (Unit* found = PickTarget(bg, bot, unit.Team, reach, enemiesOf[unit.Team], unit.Hits); found && (!target || found->GetTypeId() == TYPEID_PLAYER))
                    target = found;
                if (!target)
                    target = PickCampTarget(map, unit, bot, reach);
            }
            // A group fights together: whoever sees nobody takes on what the others fight.
            if (!target && unit.Group)
                target = GroupTarget(unit, bot);
        }
        unit.Target = target ? target->GetGUID() : ObjectGuid::Empty;
        if (target)
        {
            unit.OnLeg = false;     // the march starts afresh from where the fight ends
            continue;
        }

        switch (order.Order)
        {
            case TRT_WAR_ORDER_FOLLOW:
                // Ranks of five behind the commander; without one, where it last was.
                if (leader)
                {
                    float const back = 4.0f + float((unit.Slot / 5) % 4) * 3.0f;
                    float const angle = leader->GetOrientation() + float(M_PI) + (float(unit.Slot % 5) - 2.0f) * 0.35f;
                    float const x = leader->GetPositionX() + std::cos(angle) * back;
                    float const y = leader->GetPositionY() + std::sin(angle) * back;
                    unit.Post = Position(x, y, map->GetHeight(leader->GetPhaseMask(), x, y, leader->GetPositionZ() + 5.0f));
                    if (unit.Post.GetPositionZ() <= INVALID_HEIGHT)
                        unit.Post = leader->GetPosition();
                }
                break;
            case TRT_WAR_ORDER_ATTACK:
            case TRT_WAR_ORDER_MOVE:
            case TRT_WAR_ORDER_PATROL:
            case TRT_WAR_ORDER_TARGET:
            {
                if (unit.Waits)
                {
                    unit.Post = bot->GetPosition();
                    unit.OnLeg = false;
                    break;
                }
                March(unit, bot);
                bool const far = bot->GetExactDist2d(&order.Place) > RIDE_FROM;
                unit.Ride = far;
                // Told only to go, it walks out of a fight and past one.
                unit.Hurry = order.Order == TRT_WAR_ORDER_MOVE && (!far || bot->IsInCombat());
                break;
            }
            case TRT_WAR_ORDER_STOP:
            case TRT_WAR_ORDER_HOLD:
            default:
                unit.Post = order.Place;
                break;
        }
    }
}

// The match is over: nobody is sent anywhere, and nobody else is coming.
void TanarisWar::StandDown()
{
    _strikes.clear();
    _units.clear();
    _recruits.clear();
}
