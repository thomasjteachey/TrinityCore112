#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Config.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Random.h"

// ------------------------------------------------------------------- marching

// The Cores are far apart, so whoever rides in this war rides fast: players and
// soldiers of both sides alike. The setting is read again every second, and
// everybody in the saddle is told when it changes - when the match ends, too.
void TanarisWar::UpdateMountSpeed(BattlegroundTRT& bg)
{
    float const speed = _over ? 0.0f : std::clamp(sConfigMgr->GetFloatDefault("Centurion.TanarisWar.MountSpeed", 32.0f, true), 0.0f, 50.0f);
    if (speed == _mountSpeed)
        return;
    _mountSpeed = speed;
    for (auto const& entry : bg.GetPlayers())
        if (Player* player = ObjectAccessor::FindPlayer(entry.first); player && player->IsMounted() && player->FindMap() == bg.FindBgMap())
            player->UpdateSpeed(MOVE_RUN);
}

// A leg is five seconds' run and the next one comes halfway through it: orders
// are given every 0.4 s and a bot takes a new destination at most every 0.5 s,
// so a rider at 32 yards a second needs its next leg well over 30 yards early.
float TanarisWar::LegLength(Player const* bot)
{
    return std::max(80.0f, bot->GetSpeed(MOVE_RUN) * 5.0f);
}

float TanarisWar::NextLegAt(Player const* bot)
{
    return std::max(30.0f, bot->GetSpeed(MOVE_RUN) * 2.5f);
}

// Where a hire appears: in front of the door, a few yards from the others, on
// ground that joins the road. A ledge beside the door may not, and whoever
// started there would never leave it.
Position TanarisWar::DoorSpot(BattlegroundMap* map, Building const& building, float ahead) const
{
    float const o = building.Pos.GetOrientation();
    Position const road = RallyPoint(building.Team);
    G3D::Vector3 const to(road.GetPositionX(), road.GetPositionY(), map->GetGridHeight(road.GetPositionX(), road.GetPositionY()));
    // Asked for a player, because the ways of a creature may differ.
    Player const* walker = nullptr;
    for (auto const& reference : map->GetPlayers())
        if ((walker = reference.GetSource()))
            break;
    // With room on every side: beside a wall the spot itself joins the road and
    // whoever stands on it finds no way off.
    auto const joins = [&](float x, float y)
    {
        return PathGenerator(walker).IsNavMeshConnected(G3D::Vector3(x, y, map->GetGridHeight(x, y)), to);
    };
    Position spot, tight;
    bool found = false;
    for (uint8 tries = 0; tries < 16; ++tries)
    {
        float const front = ahead + frand(0.0f, 8.0f), side = frand(-8.0f, 8.0f);
        float const x = building.Pos.GetPositionX() + std::cos(o) * front - std::sin(o) * side;
        float const y = building.Pos.GetPositionY() + std::sin(o) * front + std::cos(o) * side;
        float const z = map->GetGridHeight(x, y);
        spot = Position(x, y, z + 0.5f, o);
        if (!walker)
            return spot;
        if (!joins(x, y))
            continue;
        if (joins(x + 2.0f, y) && joins(x - 2.0f, y) && joins(x, y + 2.0f) && joins(x, y - 2.0f))
            return spot;
        tight = spot;
        found = true;
    }
    if (found)
        return tight;
    TC_LOG_WARN("bg.battleground", "TanarisWar: nothing in front of the building at {:.0f} {:.0f} joins the road.",
        building.Pos.GetPositionX(), building.Pos.GetPositionY());
    return spot;
}

// How the marches go, for `.rts state`. Called before LastPos moves on.
void TanarisWar::NoteMarch(WarUnit& unit, Player const* bot, uint32 diff)
{
    if (!unit.OnLeg || bot->IsInCombat() || !unit.Target.IsEmpty())
    {
        unit.StillMs = 0;
        return;
    }
    MarchLog& log = _marches[unit.Team];
    if (!std::isfinite(_fields->Cost[0][FlowFields::CellAt(bot->GetPositionX(), bot->GetPositionY())]))
        log.LostMs += diff;
    // With nobody watching, the server moves a bot along only every second or
    // two. A pause that short is no stop: its time belongs to the next step.
    float const yards = bot->GetExactDist2d(&unit.LastPos);
    if (yards < 1.0f)
    {
        unit.StillMs += diff;
        return;
    }
    if (unit.StillMs > 2500)
        log.StoodMs += unit.StillMs;
    else
        diff += unit.StillMs;
    unit.StillMs = 0;
    (bot->IsMounted() ? log.RideYards : log.WalkYards) += yards;
    (bot->IsMounted() ? log.RideMs : log.WalkMs) += diff;
}
