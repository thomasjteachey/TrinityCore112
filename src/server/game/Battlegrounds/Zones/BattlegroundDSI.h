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

#ifndef __BATTLEGROUNDDSI_H
#define __BATTLEGROUNDDSI_H

#include "Battleground.h"
#include "BattlegroundScore.h"
#include <array>
#include <map>

// Darkspear Islands (map 2997), World of Warcraft: Forever's 15 against 15
// battleground: four bases to hold and one flag to carry to any of them.
// Only a realm whose `battleground_template` has row 1157 offers it. Eternity has
// it with Forever's own spell, item and kill credit; Centurion has a spell of its
// own number for the flag, and neither the marks nor the quest.
//
// From Forever's client: the map, the bases with their names, places and world
// states, the flag, its spell, the capture time and the flag's timers.
// Not published and therefore taken from its two models: points for held bases
// and the ten seconds at a banner (Arathi Basin), points for a flag (Eye of the
// Storm). The bases have no graveyard on the map; the two that are drawn on it,
// one behind each side's keep, are used instead. A buff lies on the road to every
// base, as in Arathi Basin. Honor for points as in every
// battleground with bases; no reputation, none is known.
//
// Whoever swims is bitten by sharks. The bites are Forever's: "Shark Attack", a
// fifth of all health at once and again every two seconds, until the swimmer is out
// of the water. Its client does not say which water has sharks nor how soon they
// are there: players tell of the whole sea, and the three seconds are ours.

enum BattlegroundDSINodes : uint8
{
    DSI_NODE_CAMP                   = 0,
    DSI_NODE_RUINS                  = 1,
    DSI_NODE_ABANDONED_TOWER        = 2,
    DSI_NODE_SHIPWRECK_COVE         = 3,
    DSI_NODES_COUNT                 = 4
};

enum BattlegroundDSINodeState : uint8
{
    DSI_STATE_NEUTRAL               = 0,
    DSI_STATE_CONTESTED_ALLIANCE    = 1,
    DSI_STATE_CONTESTED_HORDE       = 2,
    DSI_STATE_HELD_ALLIANCE         = 3,
    DSI_STATE_HELD_HORDE            = 4,
    DSI_STATES_COUNT                = 5
};

enum BattlegroundDSIObjects
{
    // for every base: a banner for each state above, then what glows around it
    DSI_OBJECT_AURA_ALLIANCE        = DSI_STATES_COUNT,
    DSI_OBJECT_AURA_HORDE,
    DSI_OBJECT_AURA_CONTESTED,
    DSI_OBJECT_POST,                                        // what the banners hang on; always there
    DSI_OBJECT_BUFFS,                                       // speed, restoration, berserk: Buff_Entries' order, HandleTriggerBuff counts on it
    DSI_OBJECTS_PER_NODE            = DSI_OBJECT_BUFFS + 3,

    DSI_OBJECT_FLAG                 = DSI_NODES_COUNT * DSI_OBJECTS_PER_NODE,
    DSI_OBJECT_DOOR_ALLIANCE,
    DSI_OBJECT_DOOR_HORDE,
    DSI_OBJECT_MAX
};

enum BattlegroundDSICreatures
{
    DSI_SPIRIT_ALLIANCE             = 0,
    DSI_SPIRIT_HORDE                = 1,
    DSI_CREATURE_MAX                = 2
};

enum BattlegroundDSIFlagState : uint8
{
    DSI_FLAG_AT_CENTRE,
    DSI_FLAG_CARRIED,
    DSI_FLAG_DROPPED,
    DSI_FLAG_WAITING                                        // captured, not back yet
};

struct BattlegroundDSIScore final : public BattlegroundScore
{
    friend class BattlegroundDSI;

    protected:
        BattlegroundDSIScore(ObjectGuid playerGuid) : BattlegroundScore(playerGuid) { }

        void UpdateScore(uint32 type, uint32 value) override
        {
            switch (type)
            {
                case SCORE_FLAG_CAPTURES:
                    FlagCaptures += value;
                    break;
                case SCORE_BASES_ASSAULTED:
                    BasesAssaulted += value;
                    break;
                case SCORE_BASES_DEFENDED:
                    BasesDefended += value;
                    break;
                default:
                    BattlegroundScore::UpdateScore(type, value);
                    break;
            }
        }

        void BuildObjectivesBlock(WorldPacket& data) override;

        uint32 GetAttr1() const override { return FlagCaptures; }
        uint32 GetAttr2() const override { return BasesAssaulted; }
        uint32 GetAttr3() const override { return BasesDefended; }

        uint32 FlagCaptures = 0;
        uint32 BasesAssaulted = 0;
        uint32 BasesDefended = 0;
};

class BattlegroundDSI : public Battleground
{
    public:
        BattlegroundDSI();
        ~BattlegroundDSI() { }

        void AddPlayer(Player* player) override;
        void RemovePlayer(Player* player, ObjectGuid guid, uint32 team) override;
        void StartingEventCloseDoors() override;
        void StartingEventOpenDoors() override;
        bool SetupBattleground() override;
        void Reset() override;
        void EndBattleground(uint32 winner) override;
        WorldSafeLocsEntry const* GetClosestGraveyard(Player* player) override;
        void FillInitialWorldStates(WorldPackets::WorldState::InitWorldStates& packet) override;

        void EventPlayerClickedOnFlag(Player* player, GameObject* target) override;
        void EventPlayerDroppedFlag(Player* player) override;
        void HandleKillPlayer(Player* player, Player* killer) override;

        ObjectGuid GetFlagPickerGUID(int32 /*team*/ = -1) const override { return _carrier; }
        void SetDroppedFlagGUID(ObjectGuid guid, int32 /*team*/ = -1) override { _droppedFlag = guid; }
        bool IsAllNodesControlledByTeam(uint32 team) const override;
        uint32 GetPrematureWinner() override;

        // Objectives for players without a client, see Battleground.h
        ObjectGuid GetFlagPickupGUID(ObjectGuid playerGuid) const override;
        bool GetFlagCapturePosition(ObjectGuid carrierGuid, Position& position) const override;
        uint32 GetDynamicNodeCount() const override { return DSI_NODES_COUNT; }
        bool GetDynamicNodeInfo(ObjectGuid playerGuid, uint32 nodeId, BattlegroundNodeObjective& node) const override;

    private:
        struct Node
        {
            uint8 State = DSI_STATE_NEUTRAL;
            uint8 Before = DSI_STATE_NEUTRAL;               // what a defender gets back
            uint32 CaptureTimer = 0;
            uint32 BannerTimer = 0;                         // a new banner stands up two seconds after the old one is gone
        };

        void PostUpdateImpl(uint32 diff) override;
        void UpdateNodes(uint32 diff);
        void UpdateFlag(uint32 diff);
        void UpdatePoints(uint32 diff);
        void UpdateSharks(uint32 diff);

        void ClickBanner(Player* player, uint8 node);
        void TakeFlag(Player* player);
        void CaptureFlag(Player* player);
        void ReturnFlag(bool announce);
        void RemoveDroppedFlag();

        void SetNodeState(uint8 node, uint8 state);
        void ShowBanner(uint8 node, bool show);
        uint8 CountNodes(TeamId team) const;
        void SendNodeText(uint8 node, uint8 text, TeamId team, Player const* player = nullptr);
        void AddPoints(TeamId team, uint32 points);
        uint32 GetFlagSpell() const;
        void EndSharkAttack(Player* player) const;

        std::array<Node, DSI_NODES_COUNT> _nodes;
        std::array<uint32, PVP_TEAMS_COUNT> _pointTimers = { };
        std::array<uint32, PVP_TEAMS_COUNT> _honorPoints = { };    // points since the last honor for them
        ObjectGuid _carrier;
        ObjectGuid _droppedFlag;
        uint8 _flagState = DSI_FLAG_AT_CENTRE;
        uint32 _flagTimer = 0;
        uint32 _sinceLook = 0;
        uint32 _sinceSharkLook = 0;
        std::map<ObjectGuid, uint32> _swimmers;             // who is in deep water, and for how long
        bool _nearVictoryTold = false;
};

#endif // __BATTLEGROUNDDSI_H
