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
    auto const best = [&players](uint32 Candidate::* stat, bool winnersOnly)
    {
        uint32 most = 0;
        for (Candidate const& player : players)
            if (player.Winner || !winnersOnly)
                most = std::max(most, player.*stat);
        return most;
    };

    struct Ranked
    {
        Candidate const* Player;
        float Score;
    };

    std::vector<Ranked> ranking;
    float const unit = std::max(1.f, best(&Candidate::Takedowns, false) / 12.f);

    // As much of the match's best as they did. A little of something nobody did much of is not all of it: where nobody
    // healed but for themselves, the most of that is not a healer's match, nor is a single flag.
    float const mostDamage = float(std::max(best(&Candidate::Damage, false), 1u));
    float const mostHealing = std::max(float(best(&Candidate::Healing, false)), mostDamage / 2.f);
    float const mostObjectives = float(std::max(best(&Candidate::ObjectiveWorth, false), 4u));
    for (Candidate const& player : players)
    {
        if (!player.Winner || !(player.Takedowns || player.Damage || player.Healing || player.Objectives || player.HardControl || player.ClutchHeals || player.Interrupts))
            continue;

        float const deeds = float(player.Takedowns) + 0.5f * player.KillingBlows - float(player.Deaths) + float(player.ClutchHeals)
            + 0.4f * player.Interrupts + player.HardControl / 15.f;
        float const shares = 2.f * player.Damage / mostDamage + 2.f * player.Healing / mostHealing + 4.f * player.ObjectiveWorth / mostObjectives;
        ranking.push_back({ &player, deeds + unit * shares });
    }

    // From here on a healer healed more than they hurt: the leeching and self-healing of the others makes nobody the best
    // healer.
    for (Candidate& player : players)
        if (player.Healing <= player.Damage)
            player.Healing = 0;

    // What a best of the side, and of the match, counts for, from how much on in a match with a dozen takedowns.
    struct Feat
    {
        uint32 Candidate::* Stat;
        float Least;
    };

    static constexpr std::array<Feat, 6> feats =
    {{
        { &Candidate::Damage, 0.f }, { &Candidate::Healing, 0.f }, { &Candidate::ObjectiveWorth, 0.f }, { &Candidate::HardControl, 15.f },
        { &Candidate::ClutchHeals, 2.f }, { &Candidate::Interrupts, 3.f }
    }};

    for (Ranked& ranked : ranking)
        for (Feat const& feat : feats)
            if (uint32 const number = ranked.Player->*feat.Stat; number && number >= feat.Least * unit)
                ranked.Score += unit * (float(number == best(feat.Stat, true)) + float(number == best(feat.Stat, false)));

    std::sort(ranking.begin(), ranking.end(), [](Ranked const& a, Ranked const& b)
    {
        auto const key = [](Ranked const& r)
        {
            return std::make_tuple(r.Score, r.Player->ObjectiveWorth, uint64(r.Player->Damage) + r.Player->Healing, r.Player->Guid);
        };
        return key(a) > key(b);
    });

    // What there is to be the best at, the first of equals. Below some amount it is only shown when there is nothing else:
    // two seconds of stun are not what won the match, however few the others had.
    struct Award
    {
        PodiumTitle Title;
        uint32 Candidate::* Stat;
        uint32 Least;
        PodiumReason Reason;
        uint32 Candidate::* Number;     // what is shown of it
    };

    PodiumTitle const objectiveTitle = objective == PodiumReason::Flags ? PodiumTitle::FlagRunner
        : objective == PodiumReason::Alterac || objective == PodiumReason::Siege ? PodiumTitle::SiegeMaster : PodiumTitle::PointGuard;
    std::array<Award, 10> const awards =
    {{
        { PodiumTitle::MainHealer, &Candidate::Healing, 1, PodiumReason::Healing, &Candidate::Healing },
        { PodiumTitle::Painbringer, &Candidate::Damage, 1, PodiumReason::Damage, &Candidate::Damage },
        { objectiveTitle, &Candidate::ObjectiveWorth, 2, objective, &Candidate::Objectives },
        { PodiumTitle::Dominator, &Candidate::KillStreak, 3, PodiumReason::KillStreak, &Candidate::KillStreak },
        { PodiumTitle::ClutchHealer, &Candidate::ClutchHeals, 2, PodiumReason::ClutchHeals, &Candidate::ClutchHeals },
        { PodiumTitle::Finisher, &Candidate::KillingBlows, 2, PodiumReason::KillingBlows, &Candidate::KillingBlows },
        { PodiumTitle::Stunner, &Candidate::HardControl, 20, PodiumReason::HardControl, &Candidate::HardControl },
        { PodiumTitle::Silencer, &Candidate::Interrupts, 3, PodiumReason::Interrupts, &Candidate::Interrupts },
        { PodiumTitle::Avenger, &Candidate::Avenged, 2, PodiumReason::Avenged, &Candidate::Avenged },
        { PodiumTitle::TeamPlayer, &Candidate::Takedowns, 2, kills, kills == PodiumReason::HonorableKills ? &Candidate::Takedowns : &Candidate::KillingBlows }
    }};

    std::vector<Place> places;
    auto const isFree = [&places](PodiumTitle title)
    {
        return std::none_of(places.begin(), places.end(), [title](Place const& place) { return place.Title == title; });
    };

    auto const placeOf = [&](Candidate const& player) -> Place
    {
        // The one best of the match, the one best of the side, and only then one of several.
        struct Among
        {
            bool Winners, Alone;
        };
        for (Among const& among : { Among{ false, true }, Among{ true, true }, Among{ true, false } })
        {
            for (Award const& award : awards)
            {
                uint32 const value = player.*award.Stat;
                if (value < award.Least || value != best(award.Stat, among.Winners) || !isFree(award.Title))
                    continue;
                if (among.Alone && std::count_if(players.begin(), players.end(), [&](Candidate const& other) { return (other.Winner || !among.Winners) && other.*award.Stat == value; }) > 1)
                    continue;
                return { player.Guid, award.Reason, player.*award.Number, award.Title };
            }
        }

        if (!player.Deaths && isFree(PodiumTitle::SoleSurvivor))
            return { player.Guid, PodiumReason::Deaths, 0, PodiumTitle::SoleSurvivor };

        Place place = { player.Guid, kills, player.KillingBlows };
        float closest = 0.f;
        for (Award const& award : awards)
        {
            uint32 const value = player.*award.Stat;
            float const share = float(value) / std::max(award.Least, best(award.Stat, true)) * (value < award.Least ? 0.001f : 1.f);
            if (share > closest)
            {
                closest = share;
                place = { player.Guid, award.Reason, player.*award.Number };
            }
        }
        for (PodiumTitle const title : { PodiumTitle::Scrapper, PodiumTitle::Guardian, PodiumTitle::Protector })
            if (place.Title == PodiumTitle::None && isFree(title))
                place.Title = title;
        return place;
    };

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

// Where the podium stands on a map, and the way it faces: dry, level ground to all sides of the pedestals, and nothing
// between them and the camera up to 19 yards in front, by the realm's own collision data and object spawns
// (clientedits/mados/qa/podium_spots.py finds such places). A map that is not here has no ceremony.
Position const* SpotOf(uint32 mapId)
{
    static std::unordered_map<uint32, Position> const spots =
    {
        { 30, { -200.f, -301.f, 6.67f, 4.71f } },               // Alterac Valley: the Field of Strife
        { 489, { 1237.f, 1424.f, 309.78f, 3.93f } },            // Warsong Gulch: midfield
        { 529, { 980.f, 1037.f, -43.83f, 5.5f } },              // Arathi Basin: the blacksmith, its flag behind them
        { 559, { 4067.f, 2898.f, 13.05f, 4.71f } },             // Nagrand Arena
        { 562, { 6240.f, 260.f, 0.89f, 1.57f } },               // Blade's Edge Arena: under the bridge
        { 566, { 2272.7f, 1650.f, 1165.44f, 0.79f } },          // Eye of the Storm
        { 572, { 1302.f, 1642.f, 34.82f, 5.5f } },              // Ruins of Lordaeron
        { 607, { 1609.4f, 46.1f, 7.58f, 2.36f } },              // Strand of the Ancients: the beach
        { 617, { 1292.f, 779.f, 7.11f, 0.79f } },               // Dalaran Sewers: beside the waterfall
        { 618, { 763.7f, -284.5f, 28.28f, 0.79f } },            // Ring of Valor: between the pillars
        { 628, { 834.5f, -846.8f, 5.79f, 0.f } },               // Isle of Conquest
        { 726, { 1787.1f, 231.4f, -14.11f, 4.71f } },           // Twin Peaks
        { 761, { 1142.8f, 1136.9f, 29.92f, 3.93f } },           // Battle for Gilneas
        { 980, { -10714.f, 429.5f, 24.41f, 2.36f } },           // Tol'Viron Arena
        { 982, { 8078.3f, -2750.4f, 1133.7f, 3.93f } },         // Colosseum of Past Echoes
        { 983, { 534.9f, -888.1f, 26.18f, 3.14f } },            // Imperial Arena of Thakraj
        { 984, { 2852.9f, 2253.4f, 3260.36f, 3.14f } },         // Maldraxxus Colosseum
        { 985, { -2062.6f, 6695.f, 12.63f, 4.71f } },           // Nagrand Arena (remake)
        { 986, { 2787.1f, 6004.2f, 4.63f, 3.93f } },            // Blade's Edge Arena (remake)
        { 998, { 1782.5f, 1335.f, 5.56f, 0.f } },               // Temple of Kotmogu: the middle
        { 1007, { 516.5f, 796.9f, 0.f, 4.71f } },               // Guardian's Hall
        { 1008, { 517.9f, 802.f, 0.92f, 0.f } },                // Spark of Creator
        { 1134, { 567.9f, 621.4f, 380.7f, 1.57f } },            // Tiger's Peak
        { 1189, { 974.5f, 1402.2f, 27.14f, 0.f } },             // Scarlet Chapel
        { 1230, { 1380.1f, -770.7f, -92.72f, 4.71f } },         // Blackrock Throne
        { 1401, { -1232.f, 1006.f, 119.73f, 1.57f } },          // Baradin Hold, Four Corners too
        { 1402, { -9272.3f, -1522.1f, 68.12f, 2.36f } },        // Obelisk of the Stars
        { 1403, { 4499.f, -1428.f, 390.18f, 1.57f } },          // The Twisting Nether
        { 1504, { 1412.4f, 1247.2f, 34.11f, 3.14f } },          // Black Rook Hold Arena
        { 1532, { -11080.7f, -1875.2f, 220.67f, 3.93f } },      // The Gamesman's Hall: between the chess pieces
        { 1552, { 3574.7f, 5524.9f, 324.41f, 4.71f } },         // Ashamane's Fall
        { 1572, { -7542.f, -1174.f, 476.8f, 5.5f } },           // Nefarian's Arena
        { 1615, { 3250.2f, 516.f, 58.6f, 1.57f } },             // Obsidian Colosseum
        { 1616, { 754.4f, 1300.9f, 266.17f, 0.79f } },          // The Eye of Eternity: between the pillars
        { 1683, { 8140.4f, -876.3f, 955.66f, 4.71f } },         // The Inventor's Library
        { 1684, { 5783.3f, -2978.5f, 273.54f, 0.79f } },        // Amphitheater of Anguish
        { 2997, { -271.f, 1936.f, 0.5f, 4.71f } },              // Darkspear Islands: clear of the flag in the middle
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
        // the spot's own height where the server has no ground there, or only what lies far below it
        bool const level = std::fabs(ground - _spot.GetPositionZ()) < 1.5f;
        return { x, y, (level ? ground : _spot.GetPositionZ()) + up, Position::NormalizeOrientation(facing + turn) };
    }

    // As they look to themselves, transmogrification and hidden helm included, but on their own two feet and in good
    // health: no mount, no other shape, nothing that hangs on them.
    ObjectGuid AddPlayer(Player const* player, Position const& place)
    {
        ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(0xE0000000 | (_serial & 0xFFFFF) << 8 | ++_objects);

        ByteBuffer name;
        name << guid.WriteAsPacked() << uint8(0) << Battleground::GetPlayerDisplayName(player) << uint8(0);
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
        // A form has the gender of its model, mostly none at all, and there is no armor made for that: the client showed
        // a bare chest and a cube for the helm.
        uint32 constexpr genderShift = UNIT_BYTES_0_OFFSET_GENDER * 8;
        fields[UNIT_FIELD_BYTES_0] = (fields[UNIT_FIELD_BYTES_0] & ~(0xFFu << genderShift)) | uint32(player->GetNativeGender()) << genderShift;
        fields[UNIT_FIELD_HEALTH] = fields[UNIT_FIELD_MAXHEALTH];
        fields[UNIT_FIELD_FLAGS] = UNIT_FLAG_PLAYER_CONTROLLED | UNIT_FLAG_UNINTERACTIBLE;
        fields[UNIT_FIELD_DISPLAYID] = player->GetNativeDisplayId();
        fields[UNIT_FIELD_BYTES_2] = player->GetClass() == CLASS_HUNTER ? SHEATH_STATE_RANGED : SHEATH_STATE_MELEE;
        fields[PLAYER_FLAGS] &= PLAYER_FLAGS_HIDE_HELM | PLAYER_FLAGS_HIDE_CLOAK;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            fields[PLAYER_VISIBLE_ITEM_1_ENTRYID + slot * 2] = player->GetVisibleItemEntryFor(player, slot);

        // The client lets whoever it creates in the air fall at once, and what they are to stand on is still being loaded then.
        MovementInfo standing;
        standing.SetMovementFlags(MOVEMENTFLAG_ROOT | MOVEMENTFLAG_DISABLE_GRAVITY);

        ByteBuffer movement;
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

// Every update of a running match: whose crowd control holds an enemy now. Two players holding the same enemy both get the
// time, and one player holding two enemies gets it twice.
void Battleground::TrackHardControl(uint32 diff)
{
    if (!IsEnabled() || !HasPlayerScores(this))
        return;

    std::vector<ObjectGuid> holders;
    for (auto const& [guid, _] : m_Players)
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || !player->IsAlive())
            continue;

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
        player.Deaths = score->GetDeaths();
        player.HardControl = InSeconds(score->HardControlTime);
        player.ClutchHeals = score->ClutchHeals;
        player.Interrupts = score->Interrupts;
        player.KillStreak = score->BestKillStreak;
        player.Avenged = score->Avenged;
        if (hasObjective)
        {
            player.Objectives = score->GetAttr1() + score->GetAttr2() + score->GetAttr3() + score->GetAttr4() + score->GetAttr5();
            // The first column is flags captured where there are flags; the Strand's second one is its gates.
            player.ObjectiveWorth = player.Objectives + (objective == PodiumReason::Flags || objective == PodiumReason::FlagsAndBases ? score->GetAttr1()
                : objective == PodiumReason::Siege ? score->GetAttr2() : 0);
        }
    }

    // An arena's scoreboard has no honorable kills.
    std::vector<VictoryPodium::Place> const places = VictoryPodium::Choose(std::move(players),
        isArena() ? PodiumReason::KillingBlows : PodiumReason::HonorableKills, objective);
    if (places.empty())
        return;

    // The best in the middle, the second to the left of them and the third to the right, as the camera sees it. The
    // pedestals are one and the same model, sunk into the ground for the lower steps.
    static constexpr uint32 PedestalEntry = 187702, PedestalDisplay = 7695;         // Shattrath Battlemaster Pedestal
    static constexpr float PedestalScale = 1.6f, PedestalTop = 0.713f * PedestalScale;  // what is stood on; the rim is higher
    // It looks like water, and soles or the hem of a robe just touching it looked as if they hung in the air above it.
    static constexpr float FeetInside = 0.1f;
    struct Step
    {
        float Right, Front, Top, Turn;
    };
    static constexpr std::array<Step, VictoryPodium::Places> steps =
    {{
        { 0.f, 0.f, 1.46f, 0.f }, { -3.2f, 0.f, 1.01f, 0.15f }, { 3.2f, 0.f, 0.61f, -0.15f }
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
        if (!player)
        {
            m_VictoryPodium.clear();
            return;
        }

        m_VictoryPodium << uint64(scene.AddPlayer(player, scene.At(steps[i].Right, steps[i].Front, steps[i].Top - FeetInside, steps[i].Turn)).GetRawValue());
        m_VictoryPodium << GetPlayerDisplayName(player);
        m_VictoryPodium << uint8(player->GetClass());
        m_VictoryPodium << uint8(place.Reason);
        m_VictoryPodium << uint32(place.Value);
    }
    scene.AppendTo(m_VictoryPodium);
    for (VictoryPodium::Place const& place : places)
        m_VictoryPodium << uint8(place.Title);
}
