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

#ifndef TRINITY_PLAYERBOT_TRAVEL_ROUTE_MATH_H
#define TRINITY_PLAYERBOT_TRAVEL_ROUTE_MATH_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// Choosing a way across a battleground: the shortest one, where every enemy
// standing near it makes it longer. No server headers, so it can be compiled
// and checked on its own (tests/game/PlayerbotTravelRouteMathTest.cpp).
namespace playerbot::TravelMath
{
// What one enemy on the way is worth in yards of detour. Warsong Gulch's upper
// way into a base is about 110 yards longer than its tunnel, so a carrier goes
// round for three in the tunnel and runs past one.
constexpr float DangerYardsPerEnemy = 60.0f;
// An enemy is on a stretch within this reach of it, on the same floor: the
// people up on the plateau are not in the tunnel under it.
constexpr float DangerReach = 20.0f;
constexpr float DangerReachVertical = 8.0f;
// Each percent of health a hop costs, in yards.
constexpr float FallYardsPerPercent = 1.5f;
constexpr std::size_t MaxThreats = 64;
constexpr float Unreachable = std::numeric_limits<float>::max();

struct Point
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

inline float Distance(Point const& a, Point const& b)
{
    return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z));
}

inline float PolylineLength(std::vector<Point> const& points)
{
    float length = 0.0f;
    for (std::size_t i = 1; i < points.size(); ++i)
        length += Distance(points[i - 1], points[i]);
    return length;
}

struct Link
{
    uint8_t from = 0;
    uint8_t to = 0;
    bool jump = false;
    bool usable = false;
    float length = 0.0f;
    float fallPercent = 0.0f;       // health the hop costs, 0-100
    float toll = 0.0f;              // extra yards charged for going from > to, never back
    std::vector<Point> points;
};

// An enemy, and how much of a threat it is: 1 when free to come after the bot,
// less when it has its hands full with the bot's teammates.
struct Threat
{
    Point at;
    float weight = 1.0f;
};

// A walk from where the bot stands onto the map.
struct Approach
{
    uint8_t node = 0;
    float length = 0.0f;
    std::vector<Point> points;
};

// Where the place nearest on foot leads to, as far as no approach begins there
// yet. Between two places a bot always has one of them nearest, and the other
// is then a way on as well. Going by the crow's flight alone, everything up in
// the field is nearer to somebody in a tunnel than the tunnel's far end, and
// every route began with turning back to the mouth.
inline std::vector<uint8_t> WaysOn(std::vector<Approach> const& approaches, std::vector<Link> const& links)
{
    std::vector<uint8_t> ways;
    auto const nearest = std::min_element(approaches.begin(), approaches.end(),
        [](Approach const& a, Approach const& b) { return a.length < b.length; });
    if (nearest == approaches.end())
        return ways;

    for (Link const& link : links)
    {
        if (link.jump || !link.usable || (link.from != nearest->node && link.to != nearest->node))
            continue;
        uint8_t const other = link.from == nearest->node ? link.to : link.from;
        if (std::none_of(approaches.begin(), approaches.end(), [other](Approach const& approach) { return approach.node == other; }) &&
            std::find(ways.begin(), ways.end(), other) == ways.end())
            ways.push_back(other);
    }
    return ways;
}

struct Route
{
    std::vector<uint8_t> nodes;
    float cost = Unreachable;

    bool Found() const { return !nodes.empty() && cost < Unreachable; }
};

inline bool IsNear(Point const& who, std::vector<Point> const& line, bool jump)
{
    auto const nearPoint = [&who](Point const& p)
    {
        float const dx = who.x - p.x;
        float const dy = who.y - p.y;
        return dx * dx + dy * dy <= DangerReach * DangerReach && std::fabs(who.z - p.z) <= DangerReachVertical;
    };

    if (line.empty())
        return false;
    // In the air nobody is near; it is the two ends that can be camped.
    if (jump || line.size() == 1)
        return nearPoint(line.front()) || nearPoint(line.back());

    for (std::size_t i = 1; i < line.size(); ++i)
    {
        Point const& a = line[i - 1];
        Point const& b = line[i];
        float const dx = b.x - a.x;
        float const dy = b.y - a.y;
        float const lengthSq = dx * dx + dy * dy;
        float const t = lengthSq > 0.0f ? std::clamp(((who.x - a.x) * dx + (who.y - a.y) * dy) / lengthSq, 0.0f, 1.0f) : 0.0f;
        if (nearPoint({ a.x + dx * t, a.y + dy * t, a.z + (b.z - a.z) * t }))
            return true;
    }
    return false;
}

// One planning pass: the links with who is near each of them. An enemy counts
// once however many stretches of the same route it is near.
class Planner
{
public:
    // tollShare is how much of a link's toll this bot minds, 0 to 1.
    Planner(std::size_t nodeCount, std::vector<Link> const& links, std::vector<Threat> const& threats, float maxFallPercent, float tollShare = 0.0f)
        : _nodeCount(nodeCount), _links(links), _threats(threats), _maxFallPercent(maxFallPercent), _tollShare(tollShare)
    {
        if (_threats.size() > MaxThreats)
            _threats.resize(MaxThreats);
        _masks.reserve(links.size());
        for (Link const& link : links)
            _masks.push_back(IsOpen(link) ? MaskOf(link.points, link.jump) : 0);
    }

    Route Best(std::vector<Approach> const& approaches, uint8_t goal) const
    {
        Route best;
        if (goal >= _nodeCount)
            return best;

        std::vector<float> const remaining = DistancesTo(goal);
        for (Approach const& approach : approaches)
        {
            if (approach.node >= _nodeCount || remaining[approach.node] >= Unreachable)
                continue;
            std::vector<uint8_t> trail{ approach.node };
            std::vector<bool> visited(_nodeCount, false);
            visited[approach.node] = true;
            uint32_t budget = SearchBudget;
            Search(goal, remaining, approach.length, MaskOf(approach.points, false), trail, visited, budget, best);
        }
        return best;
    }

    // What the rest of a route already being walked costs now.
    float Cost(Approach const& approach, std::vector<uint8_t> const& nodes, std::size_t next) const
    {
        if (next >= nodes.size() || approach.node != nodes[next])
            return Unreachable;

        float length = approach.length;
        uint64_t mask = MaskOf(approach.points, false);
        for (std::size_t i = next + 1; i < nodes.size(); ++i)
        {
            float step = Unreachable;
            uint64_t stepMask = 0;
            for (std::size_t j = 0; j < _links.size(); ++j)
                if (uint8_t to = 0; IsOpen(_links[j]) && Leads(_links[j], nodes[i - 1], to) && to == nodes[i] && LengthOf(_links[j], nodes[i - 1]) < step)
                {
                    step = LengthOf(_links[j], nodes[i - 1]);
                    stepMask = _masks[j];
                }
            if (step >= Unreachable)
                return Unreachable;
            length += step;
            mask |= stepMask;
        }
        return length + Danger(mask);
    }

private:
    // Far more than a battleground's handful of ways needs; only there so a
    // badly drawn map cannot hold up a tick.
    static constexpr uint32_t SearchBudget = 4000;

    bool IsOpen(Link const& link) const
    {
        return link.usable && link.from < _nodeCount && link.to < _nodeCount && (!link.jump || link.fallPercent <= 0.0f || link.fallPercent <= _maxFallPercent);
    }

    float LengthOf(Link const& link, uint8_t from) const
    {
        return link.length + link.fallPercent * FallYardsPerPercent + (from == link.from ? link.toll * _tollShare : 0.0f);
    }

    // Walks lead both ways, hops only down.
    static bool Leads(Link const& link, uint8_t from, uint8_t& to)
    {
        if (link.from == from)
        {
            to = link.to;
            return true;
        }
        if (!link.jump && link.to == from)
        {
            to = link.from;
            return true;
        }
        return false;
    }

    uint64_t MaskOf(std::vector<Point> const& points, bool jump) const
    {
        uint64_t mask = 0;
        for (std::size_t i = 0; i < _threats.size(); ++i)
            if (IsNear(_threats[i].at, points, jump))
                mask |= uint64_t(1) << i;
        return mask;
    }

    float Danger(uint64_t mask) const
    {
        float weight = 0.0f;
        for (std::size_t i = 0; i < _threats.size(); ++i)
            if (mask & (uint64_t(1) << i))
                weight += _threats[i].weight;
        return weight * DangerYardsPerEnemy;
    }

    std::vector<float> DistancesTo(uint8_t goal) const
    {
        std::vector<float> distance(_nodeCount, Unreachable);
        distance[goal] = 0.0f;
        for (std::size_t round = 0; round < _nodeCount; ++round)
        {
            bool changed = false;
            for (Link const& link : _links)
            {
                if (!IsOpen(link))
                    continue;
                float const there = LengthOf(link, link.from);
                float const back = LengthOf(link, link.to);
                if (distance[link.to] < Unreachable && distance[link.to] + there < distance[link.from])
                {
                    distance[link.from] = distance[link.to] + there;
                    changed = true;
                }
                if (!link.jump && distance[link.from] < Unreachable && distance[link.from] + back < distance[link.to])
                {
                    distance[link.to] = distance[link.from] + back;
                    changed = true;
                }
            }
            if (!changed)
                break;
        }
        return distance;
    }

    void Search(uint8_t goal, std::vector<float> const& remaining, float length, uint64_t mask, std::vector<uint8_t>& trail,
        std::vector<bool>& visited, uint32_t& budget, Route& best) const
    {
        uint8_t const at = trail.back();
        if (length + Danger(mask) + remaining[at] >= best.cost)
            return;
        if (at == goal)
        {
            best.nodes = trail;
            best.cost = length + Danger(mask);
            return;
        }
        if (!budget)
            return;
        --budget;

        struct Step
        {
            float estimate;
            float length;
            uint64_t mask;
            uint8_t to;
        };
        std::vector<Step> steps;
        for (std::size_t i = 0; i < _links.size(); ++i)
        {
            uint8_t to = 0;
            if (!IsOpen(_links[i]) || !Leads(_links[i], at, to) || visited[to] || remaining[to] >= Unreachable)
                continue;
            float const next = length + LengthOf(_links[i], at);
            uint64_t const nextMask = mask | _masks[i];
            steps.push_back({ next + Danger(nextMask) + remaining[to], next, nextMask, to });
        }
        // Most promising first, so the rest are cut short early.
        std::sort(steps.begin(), steps.end(), [](Step const& a, Step const& b) { return a.estimate < b.estimate; });
        for (Step const& step : steps)
        {
            trail.push_back(step.to);
            visited[step.to] = true;
            Search(goal, remaining, step.length, step.mask, trail, visited, budget, best);
            visited[step.to] = false;
            trail.pop_back();
        }
    }

    std::size_t _nodeCount;
    std::vector<Link> const& _links;
    std::vector<Threat> _threats;
    std::vector<uint64_t> _masks;
    float _maxFallPercent;
    float _tollShare;
};
}

#endif
