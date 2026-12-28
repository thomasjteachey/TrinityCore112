// The melee swing rules of the Mados client (centurion-mados SwingGuardCore.h), without the client.
//   cl /std:c++17 /EHsc /I <centurion-mados checkout> test_swing_guard.cpp && test_swing_guard
// or: python test_swing_guard.py <centurion-mados checkout>
#include "WoW/Source/Object/ObjectClient/SwingGuardCore.h"
#include <cstdio>

using Track = SwingGuardCore::Track;
static int failed = 0, checked = 0;
static void Check(bool ok, const char* what) {
    checked++;
    if (!ok) { failed++; std::printf("FAIL %s\n", what); }
}

int main() {
    enum : uint32_t { Stand = 0, Death = 1, Run = 5, Stun = 14, Attack1H = 17, Attack2H = 18, CastDirected = 53, HandsClosed = 89, Unset = 0xFFFFFFFF };
    int a, b; // two models

    { // a proc's cast animation in the same frame
        SwingGuardCore g;
        g.OnCombatMessage(1000);
        Check(!g.Drop(&a, Track::Body, Attack2H, 1000.1), "the swing plays");
        Check(g.Drop(&a, Track::Body, CastDirected, 1000.5), "a cast in the same frame does not replace it");
        Check(!g.Drop(&b, Track::Body, CastDirected, 1000.5), "another unit's cast plays");
        Check(!g.Drop(&a, Track::Other, HandsClosed, 1000.5), "a hand closes round a weapon");
        Check(!g.Drop(&a, Track::Body, Unset, 1000.5), "an animation can be taken away");
        for (uint32_t id : { Stand, Death, Stun }) Check(!g.Drop(&a, Track::Body, id, 1000.6), "stand, death and stun win");
        Check(!g.Drop(&a, Track::Body, CastDirected, 1041), "a cast 41 ms later plays");
        Check(!g.Drop(&a, Track::Body, Run, 1087), "running off 87 ms later plays");
    }
    { // two real attacks in one batch: a swing and an Eviscerate
        SwingGuardCore g;
        g.OnCombatMessage(1000);
        Check(!g.Drop(&a, Track::Torso, Attack1H, 1000.1), "batch: first attack");
        Check(!g.Drop(&a, Track::Body, Attack1H, 1003), "batch: second attack plays");
    }
    { // moving: the swing is on the torso, and comes again on the body about 200 ms later
        SwingGuardCore g;
        g.OnCombatMessage(1000);
        Check(!g.Drop(&a, Track::Torso, Attack2H, 1000.1), "moving: the swing plays on the torso");
        Check(!g.Drop(&a, Track::Body, Run, 1000.4), "moving: the legs go on running");
        Check(g.Drop(&a, Track::Torso, CastDirected, 1000.6), "moving: a cast in the same frame does not replace it");
        for (double late : { 183.1, 210.7, 214.1 }) Check(g.Drop(&a, Track::Body, Attack2H, 1000.1 + late), "moving: the second showing is dropped");
        Check(!g.Drop(&a, Track::Body, Attack1H, 1200), "moving: a different attack plays");
    }
    { // the same, but a real attack arrived just before
        SwingGuardCore g;
        g.OnCombatMessage(1000);
        g.Drop(&a, Track::Torso, Attack1H, 1000.1);
        g.OnCombatMessage(1195);
        Check(!g.Drop(&a, Track::Body, Attack1H, 1200), "an attack with its own message plays");
    }
    { // a fast weapon's next swing, and one that was on the body all along
        SwingGuardCore g;
        g.OnCombatMessage(1000);
        g.Drop(&a, Track::Torso, Attack1H, 1000.1);
        Check(!g.Drop(&a, Track::Body, Attack1H, 1301), "after 300 ms it is a new swing");
        Check(!g.Drop(&a, Track::Body, Attack1H, 1501), "a repeat on the body is not the second showing");
    }
    { // more units than the table holds
        SwingGuardCore g;
        static char models[200];
        for (int i = 0; i < 200; i++) Check(!g.Drop(&models[i], Track::Body, Attack1H, 1000 + i * 0.01), "crowd: every swing plays");
        Check(g.Drop(&models[199], Track::Body, CastDirected, 1003), "crowd: the newest swings are guarded");
        Check(!g.Drop(&models[0], Track::Body, CastDirected, 1003), "crowd: the oldest are forgotten");
    }
    std::printf("%d checks, %d failed\n", checked, failed);
    return failed != 0;
}
