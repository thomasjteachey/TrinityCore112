#ifndef CUSTOM_ARENA_LIVE_H
#define CUSTOM_ARENA_LIVE_H

#include "Define.h"
#include <string>
#include <vector>

struct Position;

// What the screen over the Gurubashi Arena shows while nobody has a video on: a battleground, an arena match, a duel or a
// fight somewhere in the world, live and from above. The realm only tells who stands where; the Mados client draws the
// picture (WorldClient/ArenaLive.cpp). Everything but the kills happens on the world thread, after the maps.
namespace ArenaLive
{
    // Twice a second. Lines for everybody who already watches; nothing while `wanted` is false.
    std::vector<std::string> Look(bool wanted, uint32 screenMap, Position const& screen, float screenSeenFrom);
    // The same scene from its beginning, for somebody who comes to watch. Empty while nothing is on.
    std::vector<std::string> Everything();
    // Another scene, please.
    void Next();
    std::string Title();
    void Register();
}

#endif
