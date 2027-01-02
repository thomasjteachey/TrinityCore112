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

#include "PlayerbotTravelRoutes.h"

#include "Battleground.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "ModelIgnoreFlags.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PlayerbotJumpTurn.h"
#include "PlayerbotJumpTurnMath.h"
#include "PlayerbotPvpCore.h"
#include "PlayerbotSharedStateGuard.h"
#include "PlayerbotTravelRouteMath.h"
#include "SharedDefines.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
namespace JumpMath = playerbot::JumpTurnMath;
namespace TravelMath = playerbot::TravelMath;
using TravelMath::Unreachable;

constexpr uint8 NoNode = 0xFF;

// What an ordinary jump adds to the height it comes down from.
constexpr float JumpRise = JumpMath::JumpSpeed * JumpMath::JumpSpeed / (2.0f * JumpMath::Gravity);

// What the landing hurts is part of the sum already, so near enough any saving
// is worth the hop.
constexpr float LedgeMinSaving = 5.0f;
constexpr float LedgeReach = 45.0f;
constexpr float LedgeReachVertical = 10.0f;
constexpr float LedgeMinDrop = 7.0f;
// A place as high as the ledge can still be over the other side of the field;
// this near it is on the same piece of ground.
constexpr float LedgeSameGround = 90.0f;
constexpr float LedgeTakeOffReach = 1.8f;
constexpr std::size_t LedgeCandidates = 3;
// The ledges of one graveyard are about as good as each other. Each bot likes
// some better than others, so a wave does not go over the same yard of edge.
constexpr uint32 LedgeTasteYards = 14;
constexpr uint32 LedgeRecheckMs = 1500;
constexpr float LedgeRecheckDistance = 15.0f;
constexpr uint32 LedgeWalkTimeoutMs = 10 * IN_MILLISECONDS;
constexpr uint32 LedgeLandingGraceMs = 2 * IN_MILLISECONDS;
constexpr float LedgeHealthReserve = 15.0f;

constexpr uint32 RouteReplanMs = 1 * IN_MILLISECONDS;
constexpr float RouteGoalNodeReach = 10.0f;
constexpr float RouteArriveReach = 25.0f;
constexpr float RouteArriveVertical = 5.0f;
constexpr float RouteNodeReach = 8.0f;
constexpr float RouteHopReach = 12.0f;
constexpr float RouteApproachReach = 160.0f;
constexpr std::size_t RouteApproaches = 6;
// A new way has to beat the one being taken by this much: turning round costs
// more than the yards say.
constexpr float RouteSwitchMargin = 25.0f;
constexpr float CarrierHealthReserve = 30.0f;

constexpr float WayOutRoomReach = 45.0f;
constexpr float WayOutTopReach = 35.0f;
constexpr float WayOutStartVertical = 9.0f;
constexpr float WayOutNodeReach = 12.0f;
// Past the graveyard by this much, measured from the flag room, is the field.
constexpr float WayOutFieldMargin = 25.0f;
constexpr float WayOutEnemyReach = 40.0f;
constexpr float WayOutEnemyVertical = 9.0f;
constexpr float WayOutFallenOff = 12.0f;
constexpr float WayOutMinHealth = 35.0f;
constexpr uint32 WayOutTimeoutMs = 75 * IN_MILLISECONDS;
constexpr uint32 WayOutRetryMs = 6 * IN_MILLISECONDS;

constexpr float CutOffTopReach = 45.0f;
constexpr float CutOffTopVertical = 12.0f;
// From the door of the flag room: a Warsong Gulch plateau is 80 yards from its
// graveyard ledges.
constexpr float CutOffLedgeReach = 110.0f;
constexpr uint32 CutOffRecheckMs = 1 * IN_MILLISECONDS;
constexpr uint32 CutOffPatienceMs = 20 * IN_MILLISECONDS;

constexpr float HoldGroundReach = 120.0f;
// Out in front of the tunnel and the ramp, 166 to 198 yards off in Warsong
// Gulch: a carrier that decides halfway up one of them turns back for the other.
constexpr float HoldDecideReach = 210.0f;
// Once decided it stays decided until the carrier is well out in the field: the
// way up may lead a few yards back over the line it was decided on.
constexpr float HoldForgetReach = 250.0f;
constexpr uint32 HoldRecheckMs = 1000;
constexpr float HoldArrivedReach = 12.0f;
constexpr float HoldSameFloor = 5.0f;
constexpr float HoldSwitchMargin = 40.0f;
constexpr float HoldDangerReach = 30.0f;
// A floor up or down is a long way round for anyone who does not jump.
constexpr float HoldFloorYards = 3.0f;
// How much more an enemy close by counts for a carrier that is nearly dead.
constexpr float HoldHurtAlarm = 1.5f;
// Against the roughly 300 yards from the flag round and up to the roof.
constexpr float HoldFlagRoomDislike = 320.0f;
// Chased off the high ground it stays down a moment before it climbs again.
constexpr float HoldFlagRoomDislikeAfterDrop = 40.0f;
constexpr uint32 HoldStayDownMs = 8 * IN_MILLISECONDS;

// Chased: an enemy this close with less than two of our side on him. The
// carrier moves on from wherever it stands while there is anywhere else to go.
constexpr float HoldChasedReach = 35.0f;
constexpr float HoldChasedWeight = 0.6f;
constexpr float HoldMoveOnYards = 400.0f;
// From the roof the balcony is a step down. Some drops go past it to the floor.
constexpr float HoldStepDownReach = 30.0f;
constexpr float HoldBalconyDislike = 30.0f;
constexpr uint32 HoldFloorFirstPercent = 35;
constexpr float HoldFloorFirstYards = 100.0f;
// From the floor it is the short way round, by the stairs: half the laps take
// it and half go all the way up.
constexpr float HoldStairsDislike = 50.0f;
constexpr float HoldStairsLapYards = 170.0f;

constexpr float TrapRoomReach = 45.0f;
constexpr float TrapCarrierReach = 150.0f;

// An enemy is known to a bot when somebody on its side can have seen it.
constexpr float KnownEnemyReach = 70.0f;
constexpr float KnownEnemyTeamReach = 45.0f;
constexpr float KnownHiddenReach = 30.0f;
constexpr float BusyEnemyReach = 20.0f;
constexpr float BusyEnemyRelief = 0.35f;
constexpr float BusyEnemyMinimum = 0.25f;

constexpr uint32 MeasureRetryMs = MINUTE * IN_MILLISECONDS;
constexpr uint32 StatePruneMs = MINUTE * IN_MILLISECONDS;
constexpr uint32 StateStaleMs = 10 * MINUTE * IN_MILLISECONDS;

TravelMath::Point ToPoint(Position const& position)
{
    return { position.GetPositionX(), position.GetPositionY(), position.GetPositionZ() };
}

JumpMath::Point ToJumpPoint(Position const& position)
{
    return { position.GetPositionX(), position.GetPositionY(), position.GetPositionZ() };
}

// The travel map with every stretch walked once by the pathfinder. A stretch
// the navmesh does not join, or a hop that hits something, is left out.
struct MeasuredMap
{
    std::vector<TravelMath::Link> links;
    uint32 measuredMs = 0;
    bool complete = true;
};

struct TravelState
{
    uint32 lastSeenMs = 0;
    uint32 instanceId = 0;

    playerbot::TravelRoutes::LedgeState ledge = playerbot::TravelRoutes::LedgeState::None;
    uint8 ledgeFrom = NoNode;
    uint8 ledgeTo = NoNode;
    uint32 ledgeSinceMs = 0;
    uint32 flightMs = 0;
    float takeOffZ = 0.0f;
    Position ledgeAskedFor;
    uint32 ledgeAskedMs = 0;

    std::vector<uint8> nodes;
    std::size_t next = 0;
    uint8 goal = NoNode;
    uint32 plannedMs = 0;

    // Leaving the base: the next of the way out's nodes, 0 when it is not.
    std::size_t wayOutNext = 0;
    uint32 wayOutSinceMs = 0;
    uint32 wayOutNotBeforeMs = 0;
    Position wayOutGoal;

    // Waiting for an enemy carrier to come down off a ledge.
    bool cutOff = false;
    Position cutOffSpot;
    uint32 cutOffSinceMs = 0;
    uint32 cutOffDecidedMs = 0;
    uint32 cutOffLastMs = 0;

    uint8 holdNode = NoNode;
    Position holdSpot;
    bool holdAway = false;          // somewhere other than the flag room
    uint32 holdMoves = 0;
    uint32 droppedMs = 0;
    uint32 holdDecidedMs = 0;

    void ClearRoute()
    {
        nodes.clear();
        next = 0;
        goal = NoNode;
        plannedMs = 0;
    }

    void ClearHold()
    {
        holdNode = NoNode;
        holdAway = false;
        droppedMs = 0;
        holdDecidedMs = 0;
    }

    void ClearLedge()
    {
        ledge = playerbot::TravelRoutes::LedgeState::None;
        ledgeFrom = NoNode;
        ledgeTo = NoNode;
    }
};

std::unordered_map<uint64, TravelState> g_TravelStates;
uint32 g_LastStatePruneMs = 0;

// Every clone arrives with a guid of its own, so old entries are swept. Only
// ones nobody has used for ten minutes: another map's bot may hold a reference
// to its own this very tick.
TravelState& TouchState(Player const* bot)
{
    uint32 const nowMs = GameTime::GetGameTimeMS();
    std::lock_guard<std::mutex> guard(playerbot::SharedBotStateStructureLock());
    if (nowMs - g_LastStatePruneMs >= StatePruneMs)
    {
        g_LastStatePruneMs = nowMs;
        for (auto itr = g_TravelStates.begin(); itr != g_TravelStates.end();)
        {
            if (nowMs - itr->second.lastSeenMs >= StateStaleMs)
                itr = g_TravelStates.erase(itr);
            else
                ++itr;
        }
    }

    TravelState& state = g_TravelStates[bot->GetGUID().GetRawValue()];
    if (state.instanceId != bot->GetInstanceId())
    {
        state = TravelState();
        state.instanceId = bot->GetInstanceId();
    }
    state.lastSeenMs = nowMs;
    return state;
}

TravelState const* FindState(Player const* bot)
{
    if (!bot)
        return nullptr;
    TravelState const* state = playerbot::LockedFind(g_TravelStates, bot->GetGUID().GetRawValue());
    return state && state->instanceId == bot->GetInstanceId() ? state : nullptr;
}

// Yards to walk between two places, and the way; Unreachable when the navmesh
// does not get all the way there.
float WalkLength(Player const* bot, Position const& from, Position const& to, std::vector<TravelMath::Point>* way = nullptr)
{
    PathGenerator path(bot);
    path.CalculatePath(from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(),
        to.GetPositionX(), to.GetPositionY(), to.GetPositionZ());
    if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT | PATHFIND_SHORT | PATHFIND_NOT_USING_PATH))
        return Unreachable;

    std::vector<TravelMath::Point> points;
    points.reserve(path.GetPath().size());
    for (G3D::Vector3 const& point : path.GetPath())
        points.push_back({ point.x, point.y, point.z });
    if (points.size() < 2)
        return Unreachable;

    float const length = TravelMath::PolylineLength(points);
    if (way)
        *way = std::move(points);
    return length;
}

float FallPercent(float drop)
{
    // Player::HandleFall's own arithmetic, from the top of the jump.
    constexpr float HarmlessFall = 14.57f;
    return drop + JumpRise < HarmlessFall ? 0.0f : std::max(0.0f, 1.8f * (drop + JumpRise) - 24.26f);
}

// The flight of a declared hop meets no wall, ceiling or slope on the way.
bool IsFlightClear(Player const* bot, Position const& from, Position const& to)
{
    Map const* map = bot->GetMap();
    JumpMath::Point const start = ToJumpPoint(from);
    JumpMath::Point const end = ToJumpPoint(to);
    float const duration = JumpMath::FlightTime(end.z - start.z);
    if (duration <= 0.0f)
        return false;

    constexpr int Steps = 12;
    constexpr float BodyHeight = 1.5f;
    constexpr float SlopeTolerance = 0.75f;
    JumpMath::Point last = start;
    for (int i = 1; i <= Steps; ++i)
    {
        float const u = float(i) / Steps;
        JumpMath::Point const at = { start.x + (end.x - start.x) * u, start.y + (end.y - start.y) * u,
            JumpMath::ArcHeight(start, end, duration, duration * u) };
        if (!map->isInLineOfSight(last.x, last.y, last.z + BodyHeight, at.x, at.y, at.z + BodyHeight, bot->GetPhaseMask(),
            LINEOFSIGHT_CHECK_VMAP, VMAP::ModelIgnoreFlags::Nothing))
            return false;
        if (i < Steps && map->GetGridHeight(at.x, at.y) > at.z + SlopeTolerance)
            return false;
        last = at;
    }
    return true;
}

// Measured once per map: the ground is the same in every match. Map threads
// share it, so it is built under its own lock and never changed afterwards.
std::shared_ptr<MeasuredMap const> GetMeasuredMap(Player const* bot, BattlegroundTravelMap const& travel)
{
    static std::mutex lock;
    static std::unordered_map<uint32, std::shared_ptr<MeasuredMap const>> measuredByMap;

    uint32 const nowMs = GameTime::GetGameTimeMS();
    std::lock_guard<std::mutex> guard(lock);
    std::shared_ptr<MeasuredMap const>& known = measuredByMap[bot->GetMapId()];
    if (known && (known->complete || nowMs - known->measuredMs < MeasureRetryMs))
        return known;

    // A swimmer or flyer gets straight lines from the pathfinder.
    if (bot->IsFlying() || bot->IsInWater())
        return known;

    auto measured = std::make_shared<MeasuredMap>();
    measured->measuredMs = nowMs;
    measured->links.reserve(travel.Links.size());
    uint32 usable = 0;
    for (std::size_t i = 0; i < travel.Links.size(); ++i)
    {
        // A later try only goes over what did not work before.
        if (known && known->links[i].usable)
        {
            measured->links.push_back(known->links[i]);
            ++usable;
            continue;
        }

        BattlegroundTravelLink const& declared = travel.Links[i];
        TravelMath::Link link;
        link.from = declared.From;
        link.to = declared.To;
        link.jump = declared.Jump;
        link.toll = declared.Toll;
        if (declared.From < travel.Nodes.size() && declared.To < travel.Nodes.size())
        {
            Position const& from = travel.Nodes[declared.From].Spot;
            Position const& to = travel.Nodes[declared.To].Spot;
            if (declared.Jump)
            {
                link.usable = IsFlightClear(bot, from, to);
                link.length = from.GetExactDist(&to);
                link.fallPercent = FallPercent(from.GetPositionZ() - to.GetPositionZ());
                link.points = { ToPoint(from), ToPoint(to) };
            }
            else
            {
                link.length = WalkLength(bot, from, to, &link.points);
                link.usable = link.length < Unreachable;
            }

            if (!link.usable)
            {
                measured->complete = false;
                TC_LOG_ERROR("playerbots.pvp.travel", "Travel map of map {}: the {} from {} to {} does not work and is left out.",
                    bot->GetMapId(), declared.Jump ? "hop" : "walk", travel.Nodes[declared.From].Name, travel.Nodes[declared.To].Name);
            }
        }
        usable += link.usable ? 1 : 0;
        measured->links.push_back(std::move(link));
    }

    TC_LOG_INFO("playerbots.pvp.travel", "Travel map of map {} measured: {} of {} stretches usable.",
        bot->GetMapId(), usable, uint32(travel.Links.size()));
    known = measured;
    return known;
}

struct TravelView
{
    Battleground* battleground = nullptr;
    BattlegroundTravelMap const* travel = nullptr;
    std::shared_ptr<MeasuredMap const> measured;
};

bool OpenTravelView(Player const* bot, TravelView& view)
{
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->InBattleground() || bot->GetVehicle() || bot->GetTransport())
        return false;

    view.battleground = bot->GetBattleground();
    if (!view.battleground || view.battleground->GetStatus() != STATUS_IN_PROGRESS)
        return false;

    view.travel = view.battleground->GetTravelMap();
    if (!view.travel || view.travel->Nodes.size() >= NoNode)
        return false;

    view.measured = GetMeasuredMap(bot, *view.travel);
    return view.measured != nullptr;
}

TeamId ResolveTeam(Battleground const* battleground, Player const* player)
{
    uint32 team = battleground->GetPlayerTeam(player->GetGUID());
    if (!team && player->GetBattlegroundId() == battleground->GetInstanceID())
        team = player->GetBGTeam();
    return team == ALLIANCE ? TEAM_ALLIANCE : team == HORDE ? TEAM_HORDE : TEAM_NEUTRAL;
}

// Enemies the bot's side knows about, and how free each is to come after it.
std::vector<TravelMath::Threat> CollectThreats(Player const* bot, Battleground const* battleground)
{
    std::vector<Player const*> friends;
    std::vector<Player const*> enemies;
    TeamId const team = ResolveTeam(battleground, bot);
    Map::PlayerList const& players = bot->GetMap()->GetPlayers();
    for (Map::PlayerList::const_iterator itr = players.begin(); itr != players.end(); ++itr)
    {
        Player const* player = itr->GetSource();
        if (!player || player == bot || !player->IsInWorld() || !player->IsAlive() || player->IsSpectator() || player->IsGameMaster())
            continue;

        TeamId const playerTeam = ResolveTeam(battleground, player);
        if (playerTeam == TEAM_NEUTRAL)
            continue;
        (playerTeam == team ? friends : enemies).push_back(player);
    }

    std::vector<TravelMath::Threat> threats;
    threats.reserve(enemies.size());
    for (Player const* enemy : enemies)
    {
        bool known = false;
        if (enemy->HasStealthAura() || enemy->HasInvisibilityAura())
            known = bot->IsWithinDistInMap(enemy, KnownHiddenReach) && bot->CanSeeOrDetect(enemy);
        else
            known = bot->IsWithinDistInMap(enemy, KnownEnemyReach) ||
                std::any_of(friends.begin(), friends.end(), [enemy](Player const* mate) { return mate->IsWithinDistInMap(enemy, KnownEnemyTeamReach); });
        if (!known)
            continue;

        auto const busyWith = std::count_if(friends.begin(), friends.end(),
            [enemy](Player const* mate) { return mate->IsWithinDistInMap(enemy, BusyEnemyReach); });
        threats.push_back({ ToPoint(*enemy), std::max(BusyEnemyMinimum, 1.0f - BusyEnemyRelief * float(busyWith)) });
    }
    return threats;
}

// How many enemies are near a spot, where the people on the floor above or
// below are far away.
float ThreatOnFloor(std::vector<TravelMath::Threat> const& threats, TravelMath::Point const& spot, float reach)
{
    float weight = 0.0f;
    for (TravelMath::Threat const& threat : threats)
        if (std::hypot(threat.at.x - spot.x, threat.at.y - spot.y) + HoldFloorYards * std::fabs(threat.at.z - spot.z) <= reach)
            weight += threat.weight;
    return weight;
}

bool IsAtHoldSpot(Player const* bot, Position const& spot)
{
    return bot->GetExactDist2d(spot.GetPositionX(), spot.GetPositionY()) <= HoldArrivedReach &&
        std::fabs(bot->GetPositionZ() - spot.GetPositionZ()) <= HoldSameFloor;
}

uint8 NodeAt(BattlegroundTravelMap const& travel, Position const& spot, float reach)
{
    uint8 best = NoNode;
    for (std::size_t i = 0; i < travel.Nodes.size(); ++i)
    {
        float const distance = travel.Nodes[i].Spot.GetExactDist(&spot);
        if (distance <= reach)
        {
            reach = distance;
            best = uint8(i);
        }
    }
    return best;
}

// The flag room a stand is in and the hold grounds round it.
struct HoldGrounds
{
    uint8 room = NoNode;
    uint8 top = NoNode;             // the highest of them
    std::vector<uint8> high;        // all of them, the flag room left out
};

HoldGrounds FindHoldGrounds(BattlegroundTravelMap const& travel, Position const& flagStand)
{
    HoldGrounds grounds;
    grounds.room = NodeAt(travel, flagStand, RouteGoalNodeReach);
    for (std::size_t i = 0; i < travel.Nodes.size(); ++i)
    {
        BattlegroundTravelNode const& node = travel.Nodes[i];
        if (!node.HoldGround || node.Spot.GetExactDist(&flagStand) > HoldGroundReach)
            continue;
        grounds.high.push_back(uint8(i));
        if (grounds.top == NoNode || node.Spot.GetPositionZ() > travel.Nodes[grounds.top].Spot.GetPositionZ())
            grounds.top = uint8(i);
    }
    return grounds;
}

// The stops of a team's way out, the field it leads to last.
struct WayOutView
{
    BattlegroundTravelMap const& travel;
    std::vector<uint8> const& way;

    Position const& Spot(std::size_t i) const { return travel.Nodes[way[i]].Spot; }
    std::size_t Graveyard() const { return way.size() - 2; }
    float FromRoom(Position const& spot) const { return spot.GetExactDist2d(Spot(0).GetPositionX(), Spot(0).GetPositionY()); }
    bool IsField(Position const& spot) const { return FromRoom(spot) > FromRoom(Spot(Graveyard())) + WayOutFieldMargin; }

    // The stop the bot stands at, the furthest along; way.size() for none.
    std::size_t StopAt(Player const* bot) const
    {
        for (std::size_t i = Graveyard() + 1; i-- > 0;)
            if (bot->GetExactDist2d(Spot(i).GetPositionX(), Spot(i).GetPositionY()) <= (i ? WayOutTopReach : WayOutRoomReach) &&
                std::fabs(bot->GetPositionZ() - Spot(i).GetPositionZ()) <= WayOutStartVertical)
                return i;
        return way.size();
    }

    bool HasFallenOff(Player const* bot) const
    {
        float lowest = Spot(0).GetPositionZ();
        for (std::size_t i = 1; i <= Graveyard(); ++i)
            lowest = std::min(lowest, Spot(i).GetPositionZ());
        return bot->GetPositionZ() < lowest - WayOutFallenOff;
    }
};

std::optional<WayOutView> GetWayOut(TravelView const& view, Player const* bot)
{
    TeamId const team = ResolveTeam(view.battleground, bot);
    if ((team != TEAM_ALLIANCE && team != TEAM_HORDE) || view.travel->WayOut[team].size() < 3)
        return std::nullopt;
    return WayOutView{ *view.travel, view.travel->WayOut[team] };
}

// Somebody to fight up here. People down in the field are where the bot is
// going anyway.
bool HasCompanyOnTop(Player const* bot, Battleground const* battleground)
{
    for (TravelMath::Threat const& threat : CollectThreats(bot, battleground))
        if (std::fabs(threat.at.z - bot->GetPositionZ()) <= WayOutEnemyVertical && bot->GetExactDist2d(threat.at.x, threat.at.y) <= WayOutEnemyReach)
            return true;
    return false;
}

// Some bots like the tunnel, some the top; each keeps its taste for a match.
float TollShare(Player const* bot)
{
    return float((bot->GetGUID().GetCounter() * 37u + bot->GetInstanceId() * 53u) % 100u) / 100.0f;
}

// Ways onto the map from where the bot stands: the nearest few nodes by the
// crow's flight, floors counted double, and those the nearest on foot leads on
// to, each walked by the pathfinder.
std::vector<TravelMath::Approach> BuildApproaches(Player const* bot, TravelView const& view, std::vector<uint8> const& always)
{
    BattlegroundTravelMap const& travel = *view.travel;
    std::vector<std::pair<float, uint8>> nearest;
    for (std::size_t i = 0; i < travel.Nodes.size(); ++i)
    {
        Position const& spot = travel.Nodes[i].Spot;
        float const distance = bot->GetExactDist2d(spot.GetPositionX(), spot.GetPositionY()) +
            2.0f * std::fabs(bot->GetPositionZ() - spot.GetPositionZ());
        if (distance <= RouteApproachReach)
            nearest.emplace_back(distance, uint8(i));
    }
    std::sort(nearest.begin(), nearest.end());
    if (nearest.size() > RouteApproaches)
        nearest.resize(RouteApproaches);
    for (uint8 node : always)
        if (node < travel.Nodes.size() &&
            std::none_of(nearest.begin(), nearest.end(), [node](std::pair<float, uint8> const& entry) { return entry.second == node; }))
            nearest.emplace_back(0.0f, node);

    std::vector<TravelMath::Approach> approaches;
    auto const walkTo = [&](uint8 node)
    {
        TravelMath::Approach approach;
        approach.node = node;
        Position const& spot = travel.Nodes[node].Spot;
        if (bot->GetExactDist(&spot) <= 2.0f)
            approach.points = { ToPoint(*bot) };
        else
            approach.length = WalkLength(bot, *bot, spot, &approach.points);
        if (approach.length < Unreachable)
            approaches.push_back(std::move(approach));
    };
    for (std::pair<float, uint8> const& entry : nearest)
        walkTo(entry.second);
    for (uint8 node : TravelMath::WaysOn(approaches, view.measured->links))
        walkTo(node);
    return approaches;
}

TravelMath::Link const* FindHop(MeasuredMap const& measured, uint8 from, uint8 to)
{
    for (TravelMath::Link const& link : measured.links)
        if (link.jump && link.usable && link.from == from && link.to == to)
            return &link;
    return nullptr;
}

bool CanAffordFall(Player const* bot, float fallPercent)
{
    if (fallPercent <= 0.0f)
        return true;
    bool const carrying = playerbot::PvpCore::IsBattlegroundFlagCarrier(bot);
    return bot->GetHealthPct() - fallPercent >= (carrying ? CarrierHealthReserve : LedgeHealthReserve);
}

// The hop that costs least on the way to a place, if the bot has one in reach.
// Always: it is going over the edge in any case. Otherwise only when that beats
// walking there.
TravelMath::Link const* PickLedge(Player const* bot, TravelView const& view, TravelState& state, Position const& destination, bool always)
{
    if (bot->IsFlying() || bot->IsInWater())
        return nullptr;

    struct Candidate
    {
        float estimate;
        TravelMath::Link const* hop;
    };
    std::vector<Candidate> candidates;
    for (TravelMath::Link const& link : view.measured->links)
    {
        if (!link.jump || !link.usable)
            continue;
        Position const& edge = view.travel->Nodes[link.from].Spot;
        if ((destination.GetPositionZ() > edge.GetPositionZ() - LedgeMinDrop && bot->GetExactDist2d(destination.GetPositionX(), destination.GetPositionY()) < LedgeSameGround) ||
            std::fabs(bot->GetPositionZ() - edge.GetPositionZ()) > LedgeReachVertical ||
            bot->GetExactDist2d(edge.GetPositionX(), edge.GetPositionY()) > LedgeReach || !CanAffordFall(bot, link.fallPercent))
            continue;
        candidates.push_back({ bot->GetExactDist(&edge) + view.travel->Nodes[link.to].Spot.GetExactDist(&destination), &link });
    }
    if (candidates.empty())
        return nullptr;

    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (!always && state.ledgeAskedMs && nowMs - state.ledgeAskedMs < LedgeRecheckMs &&
        state.ledgeAskedFor.GetExactDist(&destination) < LedgeRecheckDistance)
        return nullptr;
    state.ledgeAskedMs = nowMs;
    state.ledgeAskedFor = destination;

    std::sort(candidates.begin(), candidates.end(), [](Candidate const& a, Candidate const& b) { return a.estimate < b.estimate; });
    if (candidates.size() > LedgeCandidates)
        candidates.resize(LedgeCandidates);

    float const direct = always ? Unreachable : WalkLength(bot, *bot, destination);
    TravelMath::Link const* best = nullptr;
    float bestCost = Unreachable;
    float bestLength = Unreachable;
    for (Candidate const& candidate : candidates)
    {
        TravelMath::Link const& hop = *candidate.hop;
        Position const& edge = view.travel->Nodes[hop.from].Spot;
        float const toEdge = bot->GetExactDist(&edge) <= LedgeTakeOffReach ? 0.0f : WalkLength(bot, *bot, edge);
        if (toEdge >= Unreachable)
            continue;
        float const onward = WalkLength(bot, view.travel->Nodes[hop.to].Spot, destination);
        if (onward >= Unreachable)
            continue;

        float const length = toEdge + hop.length + hop.fallPercent * TravelMath::FallYardsPerPercent + onward;
        float const cost = length + float((bot->GetGUID().GetCounter() * 31u + hop.from * 17u) % LedgeTasteYards);
        if (cost < bestCost)
        {
            best = &hop;
            bestCost = cost;
            bestLength = length;
        }
    }

    if (!best || (direct < Unreachable && bestLength + LedgeMinSaving > direct))
        return nullptr;

    TC_LOG_DEBUG("playerbots.pvp.travel", "Ledge picked: bot={} ({}) {} > {}, {:.0f} yards against {:.0f} on foot.",
        bot->GetName(), bot->GetGUID().ToString(), view.travel->Nodes[best->from].Name, view.travel->Nodes[best->to].Name,
        bestLength, direct < Unreachable ? direct : -1.0f);
    return best;
}

void BeginLedge(TravelState& state, TravelMath::Link const& hop)
{
    state.ledge = playerbot::TravelRoutes::LedgeState::Walking;
    state.ledgeFrom = hop.from;
    state.ledgeTo = hop.to;
    state.ledgeSinceMs = GameTime::GetGameTimeMS();
}

std::string NameRoute(BattlegroundTravelMap const& travel, std::vector<uint8> const& nodes, std::size_t next)
{
    std::ostringstream names;
    for (std::size_t i = next; i < nodes.size(); ++i)
        names << (i > next ? " > " : "") << travel.Nodes[nodes[i]].Name;
    return names.str();
}
}

namespace playerbot
{
bool TravelRoutes::TryStartLedge(Player* bot, Position const& destination)
{
    TravelView view;
    if (!OpenTravelView(bot, view))
        return false;

    TravelState& state = TouchState(bot);
    if (state.ledge != LedgeState::None)
        return false;

    // A carrier that waits at home jumps only to where it means to wait. On the
    // roof it went over the edge after whatever it was fighting below.
    if (state.holdNode != NoNode && state.holdSpot.GetExactDist(&destination) > RouteHopReach &&
        playerbot::PvpCore::IsBattlegroundFlagCarrier(bot))
        return false;

    TravelMath::Link const* hop = PickLedge(bot, view, state, destination, false);
    if (!hop)
        return false;
    BeginLedge(state, *hop);
    return true;
}

TravelRoutes::LedgeState TravelRoutes::UpdateLedge(Player* bot, Position& walkTo)
{
    if (!IsTakingLedge(bot))
        return LedgeState::None;

    TravelState& state = TouchState(bot);
    TravelView view;
    TravelMath::Link const* hop = OpenTravelView(bot, view) ? FindHop(*view.measured, state.ledgeFrom, state.ledgeTo) : nullptr;
    if (!hop)
    {
        state.ClearLedge();
        return LedgeState::None;
    }

    uint32 const nowMs = GameTime::GetGameTimeMS();
    uint32 const elapsedMs = nowMs - state.ledgeSinceMs;
    Position const& edge = view.travel->Nodes[hop->from].Spot;
    Position const& landing = view.travel->Nodes[hop->to].Spot;

    if (state.ledge == LedgeState::Airborne)
    {
        bool const flying = bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE ||
            (bot->movespline->Initialized() && !bot->movespline->Finalized());
        if (elapsedMs < state.flightMs + LedgeLandingGraceMs && (flying || elapsedMs < 250))
            return LedgeState::Airborne;

        // Down. It hurts as much as it would a player: a bot sends no fall
        // packets, so the landing is reported for it. Not when the flight was
        // lost track of - a bot that died on the way and stands at a graveyard.
        if (elapsedMs < state.flightMs + LedgeLandingGraceMs && bot->GetExactDist2d(landing.GetPositionX(), landing.GetPositionY()) <= 15.0f)
        {
            MovementInfo info = bot->m_movementInfo;
            info.pos.Relocate(bot->GetPosition());
            bot->SetFallInformation(0, state.takeOffZ + JumpRise);
            bot->HandleFall(info);
            bot->SetFallInformation(0, bot->GetPositionZ());
        }
        TC_LOG_INFO("playerbots.pvp.travel", "Ledge hop landed: bot={} ({}) {} > {} at ({:.1f}, {:.1f}, {:.1f}), {:.1f} from the landing, after {} ms.",
            bot->GetName(), bot->GetGUID().ToString(), view.travel->Nodes[hop->from].Name, view.travel->Nodes[hop->to].Name,
            bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetExactDist(&landing), elapsedMs);

        // Carry on along the route from the landing.
        if (state.next + 1 < state.nodes.size() && state.nodes[state.next] == hop->from && state.nodes[state.next + 1] == hop->to)
            ++state.next;
        state.ClearLedge();
        return LedgeState::None;
    }

    // Getting on its mount, or calling its demon, before it jumps.
    if (bot->IsNonMeleeSpellCast(false))
        state.ledgeSinceMs = nowMs;

    if (nowMs - state.ledgeSinceMs > LedgeWalkTimeoutMs || !CanAffordFall(bot, hop->fallPercent) ||
        std::fabs(bot->GetPositionZ() - edge.GetPositionZ()) > LedgeReachVertical + 5.0f)
    {
        state.ClearLedge();
        state.ledgeAskedMs = nowMs;
        return LedgeState::None;
    }

    walkTo = edge;
    if (bot->GetExactDist2d(edge.GetPositionX(), edge.GetPositionY()) > LedgeTakeOffReach ||
        std::fabs(bot->GetPositionZ() - edge.GetPositionZ()) > 2.5f)
        return LedgeState::Walking;

    // At the edge, but tied up for a moment.
    if (bot->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING) ||
        bot->IsNonMeleeSpellCast(false) || JumpTurn::IsActive(bot))
        return LedgeState::Walking;

    // An ordinary running jump: the time it takes to come down that far under
    // gravity sets the pace, and the hump on the spline makes the rest of the
    // arc fall at exactly one gravity.
    float const duration = JumpMath::FlightTime(landing.GetPositionZ() - bot->GetPositionZ());
    if (duration <= 0.0f)
    {
        state.ClearLedge();
        return LedgeState::None;
    }

    float const distance = bot->GetExactDist(&landing);
    bot->GetMotionMaster()->Clear();
    bot->GetMotionMaster()->MoveJump(landing, distance / duration, JumpMath::Gravity * duration / 2.0f);
    state.ledge = LedgeState::Airborne;
    state.ledgeSinceMs = nowMs;
    state.flightMs = uint32(duration * float(IN_MILLISECONDS));
    state.takeOffZ = bot->GetPositionZ();
    return LedgeState::Airborne;
}

bool TravelRoutes::IsTakingLedge(Player const* bot)
{
    TravelState const* state = FindState(bot);
    return state && state->ledge != LedgeState::None;
}

bool TravelRoutes::NextStep(Player* bot, Position const& goal, Position& walkTo)
{
    TravelView view;
    if (!OpenTravelView(bot, view))
        return false;

    uint8 const goalNode = NodeAt(*view.travel, goal, RouteGoalNodeReach);
    if (goalNode == NoNode)
        return false;

    TravelState& state = TouchState(bot);
    if (bot->GetExactDist2d(goal.GetPositionX(), goal.GetPositionY()) <= RouteArriveReach &&
        std::fabs(bot->GetPositionZ() - goal.GetPositionZ()) <= RouteArriveVertical)
    {
        state.ClearRoute();
        return false;
    }

    if (state.goal != goalNode)
        state.ClearRoute();
    state.goal = goalNode;

    while (state.next + 1 < state.nodes.size() && !FindHop(*view.measured, state.nodes[state.next], state.nodes[state.next + 1]) &&
        bot->GetExactDist(&view.travel->Nodes[state.nodes[state.next]].Spot) <= RouteNodeReach)
        ++state.next;

    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (state.nodes.empty() || nowMs - state.plannedMs >= RouteReplanMs)
    {
        state.plannedMs = nowMs;
        std::vector<uint8> always;
        if (!state.nodes.empty())
            always.push_back(state.nodes[state.next]);
        std::vector<TravelMath::Approach> const approaches = BuildApproaches(bot, view, always);
        TravelMath::Planner const planner(view.travel->Nodes.size(), view.measured->links, CollectThreats(bot, view.battleground),
            bot->GetHealthPct() - CarrierHealthReserve, TollShare(bot));
        TravelMath::Route best = planner.Best(approaches, goalNode);

        float currentCost = Unreachable;
        if (!state.nodes.empty())
            for (TravelMath::Approach const& approach : approaches)
                if (approach.node == state.nodes[state.next])
                    currentCost = planner.Cost(approach, state.nodes, state.next);

        if (best.Found() && (currentCost >= Unreachable || best.cost + RouteSwitchMargin < currentCost))
        {
            TC_LOG_INFO("playerbots.pvp.travel", "Route: bot={} ({}) health={:.0f} takes {} (cost {:.0f}) instead of {} (cost {:.0f}).",
                bot->GetName(), bot->GetGUID().ToString(), bot->GetHealthPct(), NameRoute(*view.travel, best.nodes, 0), best.cost,
                state.nodes.empty() ? std::string("nothing") : NameRoute(*view.travel, state.nodes, state.next),
                currentCost < Unreachable ? currentCost : -1.0f);
            state.nodes = std::move(best.nodes);
            state.next = 0;
        }
        else if (currentCost >= Unreachable)
            state.nodes.clear();
    }

    if (state.nodes.empty() || state.next >= state.nodes.size())
    {
        state.next = 0;
        return false;
    }

    uint8 const node = state.nodes[state.next];
    walkTo = view.travel->Nodes[node].Spot;
    if (state.next + 1 < state.nodes.size() && state.ledge == LedgeState::None && bot->GetExactDist(&walkTo) <= RouteHopReach)
        if (TravelMath::Link const* hop = FindHop(*view.measured, node, state.nodes[state.next + 1]))
            BeginLedge(state, *hop);
    return true;
}

bool TravelRoutes::IsAtWayOut(Player* bot)
{
    TravelView view;
    if (!OpenTravelView(bot, view))
        return false;
    std::optional<WayOutView> const out = GetWayOut(view, bot);
    return out && out->StopAt(bot) < out->way.size();
}

bool TravelRoutes::StartWayOut(Player* bot, Position const* destination)
{
    TravelView view;
    if (!OpenTravelView(bot, view) || bot->GetHealthPct() < WayOutMinHealth)
        return false;

    std::optional<WayOutView> const out = GetWayOut(view, bot);
    if (!out || (destination && !out->IsField(*destination)))
        return false;
    std::size_t const stop = out->StopAt(bot);
    if (stop >= out->way.size())
        return false;

    TravelState& state = TouchState(bot);
    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (state.wayOutNext || state.ledge != LedgeState::None || (state.wayOutNotBeforeMs && int32(state.wayOutNotBeforeMs - nowMs) > 0))
        return false;
    if (HasCompanyOnTop(bot, view.battleground))
    {
        state.wayOutNotBeforeMs = nowMs + WayOutRetryMs / 3;
        return false;
    }

    state.wayOutNext = stop + 1;
    state.wayOutSinceMs = nowMs;
    state.wayOutGoal = destination ? *destination : out->Spot(out->way.size() - 1);
    TC_LOG_DEBUG("playerbots.pvp.travel", "Way out: bot={} ({}) leaves its base from the {}.",
        bot->GetName(), bot->GetGUID().ToString(), view.travel->Nodes[out->way[stop]].Name);
    return true;
}

bool TravelRoutes::NextStepOut(Player* bot, Position& walkTo)
{
    if (!IsLeavingBase(bot))
        return false;

    TravelState& state = TouchState(bot);
    uint32 const nowMs = GameTime::GetGameTimeMS();
    TravelView view;
    std::optional<WayOutView> const out = OpenTravelView(bot, view) ? GetWayOut(view, bot) : std::nullopt;
    if (!out || state.wayOutNext >= out->way.size() || nowMs - state.wayOutSinceMs > WayOutTimeoutMs ||
        out->HasFallenOff(bot) || HasCompanyOnTop(bot, view.battleground))
    {
        state.wayOutNext = 0;
        state.wayOutNotBeforeMs = nowMs + WayOutRetryMs;
        return false;
    }

    while (state.wayOutNext <= out->Graveyard() && bot->GetExactDist(&out->Spot(state.wayOutNext)) <= WayOutNodeReach)
        ++state.wayOutNext;
    if (state.wayOutNext <= out->Graveyard())
    {
        walkTo = out->Spot(state.wayOutNext);
        return true;
    }

    // Up at the ledges. Whichever this bot likes takes it down. Too hurt to
    // jump, it is on its own from here.
    state.wayOutNext = 0;
    TravelMath::Link const* hop = state.ledge == LedgeState::None ? PickLedge(bot, view, state, state.wayOutGoal, true) : nullptr;
    if (!hop)
    {
        state.wayOutNotBeforeMs = nowMs + WayOutRetryMs;
        return false;
    }
    BeginLedge(state, *hop);
    walkTo = view.travel->Nodes[hop->from].Spot;
    return true;
}

bool TravelRoutes::IsLeavingBase(Player const* bot)
{
    TravelState const* state = FindState(bot);
    return state && state->wayOutNext;
}

void TravelRoutes::StopLeaving(Player const* bot)
{
    if (!IsLeavingBase(bot))
        return;
    TravelState& state = TouchState(bot);
    state.wayOutNext = 0;
    state.wayOutNotBeforeMs = GameTime::GetGameTimeMS() + WayOutRetryMs;
}

bool TravelRoutes::MayMountOnTheWay(Player const* bot)
{
    TravelState const* state = FindState(bot);
    return state && (state->wayOutNext || state->ledge == LedgeState::Walking);
}

bool TravelRoutes::CutOffUnderLedge(Player* bot, Player const* carrier, Position& waitAt)
{
    TravelView view;
    std::optional<WayOutView> const out = carrier && OpenTravelView(bot, view) ? GetWayOut(view, bot) : std::nullopt;
    if (!out)
        return false;

    bool onTop = false;
    for (std::size_t i = 1; i <= out->Graveyard() && !onTop; ++i)
        onTop = carrier->GetExactDist2d(out->Spot(i).GetPositionX(), out->Spot(i).GetPositionY()) <= CutOffTopReach &&
            std::fabs(carrier->GetPositionZ() - out->Spot(i).GetPositionZ()) <= CutOffTopVertical;

    TravelState& state = TouchState(bot);
    if (!onTop)
    {
        state.cutOff = false;
        state.cutOffSinceMs = 0;
        state.cutOffDecidedMs = 0;
        return false;
    }

    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (!state.cutOffSinceMs)
        state.cutOffSinceMs = nowMs;
    if (nowMs - state.cutOffSinceMs > CutOffPatienceMs)
    {
        state.cutOff = false;
        return false;
    }

    if (!state.cutOffDecidedMs || nowMs - state.cutOffDecidedMs >= CutOffRecheckMs)
    {
        state.cutOffDecidedMs = nowMs;
        state.cutOff = false;

        TravelMath::Link const* nearest = nullptr;
        float nearestDistance = CutOffLedgeReach;
        for (TravelMath::Link const& link : view.measured->links)
        {
            // Only the ones that lead out: nobody leaves by jumping back down
            // into the flag room.
            if (!link.jump || !link.usable || out->FromRoom(view.travel->Nodes[link.to].Spot) < out->FromRoom(view.travel->Nodes[link.from].Spot))
                continue;
            Position const& edge = view.travel->Nodes[link.from].Spot;
            float const distance = carrier->GetExactDist2d(edge.GetPositionX(), edge.GetPositionY());
            if (distance < nearestDistance && std::fabs(edge.GetPositionZ() - carrier->GetPositionZ()) <= LedgeReachVertical)
            {
                nearest = &link;
                nearestDistance = distance;
            }
        }
        if (nearest)
        {
            // A few steps out from where it comes down, not all on one spot.
            Position const& edge = view.travel->Nodes[nearest->from].Spot;
            Position spot = view.travel->Nodes[nearest->to].Spot;
            float const outward = std::atan2(spot.GetPositionY() - edge.GetPositionY(), spot.GetPositionX() - edge.GetPositionX());
            float const step = 2.0f + 3.0f * float(bot->GetGUID().GetCounter() % 3u);
            float x = spot.GetPositionX() + step * std::cos(outward);
            float y = spot.GetPositionY() + step * std::sin(outward);
            float z = spot.GetPositionZ() + 2.0f;
            bot->UpdateGroundPositionZ(x, y, z);
            spot.Relocate(x, y, z);

            float const under = WalkLength(bot, *bot, spot);
            state.cutOff = under < Unreachable && under < WalkLength(bot, *bot, *carrier);
            state.cutOffSpot = spot;
        }
    }

    if (!state.cutOff)
        return false;
    state.cutOffLastMs = nowMs;
    waitAt = state.cutOffSpot;
    return true;
}

bool TravelRoutes::IsCuttingOff(Player const* bot)
{
    constexpr uint32 StillMs = 500;
    TravelState const* state = FindState(bot);
    return state && state->cutOff && GameTime::GetGameTimeMS() - state->cutOffLastMs <= StillMs;
}

Position TravelRoutes::ChooseHoldGround(Player* bot, Position const& ownFlagStand, bool stalemate)
{
    TravelView view;
    TravelState const* known = FindState(bot);
    float const reach = known && known->holdNode != NoNode ? HoldForgetReach : HoldDecideReach;
    if (!OpenTravelView(bot, view) || bot->GetExactDist2d(ownFlagStand.GetPositionX(), ownFlagStand.GetPositionY()) > reach)
    {
        StopHolding(bot);
        return ownFlagStand;
    }

    HoldGrounds const base = FindHoldGrounds(*view.travel, ownFlagStand);
    uint8 const room = base.room;
    uint8 const top = base.top;
    if (room == NoNode || top == NoNode)
        return ownFlagStand;

    TravelState& state = TouchState(bot);
    uint32 const nowMs = GameTime::GetGameTimeMS();
    if (state.holdNode == NoNode || nowMs - state.holdDecidedMs >= HoldRecheckMs)
    {
        state.holdDecidedMs = nowMs;
        bool const arrived = state.holdNode != NoNode && IsAtHoldSpot(bot, state.holdSpot);
        bool const onHighGround = arrived && state.holdAway;
        bool const stayDown = state.droppedMs && nowMs - state.droppedMs < HoldStayDownMs;
        auto const share = [bot, &state](uint32 salt) { return (bot->GetGUID().GetCounter() * 41u + bot->GetInstanceId() * 59u + state.holdMoves * 37u + salt) % 100u; };

        // The roof, by default: the safest place there is, and the flag is one
        // jump away. Chased, the carrier fights nobody it can lead round the
        // base: off the roof to the balcony or the floor, off the balcony, and
        // up again by the stairs or the hill.
        std::vector<TravelMath::Threat> const threats = CollectThreats(bot, view.battleground);
        bool const chased = ThreatOnFloor(threats, ToPoint(*bot), HoldChasedReach) >= HoldChasedWeight;
        float const alarm = TravelMath::DangerYardsPerEnemy * (1.0f + HoldHurtAlarm * (1.0f - bot->GetHealthPct() / 100.0f));

        std::vector<uint8> grounds = base.high;
        grounds.push_back(room);
        std::vector<TravelMath::Approach> const approaches = BuildApproaches(bot, view, grounds);
        TravelMath::Planner const planner(view.travel->Nodes.size(), view.measured->links, threats, bot->GetHealthPct() - CarrierHealthReserve);

        uint8 chosen = NoNode;
        float chosenCost = Unreachable;
        for (uint8 node : grounds)
        {
            TravelMath::Route const route = planner.Best(approaches, node);
            if (!route.Found())
                continue;

            Position const& spot = view.travel->Nodes[node].Spot;
            bool const current = node == state.holdNode;
            float cost = route.cost + (current ? 0.0f : HoldSwitchMargin) + alarm * ThreatOnFloor(threats, ToPoint(spot), HoldDangerReach);
            if (current && arrived && chased)
                cost += HoldMoveOnYards;

            if (node == room)
            {
                // Our flag lies somewhere in the field: it may be home before
                // the carrier is, so there is no call to go up.
                if (stalemate)
                    cost += onHighGround || stayDown ? HoldFlagRoomDislikeAfterDrop : HoldFlagRoomDislike;
            }
            else if (node != top && !current)
            {
                bool const stepDown = bot->GetPositionZ() >= spot.GetPositionZ() - HoldSameFloor &&
                    bot->GetExactDist2d(spot.GetPositionX(), spot.GetPositionY()) <= HoldStepDownReach;
                if (stepDown)
                    cost += HoldBalconyDislike + (share(0) < HoldFloorFirstPercent ? HoldFloorFirstYards : 0.0f);
                else if (chased && arrived)
                    cost += HoldStairsDislike + (share(0) < 50 ? HoldStairsLapYards : 0.0f);
                else
                    continue;
            }

            if (cost < chosenCost)
            {
                chosen = node;
                chosenCost = cost;
            }
        }
        if (chosen == NoNode)
            chosen = room;

        if (chosen != state.holdNode)
        {
            TC_LOG_INFO("playerbots.pvp.travel", "Hold ground: bot={} ({}) health={:.0f}{}{} goes to {} instead of {}.",
                bot->GetName(), bot->GetGUID().ToString(), bot->GetHealthPct(), chased ? " chased" : "", stalemate ? "" : " flag dropped",
                view.travel->Nodes[chosen].Name, state.holdNode == NoNode ? "nowhere" : view.travel->Nodes[state.holdNode].Name);
            if (onHighGround && view.travel->Nodes[chosen].Spot.GetPositionZ() < state.holdSpot.GetPositionZ())
                state.droppedMs = nowMs;
            ++state.holdMoves;
        }
        state.holdNode = chosen;
        state.holdAway = chosen != room;
        state.holdSpot = chosen == room ? ownFlagStand : view.travel->Nodes[chosen].Spot;
    }

    return state.holdSpot;
}

std::vector<Position> TravelRoutes::FindTrapPosts(Player const* viewer, Player const* carrier, Position const& carrierStand)
{
    TravelView view;
    if (!carrier || !OpenTravelView(viewer, view) ||
        carrier->GetExactDist2d(carrierStand.GetPositionX(), carrierStand.GetPositionY()) > TrapCarrierReach)
        return {};

    HoldGrounds const base = FindHoldGrounds(*view.travel, carrierStand);
    if (base.room == NoNode || base.top == NoNode)
        return {};

    // Up to the roof there is one way on foot; the first stop on it is where a
    // carrier that runs from the flag room comes by.
    TravelMath::Approach fromRoom;
    fromRoom.node = base.room;
    fromRoom.points = { ToPoint(carrierStand) };
    TravelMath::Planner const planner(view.travel->Nodes.size(), view.measured->links, std::vector<TravelMath::Threat>(), 0.0f);
    TravelMath::Route const up = planner.Best({ fromRoom }, base.top);
    if (up.nodes.size() < 2)
        return {};

    Position const& foot = view.travel->Nodes[up.nodes[1]].Spot;
    bool const inFlagRoom = std::fabs(carrier->GetPositionZ() - carrierStand.GetPositionZ()) <= HoldSameFloor &&
        carrier->GetExactDist2d(carrierStand.GetPositionX(), carrierStand.GetPositionY()) <= TrapRoomReach;
    if (inFlagRoom)
        return { foot, carrierStand };
    return { carrierStand, foot };
}

void TravelRoutes::WaitInAmbush(Player const* bot, Position const& post)
{
    TravelState& state = TouchState(bot);
    state.cutOff = true;
    state.cutOffSpot = post;
    state.cutOffLastMs = GameTime::GetGameTimeMS();
}

void TravelRoutes::StopHolding(Player const* bot)
{
    if (!bot)
        return;
    if (TravelState* state = LockedFind(g_TravelStates, bot->GetGUID().GetRawValue()))
        state->ClearHold();
}

bool TravelRoutes::IsOnHoldGround(Player const* bot)
{
    TravelState const* state = FindState(bot);
    return state && state->holdNode != NoNode && state->ledge == LedgeState::None && IsAtHoldSpot(bot, state->holdSpot);
}

bool TravelRoutes::IsChangingHoldGround(Player const* bot)
{
    TravelState const* state = FindState(bot);
    return state && state->holdAway && !IsOnHoldGround(bot);
}

std::string TravelRoutes::Describe(Player const* bot)
{
    TravelView view;
    TravelState const* state = FindState(bot);
    if (!state || !OpenTravelView(bot, view))
        return "no route";

    std::ostringstream line;
    line << (state->nodes.empty() ? std::string("no route") : "route " + NameRoute(*view.travel, state->nodes, std::min(state->next, state->nodes.size() - 1)));
    if (state->ledge != LedgeState::None)
        line << (state->ledge == LedgeState::Airborne ? ", in the air off " : ", walking to ") << view.travel->Nodes[state->ledgeFrom].Name;
    if (state->wayOutNext)
        line << ", leaving the base";
    if (IsCuttingOff(bot))
        line << ", cutting the carrier off under a ledge";
    if (state->holdNode < view.travel->Nodes.size())
        line << ", holding at " << view.travel->Nodes[state->holdNode].Name;
    return line.str();
}
}
