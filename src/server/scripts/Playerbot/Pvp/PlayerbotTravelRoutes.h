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

#ifndef TRINITY_PLAYERBOT_TRAVEL_ROUTES_H
#define TRINITY_PLAYERBOT_TRAVEL_ROUTES_H

#include "Define.h"
#include "Position.h"

#include <string>
#include <vector>

class Battleground;
class Player;

namespace playerbot
{
// The ways across a battleground that draws them (Battleground::GetTravelMap):
// which way in and out of a base a flag carrier takes, where it waits for its
// own flag to come home, and the ledges everybody hops off.
//
// Nothing here ever decides that a drop looks jumpable. A bot leaves the
// navmesh only from a take-off point the battleground names, to the landing it
// names, on the arc an ordinary running jump makes, and only on the way out of
// its base or when that is shorter than the walk. Anything cleverer was tried in
// May and July 2026 and floated bots down the air or dove them through floors.
//
// This class picks; PlayerbotPvpLifecycleActions.cpp does the walking. All
// calls for one bot come from its own map's update thread.
class TravelRoutes
{
public:
    enum class LedgeState : uint8
    {
        None = 0,
        Walking,        // on its way to the take-off point, returned in walkTo
        Airborne
    };

    // Starts a hop when one is the shorter way to the destination.
    static bool TryStartLedge(Player* bot, Position const& destination);
    // Carries a started hop on: to the edge, off it, and the landing.
    static LedgeState UpdateLedge(Player* bot, Position& walkTo);
    static bool IsTakingLedge(Player const* bot);

    // The next stretch of the best way to a goal that the map has a node for.
    // False when the bot should simply walk there: no map, or nearly there.
    // A hop on the way is started here and then belongs to UpdateLedge.
    static bool NextStep(Player* bot, Position const& goal, Position& walkTo);

    // The way out of its own base: over the top, where it can mount, and off the
    // graveyard. A bot at the flag room, up on top or at the graveyard can start
    // on it, towards a place out in the field or just out.
    static bool IsAtWayOut(Player* bot);
    static bool StartWayOut(Player* bot, Position const* destination = nullptr);
    // The next stretch of it. False once it is out, or has somebody to fight.
    static bool NextStepOut(Player* bot, Position& walkTo);
    static bool IsLeavingBase(Player const* bot);
    static void StopLeaving(Player const* bot);
    // Somewhere on that way, feet on the ground: time to get on a mount.
    static bool MayMountOnTheWay(Player const* bot);

    // An enemy on top of the bot's base with our flag comes down off a ledge. A
    // bot that gets under it sooner than up to the carrier waits there instead
    // of running in by the tunnel while the carrier drops out behind it. Not
    // for ever: one that stays up there is gone after.
    static bool CutOffUnderLedge(Player* bot, Player const* carrier, Position& waitAt);
    static bool IsCuttingOff(Player const* bot);

    // Where an enemy carrier in its own base comes by next when it is chased,
    // the likeliest place first: the flag room under the drops when it is up
    // high, the foot of the way up when it is in the flag room. None when it is
    // not there or the battleground has no map.
    static std::vector<Position> FindTrapPosts(Player const* viewer, Player const* carrier, Position const& carrierStand);
    // The bot waits at such a post; IsCuttingOff says so for as long as this is
    // repeated.
    static void WaitInAmbush(Player const* bot, Position const& post);

    // Where a carrier waits for its own flag. In a stalemate, both flags
    // carried, that is the roof. Chased, it leads them round its base: down to
    // the balcony or the flag floor and up again.
    static Position ChooseHoldGround(Player* bot, Position const& ownFlagStand, bool stalemate);
    static void StopHolding(Player const* bot);
    // Standing on the hold ground it chose.
    static bool IsOnHoldGround(Player const* bot);
    // On its way to hold ground other than the flag room: nothing to stop for,
    // not even in the flag room.
    static bool IsChangingHoldGround(Player const* bot);

    // For .playerbot pvp ctf.
    static std::string Describe(Player const* bot);
};
}

#endif
