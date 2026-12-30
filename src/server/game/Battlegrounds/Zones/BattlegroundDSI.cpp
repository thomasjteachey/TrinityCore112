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

#include "BattlegroundDSI.h"
#include "BattlegroundMgr.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"
#include <algorithm>

enum BattlegroundDSIMisc
{
    DSI_MAX_SCORE                   = 1600,
    DSI_POINTS_PER_HONOR            = 260,                  // as in Arathi Basin and Eye of the Storm

    DSI_CAPTURE_TIME                = 60 * IN_MILLISECONDS, // the four capture points' own value
    DSI_BANNER_DELAY                = 2 * IN_MILLISECONDS,
    DSI_FLAG_DROPPED_TIME           = 10 * IN_MILLISECONDS, // the flag's own values
    DSI_FLAG_RESPAWN_TIME           = 20 * IN_MILLISECONDS,

    DSI_SHARKS_ARRIVE               = 3 * IN_MILLISECONDS,  // from the first stroke to the first bite
    DSI_SHARKS_LOOK                 = 250,

    // "Shark Attack": the first bite comes with it, the next ones every two seconds
    DSI_SPELL_SHARKS                = 1323184,              // Forever's own number, on Eternity
    DSI_SPELL_SHARKS_CENTURION      = 92311,

    DSI_ENTRY_FLAG                  = 633863,
    DSI_ENTRY_FLAG_DROPPED          = 633862,
    DSI_ENTRY_DOOR_ALLIANCE         = 661005,
    DSI_ENTRY_DOOR_HORDE            = 661004,

    DSI_DISPLAY_NEUTRAL_BANNER      = 6271,                 // Arathi Basin's grey cloth

    DSI_ITEM_MARK_OF_HONOR          = 274895,
    DSI_CREDIT_VICTORY              = 275188,

    // `WorldSafeLocs`
    DSI_GRAVEYARD_ALLIANCE          = 52722,
    DSI_GRAVEYARD_HORDE             = 52723,

    DSI_WS_MAX_SCORE                = 1780,                 // Arathi Basin's resource limit
    // the four numbers over the match, under the names Eye of the Storm has for them
    DSI_WS_SCORE_ALLIANCE           = 2749,
    DSI_WS_SCORE_HORDE              = 2750,
    DSI_WS_BASES_ALLIANCE           = 2752,
    DSI_WS_BASES_HORDE              = 2753,
    DSI_WS_FLAG_ALLIANCE            = 2769,                 // 1 nobody, 2 one of theirs carries it
    DSI_WS_FLAG_HORDE               = 2770,
    // the flag on the map; Forever's own id
    DSI_WS_FLAG_AT_CENTRE           = 31175,

    DSI_SOUND_CLAIMED               = 8192,                 // Arathi Basin's and Eye of the Storm's
    DSI_SOUND_ASSAULTED_ALLIANCE    = 8212,
    DSI_SOUND_CAPTURED_ALLIANCE     = 8173,
    DSI_SOUND_ASSAULTED_HORDE       = 8174,
    DSI_SOUND_CAPTURED_HORDE        = 8213,
    DSI_SOUND_NEAR_VICTORY_ALLIANCE = 8456,
    DSI_SOUND_NEAR_VICTORY_HORDE    = 8457,

    DSI_TEXT_ALLIANCE_NEAR_VICTORY  = 10598,
    DSI_TEXT_HORDE_NEAR_VICTORY     = 10599,
    DSI_TEXT_FLAG_TAKEN             = 18359,
    DSI_TEXT_FLAG_DROPPED           = 18361,
    DSI_TEXT_FLAG_RESET             = 18364,
    DSI_TEXT_FLAG_CAPTURED_ALLIANCE = 18375,
    DSI_TEXT_FLAG_CAPTURED_HORDE    = 18384
};

enum BattlegroundDSINodeText : uint8
{
    DSI_TEXT_ASSAULTED,
    DSI_TEXT_CAPTURED,
    DSI_TEXT_DEFENDED
};

struct BattlegroundDSINodeInfo
{
    Position Where;
    Position Buff;
    uint32 NeutralBanner;                                   // Forever's own object: the bare post
    uint32 WorldState;                                      // Forever's own state for the base. 3.3.5's map wants one per look: this * 10 + the look
    uint32 Texts[3][PVP_TEAMS_COUNT];                       // Forever's `broadcast_text` ids, by BattlegroundDSINodeText and team
};

static BattlegroundDSINodeInfo const DSINodes[DSI_NODES_COUNT] =
{
    { { -352.947f, 2121.09f, 46.232f, 1.4312f }, { -355.21f, 2095.19f, 44.71f, 1.4312f }, 637673, 30837, { { 310233, 310228 }, { 310231, 310229 }, { 310232, 310230 } } },
    { { -349.616f, 1738.68f,  5.656f, 1.7802f }, { -352.23f, 1768.57f,  5.66f, 1.7802f }, 637674, 30838, { { 310239, 310240 }, { 310235, 310234 }, { 310236, 310238 } } },
    { { -113.207f, 1745.93f, 46.269f, 1.3614f }, { -113.21f, 1771.93f, 44.63f, 1.3614f }, 637675, 30839, { { 310252, 310251 }, { 310248, 310247 }, { 310250, 310249 } } },
    { { -106.547f, 2136.82f,  5.829f, 4.5553f }, { -112.10f, 2105.31f,  5.66f, 4.5553f }, 637677, 30840, { { 310244, 310243 }, { 310246, 310245 }, { 310242, 310241 } } }
};

static Position const DSIFlagPlace = { -233.073f, 1932.83f, 2.285f, 1.8151f };    // a quarter turn from Forever's 0.2443
static Position const DSIDoorAlliance = { 69.932f, 1970.07f, 43.195f, 3.1416f };
static Position const DSIDoorHorde = { -533.283f, 1897.81f, 43.8f, 0.0175f };

// Arathi Basin's banners and glows; index as BattlegroundDSINodeState and BattlegroundDSIObjects
static uint32 const DSIBannerEntries[DSI_OBJECT_POST] = { 0, 180059, 180061, 180058, 180060, 180100, 180101, 180102 };

// Arathi Basin's points for one to four bases, Eye of the Storm's for a flag
static uint32 const DSITickIntervals[DSI_NODES_COUNT + 1] = { 0, 12000, 9000, 6000, 3000 };
static uint32 const DSITickPoints = 10;
static uint32 const DSIFlagPoints[DSI_NODES_COUNT] = { 75, 85, 100, 500 };

static constexpr float DSI_CAPTURE_RADIUS = 5.0f;           // around the banner of an own base

static uint8 HeldBy(TeamId team) { return team == TEAM_ALLIANCE ? DSI_STATE_HELD_ALLIANCE : DSI_STATE_HELD_HORDE; }
static uint8 ContestedBy(TeamId team) { return team == TEAM_ALLIANCE ? DSI_STATE_CONTESTED_ALLIANCE : DSI_STATE_CONTESTED_HORDE; }
static ChatMsg SystemChat(TeamId team) { return team == TEAM_ALLIANCE ? CHAT_MSG_BG_SYSTEM_ALLIANCE : CHAT_MSG_BG_SYSTEM_HORDE; }

void BattlegroundDSIScore::BuildObjectivesBlock(WorldPacket& data)
{
    data << uint32(3);
    data << uint32(FlagCaptures);
    data << uint32(BasesAssaulted);
    data << uint32(BasesDefended);
}

BattlegroundDSI::BattlegroundDSI()
{
    BgObjects.resize(DSI_OBJECT_MAX);
    BgCreatures.resize(DSI_CREATURE_MAX);
    m_BuffChange = true;
}

bool BattlegroundDSI::SetupBattleground()
{
    auto add = [this](uint32 type, uint32 entry, Position const& where, uint32 respawn)
    {
        QuaternionData const rot = QuaternionData::fromEulerAnglesZYX(where.GetOrientation(), 0.f, 0.f);
        return AddObject(type, entry, where.GetPositionX(), where.GetPositionY(), where.GetPositionZ(), where.GetOrientation(),
            rot.x, rot.y, rot.z, rot.w, respawn);
    };

    for (uint8 node = 0; node < DSI_NODES_COUNT; ++node)
    {
        uint32 const first = node * DSI_OBJECTS_PER_NODE;
        for (uint8 i = 0; i <= DSI_OBJECT_POST; ++i)
            if (!add(first + i, i && i < DSI_OBJECT_POST ? DSIBannerEntries[i] : DSINodes[node].NeutralBanner, DSINodes[node].Where,
                i == DSI_OBJECT_POST ? RESPAWN_IMMEDIATELY : RESPAWN_ONE_DAY))
            {
                TC_LOG_ERROR("sql.sql", "BattlegroundDSI: Failed to spawn the banners of base {}. The battleground was not created.", node);
                return false;
            }

        // Forever's object is only a post, and every other banner only a cloth: the
        // post stays, and the object to click on while nobody has the base is a cloth too
        if (GameObject* post = GetBGObject(first + DSI_OBJECT_POST))
            post->SetFlag(GO_FLAG_NOT_SELECTABLE);
        if (GameObject* neutral = GetBGObject(first + DSI_STATE_NEUTRAL))
            neutral->SetDisplayId(DSI_DISPLAY_NEUTRAL_BANNER);

        for (uint8 i = 0; i < std::size(Buff_Entries); ++i)
            if (!add(first + DSI_OBJECT_BUFFS + i, Buff_Entries[i], DSINodes[node].Buff, RESPAWN_ONE_DAY))
                TC_LOG_ERROR("sql.sql", "BattlegroundDSI: Failed to spawn a buff of base {}.", node);
    }

    if (!add(DSI_OBJECT_FLAG, DSI_ENTRY_FLAG, DSIFlagPlace, RESPAWN_ONE_DAY)
        || !add(DSI_OBJECT_DOOR_ALLIANCE, DSI_ENTRY_DOOR_ALLIANCE, DSIDoorAlliance, RESPAWN_IMMEDIATELY)
        || !add(DSI_OBJECT_DOOR_HORDE, DSI_ENTRY_DOOR_HORDE, DSIDoorHorde, RESPAWN_IMMEDIATELY))
    {
        TC_LOG_ERROR("sql.sql", "BattlegroundDSI: Failed to spawn the flag or a door. The battleground was not created.");
        return false;
    }

    // the match opens them, not a player's click
    for (uint32 type : { DSI_OBJECT_DOOR_ALLIANCE, DSI_OBJECT_DOOR_HORDE })
        if (GameObject* door = GetBGObject(type))
            door->SetFlag(GO_FLAG_NOT_SELECTABLE);

    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        WorldSafeLocsEntry const* loc = sWorldSafeLocsStore.LookupEntry(team == TEAM_ALLIANCE ? DSI_GRAVEYARD_ALLIANCE : DSI_GRAVEYARD_HORDE);
        if (!loc || !AddSpiritGuide(team == TEAM_ALLIANCE ? DSI_SPIRIT_ALLIANCE : DSI_SPIRIT_HORDE, loc->Loc.X, loc->Loc.Y, loc->Loc.Z,
            team == TEAM_ALLIANCE ? float(M_PI) : 0.0f, team))
        {
            TC_LOG_ERROR("sql.sql", "BattlegroundDSI: Failed to spawn a spirit guide. The battleground was not created.");
            return false;
        }
    }

    return true;
}

void BattlegroundDSI::Reset()
{
    Battleground::Reset();

    _nodes.fill(Node());
    _pointTimers.fill(0);
    _honorPoints.fill(0);
    _carrier.Clear();
    _droppedFlag.Clear();
    _flagState = DSI_FLAG_AT_CENTRE;
    _flagTimer = 0;
    _sinceLook = 0;
    _sinceSharkLook = 0;
    _swimmers.clear();
    _nearVictoryTold = false;
    m_TeamScores[TEAM_ALLIANCE] = 0;
    m_TeamScores[TEAM_HORDE] = 0;
}

void BattlegroundDSI::StartingEventCloseDoors()
{
    for (uint32 i = 0; i < DSI_OBJECT_FLAG; ++i)
        SpawnBGObject(i, i % DSI_OBJECTS_PER_NODE == DSI_OBJECT_POST ? RESPAWN_IMMEDIATELY : RESPAWN_ONE_DAY);
    SpawnBGObject(DSI_OBJECT_FLAG, RESPAWN_ONE_DAY);

    for (uint32 door : { DSI_OBJECT_DOOR_ALLIANCE, DSI_OBJECT_DOOR_HORDE })
    {
        DoorClose(door);
        SpawnBGObject(door, RESPAWN_IMMEDIATELY);
    }
}

void BattlegroundDSI::StartingEventOpenDoors()
{
    for (uint8 node = 0; node < DSI_NODES_COUNT; ++node)
    {
        ShowBanner(node, true);
        SpawnBGObject(node * DSI_OBJECTS_PER_NODE + DSI_OBJECT_BUFFS + urand(0, std::size(Buff_Entries) - 1), RESPAWN_IMMEDIATELY);
    }
    SpawnBGObject(DSI_OBJECT_FLAG, RESPAWN_IMMEDIATELY);

    DoorOpen(DSI_OBJECT_DOOR_ALLIANCE);
    DoorOpen(DSI_OBJECT_DOOR_HORDE);
}

void BattlegroundDSI::AddPlayer(Player* player)
{
    bool const isInBattleground = IsPlayerInBattleground(player->GetGUID());
    Battleground::AddPlayer(player);
    if (!isInBattleground)
        PlayerScores[player->GetGUID().GetCounter()] = new BattlegroundDSIScore(player->GetGUID());
}

void BattlegroundDSI::RemovePlayer(Player* player, ObjectGuid guid, uint32 /*team*/)
{
    _swimmers.erase(guid);
    if (player)
        EndSharkAttack(player);

    if (_flagState != DSI_FLAG_CARRIED || _carrier != guid)
        return;

    if (player)
        EventPlayerDroppedFlag(player);
    else
    {
        _carrier.Clear();
        ReturnFlag(true);
    }
}

void BattlegroundDSI::PostUpdateImpl(uint32 diff)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    UpdateNodes(diff);
    UpdateFlag(diff);
    UpdatePoints(diff);
    UpdateSharks(diff);
}

void BattlegroundDSI::UpdateNodes(uint32 diff)
{
    for (uint8 i = 0; i < DSI_NODES_COUNT; ++i)
    {
        Node& node = _nodes[i];
        if (node.BannerTimer)
        {
            node.BannerTimer -= std::min(node.BannerTimer, diff);
            if (!node.BannerTimer)
                ShowBanner(i, true);
        }

        if (!node.CaptureTimer)
            continue;

        node.CaptureTimer -= std::min(node.CaptureTimer, diff);
        if (node.CaptureTimer)
            continue;

        TeamId const team = node.State == DSI_STATE_CONTESTED_ALLIANCE ? TEAM_ALLIANCE : TEAM_HORDE;
        SetNodeState(i, HeldBy(team));
        SendNodeText(i, DSI_TEXT_CAPTURED, team);
        PlaySoundToAll(team == TEAM_ALLIANCE ? DSI_SOUND_CAPTURED_ALLIANCE : DSI_SOUND_CAPTURED_HORDE);
    }
}

void BattlegroundDSI::UpdateFlag(uint32 diff)
{
    if (_flagTimer)
    {
        _flagTimer -= std::min(_flagTimer, diff);
        if (!_flagTimer)
        {
            bool const dropped = _flagState == DSI_FLAG_DROPPED;
            RemoveDroppedFlag();
            ReturnFlag(dropped);
        }
    }

    // no area trigger lies on the bases: look whether the carrier stands at one
    _sinceLook += diff;
    if (_flagState != DSI_FLAG_CARRIED || _sinceLook < 250)
        return;

    _sinceLook = 0;
    Player* carrier = ObjectAccessor::FindPlayer(_carrier);
    if (!carrier || !carrier->IsAlive() || carrier->GetMapId() != GetMapId())
        return;

    uint8 const held = HeldBy(GetTeamIndexByTeamId(carrier->GetBGTeam()));
    for (uint8 i = 0; i < DSI_NODES_COUNT; ++i)
        if (_nodes[i].State == held && carrier->GetExactDist(&DSINodes[i].Where) <= DSI_CAPTURE_RADIUS)
        {
            CaptureFlag(carrier);
            return;
        }
}

void BattlegroundDSI::UpdatePoints(uint32 diff)
{
    for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
    {
        uint8 const bases = CountNodes(team);
        if (!bases)
            continue;

        _pointTimers[team] += diff;
        if (_pointTimers[team] < DSITickIntervals[bases])
            continue;

        _pointTimers[team] -= DSITickIntervals[bases];
        AddPoints(team, ScaleResourceGain(DSITickPoints));
    }
}

void BattlegroundDSI::AddPoints(TeamId team, uint32 points)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    uint32 const limit = GetResourceLimit(DSI_MAX_SCORE);
    uint32 const nearVictory = limit > 1 ? limit * 9 / 10 : 1;
    m_TeamScores[team] = std::min<uint32>(m_TeamScores[team] + points, limit);
    UpdateWorldState(team == TEAM_ALLIANCE ? DSI_WS_SCORE_ALLIANCE : DSI_WS_SCORE_HORDE, m_TeamScores[team]);

    _honorPoints[team] += points;
    while (_honorPoints[team] >= DSI_POINTS_PER_HONOR)
    {
        _honorPoints[team] -= DSI_POINTS_PER_HONOR;
        RewardHonorToTeam(sWorld->getIntConfig(CONFIG_CENTURION_BG_REWARD_HONOR_FLAG_CAP) / 2, team == TEAM_ALLIANCE ? ALLIANCE : HORDE);
    }

    if (!_nearVictoryTold && uint32(m_TeamScores[team]) >= nearVictory)
    {
        _nearVictoryTold = true;
        SendBroadcastText(team == TEAM_ALLIANCE ? DSI_TEXT_ALLIANCE_NEAR_VICTORY : DSI_TEXT_HORDE_NEAR_VICTORY, CHAT_MSG_BG_SYSTEM_NEUTRAL);
        PlaySoundToAll(team == TEAM_ALLIANCE ? DSI_SOUND_NEAR_VICTORY_ALLIANCE : DSI_SOUND_NEAR_VICTORY_HORDE);
    }

    if (uint32(m_TeamScores[team]) >= limit)
        EndBattleground(team == TEAM_ALLIANCE ? ALLIANCE : HORDE);
}

// The number the realm's own client knows the sharks under.
static uint32 GetSharkSpell()
{
    for (uint32 spell : { DSI_SPELL_SHARKS, DSI_SPELL_SHARKS_CENTURION })
        if (sSpellMgr->GetSpellInfo(spell))
            return spell;
    return 0;
}

// In the water, and too deep to stand in it. Walking on the water or on a bridge
// over it is not swimming, and wading at the shore is safe.
static bool IsInDeepWater(Player const* player)
{
    LiquidData liquid;
    ZLiquidStatus const status = player->GetMap()->GetLiquidStatus(player->GetPhaseMask(), player->GetPositionX(), player->GetPositionY(),
        player->GetPositionZ(), MAP_ALL_LIQUIDS, &liquid, player->GetCollisionHeight());
    // A swimming spline can ride exactly at the surface. The map calls that
    // WATER_WALK even when the swimmer has no way to walk on water.
    bool const surfaceSwim = status == LIQUID_MAP_WATER_WALK && player->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) &&
        !player->HasUnitMovementFlag(MOVEMENTFLAG_WATERWALKING) && !player->HasAuraType(SPELL_AURA_WATER_WALK);
    return ((status & MAP_LIQUID_STATUS_SWIMMING) || surfaceSwim) && liquid.level - liquid.depth_level >= player->GetCollisionHeight();
}

void BattlegroundDSI::UpdateSharks(uint32 diff)
{
    _sinceSharkLook += diff;
    if (_sinceSharkLook < DSI_SHARKS_LOOK)
        return;

    uint32 const passed = _sinceSharkLook;
    _sinceSharkLook = 0;
    uint32 const spell = GetSharkSpell();
    if (!spell)
        return;

    for (auto const& [guid, info] : GetPlayers())
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || player->GetMapId() != GetMapId())
        {
            _swimmers.erase(guid);
            continue;
        }

        if (!player->IsAlive() || player->IsSpectator() || player->IsGameMaster())
        {
            if (_swimmers.erase(guid))
                EndSharkAttack(player);
            continue;
        }

        if (IsInDeepWater(player))
        {
            uint32& time = _swimmers[guid];
            time += passed;
            if (time >= DSI_SHARKS_ARRIVE && !player->HasAura(spell))
            {
                time = DSI_SHARKS_ARRIVE - 2 * IN_MILLISECONDS;     // who cannot be hurt now is tried again at the next bite
                TC_LOG_DEBUG("bg.battleground", "Darkspear Islands: sharks at {}, {:.0f} {:.0f} {:.1f}", player->GetName(),
                    player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());
                player->CastSpell(player, spell, true);
            }
        }
        // a leap out of the water and back in shakes nobody off: only ground under the feet does
        else if (!player->IsFalling() && _swimmers.erase(guid))
            EndSharkAttack(player);
    }
}

void BattlegroundDSI::EndSharkAttack(Player* player) const
{
    if (uint32 const spell = GetSharkSpell())
        player->RemoveAurasDueToSpell(spell);
}

// The spell is what the flag's own object says it is: Centurion's client knows
// Forever's spell under another number than Eternity's.
uint32 BattlegroundDSI::GetFlagSpell() const
{
    GameObjectTemplate const* flag = sObjectMgr->GetGameObjectTemplate(DSI_ENTRY_FLAG);
    return flag && flag->type == GAMEOBJECT_TYPE_FLAGSTAND ? flag->flagstand.pickupSpell : 0;
}

uint8 BattlegroundDSI::CountNodes(TeamId team) const
{
    return uint8(std::count_if(_nodes.begin(), _nodes.end(), [held = HeldBy(team)](Node const& node) { return node.State == held; }));
}

void BattlegroundDSI::ShowBanner(uint8 node, bool show)
{
    uint8 const state = _nodes[node].State;
    uint32 const first = node * DSI_OBJECTS_PER_NODE;
    uint32 const respawn = show ? RESPAWN_IMMEDIATELY : RESPAWN_ONE_DAY;

    SpawnBGObject(first + state, respawn);
    switch (state)
    {
        case DSI_STATE_CONTESTED_ALLIANCE:
        case DSI_STATE_CONTESTED_HORDE:
            SpawnBGObject(first + DSI_OBJECT_AURA_CONTESTED, respawn);
            break;
        case DSI_STATE_HELD_ALLIANCE:
            SpawnBGObject(first + DSI_OBJECT_AURA_ALLIANCE, respawn);
            break;
        case DSI_STATE_HELD_HORDE:
            SpawnBGObject(first + DSI_OBJECT_AURA_HORDE, respawn);
            break;
        default:
            break;
    }
}

void BattlegroundDSI::SetNodeState(uint8 i, uint8 state)
{
    Node& node = _nodes[i];
    ShowBanner(i, false);
    UpdateWorldState(DSINodes[i].WorldState * 10 + node.State, 0);

    // a base that is fought over goes back to its holder, not to whoever fought for it last
    if (node.State == DSI_STATE_NEUTRAL || node.State >= DSI_STATE_HELD_ALLIANCE)
        node.Before = node.State;
    node.State = state;
    node.CaptureTimer = state == DSI_STATE_CONTESTED_ALLIANCE || state == DSI_STATE_CONTESTED_HORDE
        ? GetNodeBaseCaptureTime(DSI_CAPTURE_TIME) : 0;
    node.BannerTimer = DSI_BANNER_DELAY;

    UpdateWorldState(DSINodes[i].WorldState * 10 + state, 1);
    UpdateWorldState(DSI_WS_BASES_ALLIANCE, CountNodes(TEAM_ALLIANCE));
    UpdateWorldState(DSI_WS_BASES_HORDE, CountNodes(TEAM_HORDE));
}

void BattlegroundDSI::SendNodeText(uint8 node, uint8 text, TeamId team, Player const* player)
{
    SendBroadcastText(DSINodes[node].Texts[text][team], SystemChat(team), player);
}

void BattlegroundDSI::EventPlayerClickedOnFlag(Player* player, GameObject* target)
{
    if (GetStatus() != STATUS_IN_PROGRESS || !target || player->IsSpectator() || !player->IsWithinDistInMap(target, 10.0f))
        return;

    if (target->GetEntry() == DSI_ENTRY_FLAG || target->GetEntry() == DSI_ENTRY_FLAG_DROPPED)
    {
        TakeFlag(player);
        return;
    }

    for (uint8 i = 0; i < DSI_NODES_COUNT; ++i)
        if (target->GetGUID() == BgObjects[i * DSI_OBJECTS_PER_NODE + _nodes[i].State])
        {
            ClickBanner(player, i);
            return;
        }
}

void BattlegroundDSI::ClickBanner(Player* player, uint8 i)
{
    TeamId const team = GetTeamIndexByTeamId(player->GetBGTeam());
    Node const& node = _nodes[i];
    if (node.BannerTimer || node.State == HeldBy(team) || node.State == ContestedBy(team))
        return;

    player->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_ENTER_PVP_COMBAT);

    // the other side is taking a base that was ours: it is ours again at once
    if (node.CaptureTimer && node.Before == HeldBy(team))
    {
        UpdatePlayerScore(player, SCORE_BASES_DEFENDED, 1);
        SetNodeState(i, HeldBy(team));
        SendNodeText(i, DSI_TEXT_DEFENDED, team, player);
        PlaySoundToAll(team == TEAM_ALLIANCE ? DSI_SOUND_CAPTURED_ALLIANCE : DSI_SOUND_CAPTURED_HORDE);
        return;
    }

    bool const neutral = node.State == DSI_STATE_NEUTRAL;
    UpdatePlayerScore(player, SCORE_BASES_ASSAULTED, 1);
    SetNodeState(i, ContestedBy(team));
    SendNodeText(i, DSI_TEXT_ASSAULTED, team, player);
    PlaySoundToAll(neutral ? DSI_SOUND_CLAIMED : team == TEAM_ALLIANCE ? DSI_SOUND_ASSAULTED_ALLIANCE : DSI_SOUND_ASSAULTED_HORDE);
}

void BattlegroundDSI::TakeFlag(Player* player)
{
    if (_flagState != DSI_FLAG_AT_CENTRE && _flagState != DSI_FLAG_DROPPED)
        return;

    TeamId const team = GetTeamIndexByTeamId(player->GetBGTeam());
    SpawnBGObject(DSI_OBJECT_FLAG, RESPAWN_ONE_DAY);
    _droppedFlag.Clear();                                   // the object on the ground deletes itself when it is used
    _flagState = DSI_FLAG_CARRIED;
    _flagTimer = 0;
    _carrier = player->GetGUID();

    player->CastSpell(player, GetFlagSpell(), true);
    player->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_ENTER_PVP_COMBAT);

    UpdateWorldState(DSI_WS_FLAG_AT_CENTRE, 0);
    UpdateWorldState(team == TEAM_ALLIANCE ? DSI_WS_FLAG_ALLIANCE : DSI_WS_FLAG_HORDE, 2);
    SendBroadcastText(DSI_TEXT_FLAG_TAKEN, SystemChat(team), player);
    PlaySoundToAll(team == TEAM_ALLIANCE ? DSI_SOUND_ASSAULTED_ALLIANCE : DSI_SOUND_ASSAULTED_HORDE);
}

void BattlegroundDSI::EventPlayerDroppedFlag(Player* player)
{
    if (_flagState != DSI_FLAG_CARRIED || _carrier != player->GetGUID())
        return;

    // cleared first: taking the aura off calls this again
    _carrier.Clear();
    _flagState = DSI_FLAG_DROPPED;
    player->RemoveAurasDueToSpell(GetFlagSpell());
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    _flagTimer = DSI_FLAG_DROPPED_TIME;
    if (GameObject* flag = player->SummonGameObject(DSI_ENTRY_FLAG_DROPPED, player->GetPosition(),
        QuaternionData::fromEulerAnglesZYX(player->GetOrientation(), 0.f, 0.f), 1min, GO_SUMMON_TIMED_DESPAWN))
        _droppedFlag = flag->GetGUID();

    UpdateWorldState(DSI_WS_FLAG_ALLIANCE, 1);
    UpdateWorldState(DSI_WS_FLAG_HORDE, 1);
    SendBroadcastText(DSI_TEXT_FLAG_DROPPED, SystemChat(GetTeamIndexByTeamId(player->GetBGTeam())));
}

void BattlegroundDSI::CaptureFlag(Player* player)
{
    TeamId const team = GetTeamIndexByTeamId(player->GetBGTeam());
    _carrier.Clear();
    _flagState = DSI_FLAG_WAITING;
    _flagTimer = DSI_FLAG_RESPAWN_TIME;
    player->RemoveAurasDueToSpell(GetFlagSpell());

    UpdateWorldState(DSI_WS_FLAG_ALLIANCE, 1);
    UpdateWorldState(DSI_WS_FLAG_HORDE, 1);
    SendBroadcastText(team == TEAM_ALLIANCE ? DSI_TEXT_FLAG_CAPTURED_ALLIANCE : DSI_TEXT_FLAG_CAPTURED_HORDE, SystemChat(team), player);
    PlaySoundToAll(team == TEAM_ALLIANCE ? DSI_SOUND_CAPTURED_ALLIANCE : DSI_SOUND_CAPTURED_HORDE);

    UpdatePlayerScore(player, SCORE_FLAG_CAPTURES, 1);
    if (uint8 const bases = CountNodes(team))
        AddPoints(team, ScaleResourceGain(DSIFlagPoints[bases - 1]));
}

void BattlegroundDSI::RemoveDroppedFlag()
{
    if (GameObject* flag = _droppedFlag ? GetBgMap()->GetGameObject(_droppedFlag) : nullptr)
        flag->Delete();
    _droppedFlag.Clear();
}

void BattlegroundDSI::ReturnFlag(bool announce)
{
    _flagState = DSI_FLAG_AT_CENTRE;
    _flagTimer = 0;
    SpawnBGObject(DSI_OBJECT_FLAG, RESPAWN_IMMEDIATELY);
    UpdateWorldState(DSI_WS_FLAG_AT_CENTRE, 1);
    UpdateWorldState(DSI_WS_FLAG_ALLIANCE, 1);
    UpdateWorldState(DSI_WS_FLAG_HORDE, 1);

    if (announce)
    {
        SendBroadcastText(DSI_TEXT_FLAG_RESET, CHAT_MSG_BG_SYSTEM_NEUTRAL);
        PlaySoundToAll(DSI_SOUND_CLAIMED);
    }
}

void BattlegroundDSI::HandleKillPlayer(Player* player, Player* killer)
{
    if (GetStatus() != STATUS_IN_PROGRESS)
        return;

    Battleground::HandleKillPlayer(player, killer);
    EventPlayerDroppedFlag(player);
}

void BattlegroundDSI::EndBattleground(uint32 winner)
{
    for (auto const& [guid, time] : _swimmers)
        if (Player* player = ObjectAccessor::FindPlayer(guid))
            EndSharkAttack(player);
    _swimmers.clear();

    // marks as every battleground of its time gives them, and the kill credit
    // the quest for a victory asks for, where the realm has them. A bot has no
    // use for either.
    if (GetStatus() == STATUS_IN_PROGRESS && !IsCustomGame() && sObjectMgr->GetItemTemplate(DSI_ITEM_MARK_OF_HONOR))
        for (auto const& [guid, info] : GetPlayers())
        {
            Player* player = ObjectAccessor::FindPlayer(guid);
            if (!player || player->IsSpectator() || player->GetSession()->IsVirtualSession() || player->GetSession()->IsTransientPlayerSession())
                continue;

            bool const won = winner && GetPlayerTeam(guid) == winner;
            uint32 const marks = won ? 3 : 1;
            if (!player->AddItem(DSI_ITEM_MARK_OF_HONOR, marks))    // bags full: they come by mail
                player->SendItemRetrievalMail(DSI_ITEM_MARK_OF_HONOR, marks);
            if (won)
                player->KilledMonsterCredit(DSI_CREDIT_VICTORY);
        }

    Battleground::EndBattleground(winner);
}

WorldSafeLocsEntry const* BattlegroundDSI::GetClosestGraveyard(Player* player)
{
    return sWorldSafeLocsStore.LookupEntry(player->GetBGTeam() == ALLIANCE ? DSI_GRAVEYARD_ALLIANCE : DSI_GRAVEYARD_HORDE);
}

void BattlegroundDSI::FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet)
{
    packet.Worldstates.emplace_back(DSI_WS_MAX_SCORE, GetResourceLimit(DSI_MAX_SCORE));
    packet.Worldstates.emplace_back(DSI_WS_SCORE_ALLIANCE, m_TeamScores[TEAM_ALLIANCE]);
    packet.Worldstates.emplace_back(DSI_WS_SCORE_HORDE, m_TeamScores[TEAM_HORDE]);
    packet.Worldstates.emplace_back(DSI_WS_BASES_ALLIANCE, CountNodes(TEAM_ALLIANCE));
    packet.Worldstates.emplace_back(DSI_WS_BASES_HORDE, CountNodes(TEAM_HORDE));

    TeamId carrierTeam = TEAM_NEUTRAL;
    if (_flagState == DSI_FLAG_CARRIED)
        carrierTeam = GetTeamIndexByTeamId(GetPlayerTeam(_carrier));
    packet.Worldstates.emplace_back(DSI_WS_FLAG_ALLIANCE, carrierTeam == TEAM_ALLIANCE ? 2 : 1);
    packet.Worldstates.emplace_back(DSI_WS_FLAG_HORDE, carrierTeam == TEAM_HORDE ? 2 : 1);
    packet.Worldstates.emplace_back(DSI_WS_FLAG_AT_CENTRE, _flagState == DSI_FLAG_AT_CENTRE ? 1 : 0);

    for (uint8 i = 0; i < DSI_NODES_COUNT; ++i)
        for (uint8 state = 0; state < DSI_STATES_COUNT; ++state)
            packet.Worldstates.emplace_back(DSINodes[i].WorldState * 10 + state, _nodes[i].State == state ? 1 : 0);
}

bool BattlegroundDSI::IsAllNodesControlledByTeam(uint32 team) const
{
    return CountNodes(GetTeamIndexByTeamId(team)) == DSI_NODES_COUNT;
}

uint32 BattlegroundDSI::GetPrematureWinner()
{
    if (m_TeamScores[TEAM_ALLIANCE] > m_TeamScores[TEAM_HORDE])
        return ALLIANCE;
    if (m_TeamScores[TEAM_HORDE] > m_TeamScores[TEAM_ALLIANCE])
        return HORDE;

    return Battleground::GetPrematureWinner();
}

ObjectGuid BattlegroundDSI::GetFlagPickupGUID(ObjectGuid /*playerGuid*/) const
{
    switch (_flagState)
    {
        case DSI_FLAG_AT_CENTRE:
            return BgObjects[DSI_OBJECT_FLAG];
        case DSI_FLAG_DROPPED:
            return _droppedFlag;
        default:
            return ObjectGuid::Empty;
    }
}

bool BattlegroundDSI::GetFlagCapturePosition(ObjectGuid carrierGuid, Position& position) const
{
    if (_carrier != carrierGuid)
        return false;

    Player* carrier = ObjectAccessor::FindPlayer(carrierGuid);
    if (!carrier)
        return false;

    uint8 const held = HeldBy(GetTeamIndexByTeamId(carrier->GetBGTeam()));
    float best = 0.0f;
    bool found = false;
    for (uint8 i = 0; i < DSI_NODES_COUNT; ++i)
    {
        if (_nodes[i].State != held)
            continue;

        float const distance = carrier->GetExactDist(&DSINodes[i].Where);
        if (found && distance >= best)
            continue;

        position = DSINodes[i].Where;
        best = distance;
        found = true;
    }

    return found;
}

bool BattlegroundDSI::GetDynamicNodeInfo(ObjectGuid playerGuid, uint32 nodeId, BattlegroundNodeObjective& node) const
{
    uint32 const playerTeam = GetPlayerTeam(playerGuid);
    if (nodeId >= DSI_NODES_COUNT || (playerTeam != ALLIANCE && playerTeam != HORDE))
        return false;

    TeamId const team = GetTeamIndexByTeamId(playerTeam);
    uint8 const state = _nodes[nodeId].State;
    node.NodeId = nodeId;
    node.Location = DSINodes[nodeId].Where;
    node.BannerGuid = BgObjects[nodeId * DSI_OBJECTS_PER_NODE + state];

    if (state == DSI_STATE_NEUTRAL)
        node.Status = BattlegroundNodeStatus::Neutral;
    else if (state == HeldBy(team))
        node.Status = BattlegroundNodeStatus::FriendlyControlled;
    else if (state == ContestedBy(team))
        node.Status = BattlegroundNodeStatus::FriendlyContested;
    else if (state >= DSI_STATE_HELD_ALLIANCE)
        node.Status = BattlegroundNodeStatus::EnemyControlled;
    else if (_nodes[nodeId].Before == HeldBy(team))
        node.Status = BattlegroundNodeStatus::FriendlyUnderAttack;
    else
        node.Status = BattlegroundNodeStatus::EnemyContested;

    return true;
}
