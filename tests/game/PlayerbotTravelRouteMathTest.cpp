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

#include "../../src/server/scripts/Playerbot/Pvp/PlayerbotTravelRouteMath.h"

#include <cstdint>
#include <vector>

using namespace playerbot::TravelMath;

namespace
{
// A base in miniature, as Warsong Gulch lays them out: a short tunnel from the
// field to the flag room, a longer way over a plateau right above it, a ledge
// off the plateau, and a roof with a way back down into the flag room.
enum Node : uint8_t { Flag, Mouth, Plateau, Ramp, Edge, Landing, Field, Roof, NodeCount };

Link Walk(uint8_t from, uint8_t to, std::vector<Point> points)
{
    Link link;
    link.from = from;
    link.to = to;
    link.usable = true;
    link.length = PolylineLength(points);
    link.points = std::move(points);
    return link;
}

Link Hop(uint8_t from, uint8_t to, Point a, Point b, float fallPercent)
{
    Link link = Walk(from, to, { a, b });
    link.jump = true;
    link.fallPercent = fallPercent;
    return link;
}

std::vector<Link> Base()
{
    return {
        Walk(Flag, Mouth, { { 200, 0, 0 }, { 0, 0, 0 } }),
        Walk(Mouth, Field, { { 0, 0, 0 }, { -100, 0, 0 } }),
        Walk(Flag, Plateau, { { 200, 0, 0 }, { 200, 60, 10 }, { 100, 60, 20 } }),
        Walk(Plateau, Ramp, { { 100, 60, 20 }, { 40, 120, 20 }, { -60, 120, 0 } }),
        Walk(Ramp, Field, { { -60, 120, 0 }, { -100, 0, 0 } }),
        Walk(Plateau, Edge, { { 100, 60, 20 }, { 40, 60, 20 } }),
        Hop(Edge, Landing, { 40, 60, 20 }, { 27, 60, 0 }, 12.0f),
        Walk(Landing, Field, { { 27, 60, 0 }, { -100, 0, 0 } }),
        Hop(Roof, Flag, { 180, 0, 25 }, { 190, 0, 0 }, 18.0f)
    };
}

std::vector<Threat> InTunnel(int count, float weight = 1.0f)
{
    std::vector<Threat> threats;
    for (int i = 0; i < count; ++i)
        threats.push_back({ { 80.0f + 5.0f * i, 2.0f, 0.0f }, weight });
    return threats;
}

using Nodes = std::vector<uint8_t>;
Approach const AtFlag{ Flag, 0.0f, { { 200, 0, 0 } } };
Approach const AtField{ Field, 0.0f, { { -100, 0, 0 } } };
}

TEST_CASE("Playerbot travel: an empty map is crossed the short way", "[Playerbot]")
{
    std::vector<Link> const links = Base();
    Planner const planner(NodeCount, links, {}, 70.0f);
    Route const route = planner.Best({ AtFlag }, Field);
    REQUIRE(route.nodes == Nodes{ Flag, Mouth, Field });
    REQUIRE(route.cost == Approx(300.0f));
}

TEST_CASE("Playerbot travel: a full tunnel sends the carrier over the top", "[Playerbot]")
{
    std::vector<Link> const links = Base();

    SECTION("out of the base, by the ledge")
    {
        REQUIRE(Planner(NodeCount, links, InTunnel(3), 70.0f).Best({ AtFlag }, Field).nodes == Nodes{ Flag, Plateau, Edge, Landing, Field });
    }

    SECTION("into the base, by the ramp: a ledge is one way")
    {
        REQUIRE(Planner(NodeCount, links, InTunnel(3), 70.0f).Best({ AtField }, Flag).nodes == Nodes{ Field, Ramp, Plateau, Flag });
    }

    SECTION("one enemy in there is run past")
    {
        REQUIRE(Planner(NodeCount, links, InTunnel(1), 70.0f).Best({ AtField }, Flag).nodes == Nodes{ Field, Mouth, Flag });
    }

    SECTION("three who have their hands full are too")
    {
        REQUIRE(Planner(NodeCount, links, InTunnel(3, 0.3f), 70.0f).Best({ AtField }, Flag).nodes == Nodes{ Field, Mouth, Flag });
    }
}

TEST_CASE("Playerbot travel: a toll is charged one way, to those who mind it", "[Playerbot]")
{
    std::vector<Link> links = Base();
    links[0].toll = 200.0f;
    REQUIRE(Planner(NodeCount, links, {}, 70.0f).Best({ AtFlag }, Field).nodes == Nodes{ Flag, Mouth, Field });
    REQUIRE(Planner(NodeCount, links, {}, 70.0f, 1.0f).Best({ AtFlag }, Field).nodes == Nodes{ Flag, Plateau, Edge, Landing, Field });

    Planner const minds(NodeCount, links, {}, 70.0f, 1.0f);
    Route const home = minds.Best({ AtField }, Flag);
    REQUIRE(home.nodes == Nodes{ Field, Mouth, Flag });
    REQUIRE(home.cost == Approx(300.0f));
    REQUIRE(minds.Cost(AtFlag, { Flag, Mouth, Field }, 0) == Approx(500.0f));
}

TEST_CASE("Playerbot travel: people overhead are not in the tunnel", "[Playerbot]")
{
    std::vector<Link> const links = Base();
    std::vector<Threat> threats;
    for (int i = 0; i < 5; ++i)
        threats.push_back({ { 80.0f, 5.0f, 20.0f }, 1.0f });
    Route const route = Planner(NodeCount, links, threats, 70.0f).Best({ AtFlag }, Field);
    REQUIRE(route.nodes == Nodes{ Flag, Mouth, Field });
    REQUIRE(route.cost == Approx(300.0f));
}

TEST_CASE("Playerbot travel: an enemy counts once however many stretches it is near", "[Playerbot]")
{
    std::vector<Link> const links = Base();
    std::vector<Threat> const atTheMouth{ { { 0, 0, 0 }, 1.0f } };
    Planner const planner(NodeCount, links, atTheMouth, 70.0f);
    REQUIRE(planner.Cost(AtFlag, { Flag, Mouth, Field }, 0) == Approx(300.0f + DangerYardsPerEnemy));
}

TEST_CASE("Playerbot travel: a hurt carrier does not jump", "[Playerbot]")
{
    std::vector<Link> const links = Base();
    REQUIRE(Planner(NodeCount, links, InTunnel(4), 5.0f).Best({ AtFlag }, Field).nodes == Nodes{ Flag, Plateau, Ramp, Field });
    REQUIRE(Planner(NodeCount, links, InTunnel(4), 5.0f).Cost(AtFlag, { Flag, Plateau, Edge, Landing, Field }, 0) >= Unreachable);
}

TEST_CASE("Playerbot travel: a drop that does not hurt is open to the nearly dead", "[Playerbot]")
{
    std::vector<Link> links = Base();
    Approach const atRoof{ Roof, 0.0f, { { 180, 0, 25 } } };
    REQUIRE_FALSE(Planner(NodeCount, links, {}, -10.0f).Best({ atRoof }, Flag).Found());
    links.back().fallPercent = 0.0f;
    REQUIRE(Planner(NodeCount, links, {}, -10.0f).Best({ atRoof }, Flag).nodes == Nodes{ Roof, Flag });
}

TEST_CASE("Playerbot travel: hops lead down only, and a broken stretch is left out", "[Playerbot]")
{
    std::vector<Link> links = Base();
    REQUIRE_FALSE(Planner(NodeCount, links, {}, 70.0f).Best({ AtField }, Roof).Found());
    REQUIRE(Planner(NodeCount, links, {}, 70.0f).Best({ { Roof, 0.0f, { { 180, 0, 25 } } } }, Flag).nodes == Nodes{ Roof, Flag });

    links[0].usable = false;
    REQUIRE(Planner(NodeCount, links, {}, 70.0f).Best({ AtFlag }, Field).nodes == Nodes{ Flag, Plateau, Edge, Landing, Field });
}

TEST_CASE("Playerbot travel: the rest of a route costs what planning it again would", "[Playerbot]")
{
    std::vector<Link> const links = Base();
    Planner const planner(NodeCount, links, InTunnel(3), 70.0f);
    Route const route = planner.Best({ AtFlag }, Field);
    REQUIRE(planner.Cost(AtFlag, route.nodes, 0) == Approx(route.cost));
    REQUIRE(planner.Cost({ Landing, 0.0f, { { 27, 60, 0 } } }, route.nodes, 3) < route.cost);
}
