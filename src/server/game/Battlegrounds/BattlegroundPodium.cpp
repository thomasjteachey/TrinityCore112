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
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "WorldPacket.h"
#include "Zones/BattlegroundTRT.h"
#include <algorithm>
#include <tuple>

std::vector<VictoryPodium::Place> VictoryPodium::Choose(std::vector<Candidate> players, PodiumReason kills, PodiumReason objective)
{
    // A healer healed more than they hurt: the leeching and self-healing of the others is not healing done for the side.
    for (Candidate& player : players)
        if (player.Healing <= player.Damage)
            player.Healing = 0;

    // What a best of the side, and of the match, counts for.
    static constexpr std::array<uint32 Candidate::*, 4> feats =
    {
        &Candidate::Damage, &Candidate::Healing, &Candidate::Objectives, &Candidate::HardControl
    };

    auto const best = [&players](uint32 Candidate::* stat, bool winnersOnly)
    {
        uint32 most = 0;
        for (Candidate const& player : players)
            if (player.Winner || !winnersOnly)
                most = std::max(most, player.*stat);
        return most;
    };

    float const unit = std::max(1.f, best(&Candidate::Takedowns, false) / 12.f);

    auto const scoreOf = [&](Candidate const& player)
    {
        float extra = -0.5f * player.DeadPercent;
        for (uint32 Candidate::* stat : feats)
            if (player.*stat)
                extra += float(player.*stat == best(stat, true)) + float(player.*stat == best(stat, false));
        return player.Takedowns + unit * extra;
    };

    // The number that says it best, the first of equals. A side's best is only worth showing from some amount on: two seconds of stun are not
    // what won the match, however few the others had.
    struct Shown
    {
        uint32 Candidate::* Stat;
        PodiumReason Reason;
        uint32 Least;
    };

    std::array<Shown, 5> const shown =
    {{
        { &Candidate::Healing, PodiumReason::Healing, 1 },
        { &Candidate::Damage, PodiumReason::Damage, 1 },
        { &Candidate::Objectives, objective, 2 },
        { &Candidate::HardControl, PodiumReason::HardControl, 20 },
        { kills == PodiumReason::HonorableKills ? &Candidate::Takedowns : &Candidate::KillingBlows, kills, 1 }
    }};

    auto const placeOf = [&](Candidate const& player)
    {
        Place place;
        float closest = 0.f;
        for (Shown const& number : shown)
        {
            float const share = float(player.*number.Stat) / std::max(number.Least, best(number.Stat, true));
            if (share > closest)
            {
                closest = share;
                place = { player.Guid, number.Reason, player.*number.Stat };
            }
        }
        return place;
    };

    struct Ranked
    {
        Candidate const* Player;
        float Score;
    };

    std::vector<Ranked> ranking;
    for (Candidate const& player : players)
        if (player.Winner && (player.Takedowns || player.Damage || player.Healing || player.Objectives || player.HardControl))
            ranking.push_back({ &player, scoreOf(player) });

    std::sort(ranking.begin(), ranking.end(), [](Ranked const& a, Ranked const& b)
    {
        auto const key = [](Ranked const& r)
        {
            return std::make_tuple(r.Score, r.Player->Objectives, uint64(r.Player->Damage) + r.Player->Healing, r.Player->Guid);
        };
        return key(a) > key(b);
    });

    std::vector<Place> places;
    for (Ranked const& ranked : ranking)
        if (places.size() < Places)
            places.push_back(placeOf(*ranked.Player));
    return places;
}

namespace
{
using VictoryPodium::PodiumReason;

bool IsEnabled()
{
    return sConfigMgr->GetBoolDefault("Centurion.VictoryPodium.Enable", false, true);
}

// The modes with a scoreboard of their own, or none by player, are left alone. So is a replay, watched after the fact.
bool HasPlayerScores(Battleground* bg)
{
    if (bg->IsReplay())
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

// Buffle Shuffle deals the teams again every round, and an All-Star player ends as somebody else: their winners are not
// a side of the scoreboard.
bool HasPodium(Battleground* bg)
{
    return HasPlayerScores(bg) && !bg->IsSoloShuffle() && !bg->IsAllStar();
}

// The auras that take a character out of its player's hands. Roots, snares, silences and disarms leave them something to
// do and do not count.
constexpr std::array<AuraType, 6> HardControlAuras =
{
    SPELL_AURA_MOD_STUN, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_CHARM, SPELL_AURA_MOD_POSSESS,
    SPELL_AURA_AOE_CHARM
};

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

uint32 Seconds(uint32 milliseconds)
{
    return (milliseconds + IN_MILLISECONDS / 2) / IN_MILLISECONDS;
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

// Every update of a running match: whose crowd control holds an enemy now, and who is dead. Two players holding the same
// enemy both get the time, and one player holding two enemies gets it twice.
void Battleground::TrackHardControl(uint32 diff)
{
    if (!IsEnabled() || !HasPlayerScores(this))
        return;

    m_TrackedTime += diff;

    std::vector<ObjectGuid> holders;
    for (auto const& [guid, _] : m_Players)
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player)
            continue;

        if (!player->IsAlive())
        {
            if (auto const itr = PlayerScores.find(guid.GetCounter()); itr != PlayerScores.end())
                itr->second->DeadTime += diff;
            continue;
        }

        holders.clear();
        for (AuraType type : HardControlAuras)
        {
            for (AuraEffect const* effect : player->GetAuraEffectsByType(type))
            {
                Unit* caster = effect->GetCaster();
                Player* holder = caster ? caster->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
                if (!holder || holder == player || !GetPlayerTeam(holder->GetGUID()) || AreTeammates(holder->GetGUID(), guid))
                    continue;

                if (std::find(holders.begin(), holders.end(), holder->GetGUID()) == holders.end())
                    holders.push_back(holder->GetGUID());
            }
        }

        for (ObjectGuid holder : holders)
            if (auto const itr = PlayerScores.find(holder.GetCounter()); itr != PlayerScores.end())
                itr->second->HardControlTime += diff;
    }
}

void Battleground::AppendHardControl(WorldPacket& data, std::vector<BattlegroundScore*> const& rows)
{
    if (!IsEnabled() || !HasPlayerScores(this))
        return;

    data << uint32(VictoryPodium::HardControlMagic);
    data << uint8(VictoryPodium::Version);
    data << uint32(rows.size());
    for (BattlegroundScore const* score : rows)
        data << uint32(Seconds(score->HardControlTime));
}

// Once, as the match ends and everybody is still in it: the podium stands for as long as the scoreboard does, whoever
// leaves in the meantime.
void Battleground::BuildVictoryPodium(uint32 winner)
{
    m_VictoryPodium.clear();

    if (!winner || !IsEnabled() || !HasPodium(this))
        return;

    PodiumReason objective = PodiumReason::Bases;
    bool const hasObjective = ObjectiveOf(GetTypeID(true), objective);

    std::vector<VictoryPodium::Candidate> players;
    for (auto const& [guid, participant] : m_Players)
    {
        BattlegroundScoreMap::const_iterator const itr = PlayerScores.find(guid.GetCounter());
        if (itr == PlayerScores.end() || !_GetPlayer(guid, participant.OfflineRemoveTime != 0, "BuildVictoryPodium"))
            continue;

        BattlegroundScore const* score = itr->second;
        VictoryPodium::Candidate& player = players.emplace_back();
        player.Guid = guid;
        player.Winner = IsWinningParticipant(guid, participant.Team, winner);
        player.KillingBlows = score->GetKillingBlows();
        player.Takedowns = std::max(score->GetHonorableKills(), score->GetKillingBlows());
        player.Damage = score->GetDamageDone();
        player.Healing = score->GetHealingDone();
        player.HardControl = Seconds(score->HardControlTime);
        if (hasObjective)
            player.Objectives = score->GetAttr1() + score->GetAttr2() + score->GetAttr3() + score->GetAttr4() + score->GetAttr5();
        if (m_TrackedTime)
            player.DeadPercent = 100.f * score->DeadTime / m_TrackedTime;
    }

    // An arena's scoreboard has no honorable kills.
    std::vector<VictoryPodium::Place> const places = VictoryPodium::Choose(std::move(players),
        isArena() ? PodiumReason::KillingBlows : PodiumReason::HonorableKills, objective);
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
