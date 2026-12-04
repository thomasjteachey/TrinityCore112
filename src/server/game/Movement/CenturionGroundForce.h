#ifndef TRINITY_CENTURION_GROUND_FORCE_H
#define TRINITY_CENTURION_GROUND_FORCE_H

#include "Define.h"

class Unit;
struct Position;

namespace CenturionGroundForce
{
    TC_GAME_API void PullToward(Unit& target, Position const& center, float runSpeedPct,
        uint32 refreshMs, uint32 clientDurationMs);
    TC_GAME_API void PushAlong(Unit& target, float angle, float runSpeedPct, uint32 durationMs);
}

#endif
