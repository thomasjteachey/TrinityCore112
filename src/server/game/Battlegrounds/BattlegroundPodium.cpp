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

#include "BattlegroundPodium.h"
#include "Battleground.h"
#include "BattlegroundScore.h"
#include "Config.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "WorldPacket.h"
#include "Zones/BattlegroundTRT.h"
#include <algorithm>
#include <tuple>

std::vector<VictoryPodium::Place> VictoryPodium::Choose(std::vector<Candidate> candidates, PodiumReason objective)
{
    std::vector<Place> places;

    // Takes the best of those left by `better`, if `fits` lets them.
    auto take = [&](auto better, auto fits, auto placeOf)
    {
        auto const best = std::min_element(candidates.begin(), candidates.end(), better);
        if (best == candidates.end() || !fits(*best))
            return false;

        places.push_back(placeOf(*best));
        candidates.erase(best);
        return true;
    };

    auto const betterKiller = [](Candidate const& a, Candidate const& b)
    {
        return std::tie(a.KillingBlows, a.Damage, a.Guid) > std::tie(b.KillingBlows, b.Damage, b.Guid);
    };

    auto const takeKiller = [&]()
    {
        return take(betterKiller,
            [](Candidate const& c) { return c.KillingBlows || c.Damage; },
            [](Candidate const& c)
            {
                return c.KillingBlows ? Place{ c.Guid, PodiumReason::KillingBlows, c.KillingBlows }
                                      : Place{ c.Guid, PodiumReason::Damage, c.Damage };
            });
    };

    takeKiller();

    // A healer healed more than they hurt: the leeching and self-healing of the others does not make them one.
    if (!take(
        [](Candidate const& a, Candidate const& b)
        {
            return std::make_tuple(a.Healing > a.Damage, a.Healing, a.Guid) > std::make_tuple(b.Healing > b.Damage, b.Healing, b.Guid);
        },
        [](Candidate const& c) { return c.Healing > c.Damage; },
        [](Candidate const& c) { return Place{ c.Guid, PodiumReason::Healing, c.Healing }; }))
        takeKiller();

    if (!take(
        [](Candidate const& a, Candidate const& b)
        {
            return std::tie(a.Objectives, a.KillingBlows, a.Guid) > std::tie(b.Objectives, b.KillingBlows, b.Guid);
        },
        [](Candidate const& c) { return c.Objectives != 0; },
        [objective](Candidate const& c) { return Place{ c.Guid, objective, c.Objectives }; }))
        takeKiller();

    return places;
}

namespace
{
using VictoryPodium::PodiumReason;

// The modes that keep the scoreboard to themselves have no podium: their winners are not a side of the scoreboard, or the
// score is not kept by player.
bool HasPodium(Battleground* bg)
{
    // Buffle Shuffle deals the teams again every round, an All-Star player ends as somebody else, and a replay is
    // watched after the fact.
    if (bg->IsSoloShuffle() || bg->IsAllStar() || bg->IsReplay())
        return false;

    switch (bg->GetTypeID(true))
    {
        case BATTLEGROUND_VHR:      // Violet Hold: a party against waves
        case BATTLEGROUND_BLT:      // Balin's Tomb: a party against a dungeon
        case BATTLEGROUND_SRF:      // Summoner's Rift: its own scoreboard
            return false;
        case BATTLEGROUND_TRT:      // the War for Tanaris; its plain deathmatch has one
            if (BattlegroundTRT* tanaris = dynamic_cast<BattlegroundTRT*>(bg))
                return !tanaris->War().IsActive();
            return true;
        default:
            return true;
    }
}

// What the score rows' own columns count here. The battlegrounds that are not listed keep none.
bool ObjectiveOf(uint32 type, PodiumReason& reason)
{
    switch (type)
    {
        case BATTLEGROUND_WS:
        case BATTLEGROUND_TP:
        case BATTLEGROUND_EY:
            reason = PodiumReason::Flags;
            return true;
        case BATTLEGROUND_AB:
        case BATTLEGROUND_IC:
        case BATTLEGROUND_BFG:
            reason = PodiumReason::Bases;
            return true;
        case BATTLEGROUND_DSI:
            reason = PodiumReason::FlagsAndBases;
            return true;
        case BATTLEGROUND_AV:
            reason = PodiumReason::Alterac;
            return true;
        case BATTLEGROUND_SA:
            reason = PodiumReason::Siege;
            return true;
        default:
            return false;
    }
}

// The look the player wears, transmogrification and hidden helm included: what they see on themselves.
void AppendLook(ByteBuffer& data, Player const* player)
{
    auto const itemAt = [player](uint8 slot) -> ItemTemplate const*
    {
        uint32 const entry = player->GetVisibleItemEntryFor(player, slot);
        return entry ? sObjectMgr->GetItemTemplate(entry) : nullptr;
    };

    data << uint32(player->GetNativeDisplayId());
    data << uint8(player->GetRace());
    data << uint8(player->GetNativeGender());
    data << uint8(player->GetClass());
    data << uint8(player->GetSkinId());
    data << uint8(player->GetFaceId());
    data << uint8(player->GetHairStyleId());
    data << uint8(player->GetHairColorId());
    data << uint8(player->GetFacialStyle());
    data << uint32(player->GetGuildId());

    static constexpr std::array<uint8, 11> worn =
    {
        EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_BODY, EQUIPMENT_SLOT_CHEST, EQUIPMENT_SLOT_WAIST,
        EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET, EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_BACK,
        EQUIPMENT_SLOT_TABARD
    };

    for (uint8 slot : worn)
    {
        bool const hidden = (slot == EQUIPMENT_SLOT_HEAD && player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_HIDE_HELM))
            || (slot == EQUIPMENT_SLOT_BACK && player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_HIDE_CLOAK));
        ItemTemplate const* item = hidden ? nullptr : itemAt(slot);
        data << uint32(item ? item->DisplayInfoID : 0);
    }

    data << uint8(player->GetAppearanceByte());

    for (uint8 slot : { EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND, EQUIPMENT_SLOT_RANGED })
    {
        ItemTemplate const* item = itemAt(slot);
        data << uint32(item ? item->DisplayInfoID : 0);
        data << uint8(item ? item->InventoryType : 0);
        data << uint32(item ? player->GetUInt32Value(PLAYER_VISIBLE_ITEM_1_ENCHANTMENT + slot * 2) : 0);
    }
}
}

// Once, as the match ends and everybody is still in it: the podium stands for as long as the scoreboard does, whoever
// leaves in the meantime.
void Battleground::BuildVictoryPodium(uint32 winner)
{
    m_VictoryPodium.clear();

    if (!winner || !sConfigMgr->GetBoolDefault("Centurion.VictoryPodium.Enable", false) || !HasPodium(this))
        return;

    PodiumReason objective = PodiumReason::KillingBlows;
    bool const hasObjective = ObjectiveOf(GetTypeID(true), objective);

    std::vector<VictoryPodium::Candidate> candidates;
    for (auto const& [guid, participant] : m_Players)
    {
        if (!IsWinningParticipant(guid, participant.Team, winner))
            continue;

        BattlegroundScoreMap::const_iterator const itr = PlayerScores.find(guid.GetCounter());
        if (itr == PlayerScores.end() || !_GetPlayer(guid, participant.OfflineRemoveTime != 0, "BuildVictoryPodium"))
            continue;

        BattlegroundScore const* score = itr->second;
        VictoryPodium::Candidate& candidate = candidates.emplace_back();
        candidate.Guid = guid;
        candidate.KillingBlows = score->GetKillingBlows();
        candidate.Damage = score->GetDamageDone();
        candidate.Healing = score->GetHealingDone();
        if (hasObjective)
            candidate.Objectives = score->GetAttr1() + score->GetAttr2() + score->GetAttr3() + score->GetAttr4() + score->GetAttr5();
    }

    std::vector<VictoryPodium::Place> const places = VictoryPodium::Choose(std::move(candidates), objective);
    if (places.empty())
        return;

    m_VictoryPodium << uint32(VictoryPodium::Magic);
    m_VictoryPodium << uint8(VictoryPodium::Version);
    m_VictoryPodium << uint8(places.size());
    for (VictoryPodium::Place const& place : places)
    {
        m_VictoryPodium << uint64(place.Guid.GetRawValue());
        m_VictoryPodium << uint8(place.Reason);
        m_VictoryPodium << uint32(place.Value);
        AppendLook(m_VictoryPodium, _GetPlayer(place.Guid, false, "BuildVictoryPodium"));
    }
}
