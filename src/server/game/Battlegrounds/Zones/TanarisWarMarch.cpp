#include "TanarisWarField.h"

#include "BattlegroundTRT.h"
#include "Config.h"
#include "ObjectAccessor.h"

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
    // The server moves a bot along about as often as this is called, so one call
    // without a step is no stop yet: its time belongs to the next step.
    float const yards = bot->GetExactDist2d(&unit.LastPos);
    if (yards < 1.0f)
    {
        unit.StillMs += diff;
        return;
    }
    if (unit.StillMs > 1000)
        log.StoodMs += unit.StillMs;
    else
        diff += unit.StillMs;
    unit.StillMs = 0;
    (bot->IsMounted() ? log.RideYards : log.WalkYards) += yards;
    (bot->IsMounted() ? log.RideMs : log.WalkMs) += diff;
}
