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

#ifndef TRINITY_PLAYERBOT_JUMP_TURN_MATH_H
#define TRINITY_PLAYERBOT_JUMP_TURN_MATH_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// The flight and turn arithmetic of PlayerbotJumpTurn.cpp. No server headers,
// so it can be compiled and checked on its own (tests/game/PlayerbotJumpTurnMathTest.cpp).
namespace playerbot::JumpTurnMath
{
constexpr float Gravity = 19.29110527f;
constexpr float JumpSpeed = 7.9555473f;     // what the client gives a player's jump
constexpr float Pi = 3.14159265358979f;

// A cast on the move ends facing its target. The bot leaves the ground this
// long before the end: turned round after 200 to 300 ms, done casting at the
// top of the jump, turned back before it lands. With less than the second left
// it would not be round in time.
constexpr int FinishLeadMs = 400;
constexpr int FinishLatestMs = 250;

// A jump shorter than this is not worth it for an instant.
constexpr float MinJumpLength = 1.5f;
// Moving Starfire slows a druid to a crawl, so its jump is nearly on the spot.
// The client does not play a flight under a sixth of a yard.
constexpr float MinSlowedJumpLength = 0.25f;

struct Point
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

inline float Distance2d(Point const& a, Point const& b)
{
    return std::hypot(b.x - a.x, b.y - a.y);
}

inline float Distance3d(Point const& a, Point const& b)
{
    return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z));
}

// Seconds until an ordinary jump comes down on ground `rise` above (or below)
// the take-off point. 0 when it never gets that high.
inline float FlightTime(float rise)
{
    float const discriminant = JumpSpeed * JumpSpeed - 2.0f * Gravity * rise;
    return discriminant < 0.0f ? 0.0f : (JumpSpeed + std::sqrt(discriminant)) / Gravity;
}

// Seconds to drop `height` from rest.
inline float DropTime(float height)
{
    return height <= 0.0f ? 0.0f : std::sqrt(2.0f * height / Gravity);
}

// A parabolic spline is a straight line with a hump on it. This is the hump
// that makes the sum accelerate at exactly one gravity over `duration`.
inline float Amplitude(float duration)
{
    return Gravity * duration * duration / 8.0f;
}

inline float ArcHeight(Point const& from, Point const& to, float duration, float t)
{
    float const u = duration > 0.0f ? t / duration : 1.0f;
    return from.z + (to.z - from.z) * u + 0.5f * Gravity * t * (duration - t);
}

// Signed shortest turn from one facing to another.
inline float TurnDelta(float from, float to)
{
    float delta = std::fmod(to - from, 2.0f * Pi);
    if (delta > Pi)
        delta -= 2.0f * Pi;
    else if (delta < -Pi)
        delta += 2.0f * Pi;
    return delta;
}

inline float StepTurn(float from, float to, float maxStep)
{
    float const delta = TurnDelta(from, to);
    return std::fabs(delta) <= maxStep ? to : from + std::copysign(maxStep, delta);
}

struct Flight
{
    Point from;
    Point landing;
    float duration = 0.0f;              // seconds
    std::vector<Point> rest;            // the route after the landing point
};

// Jump along the route the bot is already running: `route[0]` is where it is,
// the rest is what is left of its path. It lands on that same path, so the
// landing is ground the bot could walk to and whatever is steering it carries
// on from there. False when the path is too short, too steep, or bends away
// from the straight line a jump has to take.
inline bool PlanFlight(std::vector<Point> const& route, float speed, Flight& flight, float minLength = MinJumpLength)
{
    constexpr float MaxRise = 1.0f;
    constexpr float MaxDrop = 2.5f;
    constexpr float MaxSideways = 0.75f;
    constexpr float MaxPoke = 0.25f;

    if (route.size() < 2 || speed <= 0.0f)
        return false;

    flight.from = route.front();
    float duration = FlightTime(0.0f);
    std::size_t landingLeg = 0;
    // The flight time depends on the landing height, which depends on how far
    // the flight goes. It settles in a couple of rounds.
    for (int round = 0; round < 4; ++round)
    {
        float left = speed * duration;
        bool found = false;
        for (std::size_t i = 1; i < route.size(); ++i)
        {
            float const leg = Distance2d(route[i - 1], route[i]);
            if (leg > 0.0001f && left <= leg)
            {
                float const u = left / leg;
                flight.landing = { route[i - 1].x + (route[i].x - route[i - 1].x) * u,
                    route[i - 1].y + (route[i].y - route[i - 1].y) * u,
                    route[i - 1].z + (route[i].z - route[i - 1].z) * u };
                landingLeg = i;
                found = true;
                break;
            }
            left -= leg;
        }
        if (!found)
            return false;

        float const rise = flight.landing.z - flight.from.z;
        if (rise > MaxRise || rise < -MaxDrop)
            return false;
        duration = FlightTime(rise);
        if (duration <= 0.0f)
            return false;
    }
    flight.duration = duration;

    float const length = Distance2d(flight.from, flight.landing);
    // The second half: a path that doubles back lands closer than it ran.
    if (length < minLength || length < speed * duration * 0.9f)
        return false;

    float const dx = (flight.landing.x - flight.from.x) / length;
    float const dy = (flight.landing.y - flight.from.y) / length;
    for (std::size_t i = 1; i < landingLeg; ++i)
    {
        float const ox = route[i].x - flight.from.x;
        float const oy = route[i].y - flight.from.y;
        if (std::fabs(ox * dy - oy * dx) > MaxSideways)
            return false;
        float const along = std::clamp(ox * dx + oy * dy, 0.0f, length);
        if (route[i].z > ArcHeight(flight.from, flight.landing, duration, duration * along / length) + MaxPoke)
            return false;
    }

    flight.rest.assign(route.begin() + landingLeg, route.end());
    return true;
}
}

#endif
