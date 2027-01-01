#ifndef CUSTOM_ARENA_LIVE_H
#define CUSTOM_ARENA_LIVE_H

#include "Define.h"
#include <string>
#include <vector>

class Player;
class Unit;
struct Position;

// What the screen over the Gurubashi Arena shows while nobody has a video on: a battleground, an arena match, a duel or a
// fight somewhere in the world, live, and now and then a saved arena replay; or the replay somebody paid for. The realm tells who is in the picture, what they look like and do; the Mados client draws the
// picture (WorldClient/ArenaLive.cpp). Everything but the kills and spells happens on the world thread, after the maps.
namespace ArenaLive
{
    // The replay whose turn it is in the queue, its last seconds, from that getMSTime() on; 0: none is.
    struct Paid
    {
        uint32 Replay = 0;
        uint32 Seconds = 0;
        uint32 Starts = 0;
    };
    void Play(Paid const& paid);
    // It is gone or cannot be read.
    bool Unplayable();

    // Five times a second. Lines for everybody who already watches; nothing while `wanted` is false.
    std::vector<std::string> Look(bool wanted, uint32 screenMap, Position const& screen, float screenSeenFrom);
    // The same scene from its beginning, for somebody who comes to watch. Empty while nothing is on.
    std::vector<std::string> Everything();
    // Another scene, please.
    void Next();
    // That one: the match or the duel he is in, or what he does. False: he is not to be seen.
    bool Show(Player const* player);
    // That replay next, by itself. False: there is no such one.
    bool ShowReplay(uint32 replay);
    std::string Title();
    void Register();

    // One moment of a fight as the client can set it up again: the lines of LOOK, MOVE and DO (custom_arena_live.cpp) without
    // the number of a scene. For the painter in the inns (custom_painter.cpp), and nothing to do with the screen.
    struct Still
    {
        std::vector<std::string> Looks;     // the first is the one it is a picture of
        std::string Stand;
        std::string Deeds;                  // what lasts
        std::string Moment;                 // what begins when everybody stands
        uint32 After = 0;                   // ms into that
    };
    // As somebody sees it who stands there. False: nothing good to see from that side just now.
    bool Draw(Player* star, Unit* foe, Position const& from, Still& still);
}

#endif
