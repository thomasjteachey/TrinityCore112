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
#include "GameObjectData.h"
#include "Map.h"
#include "MovementInfo.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "Surnames.h"
#include "UpdateData.h"
#include "UpdateFieldFlags.h"
#include "UpdateMask.h"
#include "WorldPacket.h"
#include "Zones/BattlegroundTRT.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>
#include <unordered_map>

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

uint32 InSeconds(uint32 milliseconds)
{
    return (milliseconds + IN_MILLISECONDS / 2) / IN_MILLISECONDS;
}

// Where the podium stands on a map, and the way it faces: level ground, nothing between it and the camera 13 yards in
// front of it (clientedits/mados/qa/podium_spots.py finds such places). A map that is not here has no ceremony.
Position const* SpotOf(uint32 mapId)
{
    static std::unordered_map<uint32, Position> const spots =
    {
        { 529, { 984.f, 1037.f, -44.06f, 5.50f } },     // Arathi Basin: the blacksmith, its flag behind them
    };

    auto const itr = spots.find(mapId);
    return itr != spots.end() ? &itr->second : nullptr;
}

// What the client builds the scene from: packets it knows how to handle, about objects that are nowhere in the world.
class PodiumScene
{
public:
    PodiumScene(Battleground* bg, Position const& spot) : _map(bg->GetBgMap()), _spot(spot), _serial(bg->GetInstanceID()) { }

    // Somewhere beside the middle as the camera sees it, and in front of it. On the ground, or so much above it.
    Position At(float right, float front, float up, float turn = 0.f) const
    {
        float const facing = _spot.GetOrientation();
        float const x = _spot.GetPositionX() + front * std::cos(facing) - right * std::sin(facing);
        float const y = _spot.GetPositionY() + front * std::sin(facing) + right * std::cos(facing);
        float const ground = _map->GetHeight(PHASEMASK_NORMAL, x, y, _spot.GetPositionZ() + 2.f);
        return { x, y, (ground > INVALID_HEIGHT ? ground : _spot.GetPositionZ()) + up, Position::NormalizeOrientation(facing + turn) };
    }

    // As they look to themselves, transmogrification and hidden helm included, but on their own two feet and in good
    // health: no mount, no other shape, nothing that hangs on them.
    ObjectGuid AddPlayer(Player const* player, Position const& place)
    {
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(0xE0000000 | (_serial & 0xFFFFF) << 8 | ++_objects);

        ByteBuffer name;
        name << guid.WriteAsPacked() << uint8(0) << Surnames::Decorated(player->GetGUID(), player->GetName()) << uint8(0);
        name << uint8(player->GetRace()) << uint8(player->GetNativeGender()) << uint8(player->GetClass()) << uint8(0);
        Add(SMSG_NAME_QUERY_RESPONSE, name);

        std::vector<uint32> fields(PLAYER_END);
        for (uint16 index = 0; index < PLAYER_END; ++index)
            if (UnitUpdateFieldFlags[index] & UF_FLAG_PUBLIC)
                fields[index] = player->GetUInt32Value(index);

        std::fill(fields.begin() + UNIT_FIELD_CHARM, fields.begin() + UNIT_CHANNEL_SPELL + 1, 0);
        std::fill(fields.begin() + PLAYER_DUEL_ARBITER, fields.begin() + PLAYER_FLAGS, 0);
        for (EUnitFields index : { UNIT_FIELD_FLAGS_2, UNIT_FIELD_AURASTATE, UNIT_FIELD_MOUNTDISPLAYID, UNIT_FIELD_BYTES_1, UNIT_FIELD_PETNUMBER,
            UNIT_CREATED_BY_SPELL, UNIT_NPC_EMOTESTATE, PLAYER_DUEL_TEAM, PLAYER_FAKE_INEBRIATION })
            fields[index] = 0;

        SetHead(fields, guid, player->GetUInt32Value(OBJECT_FIELD_TYPE), 0, 1.f);
        fields[UNIT_FIELD_HEALTH] = fields[UNIT_FIELD_MAXHEALTH];
        fields[UNIT_FIELD_FLAGS] = UNIT_FLAG_PLAYER_CONTROLLED | UNIT_FLAG_UNINTERACTIBLE;
        fields[UNIT_FIELD_DISPLAYID] = player->GetNativeDisplayId();
        fields[UNIT_FIELD_BYTES_2] = player->GetClass() == CLASS_HUNTER ? SHEATH_STATE_RANGED : SHEATH_STATE_MELEE;
        fields[PLAYER_FLAGS] &= PLAYER_FLAGS_HIDE_HELM | PLAYER_FLAGS_HIDE_CLOAK;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            fields[PLAYER_VISIBLE_ITEM_1_ENTRYID + slot * 2] = player->GetVisibleItemEntryFor(player, slot);

        ByteBuffer movement;
        MovementInfo standing;
        Unit::BuildMovementPacket(place, Position(), standing, &movement);
        for (UnitMoveType type : { MOVE_WALK, MOVE_RUN, MOVE_RUN_BACK, MOVE_SWIM, MOVE_SWIM_BACK, MOVE_FLIGHT, MOVE_FLIGHT_BACK, MOVE_TURN_RATE, MOVE_PITCH_RATE })
            movement << playerBaseMoveSpeed[type];

        AddObject(guid, TYPEID_PLAYER, UPDATEFLAG_LIVING, movement, fields);
        return guid;
    }

    void AddGameObject(uint32 entry, uint32 displayId, float scale, Position const& place)
    {
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::GameObject>(entry, 0xE00000 | ++_objects);

        std::vector<uint32> fields(GAMEOBJECT_END);
        SetHead(fields, guid, TYPEMASK_OBJECT | TYPEMASK_GAMEOBJECT, entry, scale);
        fields[GAMEOBJECT_DISPLAYID] = displayId;
        fields[GAMEOBJECT_FLAGS] = GO_FLAG_NOT_SELECTABLE;
        fields[GAMEOBJECT_BYTES_1] = GO_STATE_READY | GAMEOBJECT_TYPE_GENERIC << 8 | 0xFF000000;

        // A turn about the upright axis, packed as GameObject::UpdatePackedRotation does it.
        float const half = place.GetOrientation() / 2.f;
        int64 const turn = int32(std::sin(half) * (1 << 20)) * (std::cos(half) < 0.f ? -1 : 1) & ((1 << 21) - 1);

        ByteBuffer movement;
        movement << place.GetPositionX() << place.GetPositionY() << place.GetPositionZ() << place.GetOrientation() << turn;
        AddObject(guid, TYPEID_GAMEOBJECT, UPDATEFLAG_STATIONARY_POSITION | UPDATEFLAG_ROTATION, movement, fields);
    }

    // How many packets, then each one's opcode, size and body.
    void AppendTo(ByteBuffer& data) const
    {
        data << uint8(_count);
        data.append(_packets);
    }

private:
    static void SetHead(std::vector<uint32>& fields, ObjectGuid guid, uint32 type, uint32 entry, float scale)
    {
        fields[OBJECT_FIELD_GUID] = uint32(guid.GetRawValue());
        fields[OBJECT_FIELD_GUID + 1] = uint32(guid.GetRawValue() >> 32);
        fields[OBJECT_FIELD_TYPE] = type;
        fields[OBJECT_FIELD_ENTRY] = entry;
        fields[OBJECT_FIELD_SCALE_X] = std::bit_cast<uint32>(scale);
    }

    void AddObject(ObjectGuid guid, TypeID type, uint16 flags, ByteBuffer const& movement, std::vector<uint32> const& fields)
    {
        UpdateMaskPacketBuilder mask(fields.size());
        ByteBuffer values;
        for (std::size_t index = 0; index < fields.size(); ++index)
        {
            if (!fields[index])
                continue;
            mask.SetBit(index);
            values << fields[index];
        }

        ByteBuffer data;
        data << uint32(1) << uint8(UPDATETYPE_CREATE_OBJECT) << guid.WriteAsPacked() << uint8(type) << flags;
        data.append(movement);
        mask.AppendToPacket(&data);
        data.append(values);
        Add(SMSG_UPDATE_OBJECT, data);
    }

    void Add(uint16 opcode, ByteBuffer const& body)
    {
        _packets << opcode << uint32(body.size());
        _packets.append(body);
        ++_count;
    }

    Map const* _map;
    Position _spot;
    uint32 _serial;
    uint32 _objects = 0;
    uint8 _count = 0;
    ByteBuffer _packets;
};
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
        data << InSeconds(score->HardControlTime);
}

// Once, as the match ends and everybody is still in it: the podium stands for as long as the scoreboard does, whoever
// leaves in the meantime.
void Battleground::BuildVictoryPodium(uint32 winner)
{
    m_VictoryPodium.clear();

    Position const* spot = SpotOf(GetMapId());
    if (!winner || !spot || !IsEnabled() || !HasPodium(this))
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
        player.HardControl = InSeconds(score->HardControlTime);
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

    // The best in the middle, the second to the left of them and the third to the right, as the camera sees it. The
    // pedestals are one and the same model, sunk into the ground for the lower steps.
    static constexpr uint32 PedestalEntry = 187702, PedestalDisplay = 7695;         // Shattrath Battlemaster Pedestal
    static constexpr float PedestalScale = 1.6f, PedestalTop = 0.80f * PedestalScale;
    struct Step
    {
        float Right, Front, Top, Turn;
    };
    static constexpr std::array<Step, VictoryPodium::Places> steps =
    {{
        { 0.f, 0.f, 1.6f, 0.f }, { -3.2f, 0.f, 1.15f, 0.15f }, { 3.2f, 0.f, 0.75f, -0.15f }
    }};

    PodiumScene scene(this, *spot);
    for (Step const& step : steps)
        scene.AddGameObject(PedestalEntry, PedestalDisplay, PedestalScale, scene.At(step.Right, step.Front, step.Top - PedestalTop));

    // An arena's teams are not Horde and Alliance.
    if (!isArena())
        for (float side : { -6.f, 6.f })
            scene.AddGameObject(winner == HORDE ? 194278 : 194274, winner == HORDE ? 8621 : 8623, 1.f, scene.At(side, -1.f, 0.f));

    m_VictoryPodium << uint32(VictoryPodium::Magic);
    m_VictoryPodium << uint8(VictoryPodium::PodiumVersion);
    m_VictoryPodium << spot->GetPositionX() << spot->GetPositionY() << scene.At(0.f, 0.f, 0.f).GetPositionZ() << spot->GetOrientation();
    m_VictoryPodium << uint8(places.size());
    for (std::size_t i = 0; i < places.size(); ++i)
    {
        VictoryPodium::Place const& place = places[i];
        Player const* player = _GetPlayer(place.Guid, false, "BuildVictoryPodium");
        m_VictoryPodium << uint64(scene.AddPlayer(player, scene.At(steps[i].Right, steps[i].Front, steps[i].Top, steps[i].Turn)).GetRawValue());
        m_VictoryPodium << Surnames::Decorated(place.Guid, player->GetName());
        m_VictoryPodium << uint8(player->GetClass());
        m_VictoryPodium << uint8(place.Reason);
        m_VictoryPodium << uint32(place.Value);
    }
    scene.AppendTo(m_VictoryPodium);
}
