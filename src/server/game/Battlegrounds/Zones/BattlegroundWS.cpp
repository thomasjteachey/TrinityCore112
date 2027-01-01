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

#include "BattlegroundWS.h"
#include "BattlegroundMgr.h"
#include "Chat.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "Object.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"
#include "World.h"
#include <iomanip>
#include <sstream>
#include <string>

BattlegroundWS::BattlegroundWS()
{
    BgObjects.resize(BG_WS_OBJECT_MAX);
    BgCreatures.resize(BG_CREATURES_MAX_WS);

    _flagSpellForceTimer = 0;
    _bothFlagsKept = false;
    _flagDebuffState = 0;
    m_FlagKeepers[TEAM_ALLIANCE].Clear();
    m_FlagKeepers[TEAM_HORDE].Clear();
    m_DroppedFlagGUID[TEAM_ALLIANCE].Clear();
    m_DroppedFlagGUID[TEAM_HORDE].Clear();
    _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_ON_BASE;
    _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_ON_BASE;
    _flagsTimer[TEAM_ALLIANCE] = 0;
    _flagsTimer[TEAM_HORDE] = 0;
    _flagsDropTimer[TEAM_ALLIANCE] = 0;
    _flagsDropTimer[TEAM_HORDE] = 0;
    _lastFlagCaptureTeam = 0;
    m_ReputationCapture = 0;
    _minutesElapsed = 0;
}

void BattlegroundWGScore::BuildObjectivesBlock(WorldPacket& data)
{
    data << uint32(2); // Objectives Count
    data << uint32(FlagCaptures);
    data << uint32(FlagReturns);
}

BattlegroundWS::~BattlegroundWS() { }

ObjectGuid BattlegroundWS::GetFlagPickupGUID(ObjectGuid playerGuid) const
{
    if (GetStatus() != STATUS_IN_PROGRESS || playerGuid.IsEmpty())
        return ObjectGuid::Empty;

    uint32 const playerTeam = GetPlayerTeam(playerGuid);
    if (playerTeam != ALLIANCE && playerTeam != HORDE)
        return ObjectGuid::Empty;

    TeamId const ownFlagTeam = GetTeamIndexByTeamId(playerTeam);
    TeamId const enemyFlagTeam = ownFlagTeam == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE;

    // A carrier's objective is the capture point, not another interactable flag.
    if (m_FlagKeepers[enemyFlagTeam] == playerGuid)
        return ObjectGuid::Empty;

    // Returning a friendly dropped flag is immediately useful and uses the
    // same normal GameObject interaction path as taking an enemy flag.
    if (_flagState[ownFlagTeam] == BG_WS_FLAG_STATE_ON_GROUND)
        return m_DroppedFlagGUID[ownFlagTeam];

    if (_flagState[enemyFlagTeam] == BG_WS_FLAG_STATE_ON_BASE)
        return BgObjects[enemyFlagTeam == TEAM_ALLIANCE ? BG_WS_OBJECT_A_FLAG : BG_WS_OBJECT_H_FLAG];

    if (_flagState[enemyFlagTeam] == BG_WS_FLAG_STATE_ON_GROUND)
        return m_DroppedFlagGUID[enemyFlagTeam];

    return ObjectGuid::Empty;
}

bool BattlegroundWS::GetFlagCapturePosition(ObjectGuid carrierGuid, Position& position) const
{
    if (GetStatus() != STATUS_IN_PROGRESS || carrierGuid.IsEmpty())
        return false;

    uint32 const carrierTeam = GetPlayerTeam(carrierGuid);
    if (carrierTeam != ALLIANCE && carrierTeam != HORDE)
        return false;

    TeamId const carrierTeamId = GetTeamIndexByTeamId(carrierTeam);
    TeamId const carriedFlagTeam = carrierTeamId == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE;
    if (_flagState[carriedFlagTeam] != BG_WS_FLAG_STATE_ON_PLAYER || m_FlagKeepers[carriedFlagTeam] != carrierGuid)
        return false;

    // These are the same capture triggers used by HandleFlagRoomCapturePoint.
    uint32 const areaTriggerId = carriedFlagTeam == TEAM_ALLIANCE ? 3647 : 3646;
    AreaTriggerEntry const* areaTrigger = sAreaTriggerStore.LookupEntry(areaTriggerId);
    if (!areaTrigger)
        return false;

    position.Relocate(areaTrigger->Pos.X, areaTrigger->Pos.Y, areaTrigger->Pos.Z, 0.0f);
    return true;
}

uint32 BattlegroundWS::GetFlagCaptureAreaTrigger(ObjectGuid carrierGuid) const
{
    Position capturePosition;
    if (!GetFlagCapturePosition(carrierGuid, capturePosition))
        return 0;

    // The carrier's own flag room, the trigger HandleAreaTrigger scores in.
    return GetPlayerTeam(carrierGuid) == ALLIANCE ? 3646 : 3647;
}

// The ways in and out of the two bases, and the ledges people hop off. Every
// point was read off the navmesh, and every hop checked against the terrain
// under it: a running jump that comes down 10 to 15 yards out. Both graveyards
// stand on a cliff the navmesh leads down only by the far side of the base -
// 317 yards to midfield for the Alliance and 383 for the Horde, against 226
// and 243 over the edge.
// The roof is open over the flag room: a running jump from the lip comes down
// on the balcony that looks over the flag, 11 yards below and free, or on the
// floor beside the flag, 22 below for a fifth of one's health. The front of both
// roofs has a parapet no jump clears.
enum BattlegroundWSTravelNodes : uint8
{
    WS_TRAVEL_A_FLAG,
    WS_TRAVEL_A_TUNNEL,
    WS_TRAVEL_A_TUNNEL_MOUTH,
    WS_TRAVEL_A_BALCONY,
    WS_TRAVEL_A_PLATEAU,
    WS_TRAVEL_A_RAMP_FOOT,
    WS_TRAVEL_A_HILL,
    WS_TRAVEL_A_ROOF_BACK,
    WS_TRAVEL_A_ROOF,
    WS_TRAVEL_A_GRAVEYARD,
    WS_TRAVEL_A_GY_WEST_EDGE,
    WS_TRAVEL_A_GY_WEST_LANDING,
    WS_TRAVEL_A_GY_SOUTH_EDGE,
    WS_TRAVEL_A_GY_SOUTH_LANDING,
    WS_TRAVEL_A_GY_NORTH_EDGE,
    WS_TRAVEL_A_GY_NORTH_LANDING,
    WS_TRAVEL_A_PLATEAU_EDGE,
    WS_TRAVEL_A_PLATEAU_LANDING,
    WS_TRAVEL_A_ROOF_HOLE,
    WS_TRAVEL_A_ROOF_HOLE_LANDING,
    WS_TRAVEL_A_ROOF_WATCH,
    WS_TRAVEL_A_ROOF_BALCONY_EDGE,
    WS_TRAVEL_A_FLAG_BALCONY,
    WS_TRAVEL_A_ROOF_FLAG_EDGE,
    WS_TRAVEL_A_ROOF_FLAG_LANDING,
    WS_TRAVEL_A_FLAG_BALCONY_EDGE,
    WS_TRAVEL_A_FLAG_BALCONY_LANDING,
    WS_TRAVEL_MID,
    WS_TRAVEL_MID_NORTH,
    WS_TRAVEL_MID_SOUTH,
    WS_TRAVEL_H_FLAG,
    WS_TRAVEL_H_TUNNEL,
    WS_TRAVEL_H_TUNNEL_MOUTH,
    WS_TRAVEL_H_BALCONY,
    WS_TRAVEL_H_PLATEAU,
    WS_TRAVEL_H_RAMP_FOOT,
    WS_TRAVEL_H_HILL,
    WS_TRAVEL_H_ROOF_BACK,
    WS_TRAVEL_H_ROOF,
    WS_TRAVEL_H_GRAVEYARD,
    WS_TRAVEL_H_GY_EAST_EDGE,
    WS_TRAVEL_H_GY_EAST_LANDING,
    WS_TRAVEL_H_GY_NORTH_EDGE,
    WS_TRAVEL_H_GY_NORTH_LANDING,
    WS_TRAVEL_H_GY_SOUTH_EDGE,
    WS_TRAVEL_H_GY_SOUTH_LANDING,
    WS_TRAVEL_H_RAMP_EDGE,
    WS_TRAVEL_H_RAMP_LANDING,
    WS_TRAVEL_H_ROOF_HOLE,
    WS_TRAVEL_H_ROOF_HOLE_LANDING,
    WS_TRAVEL_H_ROOF_WATCH,
    WS_TRAVEL_H_ROOF_BALCONY_EDGE,
    WS_TRAVEL_H_FLAG_BALCONY,
    WS_TRAVEL_H_ROOF_FLAG_EDGE,
    WS_TRAVEL_H_ROOF_FLAG_LANDING,
    WS_TRAVEL_H_FLAG_BALCONY_EDGE,
    WS_TRAVEL_H_FLAG_BALCONY_LANDING
};

BattlegroundTravelMap const BG_WS_TravelMap =
{
    {
        { "alliance flag room", Position(1540.4f, 1481.3f, 352.1f), false },
        { "alliance tunnel", Position(1478.0f, 1458.0f, 342.6f), false },
        { "alliance tunnel mouth", Position(1365.0f, 1461.0f, 324.8f), false },
        { "alliance balcony", Position(1471.0f, 1458.0f, 362.6f), false },
        { "alliance plateau", Position(1440.0f, 1480.0f, 351.7f), false },
        { "alliance ramp foot", Position(1374.0f, 1483.0f, 327.0f), false },
        { "alliance hill", Position(1477.0f, 1424.0f, 342.9f), false },
        { "alliance roof path", Position(1511.0f, 1408.0f, 371.5f), false },
        { "alliance roof", Position(1480.0f, 1490.0f, 373.8f), false },
        { "alliance graveyard", Position(1415.0f, 1545.0f, 343.0f), false },
        { "alliance graveyard ledge", Position(1398.1f, 1560.8f, 342.4f), false },
        { "field under the alliance graveyard", Position(1384.3f, 1555.1f, 320.9f), false },
        { "alliance graveyard south ledge", Position(1412.7f, 1537.9f, 341.4f), false },
        { "field south of the alliance graveyard", Position(1401.6f, 1533.3f, 323.2f), false },
        { "alliance graveyard north ledge", Position(1396.3f, 1570.7f, 340.9f), false },
        { "field north of the alliance graveyard", Position(1382.4f, 1564.9f, 321.0f), false },
        { "alliance plateau ledge", Position(1408.8f, 1517.6f, 342.6f), false },
        { "field under the alliance plateau", Position(1394.8f, 1517.6f, 324.5f), false },
        { "alliance roof opening", Position(1503.7f, 1482.7f, 373.8f), false },
        { "alliance flag room hall", Position(1509.5f, 1468.8f, 352.2f), false },
        { "alliance roof by the opening", Position(1515.0f, 1459.0f, 373.8f), true },
        { "alliance roof opening over the balcony", Position(1522.6f, 1463.7f, 373.8f), false },
        { "alliance balcony over the flag", Position(1526.4f, 1454.5f, 362.9f), true },
        { "alliance roof opening over the flag", Position(1518.7f, 1467.5f, 373.8f), false },
        { "alliance flag room floor", Position(1527.9f, 1476.7f, 352.1f), false },
        { "alliance balcony rail", Position(1529.5f, 1467.9f, 362.9f), false },
        { "floor under the alliance balcony", Position(1529.5f, 1477.9f, 352.0f), false },
        { "midfield", Position(1227.0f, 1476.0f, 307.5f), false },
        { "midfield north", Position(1230.0f, 1556.0f, 307.4f), false },
        { "midfield south", Position(1227.0f, 1390.0f, 310.6f), false },
        { "horde flag room", Position(916.0f, 1434.4f, 345.6f), false },
        { "horde tunnel", Position(981.0f, 1461.0f, 337.0f), false },
        { "horde tunnel mouth", Position(1110.0f, 1461.0f, 317.1f), false },
        { "horde balcony", Position(970.0f, 1459.0f, 356.3f), false },
        { "horde plateau", Position(1000.0f, 1445.0f, 350.2f), false },
        { "horde ramp foot", Position(1081.0f, 1544.0f, 318.1f), false },
        { "horde hill", Position(981.0f, 1493.0f, 339.0f), false },
        { "horde roof path", Position(944.0f, 1514.0f, 361.5f), false },
        { "horde roof", Position(952.0f, 1432.0f, 367.5f), false },
        { "horde graveyard", Position(1035.0f, 1390.0f, 341.0f), false },
        { "horde graveyard ledge", Position(1058.4f, 1391.6f, 339.6f), false },
        { "field under the horde graveyard", Position(1070.4f, 1396.6f, 324.5f), false },
        { "horde graveyard north ledge", Position(1062.1f, 1401.5f, 337.0f), false },
        { "field north of the horde graveyard", Position(1074.1f, 1396.5f, 324.2f), false },
        { "horde graveyard south ledge", Position(1064.7f, 1371.1f, 340.4f), false },
        { "field south of the horde graveyard", Position(1077.6f, 1365.7f, 322.9f), false },
        { "horde ramp ledge", Position(1070.5f, 1520.4f, 338.5f), false },
        { "field under the horde ramp", Position(1084.4f, 1526.1f, 317.8f), false },
        { "horde roof opening", Position(944.8f, 1449.3f, 367.8f), false },
        { "horde flag room hall", Position(940.6f, 1439.2f, 345.6f), false },
        { "horde roof by the opening", Position(938.0f, 1457.0f, 367.8f), true },
        { "horde roof opening over the balcony", Position(932.0f, 1450.0f, 368.2f), false },
        { "horde balcony over the flag", Position(928.2f, 1459.2f, 356.3f), true },
        { "horde roof opening over the flag", Position(937.0f, 1449.3f, 367.8f), false },
        { "horde flag room floor", Position(932.0f, 1437.3f, 345.8f), false },
        { "horde balcony rail", Position(926.0f, 1452.0f, 356.0f), false },
        { "floor under the horde balcony", Position(929.8f, 1442.8f, 345.8f), false }
    },
    {
        // Alliance base
        { WS_TRAVEL_A_FLAG, WS_TRAVEL_A_TUNNEL, false },
        { WS_TRAVEL_A_TUNNEL, WS_TRAVEL_A_TUNNEL_MOUTH, false, 120.0f },
        { WS_TRAVEL_A_FLAG, WS_TRAVEL_A_BALCONY, false },
        { WS_TRAVEL_A_BALCONY, WS_TRAVEL_A_PLATEAU, false },
        { WS_TRAVEL_A_FLAG, WS_TRAVEL_A_PLATEAU, false },
        { WS_TRAVEL_A_PLATEAU, WS_TRAVEL_A_GRAVEYARD, false },
        { WS_TRAVEL_A_PLATEAU, WS_TRAVEL_A_PLATEAU_EDGE, false },
        { WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_A_PLATEAU_EDGE, false },
        { WS_TRAVEL_A_PLATEAU, WS_TRAVEL_A_RAMP_FOOT, false },
        { WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_A_RAMP_FOOT, false },
        { WS_TRAVEL_A_TUNNEL, WS_TRAVEL_A_HILL, false },
        { WS_TRAVEL_A_HILL, WS_TRAVEL_A_ROOF_BACK, false },
        { WS_TRAVEL_A_ROOF_BACK, WS_TRAVEL_A_ROOF, false },
        { WS_TRAVEL_A_TUNNEL_MOUTH, WS_TRAVEL_A_RAMP_FOOT, false },
        { WS_TRAVEL_A_ROOF, WS_TRAVEL_A_ROOF_HOLE, false },
        { WS_TRAVEL_A_ROOF_HOLE_LANDING, WS_TRAVEL_A_FLAG, false },
        { WS_TRAVEL_A_ROOF_HOLE_LANDING, WS_TRAVEL_A_TUNNEL, false },
        { WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_A_GY_WEST_EDGE, false },
        { WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_A_GY_SOUTH_EDGE, false },
        { WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_A_GY_NORTH_EDGE, false },
        { WS_TRAVEL_A_TUNNEL_MOUTH, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_TUNNEL_MOUTH, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_TUNNEL_MOUTH, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_RAMP_FOOT, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_RAMP_FOOT, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_RAMP_FOOT, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_GY_WEST_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_GY_WEST_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_GY_WEST_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_GY_SOUTH_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_GY_SOUTH_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_GY_SOUTH_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_GY_NORTH_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_GY_NORTH_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_GY_NORTH_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_PLATEAU_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_A_PLATEAU_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_A_PLATEAU_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_A_GY_WEST_EDGE, WS_TRAVEL_A_GY_WEST_LANDING, true },
        { WS_TRAVEL_A_GY_SOUTH_EDGE, WS_TRAVEL_A_GY_SOUTH_LANDING, true },
        { WS_TRAVEL_A_GY_NORTH_EDGE, WS_TRAVEL_A_GY_NORTH_LANDING, true },
        { WS_TRAVEL_A_PLATEAU_EDGE, WS_TRAVEL_A_PLATEAU_LANDING, true },
        { WS_TRAVEL_A_ROOF_HOLE, WS_TRAVEL_A_ROOF_HOLE_LANDING, true },
        { WS_TRAVEL_A_ROOF_BACK, WS_TRAVEL_A_ROOF_WATCH, false },
        { WS_TRAVEL_A_ROOF, WS_TRAVEL_A_ROOF_WATCH, false },
        { WS_TRAVEL_A_ROOF_WATCH, WS_TRAVEL_A_ROOF_HOLE, false },
        { WS_TRAVEL_A_ROOF_WATCH, WS_TRAVEL_A_ROOF_BALCONY_EDGE, false },
        { WS_TRAVEL_A_ROOF_WATCH, WS_TRAVEL_A_ROOF_FLAG_EDGE, false },
        { WS_TRAVEL_A_BALCONY, WS_TRAVEL_A_FLAG_BALCONY, false },
        { WS_TRAVEL_A_FLAG, WS_TRAVEL_A_FLAG_BALCONY, false },
        { WS_TRAVEL_A_FLAG_BALCONY, WS_TRAVEL_A_FLAG_BALCONY_EDGE, false },
        { WS_TRAVEL_A_ROOF_FLAG_LANDING, WS_TRAVEL_A_FLAG, false },
        { WS_TRAVEL_A_ROOF_FLAG_LANDING, WS_TRAVEL_A_TUNNEL, false },
        { WS_TRAVEL_A_FLAG_BALCONY_LANDING, WS_TRAVEL_A_FLAG, false },
        { WS_TRAVEL_A_FLAG_BALCONY_LANDING, WS_TRAVEL_A_TUNNEL, false },
        { WS_TRAVEL_A_ROOF_BALCONY_EDGE, WS_TRAVEL_A_FLAG_BALCONY, true },
        { WS_TRAVEL_A_ROOF_FLAG_EDGE, WS_TRAVEL_A_ROOF_FLAG_LANDING, true },
        { WS_TRAVEL_A_FLAG_BALCONY_EDGE, WS_TRAVEL_A_FLAG_BALCONY_LANDING, true },
        // Horde base
        { WS_TRAVEL_H_FLAG, WS_TRAVEL_H_TUNNEL, false },
        { WS_TRAVEL_H_TUNNEL, WS_TRAVEL_H_TUNNEL_MOUTH, false, 120.0f },
        { WS_TRAVEL_H_FLAG, WS_TRAVEL_H_BALCONY, false },
        { WS_TRAVEL_H_BALCONY, WS_TRAVEL_H_PLATEAU, false },
        { WS_TRAVEL_H_FLAG, WS_TRAVEL_H_PLATEAU, false },
        { WS_TRAVEL_H_PLATEAU, WS_TRAVEL_H_GRAVEYARD, false },
        { WS_TRAVEL_H_PLATEAU, WS_TRAVEL_H_RAMP_FOOT, false },
        { WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_H_RAMP_FOOT, false },
        { WS_TRAVEL_H_TUNNEL, WS_TRAVEL_H_HILL, false },
        { WS_TRAVEL_H_HILL, WS_TRAVEL_H_ROOF_BACK, false },
        { WS_TRAVEL_H_ROOF_BACK, WS_TRAVEL_H_ROOF, false },
        { WS_TRAVEL_H_TUNNEL_MOUTH, WS_TRAVEL_H_RAMP_FOOT, false },
        { WS_TRAVEL_H_ROOF, WS_TRAVEL_H_ROOF_HOLE, false },
        { WS_TRAVEL_H_ROOF_HOLE_LANDING, WS_TRAVEL_H_FLAG, false },
        { WS_TRAVEL_H_ROOF_HOLE_LANDING, WS_TRAVEL_H_TUNNEL, false },
        { WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_H_GY_EAST_EDGE, false },
        { WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_H_GY_NORTH_EDGE, false },
        { WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_H_GY_SOUTH_EDGE, false },
        { WS_TRAVEL_H_PLATEAU, WS_TRAVEL_H_RAMP_EDGE, false },
        { WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_H_RAMP_EDGE, false },
        { WS_TRAVEL_H_TUNNEL_MOUTH, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_TUNNEL_MOUTH, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_TUNNEL_MOUTH, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_RAMP_FOOT, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_RAMP_FOOT, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_RAMP_FOOT, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_GY_EAST_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_GY_EAST_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_GY_EAST_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_GY_NORTH_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_GY_NORTH_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_GY_NORTH_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_GY_SOUTH_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_GY_SOUTH_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_GY_SOUTH_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_RAMP_LANDING, WS_TRAVEL_MID, false },
        { WS_TRAVEL_H_RAMP_LANDING, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_H_RAMP_LANDING, WS_TRAVEL_MID_SOUTH, false },
        { WS_TRAVEL_H_GY_EAST_EDGE, WS_TRAVEL_H_GY_EAST_LANDING, true },
        { WS_TRAVEL_H_GY_NORTH_EDGE, WS_TRAVEL_H_GY_NORTH_LANDING, true },
        { WS_TRAVEL_H_GY_SOUTH_EDGE, WS_TRAVEL_H_GY_SOUTH_LANDING, true },
        { WS_TRAVEL_H_RAMP_EDGE, WS_TRAVEL_H_RAMP_LANDING, true },
        { WS_TRAVEL_H_ROOF_HOLE, WS_TRAVEL_H_ROOF_HOLE_LANDING, true },
        { WS_TRAVEL_H_ROOF_BACK, WS_TRAVEL_H_ROOF_WATCH, false },
        { WS_TRAVEL_H_ROOF, WS_TRAVEL_H_ROOF_WATCH, false },
        { WS_TRAVEL_H_ROOF_WATCH, WS_TRAVEL_H_ROOF_HOLE, false },
        { WS_TRAVEL_H_ROOF_WATCH, WS_TRAVEL_H_ROOF_BALCONY_EDGE, false },
        { WS_TRAVEL_H_ROOF_WATCH, WS_TRAVEL_H_ROOF_FLAG_EDGE, false },
        { WS_TRAVEL_H_BALCONY, WS_TRAVEL_H_FLAG_BALCONY, false },
        { WS_TRAVEL_H_FLAG, WS_TRAVEL_H_FLAG_BALCONY, false },
        { WS_TRAVEL_H_FLAG_BALCONY, WS_TRAVEL_H_FLAG_BALCONY_EDGE, false },
        { WS_TRAVEL_H_ROOF_FLAG_LANDING, WS_TRAVEL_H_FLAG, false },
        { WS_TRAVEL_H_ROOF_FLAG_LANDING, WS_TRAVEL_H_TUNNEL, false },
        { WS_TRAVEL_H_FLAG_BALCONY_LANDING, WS_TRAVEL_H_FLAG, false },
        { WS_TRAVEL_H_FLAG_BALCONY_LANDING, WS_TRAVEL_H_TUNNEL, false },
        { WS_TRAVEL_H_ROOF_BALCONY_EDGE, WS_TRAVEL_H_FLAG_BALCONY, true },
        { WS_TRAVEL_H_ROOF_FLAG_EDGE, WS_TRAVEL_H_ROOF_FLAG_LANDING, true },
        { WS_TRAVEL_H_FLAG_BALCONY_EDGE, WS_TRAVEL_H_FLAG_BALCONY_LANDING, true },
        // Midfield
        { WS_TRAVEL_MID, WS_TRAVEL_MID_NORTH, false },
        { WS_TRAVEL_MID, WS_TRAVEL_MID_SOUTH, false }
    },
    {
        // Out over the top, where there is sky to mount under, and off the
        // graveyard. Nobody runs the tunnel on foot who does not have to.
        { WS_TRAVEL_A_FLAG, WS_TRAVEL_A_PLATEAU, WS_TRAVEL_A_GRAVEYARD, WS_TRAVEL_MID },
        { WS_TRAVEL_H_FLAG, WS_TRAVEL_H_PLATEAU, WS_TRAVEL_H_GRAVEYARD, WS_TRAVEL_MID }
    }
};

BattlegroundTravelMap const* BattlegroundWS::GetTravelMap() const
{
    return &BG_WS_TravelMap;
}

char const* BattlegroundWS::GetWSGFlagStateToken(uint8 flagState)
{
    switch (flagState)
    {
        case BG_WS_FLAG_STATE_ON_BASE:
            return "BASE";
        case BG_WS_FLAG_STATE_ON_PLAYER:
            return "PLAYER";
        case BG_WS_FLAG_STATE_ON_GROUND:
            return "GROUND";
        case BG_WS_FLAG_STATE_WAIT_RESPAWN:
            return "WAIT";
        default:
            return "BASE";
    }
}

std::string BattlegroundWS::FormatWSGCoord(float value)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(4) << value;
    return stream.str();
}

bool BattlegroundWS::GetWSGFlagWorldPositionByIdentity(uint32 flagTeam, float& x, float& y) const
{
    int32 const flagTeamIndex = GetTeamIndexByTeamId(flagTeam);
    if (flagTeamIndex != TEAM_ALLIANCE && flagTeamIndex != TEAM_HORDE)
        return false;

    if (_flagState[flagTeamIndex] == BG_WS_FLAG_STATE_ON_PLAYER)
    {
        if (Player* carrier = ObjectAccessor::FindPlayer(m_FlagKeepers[flagTeamIndex]))
        {
            x = carrier->GetPositionX();
            y = carrier->GetPositionY();
            return true;
        }
    }
    else if (_flagState[flagTeamIndex] == BG_WS_FLAG_STATE_ON_GROUND)
    {
        if (Map* map = GetBgMap())
        {
            if (GameObject* droppedFlag = map->GetGameObject(GetDroppedFlagGUID(flagTeam)))
            {
                x = droppedFlag->GetPositionX();
                y = droppedFlag->GetPositionY();
                return true;
            }
        }
    }

    return false;
}

std::string BattlegroundWS::BuildWSGFlagFullPayload(Player const* viewer) const
{
    std::string allianceCarrier;
    std::string hordeCarrier;
    std::string allianceX;
    std::string allianceY;
    std::string hordeX;
    std::string hordeY;

    bool const showAllianceFlag = ShouldShowFlagOnMapTo(viewer, TEAM_ALLIANCE);
    bool const showHordeFlag = ShouldShowFlagOnMapTo(viewer, TEAM_HORDE);

    if (showAllianceFlag && _flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_PLAYER)
    {
        if (Player* carrier = ObjectAccessor::FindPlayer(m_FlagKeepers[TEAM_ALLIANCE]))
            allianceCarrier = GetPlayerDisplayName(carrier);
    }

    if (showHordeFlag && _flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_PLAYER)
    {
        if (Player* carrier = ObjectAccessor::FindPlayer(m_FlagKeepers[TEAM_HORDE]))
            hordeCarrier = GetPlayerDisplayName(carrier);
    }

    float x = 0.0f;
    float y = 0.0f;
    if (showAllianceFlag && GetWSGFlagWorldPositionByIdentity(ALLIANCE, x, y))
    {
        Map2ZoneCoordinates(x, y, 3277);
        allianceX = FormatWSGCoord(x / 100.0f);
        allianceY = FormatWSGCoord(y / 100.0f);
    }

    if (showHordeFlag && GetWSGFlagWorldPositionByIdentity(HORDE, x, y))
    {
        Map2ZoneCoordinates(x, y, 3277);
        hordeX = FormatWSGCoord(x / 100.0f);
        hordeY = FormatWSGCoord(y / 100.0f);
    }

    return std::string("FULL:") + allianceCarrier + ":" + hordeCarrier + ":" + GetWSGFlagStateToken(_flagState[TEAM_ALLIANCE]) + ":" +
        GetWSGFlagStateToken(_flagState[TEAM_HORDE]) + ":" + allianceX + ":" + allianceY + ":" + hordeX + ":" + hordeY;
}

void BattlegroundWS::SendWSGFlagAddonMessage(std::string const& payload)
{
    // Crossfaction WSG UI patch uses this addon channel payload as authoritative flag-color state.
    std::string message = "CWSG\t" + payload;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, message, 0);

    if (!IsCustomGame() || (payload.rfind("A:", 0) != 0 && payload.rfind("H:", 0) != 0))
    {
        SendPacketToAll(&data);
        return;
    }

    TeamId const flagTeam = payload[0] == 'A' ? TEAM_ALLIANCE : TEAM_HORDE;
    for (Player* viewer : GetFlagMapViewers())
        if (ShouldShowFlagOnMapTo(viewer, flagTeam))
            viewer->SendDirectMessage(&data);
}

void BattlegroundWS::BroadcastWSGFlagFullState()
{
    SendFlagCarrierPositionsToPlayers();

    if (IsCustomGame())
    {
        for (Player* viewer : GetFlagMapViewers())
            SendWSGFlagFullStateTo(viewer);
        return;
    }

    std::string payload = BuildWSGFlagFullPayload();
    std::string message = "CWSG\t" + payload;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, message, 0);
    SendPacketToAll(&data);
}

void BattlegroundWS::SendWSGFlagFullStateTo(Player* player)
{
    if (!player || !player->GetSession())
        return;

    std::string payload = BuildWSGFlagFullPayload(player);
    std::string message = "CWSG\t" + payload;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, message, 0);
    player->SendDirectMessage(&data);
}

void BattlegroundWS::PostUpdateImpl(uint32 diff)
{
    if (GetStatus() == STATUS_IN_PROGRESS)
    {
        // A match without a person left in it is ended by Battleground::Update,
        // after a grace period for one who reconnects.
        if (_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_WAIT_RESPAWN)
        {
            _flagsTimer[TEAM_ALLIANCE] -= diff;

            if (_flagsTimer[TEAM_ALLIANCE] < 0)
            {
                _flagsTimer[TEAM_ALLIANCE] = 0;
                RespawnFlag(ALLIANCE, true);
            }
        }

        if (_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_GROUND)
        {
            _flagsDropTimer[TEAM_ALLIANCE] -= diff;

            if (_flagsDropTimer[TEAM_ALLIANCE] < 0)
            {
                _flagsDropTimer[TEAM_ALLIANCE] = 0;
                RespawnFlagAfterDrop(ALLIANCE);
                _bothFlagsKept = false;
            }
        }

        if (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_WAIT_RESPAWN)
        {
            _flagsTimer[TEAM_HORDE] -= diff;

            if (_flagsTimer[TEAM_HORDE] < 0)
            {
                _flagsTimer[TEAM_HORDE] = 0;
                RespawnFlag(HORDE, true);
            }
        }

        if (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_GROUND)
        {
            _flagsDropTimer[TEAM_HORDE] -= diff;

            if (_flagsDropTimer[TEAM_HORDE] < 0)
            {
                _flagsDropTimer[TEAM_HORDE] = 0;
                RespawnFlagAfterDrop(HORDE);
                _bothFlagsKept = false;
            }
        }

        if (_bothFlagsKept)
        {
            /*
            _flagSpellForceTimer += diff;
            if (_flagDebuffState == 0 && _flagSpellForceTimer >= 10*MINUTE*IN_MILLISECONDS)  //10 minutes
            {
                // Apply Stage 1 (Focused Assault)
                if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[0]))
                    player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
                if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[1]))
                    player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
                _flagDebuffState = 1;
            }
            else if (_flagDebuffState == 1 && _flagSpellForceTimer >= 15*MINUTE*IN_MILLISECONDS) //15 minutes
            {
                // Apply Stage 2 (Brutal Assault)
                if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[0]))
                {
                    player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
                    player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
                }
                if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[1]))
                {
                    player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
                    player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
                }
                _flagDebuffState = 2;
            }
            */
        }
        else if ((_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_BASE || _flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_WAIT_RESPAWN) &&
         (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_BASE || _flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_WAIT_RESPAWN))
        {
            // Both flags are in base or awaiting respawn.
            // Remove assault debuffs, reset timers

            if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[0]))
            {
                player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
                player->RemoveAurasDueToSpell(WS_SPELL_BRUTAL_ASSAULT);
            }
            if (Player* player = ObjectAccessor::FindPlayer(m_FlagKeepers[1]))
            {
                player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
                player->RemoveAurasDueToSpell(WS_SPELL_BRUTAL_ASSAULT);
            }

            _flagSpellForceTimer = 0; //reset timer.
            _flagDebuffState = 0;
        }
    }
}

void BattlegroundWS::StartingEventCloseDoors()
{
    for (uint32 i = BG_WS_OBJECT_DOOR_A_1; i <= BG_WS_OBJECT_DOOR_H_4; ++i)
    {
        DoorClose(i);
        SpawnBGObject(i, RESPAWN_IMMEDIATELY);
    }
    for (uint32 i = BG_WS_OBJECT_A_FLAG; i <= BG_WS_OBJECT_BERSERKBUFF_2; ++i)
        SpawnBGObject(i, RESPAWN_ONE_DAY);

    UpdateWorldState(BG_WS_STATE_TIMER_ACTIVE, 0);
    UpdateWorldState(BG_WS_STATE_TIMER, 30);
}

void BattlegroundWS::StartingEventOpenDoors()
{
    for (uint32 i = BG_WS_OBJECT_DOOR_A_1; i <= BG_WS_OBJECT_DOOR_A_6; ++i)
        DoorOpen(i);
    for (uint32 i = BG_WS_OBJECT_DOOR_H_1; i <= BG_WS_OBJECT_DOOR_H_4; ++i)
        DoorOpen(i);

    for (uint32 i = BG_WS_OBJECT_A_FLAG; i <= BG_WS_OBJECT_BERSERKBUFF_2; ++i)
        SpawnBGObject(i, RESPAWN_IMMEDIATELY);

    SpawnBGObject(BG_WS_OBJECT_DOOR_A_5, RESPAWN_ONE_DAY);
    SpawnBGObject(BG_WS_OBJECT_DOOR_A_6, RESPAWN_ONE_DAY);
    SpawnBGObject(BG_WS_OBJECT_DOOR_H_3, RESPAWN_ONE_DAY);
    SpawnBGObject(BG_WS_OBJECT_DOOR_H_4, RESPAWN_ONE_DAY);

    // players joining later are not eligibles
    StartTimedAchievement(ACHIEVEMENT_TIMED_TYPE_EVENT, WS_EVENT_START_BATTLE);

    BroadcastWSGFlagFullState();
}

void BattlegroundWS::AddPlayer(Player* player)
{
    bool const isInBattleground = IsPlayerInBattleground(player->GetGUID());
    Battleground::AddPlayer(player);
    if (!isInBattleground)
    {
        BattlegroundWGScore* scoreEntry = new BattlegroundWGScore(player->GetGUID());
        if (player->GetTeam() == HORDE)
        {
            scoreEntry->BonusHonor = 1;
        }
        PlayerScores[player->GetGUID().GetCounter()] = scoreEntry;
    }

    if (GetStatus() == STATUS_IN_PROGRESS)
    {
        // Someone joining (or starting to watch) mid-match gets the flags as
        // they stand, carriers included, without waiting for the next flag event.
        SendWSGFlagFullStateTo(player);
        SendFlagCarrierPositionsTo(player);
    }
}

void BattlegroundWS::RespawnFlag(uint32 Team, bool captured)
{
    if (Team == ALLIANCE)
    {
        TC_LOG_DEBUG("bg.battleground", "Respawn Alliance flag");
        _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_ON_BASE;
    }
    else
    {
        TC_LOG_DEBUG("bg.battleground", "Respawn Horde flag");
        _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_ON_BASE;
    }

    if (captured)
    {
        //when map_update will be allowed for battlegrounds this code will be useless
        SpawnBGObject(BG_WS_OBJECT_H_FLAG, RESPAWN_IMMEDIATELY);
        SpawnBGObject(BG_WS_OBJECT_A_FLAG, RESPAWN_IMMEDIATELY);
        SendBroadcastText(BG_WS_TEXT_FLAGS_PLACED, CHAT_MSG_BG_SYSTEM_NEUTRAL);
        PlaySoundToAll(BG_WS_SOUND_FLAGS_RESPAWNED);        // flag respawned sound...
    }
    _bothFlagsKept = false;
    BroadcastWSGFlagFullState();
}

void BattlegroundWS::RespawnFlagAfterDrop(uint32 team)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    RespawnFlag(team, false);
    if (team == ALLIANCE)
        SpawnBGObject(BG_WS_OBJECT_A_FLAG, RESPAWN_IMMEDIATELY);
    else
        SpawnBGObject(BG_WS_OBJECT_H_FLAG, RESPAWN_IMMEDIATELY);

    SendBroadcastText(team == ALLIANCE ? BG_WS_TEXT_ALLIANCE_FLAG_RETURNED_TIMEOUT : BG_WS_TEXT_HORDE_FLAG_RETURNED_TIMEOUT, CHAT_MSG_BG_SYSTEM_NEUTRAL);
    SendWSGFlagAddonMessage(team == ALLIANCE ? "A:RETURN" : "H:RETURN");
    BroadcastWSGFlagFullState();

    if (GameObject* obj = GetBgMap()->GetGameObject(GetDroppedFlagGUID(team)))
        obj->Delete();
    else
        TC_LOG_ERROR("bg.battleground", "unknown dropped flag ({})", GetDroppedFlagGUID(team).ToString());

    SetDroppedFlagGUID(ObjectGuid::Empty, GetTeamIndexByTeamId(team));
    _bothFlagsKept = false;
    // Check opposing flag if it is in capture zone; if so, capture it
    HandleFlagRoomCapturePoint(team == ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE);
}

void BattlegroundWS::EventPlayerCapturedFlag(Player* player)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    uint32 winner = 0;

    player->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_ENTER_PVP_COMBAT);
    uint32 capturedFlagIdentity = TEAM_ALLIANCE;

    if (player->GetTeam() == ALLIANCE)
    {
        if (!IsHordeFlagPickedup())
            return;
        capturedFlagIdentity = TEAM_HORDE;
        SetHordeFlagPicker(ObjectGuid::Empty);              // must be before aura remove to prevent 2 events (drop+capture) at the same time
                                                            // horde flag in base (but not respawned yet)
        _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_WAIT_RESPAWN;
                                                            // Drop Horde Flag from Player
        player->RemoveAurasDueToSpell(BG_WS_SPELL_WARSONG_FLAG);
        if (_flagDebuffState == 1)
          player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
        else if (_flagDebuffState == 2)
          player->RemoveAurasDueToSpell(WS_SPELL_BRUTAL_ASSAULT);

        if (GetTeamScore(TEAM_ALLIANCE) < GetFlagCaptureLimit(BG_WS_MAX_TEAM_SCORE))
            AddPoint(ALLIANCE, 1);
        PlaySoundToAll(BG_WS_SOUND_FLAG_CAPTURED_ALLIANCE);
        RewardReputationToTeam(890, m_ReputationCapture, ALLIANCE);
    }
    else
    {
        if (!IsAllianceFlagPickedup())
            return;
        capturedFlagIdentity = TEAM_ALLIANCE;
        SetAllianceFlagPicker(ObjectGuid::Empty);           // must be before aura remove to prevent 2 events (drop+capture) at the same time
                                                            // alliance flag in base (but not respawned yet)
        _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_WAIT_RESPAWN;
                                                            // Drop Alliance Flag from Player
        player->RemoveAurasDueToSpell(BG_WS_SPELL_SILVERWING_FLAG);
        if (_flagDebuffState == 1)
          player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
        else if (_flagDebuffState == 2)
          player->RemoveAurasDueToSpell(WS_SPELL_BRUTAL_ASSAULT);

        if (GetTeamScore(TEAM_HORDE) < GetFlagCaptureLimit(BG_WS_MAX_TEAM_SCORE))
            AddPoint(HORDE, 1);
        PlaySoundToAll(BG_WS_SOUND_FLAG_CAPTURED_HORDE);
        RewardReputationToTeam(889, m_ReputationCapture, HORDE);
    }
    uint32 flag_honor = sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_FLAG_CAP);

    RewardHonorToTeam(flag_honor, player->GetTeam());

    SpawnBGObject(BG_WS_OBJECT_H_FLAG, BG_WS_FLAG_RESPAWN_TIME);
    SpawnBGObject(BG_WS_OBJECT_A_FLAG, BG_WS_FLAG_RESPAWN_TIME);

    if (player->GetTeam() == ALLIANCE)
        SendBroadcastText(BG_WS_TEXT_CAPTURED_HORDE_FLAG, CHAT_MSG_BG_SYSTEM_ALLIANCE, player);
    else
        SendBroadcastText(BG_WS_TEXT_CAPTURED_ALLIANCE_FLAG, CHAT_MSG_BG_SYSTEM_HORDE, player);
    SendWSGFlagAddonMessage(capturedFlagIdentity == TEAM_HORDE ? "H:CAPTURE" : "A:CAPTURE");
    SendWSGFlagAddonMessage(capturedFlagIdentity == TEAM_HORDE ? "H:WAIT" : "A:WAIT");
    BroadcastWSGFlagFullState();

    UpdateFlagState(player->GetTeam(), 1);                  // flag state none
    UpdateTeamScore(player->GetTeamId());
    // only flag capture should be updated
    UpdatePlayerScore(player, SCORE_FLAG_CAPTURES, 1);      // +1 flag captures

    // update last flag capture to be used if teamscore is equal
    SetLastFlagCapture(player->GetTeam());

    if (GetTeamScore(TEAM_ALLIANCE) >= GetFlagCaptureLimit(BG_WS_MAX_TEAM_SCORE))
        winner = ALLIANCE;

    if (GetTeamScore(TEAM_HORDE) >= GetFlagCaptureLimit(BG_WS_MAX_TEAM_SCORE))
        winner = HORDE;

    if (winner)
    {
        UpdateWorldState(BG_WS_FLAG_UNK_ALLIANCE, 0);
        UpdateWorldState(BG_WS_FLAG_UNK_HORDE, 0);
        UpdateWorldState(BG_WS_FLAG_STATE_ALLIANCE, 1);
        UpdateWorldState(BG_WS_FLAG_STATE_HORDE, 1);
        UpdateWorldState(BG_WS_STATE_TIMER_ACTIVE, 0);

        EndBattleground(winner);
    }
    else
    {
        _flagsTimer[GetTeamIndexByTeamId(player->GetTeam()) ? 0 : 1] = BG_WS_FLAG_RESPAWN_TIME;
    }
}
void BattlegroundWS::HandleFlagRoomCapturePoint(int32 team)
{
    Player* flagCarrier = ObjectAccessor::GetPlayer(GetBgMap(), GetFlagPickerGUID(team));
    uint32 areaTrigger = team == TEAM_ALLIANCE ? 3647 : 3646;
    if (flagCarrier && flagCarrier->IsInAreaTriggerRadius(sAreaTriggerStore.LookupEntry(areaTrigger)))
        EventPlayerCapturedFlag(flagCarrier);
}

void BattlegroundWS::EventPlayerDroppedFlag(Player* player)
{
    ObjectGuid const playerGuid = player->GetGUID();
    bool const isAllianceFlagCarrier = GetFlagPickerGUID(TEAM_ALLIANCE) == playerGuid;
    bool const isHordeFlagCarrier = GetFlagPickerGUID(TEAM_HORDE) == playerGuid;

    if (!isAllianceFlagCarrier && !isHordeFlagCarrier)
        return;

    if (GetStatus() != STATUS_IN_PROGRESS)
    {
        // If not running, do not spawn dropped flag objects or send messages.
        // Just remove the matching flag aura and clear the physical flag picker.
        if (isAllianceFlagCarrier)
        {
            SetAllianceFlagPicker(ObjectGuid::Empty);
            player->RemoveAurasDueToSpell(BG_WS_SPELL_SILVERWING_FLAG);
        }

        if (isHordeFlagCarrier)
        {
            SetHordeFlagPicker(ObjectGuid::Empty);
            player->RemoveAurasDueToSpell(BG_WS_SPELL_WARSONG_FLAG);
        }

        return;
    }

    int32 droppedFlagIdentity = -1;

    if (isAllianceFlagCarrier)
    {
        SetAllianceFlagPicker(ObjectGuid::Empty);
        player->RemoveAurasDueToSpell(BG_WS_SPELL_SILVERWING_FLAG);
        _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_ON_GROUND;
        player->CastSpell(player, BG_WS_SPELL_SILVERWING_FLAG_DROPPED, true);
        droppedFlagIdentity = TEAM_ALLIANCE;
    }
    else if (isHordeFlagCarrier)
    {
        SetHordeFlagPicker(ObjectGuid::Empty);
        player->RemoveAurasDueToSpell(BG_WS_SPELL_WARSONG_FLAG);
        _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_ON_GROUND;
        player->CastSpell(player, BG_WS_SPELL_WARSONG_FLAG_DROPPED, true);
        droppedFlagIdentity = TEAM_HORDE;
    }

    if (droppedFlagIdentity != TEAM_ALLIANCE && droppedFlagIdentity != TEAM_HORDE)
        return;

    if (_flagDebuffState == 1)
        player->RemoveAurasDueToSpell(WS_SPELL_FOCUSED_ASSAULT);
    else if (_flagDebuffState == 2)
        player->RemoveAurasDueToSpell(WS_SPELL_BRUTAL_ASSAULT);

    // Keep this as the stock row-state update. The team passed here is the team
    // carrying the enemy physical flag, not the dropper's race/faction.
    UpdateFlagState(droppedFlagIdentity == TEAM_HORDE ? ALLIANCE : HORDE, 1);

    float dropX = player->GetPositionX();
    float dropY = player->GetPositionY();
    Map2ZoneCoordinates(dropX, dropY, 3277);
    std::string dropCoords = ":" + FormatWSGCoord(dropX / 100.0f) + ":" + FormatWSGCoord(dropY / 100.0f);

    if (droppedFlagIdentity == TEAM_HORDE)
    {
        SendBroadcastText(BG_WS_TEXT_HORDE_FLAG_DROPPED, CHAT_MSG_BG_SYSTEM_HORDE, player);
        SendWSGFlagAddonMessage("H:DROP" + dropCoords);
        UpdateWorldState(BG_WS_FLAG_UNK_HORDE, uint32(-1));
    }
    else
    {
        SendBroadcastText(BG_WS_TEXT_ALLIANCE_FLAG_DROPPED, CHAT_MSG_BG_SYSTEM_ALLIANCE, player);
        SendWSGFlagAddonMessage("A:DROP" + dropCoords);
        UpdateWorldState(BG_WS_FLAG_UNK_ALLIANCE, uint32(-1));
    }

    _flagsDropTimer[droppedFlagIdentity] = BG_WS_FLAG_DROP_TIME;
    BroadcastWSGFlagFullState();
}

void BattlegroundWS::EventPlayerClickedOnFlag(Player* player, GameObject* target_obj)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    //alliance flag picked up from base
    if (player->GetTeam() == HORDE && GetFlagState(ALLIANCE) == BG_WS_FLAG_STATE_ON_BASE
        && BgObjects[BG_WS_OBJECT_A_FLAG] == target_obj->GetGUID())
    {
        SendBroadcastText(BG_WS_TEXT_ALLIANCE_FLAG_PICKED_UP, CHAT_MSG_BG_SYSTEM_HORDE, player);
        PlaySoundToAll(BG_WS_SOUND_ALLIANCE_FLAG_PICKED_UP);
        SpawnBGObject(BG_WS_OBJECT_A_FLAG, RESPAWN_ONE_DAY);
        SetAllianceFlagPicker(player->GetGUID());
        _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_ON_PLAYER;
        //update world state to show correct flag carrier
        UpdateFlagState(HORDE, BG_WS_FLAG_STATE_ON_PLAYER);
        UpdateWorldState(BG_WS_FLAG_UNK_ALLIANCE, 1);
        player->CastSpell(player, BG_WS_SPELL_SILVERWING_FLAG, true);
        player->StartTimedAchievement(ACHIEVEMENT_TIMED_TYPE_SPELL_TARGET, BG_WS_SPELL_SILVERWING_FLAG_PICKED);
        if (_flagState[1] == BG_WS_FLAG_STATE_ON_PLAYER)
          _bothFlagsKept = true;

        if (_flagDebuffState == 1)
          player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
        else if (_flagDebuffState == 2)
          player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
        float x = player->GetPositionX();
        float y = player->GetPositionY();
        Map2ZoneCoordinates(x, y, 3277);
        SendWSGFlagAddonMessage(std::string("A:PICKUP:") + GetPlayerDisplayName(player) + ":" + FormatWSGCoord(x / 100.0f) + ":" + FormatWSGCoord(y / 100.0f));
        BroadcastWSGFlagFullState();
    }

    //horde flag picked up from base
    if (player->GetTeam() == ALLIANCE && GetFlagState(HORDE) == BG_WS_FLAG_STATE_ON_BASE
        && BgObjects[BG_WS_OBJECT_H_FLAG] == target_obj->GetGUID())
    {
        SendBroadcastText(BG_WS_TEXT_HORDE_FLAG_PICKED_UP, CHAT_MSG_BG_SYSTEM_ALLIANCE, player);
        PlaySoundToAll(BG_WS_SOUND_HORDE_FLAG_PICKED_UP);
        SpawnBGObject(BG_WS_OBJECT_H_FLAG, RESPAWN_ONE_DAY);
        SetHordeFlagPicker(player->GetGUID());
        _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_ON_PLAYER;
        //update world state to show correct flag carrier
        UpdateFlagState(ALLIANCE, BG_WS_FLAG_STATE_ON_PLAYER);
        UpdateWorldState(BG_WS_FLAG_UNK_HORDE, 1);
        player->CastSpell(player, BG_WS_SPELL_WARSONG_FLAG, true);
        player->StartTimedAchievement(ACHIEVEMENT_TIMED_TYPE_SPELL_TARGET, BG_WS_SPELL_WARSONG_FLAG_PICKED);
        if (_flagState[0] == BG_WS_FLAG_STATE_ON_PLAYER)
          _bothFlagsKept = true;

        if (_flagDebuffState == 1)
          player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
        else if (_flagDebuffState == 2)
          player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
        float x = player->GetPositionX();
        float y = player->GetPositionY();
        Map2ZoneCoordinates(x, y, 3277);
        SendWSGFlagAddonMessage(std::string("H:PICKUP:") + GetPlayerDisplayName(player) + ":" + FormatWSGCoord(x / 100.0f) + ":" + FormatWSGCoord(y / 100.0f));
        BroadcastWSGFlagFullState();
    }

    //Alliance flag on ground(not in base) (returned or picked up again from ground!)
    if (GetFlagState(ALLIANCE) == BG_WS_FLAG_STATE_ON_GROUND && player->IsWithinDistInMap(target_obj, 10)
        && target_obj->GetGOInfo()->entry == BG_OBJECT_A_FLAG_GROUND_WS_ENTRY)
    {
        if (player->GetTeam() == ALLIANCE)
        {
            SendBroadcastText(BG_WS_TEXT_ALLIANCE_FLAG_RETURNED, CHAT_MSG_BG_SYSTEM_ALLIANCE, player);
            UpdateFlagState(HORDE, BG_WS_FLAG_STATE_WAIT_RESPAWN);
            RespawnFlag(ALLIANCE, false);
            SpawnBGObject(BG_WS_OBJECT_A_FLAG, RESPAWN_IMMEDIATELY);
            PlaySoundToAll(BG_WS_SOUND_FLAG_RETURNED);
            UpdatePlayerScore(player, SCORE_FLAG_RETURNS, 1);
            _bothFlagsKept = false;
            HandleFlagRoomCapturePoint(TEAM_HORDE); // Check Horde flag if it is in capture zone; if so, capture it
            SendWSGFlagAddonMessage("A:RETURN");
            BroadcastWSGFlagFullState();
        }
        else
        {
            SendBroadcastText(BG_WS_TEXT_ALLIANCE_FLAG_PICKED_UP, CHAT_MSG_BG_SYSTEM_HORDE, player);
            PlaySoundToAll(BG_WS_SOUND_ALLIANCE_FLAG_PICKED_UP);
            SpawnBGObject(BG_WS_OBJECT_A_FLAG, RESPAWN_ONE_DAY);
            SetAllianceFlagPicker(player->GetGUID());
            player->CastSpell(player, BG_WS_SPELL_SILVERWING_FLAG, true);
            _flagState[TEAM_ALLIANCE] = BG_WS_FLAG_STATE_ON_PLAYER;
            UpdateFlagState(HORDE, BG_WS_FLAG_STATE_ON_PLAYER);
            if (_flagDebuffState == 1)
              player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
            else if (_flagDebuffState == 2)
              player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
            UpdateWorldState(BG_WS_FLAG_UNK_ALLIANCE, 1);
            float x = player->GetPositionX();
            float y = player->GetPositionY();
            Map2ZoneCoordinates(x, y, 3277);
            SendWSGFlagAddonMessage(std::string("A:PICKUP:") + GetPlayerDisplayName(player) + ":" + FormatWSGCoord(x / 100.0f) + ":" + FormatWSGCoord(y / 100.0f));
            BroadcastWSGFlagFullState();
        }
        //called in HandleGameObjectUseOpcode:
        //target_obj->Delete();
    }

    //Horde flag on ground(not in base) (returned or picked up again)
    if (GetFlagState(HORDE) == BG_WS_FLAG_STATE_ON_GROUND && player->IsWithinDistInMap(target_obj, 10)
        && target_obj->GetGOInfo()->entry == BG_OBJECT_H_FLAG_GROUND_WS_ENTRY)
    {
        if (player->GetTeam() == HORDE)
        {
            SendBroadcastText(BG_WS_TEXT_HORDE_FLAG_RETURNED, CHAT_MSG_BG_SYSTEM_HORDE, player);
            UpdateFlagState(ALLIANCE, BG_WS_FLAG_STATE_WAIT_RESPAWN);
            RespawnFlag(HORDE, false);
            SpawnBGObject(BG_WS_OBJECT_H_FLAG, RESPAWN_IMMEDIATELY);
            PlaySoundToAll(BG_WS_SOUND_FLAG_RETURNED);
            UpdatePlayerScore(player, SCORE_FLAG_RETURNS, 1);
            _bothFlagsKept = false;
            HandleFlagRoomCapturePoint(TEAM_ALLIANCE); // Check Alliance flag if it is in capture zone; if so, capture it
            SendWSGFlagAddonMessage("H:RETURN");
            BroadcastWSGFlagFullState();
        }
        else
        {
            SendBroadcastText(BG_WS_TEXT_HORDE_FLAG_PICKED_UP, CHAT_MSG_BG_SYSTEM_ALLIANCE, player);
            PlaySoundToAll(BG_WS_SOUND_HORDE_FLAG_PICKED_UP);
            SpawnBGObject(BG_WS_OBJECT_H_FLAG, RESPAWN_ONE_DAY);
            SetHordeFlagPicker(player->GetGUID());
            player->CastSpell(player, BG_WS_SPELL_WARSONG_FLAG, true);
            _flagState[TEAM_HORDE] = BG_WS_FLAG_STATE_ON_PLAYER;
            UpdateFlagState(ALLIANCE, BG_WS_FLAG_STATE_ON_PLAYER);
            if (_flagDebuffState == 1)
              player->CastSpell(player, WS_SPELL_FOCUSED_ASSAULT, true);
            else if (_flagDebuffState == 2)
              player->CastSpell(player, WS_SPELL_BRUTAL_ASSAULT, true);
            UpdateWorldState(BG_WS_FLAG_UNK_HORDE, 1);
            float x = player->GetPositionX();
            float y = player->GetPositionY();
            Map2ZoneCoordinates(x, y, 3277);
            SendWSGFlagAddonMessage(std::string("H:PICKUP:") + GetPlayerDisplayName(player) + ":" + FormatWSGCoord(x / 100.0f) + ":" + FormatWSGCoord(y / 100.0f));
            BroadcastWSGFlagFullState();
        }
        //called in HandleGameObjectUseOpcode:
        //target_obj->Delete();
    }

    player->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_ENTER_PVP_COMBAT);
}

void BattlegroundWS::RemovePlayer(Player* player, ObjectGuid guid, uint32 /*team*/)
{
    // sometimes flag aura not removed :(
    if (IsAllianceFlagPickedup() && m_FlagKeepers[TEAM_ALLIANCE] == guid)
    {
        if (!player)
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundWS: Removing offline player who has the FLAG!!");
            SetAllianceFlagPicker(ObjectGuid::Empty);
            RespawnFlag(ALLIANCE, false);
        }
        else
            EventPlayerDroppedFlag(player);
    }
    if (IsHordeFlagPickedup() && m_FlagKeepers[TEAM_HORDE] == guid)
    {
        if (!player)
        {
            TC_LOG_ERROR("bg.battleground", "BattlegroundWS: Removing offline player who has the FLAG!!");
            SetHordeFlagPicker(ObjectGuid::Empty);
            RespawnFlag(HORDE, false);
        }
        else
            EventPlayerDroppedFlag(player);
    }
}

void BattlegroundWS::UpdateFlagState(uint32 team, uint32 value)
{
    if (team == ALLIANCE)
        UpdateWorldState(BG_WS_FLAG_STATE_ALLIANCE, value);
    else
        UpdateWorldState(BG_WS_FLAG_STATE_HORDE, value);
}

void BattlegroundWS::UpdateTeamScore(uint32 team)
{
    if (team == TEAM_ALLIANCE)
        UpdateWorldState(BG_WS_FLAG_CAPTURES_ALLIANCE, GetTeamScore(team));
    else
        UpdateWorldState(BG_WS_FLAG_CAPTURES_HORDE, GetTeamScore(team));
}

void BattlegroundWS::HandleAreaTrigger(Player* player, uint32 trigger)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    //uint32 SpellId = 0;
    //uint64 buff_guid = 0;
    switch (trigger)
    {
        case 3686:                                          // Alliance elixir of speed spawn. Trigger not working, because located inside other areatrigger, can be replaced by IsWithinDist(object, dist) in Battleground::Update().
            //buff_guid = BgObjects[BG_WS_OBJECT_SPEEDBUFF_1];
            break;
        case 3687:                                          // Horde elixir of speed spawn. Trigger not working, because located inside other areatrigger, can be replaced by IsWithinDist(object, dist) in Battleground::Update().
            //buff_guid = BgObjects[BG_WS_OBJECT_SPEEDBUFF_2];
            break;
        case 3706:                                          // Alliance elixir of regeneration spawn
            //buff_guid = BgObjects[BG_WS_OBJECT_REGENBUFF_1];
            break;
        case 3708:                                          // Horde elixir of regeneration spawn
            //buff_guid = BgObjects[BG_WS_OBJECT_REGENBUFF_2];
            break;
        case 3707:                                          // Alliance elixir of berserk spawn
            //buff_guid = BgObjects[BG_WS_OBJECT_BERSERKBUFF_1];
            break;
        case 3709:                                          // Horde elixir of berserk spawn
            //buff_guid = BgObjects[BG_WS_OBJECT_BERSERKBUFF_2];
            break;
        case 3646:                                          // Alliance Flag spawn
            if (_flagState[TEAM_HORDE] && !_flagState[TEAM_ALLIANCE])
                if (GetFlagPickerGUID(TEAM_HORDE) == player->GetGUID())
                    EventPlayerCapturedFlag(player);
            break;
        case 3647:                                          // Horde Flag spawn
            if (_flagState[TEAM_ALLIANCE] && !_flagState[TEAM_HORDE])
                if (GetFlagPickerGUID(TEAM_ALLIANCE) == player->GetGUID())
                    EventPlayerCapturedFlag(player);
            break;
        case 3649:                                          // unk1
        case 3688:                                          // unk2
        case 4628:                                          // unk3
        case 4629:                                          // unk4
            break;
        default:
            Battleground::HandleAreaTrigger(player, trigger);
            break;
    }

    //if (buff_guid)
    //    HandleTriggerBuff(buff_guid, player);
}

bool BattlegroundWS::SetupBattleground()
{
    // flags
    if (!AddObject(BG_WS_OBJECT_A_FLAG, BG_OBJECT_A_FLAG_WS_ENTRY, 1540.423f, 1481.325f, 351.8284f, 3.089233f, 0, 0, 0.9996573f, 0.02617699f, BG_WS_FLAG_RESPAWN_TIME/1000)
        || !AddObject(BG_WS_OBJECT_H_FLAG, BG_OBJECT_H_FLAG_WS_ENTRY, 916.0226f, 1434.405f, 345.413f, 0.01745329f, 0, 0, 0.008726535f, 0.9999619f, BG_WS_FLAG_RESPAWN_TIME/1000)
        // buffs
        || !AddObject(BG_WS_OBJECT_SPEEDBUFF_1, BG_OBJECTID_SPEEDBUFF_ENTRY, 1449.93f, 1470.71f, 342.6346f, -1.64061f, 0, 0, 0.7313537f, -0.6819983f, BG_WS_SPEED_BUFF_RESPAWN_TIME)
        || !AddObject(BG_WS_OBJECT_SPEEDBUFF_2, BG_OBJECTID_SPEEDBUFF_ENTRY, 1005.171f, 1447.946f, 335.9032f, 1.64061f, 0, 0, 0.7313537f, 0.6819984f, BG_WS_SPEED_BUFF_RESPAWN_TIME)
        || !AddObject(BG_WS_OBJECT_REGENBUFF_1, BG_OBJECTID_REGENBUFF_ENTRY, 1317.506f, 1550.851f, 313.2344f, -0.2617996f, 0, 0, 0.1305263f, -0.9914448f, BG_WS_RESTORATION_BUFF_RESPAWN_TIME)
        || !AddObject(BG_WS_OBJECT_REGENBUFF_2, BG_OBJECTID_REGENBUFF_ENTRY, 1110.451f, 1353.656f, 316.5181f, -0.6806787f, 0, 0, 0.333807f, -0.9426414f, BG_WS_RESTORATION_BUFF_RESPAWN_TIME)
        || !AddObject(BG_WS_OBJECT_BERSERKBUFF_1, BG_OBJECTID_BERSERKERBUFF_ENTRY, 1320.09f, 1378.79f, 314.7532f, 1.186824f, 0, 0, 0.5591929f, 0.8290376f, BG_WS_BERSERKING_BUFF_RESPAWN_TIME)
        || !AddObject(BG_WS_OBJECT_BERSERKBUFF_2, BG_OBJECTID_BERSERKERBUFF_ENTRY, 1139.688f, 1560.288f, 306.8432f, -2.443461f, 0, 0, 0.9396926f, -0.3420201f, BG_WS_BERSERKING_BUFF_RESPAWN_TIME)
        // alliance gates
        || !AddObject(BG_WS_OBJECT_DOOR_A_1, BG_OBJECT_DOOR_A_1_WS_ENTRY, 1503.335f, 1493.466f, 352.1888f, 3.115414f, 0, 0, 0.9999143f, 0.01308903f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_A_2, BG_OBJECT_DOOR_A_2_WS_ENTRY, 1492.478f, 1457.912f, 342.9689f, 3.115414f, 0, 0, 0.9999143f, 0.01308903f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_A_3, BG_OBJECT_DOOR_A_3_WS_ENTRY, 1468.503f, 1494.357f, 351.8618f, 3.115414f, 0, 0, 0.9999143f, 0.01308903f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_A_4, BG_OBJECT_DOOR_A_4_WS_ENTRY, 1471.555f, 1458.778f, 362.6332f, 3.115414f, 0, 0, 0.9999143f, 0.01308903f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_A_5, BG_OBJECT_DOOR_A_5_WS_ENTRY, 1492.347f, 1458.34f, 342.3712f, -0.03490669f, 0, 0, 0.01745246f, -0.9998477f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_A_6, BG_OBJECT_DOOR_A_6_WS_ENTRY, 1503.466f, 1493.367f, 351.7352f, -0.03490669f, 0, 0, 0.01745246f, -0.9998477f, RESPAWN_IMMEDIATELY)
        // horde gates
        || !AddObject(BG_WS_OBJECT_DOOR_H_1, BG_OBJECT_DOOR_H_1_WS_ENTRY, 949.1663f, 1423.772f, 345.6241f, -0.5756807f, -0.01673368f, -0.004956111f, -0.2839723f, 0.9586737f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_H_2, BG_OBJECT_DOOR_H_2_WS_ENTRY, 953.0507f, 1459.842f, 340.6526f, -1.99662f, -0.1971825f, 0.1575096f, -0.8239487f, 0.5073641f, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_H_3, BG_OBJECT_DOOR_H_3_WS_ENTRY, 949.9523f, 1422.751f, 344.9273f, 0.0f, 0, 0, 0, 1, RESPAWN_IMMEDIATELY)
        || !AddObject(BG_WS_OBJECT_DOOR_H_4, BG_OBJECT_DOOR_H_4_WS_ENTRY, 950.7952f, 1459.583f, 342.1523f, 0.05235988f, 0, 0, 0.02617695f, 0.9996573f, RESPAWN_IMMEDIATELY)
)
    {
        TC_LOG_ERROR("sql.sql", "BatteGroundWS: Failed to spawn some object Battleground not created!");
        return false;
    }

    WorldSafeLocsEntry const* sg = sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_MAIN_ALLIANCE);
    if (!sg || !AddSpiritGuide(WS_SPIRIT_MAIN_ALLIANCE, sg->Loc.X, sg->Loc.Y, sg->Loc.Z, 3.124139f, TEAM_ALLIANCE))
    {
        TC_LOG_ERROR("sql.sql", "BatteGroundWS: Failed to spawn Alliance spirit guide! Battleground not created!");
        return false;
    }

    sg = sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_MAIN_HORDE);
    if (!sg || !AddSpiritGuide(WS_SPIRIT_MAIN_HORDE, sg->Loc.X, sg->Loc.Y, sg->Loc.Z, 3.193953f, TEAM_HORDE))
    {
        TC_LOG_ERROR("sql.sql", "BatteGroundWS: Failed to spawn Horde spirit guide! Battleground not created!");
        return false;
    }

    TC_LOG_DEBUG("bg.battleground", "BatteGroundWS: BG objects and spirit guides spawned");

    return true;
}

void BattlegroundWS::Reset()
{
    //call parent's class reset
    Battleground::Reset();

    m_FlagKeepers[TEAM_ALLIANCE].Clear();
    m_FlagKeepers[TEAM_HORDE].Clear();
    m_DroppedFlagGUID[TEAM_ALLIANCE].Clear();
    m_DroppedFlagGUID[TEAM_HORDE].Clear();
    _flagState[TEAM_ALLIANCE]        = BG_WS_FLAG_STATE_ON_BASE;
    _flagState[TEAM_HORDE]           = BG_WS_FLAG_STATE_ON_BASE;
    m_TeamScores[TEAM_ALLIANCE]      = 0;
    m_TeamScores[TEAM_HORDE]         = 0;

    m_ReputationCapture = 35;
    _minutesElapsed                  = 0;
    _lastFlagCaptureTeam             = 0;
    _bothFlagsKept                   = false;
    _flagDebuffState                 = 0;
    _flagSpellForceTimer             = 0;
    _flagsDropTimer[TEAM_ALLIANCE]   = 0;
    _flagsDropTimer[TEAM_HORDE]      = 0;
    _flagsTimer[TEAM_ALLIANCE]       = 0;
    _flagsTimer[TEAM_HORDE]          = 0;
}

void BattlegroundWS::EndBattleground(uint32 winner)
{
    // End-of-match honor is the flat Centurion.Battleground.RewardHonorWinner /
    // _LOSER that Battleground::EndBattleground pays every participant. The
    // stock per-kill awards that used to sit here paid a second, unconfigurable
    // amount on top of it.
    Battleground::EndBattleground(winner);
}

void BattlegroundWS::HandleKillPlayer(Player* player, Player* killer)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    EventPlayerDroppedFlag(player);

    Battleground::HandleKillPlayer(player, killer);
}

bool BattlegroundWS::UpdatePlayerScore(Player* player, uint32 type, uint32 value, bool doAddHonor)
{
    if (!Battleground::UpdatePlayerScore(player, type, value, doAddHonor))
        return false;

    switch (type)
    {
        case SCORE_FLAG_CAPTURES:                           // flags captured
            player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_BG_OBJECTIVE_CAPTURE, WS_OBJECTIVE_CAPTURE_FLAG);
            break;
        case SCORE_FLAG_RETURNS:                            // flags returned
            player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_BG_OBJECTIVE_CAPTURE, WS_OBJECTIVE_RETURN_FLAG);
            break;
        default:
            break;
    }
    return true;
}

WorldSafeLocsEntry const* BattlegroundWS::GetClosestGraveyard(Player* player)
{
    //if status in progress, it returns main graveyards with spiritguides
    //else it will return the graveyard in the flagroom - this is especially good
    //if a player dies in preparation phase - then the player can't cheat
    //and teleport to the graveyard outside the flagroom
    //and start running around, while the doors are still closed
    if (player->GetTeam() == ALLIANCE)
    {
        if (GetStatus() == STATUS_IN_PROGRESS)
            return sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_MAIN_ALLIANCE);
        else
            return sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_FLAGROOM_ALLIANCE);
    }
    else
    {
        if (GetStatus() == STATUS_IN_PROGRESS)
            return sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_MAIN_HORDE);
        else
            return sWorldSafeLocsStore.LookupEntry(WS_GRAVEYARD_FLAGROOM_HORDE);
    }
}

void BattlegroundWS::FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet)
{
    packet.Worldstates.emplace_back(BG_WS_FLAG_CAPTURES_ALLIANCE, GetTeamScore(TEAM_ALLIANCE));
    packet.Worldstates.emplace_back(BG_WS_FLAG_CAPTURES_HORDE, GetTeamScore(TEAM_HORDE));

    if (_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_GROUND)
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_ALLIANCE, uint32(-1)); // ??
    else if (_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_PLAYER)
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_ALLIANCE, 1);
    else
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_ALLIANCE, 0);

    if (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_GROUND)
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_HORDE, uint32(-1)); // ??
    else if (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_PLAYER)
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_HORDE, 1);
    else
        packet.Worldstates.emplace_back(BG_WS_FLAG_UNK_HORDE, 0);

    packet.Worldstates.emplace_back(BG_WS_FLAG_CAPTURES_MAX, GetFlagCaptureLimit(BG_WS_MAX_TEAM_SCORE));

    if (GetStatus() == STATUS_IN_PROGRESS)
    {
        //packet.Worldstates.emplace_back(BG_WS_STATE_TIMER_ACTIVE, 1);
        //packet.Worldstates.emplace_back(BG_WS_STATE_TIMER, 25 - _minutesElapsed);
    }
    else
        packet.Worldstates.emplace_back(BG_WS_STATE_TIMER_ACTIVE, 0);

    // BG_WS_FLAG_STATE_<team> means "<team> is carrying the enemy flag" (the
    // Alliance row's HordeFlag icon reads 2339), matching every UpdateFlagState
    // call. _flagState is indexed by the flag's own team, so it crosses here.
    // Filling these same-side made a late joiner see the carried flag on the
    // wrong row while the CWSG snapshot lit the right one: both rows occupied.
    if (_flagState[TEAM_ALLIANCE] == BG_WS_FLAG_STATE_ON_PLAYER)
        packet.Worldstates.emplace_back(BG_WS_FLAG_STATE_HORDE, 2);
    else
        packet.Worldstates.emplace_back(BG_WS_FLAG_STATE_HORDE, 1);

    if (_flagState[TEAM_HORDE] == BG_WS_FLAG_STATE_ON_PLAYER)
        packet.Worldstates.emplace_back(BG_WS_FLAG_STATE_ALLIANCE, 2);
    else
        packet.Worldstates.emplace_back(BG_WS_FLAG_STATE_ALLIANCE, 1);
}

uint32 BattlegroundWS::GetPrematureWinner()
{
    if (GetTeamScore(TEAM_ALLIANCE) > GetTeamScore(TEAM_HORDE))
        return ALLIANCE;
    else if (GetTeamScore(TEAM_HORDE) > GetTeamScore(TEAM_ALLIANCE))
        return HORDE;

    return Battleground::GetPrematureWinner();
}

bool BattlegroundWS::CheckAchievementCriteriaMeet(uint32 criteriaId, Player const* player, Unit const* target, uint32 miscValue)
{
    switch (criteriaId)
    {
        case BG_CRITERIA_CHECK_SAVE_THE_DAY:
            if (target)
                if (Player const* playerTarget = target->ToPlayer())
                    return GetFlagState(playerTarget->GetTeam()) == BG_WS_FLAG_STATE_ON_BASE;
            return false;
    }

    return Battleground::CheckAchievementCriteriaMeet(criteriaId, player, target, miscValue);
}

uint32 BattlegroundWS::GetBuffRespawnTime(uint32 type) const
{
    switch (type)
    {
        case BG_WS_OBJECT_REGENBUFF_1:
        case BG_WS_OBJECT_REGENBUFF_2:
            return BG_WS_RESTORATION_BUFF_RESPAWN_TIME;
        case BG_WS_OBJECT_BERSERKBUFF_1:
        case BG_WS_OBJECT_BERSERKBUFF_2:
            return BG_WS_BERSERKING_BUFF_RESPAWN_TIME;
        case BG_WS_OBJECT_SPEEDBUFF_1:
        case BG_WS_OBJECT_SPEEDBUFF_2:
            return BG_WS_SPEED_BUFF_RESPAWN_TIME;
        default:
            return Battleground::GetBuffRespawnTime(type);
    }
}
