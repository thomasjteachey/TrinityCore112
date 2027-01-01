/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef CUSTOM_ATMOSPHERE_H
#define CUSTOM_ATMOSPHERE_H

#include "Define.h"
#include "ObjectGuid.h"

class Player;
class Unit;

// Another sky over one person, for a while: the light of another place, its
// music, its weather. For events that want the world to feel different to
// whoever they happen to, and to nobody else.
//
// It always comes off again, whatever becomes of the event: when its time is
// up, and when the person dies, leaves the zone or the map, enters a battle-
// ground or an instance, or logs out. Nothing of it is saved, and whoever asked
// for it may be gone by then.
//
// Light: the sky, the light and the fog of any Light.dbc row, faded in over the
// zone's own. The client draws it with what it has; the rows are the same in
// every pack, so a new mood costs a number. ".mood" shows one.
//
// World thread only. Centurion.Atmosphere.Enable switches all of it.
namespace Atmosphere
{
    struct Mood
    {
        uint32 Light = 0;           // Light.dbc; 0: the zone's own
        uint32 Music = 0;           // SoundEntries.dbc; 0: the zone's own
        uint32 Sound = 0;           // heard once, as it begins
        uint32 Weather = 0;         // a WeatherState; 0: the zone's own
        float Grade = 0.0f;         // how much of it
        uint32 InMs = 4000;
        uint32 OutMs = 4000;
    };

    // Who asks. Everything of an owner can be taken off at once.
    using Owner = uint32;
    Owner NewOwner();

    // One mood at a time: a second owner has to wait until the first is done,
    // unless it insists. The same owner may change its own as it goes. False
    // when the person cannot have it now.
    bool Put(Player* person, Owner owner, Mood const& mood, uint32 seconds, bool insist = false);
    // outMs: how fast it goes; below 0, as the mood says.
    void Lift(ObjectGuid person, Owner owner, int32 outMs = -1);
    void LiftAll(Owner owner, int32 outMs = -1);
    // Whether somebody has that owner's mood over them right now.
    bool IsOver(ObjectGuid person, Owner owner);

    // --- what somebody looks like -------------------------------------------

    // Looks only: none of these do anything, show in the buff bar or reach the
    // combat log. They run out by themselves, and end with the wearer's life.
    enum Look : uint32
    {
        LOOK_GHOST          = 22650,    // pale, and see-through
        LOOK_GHOST_GREEN    = 25039,
        LOOK_GHOST_RED      = 35847,
        LOOK_WISPS          = 17327,    // small lights rising off them
        LOOK_WISPS_RED      = 36725,
        LOOK_HALF_GONE      = 44816,    // half of them is not there
        LOOK_NEARLY_GONE    = 44823
    };

    void Wear(Unit* who, Look look, uint32 seconds);
    void TakeOff(Unit* who, Look look);

    // The switch. Any thread.
    bool IsOn();

    // A sound, for one person only.
    void Play(Player* person, uint32 soundId);
}

#endif // CUSTOM_ATMOSPHERE_H
