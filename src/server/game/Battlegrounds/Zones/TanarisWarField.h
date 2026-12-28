#ifndef TANARIS_WAR_FIELD_H
#define TANARIS_WAR_FIELD_H

// What the parts of the War for Tanaris share, for them alone: its numbers, its
// places and the flow field. Parts: BattlegroundTRTWar.cpp (the match, wells,
// the lines to the console), TanarisWarBase.cpp (buildings and training),
// TanarisWarGold.cpp (mines, peons, whose Core is where), TanarisWarArmy.cpp
// (orders and soldiers), TanarisWarComputer.cpp, TanarisWarScouting.cpp (what a
// side can see), TanarisWarMarch.cpp (the pace),
// TanarisWarHero.cpp (heroes and their powers), TanarisWarCamps.cpp (neutrals).

#include "TanarisWarTech.h"
#include "Log.h"
#include "Map.h"
#include "Player.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <mutex>
#include <queue>
#include <unordered_map>

namespace TanarisWarData
{
    // The Rift's two sides' factions: each hostile to the other and to the other
    // side's players.
    inline constexpr uint32 FACTION_OF[2] = { 1732, 1735 };

    struct Site { float X, Y; char const* Name; };

    // Both Cores sit 80 yards from their side's start. The wells mirror each
    // other by marching distance rather than on the map: the near pair is
    // 633/645 yards from its own Core, the far pair 1052/1030, the middle one
    // 1438/1420 from each.
    inline constexpr Site SITES[TRT_WAR_PLACES] =
    {
        { -9315.0f, -3010.0f, "the Alliance Core" },
        { -7246.0f, -3761.0f, "the Horde Core" },
        { -9200.0f, -3560.0f, "the southern well" },
        { -8580.0f, -2940.0f, "the western well" },
        { -8420.0f, -3740.0f, "the central well" },
        { -8100.0f, -4020.0f, "the eastern well" },
        { -7420.0f, -3240.0f, "the northern well" },
        // The camps, 80 yards and more off every road between the others: one of
        // each size to a side, as far from its Core as the other's, and one in the middle.
        { -9220.0f, -3320.0f, "the hyenas in the south" },
        { -7220.0f, -3420.0f, "the hyenas in the north" },
        { -8620.0f, -2780.0f, "the Wastewander in the west" },
        { -7980.0f, -4140.0f, "the Wastewander in the east" },
        { -9240.0f, -3700.0f, "the ogres in the south" },
        { -7400.0f, -3060.0f, "the ogres in the north" },
        { -8500.0f, -3860.0f, "the dune smasher" }
    };

    // The mine each side begins with, behind its Core. The others are guarded:
    // each lies 20 to 28 yards behind one of the five bigger camps (an index
    // among the camps), on ground with room for a Core on every side.
    inline constexpr uint8 MINE_CAMP[TRT_WAR_WELLS] = { 4, 2, 6, 3, 5 };
    inline constexpr float GUARDED_MINE[TRT_WAR_WELLS][2] = { { -9262.0f, -3700.0f }, { -8639.0f, -2787.0f }, { -8527.0f, -3853.0f },
        { -7966.0f, -4155.0f }, { -7387.0f, -3047.0f } };
    inline constexpr float HOME_MINE[2][2] = { { -9345.9f, -3018.3f }, { -7218.3f, -3777.0f } };
    inline constexpr char const* MINE_NAMES[TRT_WAR_OBJECTIVES] = { "the Alliance's home mine", "the Horde's home mine",
        "the southern mine", "the western mine", "the central mine", "the eastern mine", "the northern mine" };

    struct UnitType
    {
        char const* Name;
        float Sight;            // how far off it picks a fight
    };

    inline constexpr UnitType UNITS[TRT_WAR_KINDS] =
    {
        { "Melee",  30.0f },
        { "Ranged", 40.0f },
        { "Healer", 40.0f }
    };

    inline constexpr float START_SUPPLIES = 500.0f;     // a workshop and a first squad

    inline constexpr float CANNON_RANGE = 45.0f;
    inline constexpr uint32 CANNON_SHOT_MS = 2000;
    inline constexpr float CANNON_SHOT_PER_LEVEL = 8.0f;

    inline constexpr float WELL_RADIUS = 25.0f;
    inline constexpr uint32 WELL_TAKE_MS = 10000;

    // The computer's army: where it gathers, how many go where, and when they
    // have had enough.
    inline constexpr float RALLY_YARDS = 170.0f;       // along the road from its Core
    inline constexpr float RALLY_NEAR = 35.0f;         // counted as gathered this close to it
    inline constexpr uint8 GROUP_FREE_WELL = 3;
    inline constexpr uint8 GROUP_ENEMY_WELL = 5;
    inline constexpr uint8 GROUP_CORE_TENTHS = 6;      // of a full army
    inline constexpr float GROUP_ODDS = 1.3f;          // so many to each enemy it knows of there
    inline constexpr float GROUP_LOSING = 0.6f;        // weaker than this against the enemy: home
    inline constexpr float GROUP_FIGHT_RADIUS = 80.0f;
    inline constexpr float GROUP_SPREAD = 45.0f;       // the front this far ahead waits
    inline constexpr float GROUP_CLOSED_UP = 25.0f;    // and goes on when the rear is this close
    inline constexpr uint32 GROUP_PATIENCE_MS = 15000; // then whoever is behind is left behind
    inline constexpr float GROUP_NO_MORE_WAITING = 200.0f; // of the way to go

    // How far a side sees from what it has.
    inline constexpr float SIGHT_SOLDIER = 100.0f;
    inline constexpr float SIGHT_BUILDING = 120.0f;
    inline constexpr float SIGHT_WELL = 120.0f;

    inline constexpr uint32 THINK_MS = 400;
    inline constexpr uint32 COMPUTER_MS = 3000;
    inline constexpr uint32 AWAY_MS = 60000;           // then the units change hands
    inline constexpr float CHASE_LEASH = 45.0f;
    inline constexpr float FOLLOW_LEASH = 45.0f;
    inline constexpr float HOLD_REACH[TRT_WAR_KINDS] = { 6.0f, 30.0f, 30.0f };  // of a soldier that keeps its spot
    inline constexpr float RANK_SPACING = 4.0f;        // between two soldiers in a formation
    inline constexpr float RIDE_FROM = 80.0f;          // a way this long is worth a mount
    inline constexpr size_t ORDER_QUEUE_CAP = 10;
    inline constexpr uint32 COMMANDS_A_SECOND = 25;
    inline constexpr uint32 BODY_MS = 5000;            // a dead soldier lies this long
    inline constexpr uint32 RECRUIT_MS = 45000;        // no bot by then: the money back

    inline TeamId Enemy(TeamId team) { return team == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE; }
    inline uint32 TeamValueOf(TeamId team) { return team == TEAM_ALLIANCE ? ALLIANCE : HORDE; }

    inline bool IsVirtual(Player const* player)
    {
        return !player->GetSession() || player->GetSession()->IsVirtualSession();
    }

    inline float Dist2d(Position const& pos, float x, float y)
    {
        return std::hypot(pos.GetPositionX() - x, pos.GetPositionY() - y);
    }
}

using namespace TanarisWarData;

// ------------------------------------------------------------- the flow field

// For every objective, which way to walk from every 20-yard cell of the field:
// a shortest-path tree over the terrain, slopes costing extra and cliffs
// impassable. The terrain never changes, so one copy serves every match.
struct TanarisWar::FlowFields
{
    static constexpr float CELL = 20.0f;
    static constexpr float MIN_X = -9500.0f;
    static constexpr float MIN_Y = -4500.0f;
    static constexpr int32 NX = 131;
    static constexpr int32 NY = 111;
    static constexpr uint16 NONE = 0xFFFF;
    static constexpr float MAX_SLOPE = 0.8f;

    std::vector<float> Height;
    std::array<std::vector<uint16>, TRT_WAR_PLACES> Next;
    std::array<std::vector<float>, TRT_WAR_PLACES> Cost;

    static uint16 CellAt(float x, float y)
    {
        int32 const i = std::clamp(int32(std::lround((x - MIN_X) / CELL)), 0, NX - 1);
        int32 const j = std::clamp(int32(std::lround((y - MIN_Y) / CELL)), 0, NY - 1);
        return uint16(i * NY + j);
    }

    static float CellX(uint16 cell) { return MIN_X + float(cell / NY) * CELL; }
    static float CellY(uint16 cell) { return MIN_Y + float(cell % NY) * CELL; }
    static float Apart(uint16 a, uint16 b) { return std::hypot(CellX(a) - CellX(b), CellY(a) - CellY(b)); }

    static std::shared_ptr<FlowFields const> Get(Map* map)
    {
        static std::mutex lock;
        static std::shared_ptr<FlowFields const> shared;
        std::lock_guard<std::mutex> guard(lock);
        if (!shared)
            shared = Build(map);
        return shared;
    }

    // The nearest cell with a way to the objective, for a unit knocked onto a
    // cliff or outside the field.
    uint16 Entry(uint8 objective, float x, float y) const
    {
        uint16 const at = CellAt(x, y);
        std::vector<float> const& cost = Cost[objective];
        if (std::isfinite(cost[at]))
            return at;
        int32 const ci = at / NY, cj = at % NY;
        uint16 best = NONE;
        int32 bestD = std::numeric_limits<int32>::max();
        for (int32 di = -6; di <= 6; ++di)
            for (int32 dj = -6; dj <= 6; ++dj)
            {
                int32 const i = ci + di, j = cj + dj;
                if (i < 0 || j < 0 || i >= NX || j >= NY || !std::isfinite(cost[i * NY + j]))
                    continue;
                if (int32 const d = di * di + dj * dj; d < bestD)
                {
                    bestD = d;
                    best = uint16(i * NY + j);
                }
            }
        return best;
    }

    // Fills `next` (and `cost`) with the way to one goal from everywhere.
    static void Spread(std::vector<float> const& height, uint16 goal, std::vector<uint16>& next, std::vector<float>& cost)
    {
        next.assign(NX * NY, NONE);
        cost.assign(NX * NY, std::numeric_limits<float>::infinity());

        using Step = std::pair<float, uint16>;
        std::priority_queue<Step, std::vector<Step>, std::greater<Step>> open;
        cost[goal] = 0.0f;
        open.emplace(0.0f, goal);
        while (!open.empty())
        {
            Step const step = open.top();
            open.pop();
            uint16 const at = step.second;
            if (step.first > cost[at])
                continue;
            int32 const ci = at / NY, cj = at % NY;
            for (int32 di = -1; di <= 1; ++di)
                for (int32 dj = -1; dj <= 1; ++dj)
                {
                    int32 const i = ci + di, j = cj + dj;
                    if ((!di && !dj) || i < 0 || j < 0 || i >= NX || j >= NY)
                        continue;
                    uint16 const to = uint16(i * NY + j);
                    if (height[to] <= INVALID_HEIGHT || height[at] <= INVALID_HEIGHT)
                        continue;
                    float const run = CELL * (di && dj ? float(M_SQRT2) : 1.0f);
                    float const slope = std::fabs(height[to] - height[at]) / run;
                    if (slope > MAX_SLOPE)
                        continue;
                    float const total = step.first + run * (1.0f + 3.0f * slope);
                    if (total >= cost[to])
                        continue;
                    cost[to] = total;
                    next[to] = at;
                    open.emplace(total, to);
                }
        }
    }

private:
    static std::shared_ptr<FlowFields const> Build(Map* map)
    {
        auto fields = std::make_shared<FlowFields>();
        fields->Height.resize(NX * NY);
        for (int32 cell = 0; cell < NX * NY; ++cell)
            fields->Height[cell] = map->GetGridHeight(CellX(uint16(cell)), CellY(uint16(cell)));

        for (uint8 objective = 0; objective < TRT_WAR_PLACES; ++objective)
            Spread(fields->Height, CellAt(SITES[objective].X, SITES[objective].Y), fields->Next[objective], fields->Cost[objective]);
        TC_LOG_INFO("bg.battleground", "TanarisWar: flow fields built, Core to Core costs {:.0f}.",
            fields->Cost[1][CellAt(SITES[0].X, SITES[0].Y)]);
        return fields;
    }
};

// The ways to wherever soldiers have been sent, by the goal's cell. One takes a
// few milliseconds to work out, so another thread does it and the soldiers set
// off a moment later. The world thread's alone but for that work.
struct TanarisWar::Ways
{
    using Way = std::vector<uint16>;

    static constexpr size_t KEPT = 48;
    static constexpr size_t AT_ONCE = 2;

    explicit Ways(std::shared_ptr<FlowFields const> ground) : _ground(std::move(ground)) { }

    // The next cell from every cell, or null while it is being worked out: ask
    // again when Collect says something has come.
    Way const* To(uint16 goal)
    {
        for (uint8 objective = 0; objective < TRT_WAR_PLACES; ++objective)
            if (FlowFields::CellAt(SITES[objective].X, SITES[objective].Y) == goal)
                return &_ground->Next[objective];
        if (auto const known = _known.find(goal); known != _known.end())
        {
            known->second.Used = ++_clock;
            return known->second.Next.get();
        }
        if (_coming.size() < AT_ONCE && !_coming.count(goal))
            _coming[goal] = std::async(std::launch::async, [ground = _ground, goal]
            {
                Way next;
                std::vector<float> cost;
                FlowFields::Spread(ground->Height, goal, next, cost);
                return next;
            });
        return nullptr;
    }

    bool Collect()
    {
        bool any = false;
        for (auto itr = _coming.begin(); itr != _coming.end();)
        {
            if (itr->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            {
                ++itr;
                continue;
            }
            if (_known.size() >= KEPT)
                _known.erase(std::min_element(_known.begin(), _known.end(), [](auto const& a, auto const& b) { return a.second.Used < b.second.Used; }));
            _known[itr->first] = { std::make_unique<Way>(itr->second.get()), ++_clock };
            itr = _coming.erase(itr);
            any = true;
        }
        return any;
    }

private:
    struct Known
    {
        std::unique_ptr<Way> Next;
        uint32 Used = 0;
    };

    std::shared_ptr<FlowFields const> _ground;
    std::unordered_map<uint16, Known> _known;
    std::unordered_map<uint16, std::future<Way>> _coming;
    uint32 _clock = 0;
};

#endif
