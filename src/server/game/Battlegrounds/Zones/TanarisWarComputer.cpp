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

    // Two melee and two ranged to a healer; it hires whichever it is shortest of.
    constexpr float SHARE[TRT_WAR_KINDS] = { 2.0f, 2.0f, 1.0f };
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
    if (army >= uint32(_armySize) * 3 / 10 && c.Supplies >= float(CANNON_COST) && CountBuildings(team, BUILDING_CANNON) < 2)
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
    bool const assaulting = c.Orders[TRT_WAR_MELEE].Order == TRT_WAR_ORDER_ATTACK && c.Orders[TRT_WAR_MELEE].Objective == uint8(Enemy(team));
    if (army >= uint32(_armySize) * 6 / 10 || (assaulting && army >= uint32(_armySize) * 3 / 10))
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
