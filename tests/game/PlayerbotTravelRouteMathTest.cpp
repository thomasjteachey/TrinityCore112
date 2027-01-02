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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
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

// Warsong Gulch's own places around both tunnels. A flag carrier on its way in
// went back and forth at the mouth: with the ledges and the field overhead
// nearer by the crow's flight, no route could begin with the tunnel's far end.
TEST_CASE("Playerbot travel: nobody in a tunnel has to turn back to its mouth", "[Playerbot]")
{
    // 0 the flag room, 1 the tunnel's far end, 2 its mouth, 3 the ramp foot, 4 the plateau, 12 the hill
    std::vector<Point> const bases[] = {
        { { 1540.4f, 1481.3f, 352.1f }, { 1478.0f, 1458.0f, 342.6f }, { 1365.0f, 1461.0f, 324.8f }, { 1374.0f, 1483.0f, 327.0f },
          { 1440.0f, 1480.0f, 351.7f }, { 1415.0f, 1545.0f, 343.0f }, { 1384.3f, 1555.1f, 320.9f }, { 1412.7f, 1537.9f, 341.4f },
          { 1401.6f, 1533.3f, 323.2f }, { 1382.4f, 1564.9f, 321.0f }, { 1408.8f, 1517.6f, 342.6f }, { 1394.8f, 1517.6f, 324.5f },
          { 1477.0f, 1424.0f, 342.9f } },
        { { 916.0f, 1434.4f, 345.6f }, { 981.0f, 1461.0f, 337.0f }, { 1110.0f, 1461.0f, 317.1f }, { 1081.0f, 1544.0f, 318.1f },
          { 1000.0f, 1445.0f, 350.2f }, { 1035.0f, 1390.0f, 341.0f }, { 1070.4f, 1396.6f, 324.5f }, { 1062.1f, 1401.5f, 337.0f },
          { 1074.1f, 1396.5f, 324.2f }, { 1077.6f, 1365.7f, 322.9f }, { 1070.5f, 1520.4f, 338.5f }, { 1084.4f, 1526.1f, 317.8f },
          { 981.0f, 1493.0f, 339.0f } } };

    for (std::vector<Point> const& at : bases)
    {
        std::vector<Link> const links = { Walk(0, 1, { at[0], at[1] }), Walk(1, 2, { at[1], at[2] }), Walk(2, 3, { at[2], at[3] }),
            Walk(3, 4, { at[3], at[4] }), Walk(0, 4, { at[0], at[4] }), Walk(1, 12, { at[1], at[12] }) };
        Planner const planner(at.size(), links, {}, 70.0f);

        for (int i = 0; i <= 20; ++i)
        {
            float const t = float(i) / 20.0f;
            Point const bot{ at[2].x + (at[1].x - at[2].x) * t, at[2].y + (at[1].y - at[2].y) * t, at[2].z + (at[1].z - at[2].z) * t };
            // Out of a tunnel there are its two ends, whatever is right overhead.
            auto const walkTo = [&](uint8_t node)
            {
                if (node == 1 || node == 2)
                    return Approach{ node, Distance(bot, at[node]), { bot, at[node] } };
                uint8_t const end = node == 0 || node == 4 || node == 12 ? 1 : 2;
                return Approach{ node, Distance(bot, at[end]) + Distance(at[end], at[node]), { bot, at[end], at[node] } };
            };

            // The six nearest by the crow's flight, as BuildApproaches takes them.
            std::vector<std::pair<float, uint8_t>> nearest;
            for (std::size_t node = 0; node < at.size(); ++node)
                nearest.emplace_back(std::hypot(at[node].x - bot.x, at[node].y - bot.y) + 2.0f * std::fabs(at[node].z - bot.z), uint8_t(node));
            std::sort(nearest.begin(), nearest.end());
            std::vector<Approach> approaches;
            for (std::size_t k = 0; k < 6; ++k)
                approaches.push_back(walkTo(nearest[k].second));
            for (uint8_t node : WaysOn(approaches, links))
                approaches.push_back(walkTo(node));

            INFO("x " << bot.x);
            for (uint8_t goal : { uint8_t(0), uint8_t(12) })
            {
                Route const route = planner.Best(approaches, goal);
                REQUIRE(route.Found());
                // At the mouth itself it makes no odds which of them is named.
                REQUIRE((i == 0 || route.nodes.front() != 2));
                REQUIRE(route.cost <= Distance(bot, at[1]) + Distance(at[1], at[goal]) + 0.5f);
            }
        }
    }
}
