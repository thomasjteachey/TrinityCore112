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

#include "../tc_catch2.h"

#include "../../src/server/scripts/Playerbot/Pvp/PlayerbotJumpTurnMath.h"

using namespace playerbot::JumpTurnMath;

namespace
{
// What the client and the server both do with a parabolic spline: walk the
// line at constant speed and add half a * t * (T - t), a = amplitude * 8 / T^2.
float SplineHeight(Point const& from, Point const& to, float amplitude, float duration, float t)
{
    float const acceleration = amplitude * 8.0f / (duration * duration);
    return from.z + (to.z - from.z) * t / duration + 0.5f * acceleration * t * (duration - t);
}
}

TEST_CASE("Playerbot jump turn: the arc is an ordinary jump", "[Playerbot]")
{
    for (float rise : { 0.0f, 0.8f, -2.0f })
    {
        Flight flight;
        // Level, then a step where the bot would land.
        float const step = rise > 0.0f ? 5.0f : 2.0f;
        REQUIRE(PlanFlight({ { 0.f, 0.f, 0.f }, { step, 0.f, rise }, { 40.f, 0.f, rise } }, 7.0f, flight));
        REQUIRE(flight.landing.z == Approx(rise).margin(0.01));
        for (float t = 0.f; t <= flight.duration; t += 0.05f)
            REQUIRE(SplineHeight(flight.from, flight.landing, Amplitude(flight.duration), flight.duration, t) ==
                Approx(JumpSpeed * t - 0.5f * Gravity * t * t).margin(0.02));
    }
}

TEST_CASE("Playerbot jump turn: it lands on its own path at its own speed", "[Playerbot]")
{
    Flight flight;
    REQUIRE(PlanFlight({ { 0.f, 0.f, 5.f }, { 3.f, 0.f, 5.f }, { 20.f, 0.f, 5.f }, { 20.f, 9.f, 5.f } }, 7.0f, flight));
    REQUIRE(flight.duration == Approx(0.8248).margin(0.001));
    REQUIRE(flight.landing.x == Approx(7.0f * flight.duration).margin(0.001));
    REQUIRE(flight.rest.size() == 2);
    REQUIRE(flight.rest.front().x == Approx(20.f));
    REQUIRE(flight.rest.back().y == Approx(9.f));
}

TEST_CASE("Playerbot jump turn: no jump without room for one", "[Playerbot]")
{
    Flight flight;
    CHECK_FALSE(PlanFlight({}, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 40.f, 0.f, 0.f } }, 0.0f, flight));
    // The path ends before the landing, or the bot is too slow to get anywhere.
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 5.f, 0.f, 0.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 40.f, 0.f, 0.f } }, 1.0f, flight));
    // Round a corner, back on itself, off a ledge, up a steep ramp, over a hump.
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 3.f, 0.f, 0.f }, { 3.f, 40.f, 0.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 3.f, 0.f, 0.f }, { -40.f, 0.f, 0.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 3.f, 0.f, 0.f }, { 3.5f, 0.f, -8.f }, { 40.f, 0.f, -8.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 40.f, 0.f, 20.f } }, 7.0f, flight));
    CHECK_FALSE(PlanFlight({ { 0.f, 0.f, 0.f }, { 1.f, 0.f, 2.5f }, { 3.f, 0.f, 0.f }, { 40.f, 0.f, 0.f } }, 7.0f, flight));
}

TEST_CASE("Playerbot jump turn: turns the short way and fits in the air", "[Playerbot]")
{
    CHECK(TurnDelta(0.1f, 2.0f * Pi - 0.1f) == Approx(-0.2f).margin(0.001));
    CHECK(TurnDelta(2.0f * Pi - 0.1f, 0.1f) == Approx(0.2f).margin(0.001));

    // The generator's schedule, down to a slow 100 ms server tick: off the
    // ground, half a turn, the cast, a hold, half a turn back, then landing.
    int const flightMs = int(FlightTime(0.0f) * 1000.0f);
    for (int tick : { 10, 50, 100 })
    {
        float facing = 0.0f;
        int castAt = -1;
        int backAt = -1;
        for (int now = tick; now < flightMs; now += tick)
        {
            if (now < 90)
                continue;
            bool const back = castAt >= 0 && now >= castAt + 130;
            facing = StepTurn(facing, back ? 0.0f : Pi, 0.024f * tick);
            if (castAt < 0 && std::fabs(TurnDelta(facing, Pi)) <= 0.05f)
                castAt = now;
            if (back && backAt < 0 && std::fabs(TurnDelta(facing, 0.0f)) <= 0.05f)
                backAt = now;
        }
        CHECK(castAt > 0);
        CHECK(castAt <= 300);
        CHECK(backAt > castAt);
        CHECK(backAt <= flightMs - 100);
    }
}

TEST_CASE("Playerbot jump turn: a slowed druid hops nearly on the spot", "[Playerbot]")
{
    Flight flight;
    std::vector<Point> const route{ { 0.f, 0.f, 0.f }, { 20.f, 0.f, 0.f } };
    // Feral Aggression lets a druid walk at 5 to 25 percent during Starfire.
    for (float rate : { 0.05f, 0.10f, 0.15f, 0.20f, 0.25f })
    {
        CHECK_FALSE(PlanFlight(route, 7.0f * rate, flight));
        REQUIRE(PlanFlight(route, 7.0f * rate, flight, MinSlowedJumpLength));
        CHECK(flight.duration == Approx(0.8248).margin(0.001));
        CHECK(flight.landing.x == Approx(7.0f * rate * flight.duration).margin(0.001));
    }
    CHECK_FALSE(PlanFlight(route, 0.1f, flight, MinSlowedJumpLength));
}

TEST_CASE("Playerbot jump turn: a cast on the move ends facing the target", "[Playerbot]")
{
    // The jump starts on the first tick with FinishLeadMs or less to go, or a
    // little later when there was no room at first.
    int const flightMs = int(FlightTime(0.0f) * 1000.0f);
    for (int tick : { 10, 50, 100 })
        for (int left = FinishLatestMs; left <= FinishLeadMs; left += 10)
        {
            float facing = 0.0f;
            int castAt = -1;
            int backAt = -1;
            for (int now = tick; now < flightMs; now += tick)
            {
                // The spell is updated first, the jump after it.
                if (castAt < 0 && now >= left)
                {
                    castAt = now;
                    // Round, or within a quarter turn on a slow tick at the latest start.
                    CHECK(std::fabs(TurnDelta(facing, Pi)) <= (left >= FinishLeadMs - tick ? 0.05f : Pi / 2.0f));
                }
                if (now < 90)
                    continue;
                bool const back = castAt >= 0 && (now >= castAt + 130 || now * 10 >= flightMs * 7);
                facing = StepTurn(facing, back ? 0.0f : Pi, 0.024f * tick);
                if (back && backAt < 0 && std::fabs(TurnDelta(facing, 0.0f)) <= 0.05f)
                    backAt = now;
            }
            CHECK(castAt > 0);
            CHECK(backAt > castAt);
            CHECK(backAt <= flightMs);
        }
}

TEST_CASE("Playerbot jump turn: the drop is a free fall", "[Playerbot]")
{
    float const height = 1.6f;
    float const duration = DropTime(height);
    Point const from{ 0.f, 0.f, height };
    Point const to{ 0.f, 0.f, 0.f };
    CHECK(height / 4.0f == Approx(Amplitude(duration)).margin(0.001));
    for (float t = 0.f; t <= duration; t += 0.05f)
        CHECK(SplineHeight(from, to, height / 4.0f, duration, t) == Approx(height - 0.5f * Gravity * t * t).margin(0.01));
}
