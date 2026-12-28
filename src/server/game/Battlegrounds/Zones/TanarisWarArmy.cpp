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
        unit.Post = unit.LastPos;
        unit.OnLeg = false;
        // Called away from a fight, a soldier goes; PickTarget finds it a new one.
        unit.Target.Clear();
    }
}

// The nearest enemy fighter in reach; with none, the nearest enemy structure.
Unit* TanarisWar::PickTarget(BattlegroundTRT& bg, Unit* source, TeamId team, float range, std::vector<Player*> const& enemies) const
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
    for (Building const& building : _buildings)
        if (building.Team != team && source->GetExactDist2d(&building.Pos) <= range + 50.0f)
            if (Creature* creature = map->GetCreature(building.Guid); creature && creature->IsAlive())
                consider(creature);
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
    unit.Orders = _commanders[commander].Orders[kind];
    unit.Anchor = unit.Post = unit.LastPos = bot->GetPosition();
    _units.push_back(unit);
}

void TanarisWar::RecruitArrived(uint32 id, Player* bot)
{
    auto const itr = std::find_if(_recruits.begin(), _recruits.end(), [id](TanarisWarRecruit const& recruit) { return recruit.Id == id; });
    if (itr == _recruits.end())
        return;
    TanarisWarRecruit const recruit = *itr;
    _recruits.erase(itr);
    Muster(bot, recruit.Kind, recruit.Commander, true);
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
    return true;
}

// A leg of up to four cells (80 yards) at a time, the next one given well before
// the last is finished so the column never stops between them, mounted or not.
// Every soldier keeps its own few yards off the line.
void TanarisWar::March(WarUnit& unit, Player* bot, uint8 objective) const
{
    Site const& site = SITES[objective];
    float const spread = 6.0f + float(unit.Slot % 4) * 3.0f;
    float const angle = float(unit.Slot) * 2.4f;
    float const goalX = site.X + std::cos(angle) * spread;
    float const goalY = site.Y + std::sin(angle) * spread;
    Map* map = bot->GetMap();

    if (Dist2d(bot->GetPosition(), goalX, goalY) <= 45.0f)
    {
        unit.Post = Position(goalX, goalY, map->GetGridHeight(goalX, goalY));
        unit.OnLeg = false;
        return;
    }
    if (unit.OnLeg && bot->GetExactDist2d(&unit.Post) > 30.0f)
        return;

    uint16 cell = _fields->Entry(objective, bot->GetPositionX(), bot->GetPositionY());
    if (cell == FlowFields::NONE)
        return;
    for (uint8 step = 0; step < 4 && _fields->Next[objective][cell] != FlowFields::NONE; ++step)
        cell = _fields->Next[objective][cell];
    float const x = FlowFields::CellX(cell) + std::cos(angle) * spread * 0.5f;
    float const y = FlowFields::CellY(cell) + std::sin(angle) * spread * 0.5f;
    unit.Post = Position(x, y, map->GetGridHeight(x, y));
    unit.OnLeg = true;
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
            unit.Post = bot->GetPosition();
        }
        unit.LastPos = bot->GetPosition();

        Commander const& commander = _commanders[unit.Commander];
        Player* leader = commander.Guid.IsEmpty() ? nullptr : ObjectAccessor::GetPlayer(map, commander.Guid);
        if (leader && !leader->IsAlive())
            leader = nullptr;
        bool const follows = unit.Orders.Order == TRT_WAR_ORDER_FOLLOW;

        // Who to fight. A fight is broken off when it leads too far away.
        Unit* target = unit.Target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*bot, unit.Target);
        if (target && (!target->IsAlive() || !bot->IsValidAttackTarget(target) || !bot->CanSeeOrDetect(target) ||
            bot->GetDistance(target) > CHASE_LEASH ||
            (unit.Orders.Order == TRT_WAR_ORDER_HOLD && unit.Anchor.GetExactDist2d(target) > CHASE_LEASH + 15.0f)))
            target = nullptr;
        if (follows && leader && bot->GetExactDist2d(leader) > FOLLOW_LEASH)
            target = nullptr;
        else
        {
            // What its commander is fighting comes first.
            Unit* called = follows && leader ? leader->GetVictim() : nullptr;
            if (called && called->IsAlive() && bot->IsValidAttackTarget(called) && bot->GetDistance(called) <= CHASE_LEASH)
                target = called;
            // A structure lets a soldier look up: it turns on whoever comes at it.
            else if (!target || target->GetTypeId() != TYPEID_PLAYER)
                if (Unit* found = PickTarget(bg, bot, unit.Team, UNITS[unit.Kind].Sight, enemiesOf[unit.Team]))
                    target = found;
        }
        unit.Target = target ? target->GetGUID() : ObjectGuid::Empty;
        if (target)
        {
            unit.OnLeg = false;     // the march starts afresh from where the fight ends
            continue;
        }

        switch (unit.Orders.Order)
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
                March(unit, bot, unit.Orders.Objective);
                break;
            case TRT_WAR_ORDER_HOLD:
            default:
                unit.Post = unit.Anchor;
                break;
        }
    }
}

// The match is over: nobody is sent anywhere, and nobody else is coming.
void TanarisWar::StandDown()
{
    _units.clear();
    _recruits.clear();
}
