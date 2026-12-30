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

#include "BattlegroundPlay.h"
#include "Battleground.h"
#include "BattlegroundScore.h"
#include "Config.h"
#include "Creature.h"
#include "DynamicObject.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "MoveSpline.h"
#include "MovementPacketBuilder.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Pet.h"
#include "Player.h"
#include "SpellAuras.h"
#include "UpdateFieldFlags.h"
#include "UpdateFields.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "Zones/BattlegroundTRT.h"
#include <zlib.h>
#include <algorithm>
#include <cstring>
#include <mutex>

std::atomic<int32> PlayOfTheGame::Recorders{ 0 };

namespace
{
    // A clip reaches back at most eight seconds from a play's last, and a save is only known three seconds later.
    constexpr uint32 PagesKept = 13;
    constexpr uint32 PageMs = 1000;
    constexpr uint32 SampleMs = 100;
    // A creature nobody commands is forgotten when it has done nothing for so long.
    constexpr uint32 SilenceMs = 12000;
    constexpr std::size_t CreaturesMost = 64;
    // What the client does around the clip: a title card before it, the last picture held and faded after it.
    constexpr uint32 TitleMs = 1500;
    constexpr uint32 OutroMs = 1500;

    // The packets are read by numbers of their own (BattlegroundPlayClip.h knows nothing of the core).
    static_assert(int(PlayClip::OP_NAME_QUERY_RESPONSE) == int(SMSG_NAME_QUERY_RESPONSE) && int(PlayClip::OP_UPDATE_OBJECT) == int(SMSG_UPDATE_OBJECT)
        && int(PlayClip::OP_DESTROY_OBJECT) == int(SMSG_DESTROY_OBJECT) && int(PlayClip::OP_MONSTER_MOVE) == int(SMSG_MONSTER_MOVE)
        && int(PlayClip::OP_EMOTE) == int(SMSG_EMOTE) && int(PlayClip::OP_SPELL_START) == int(SMSG_SPELL_START) && int(PlayClip::OP_SPELL_GO) == int(SMSG_SPELL_GO)
        && int(PlayClip::OP_SPELL_FAILURE) == int(SMSG_SPELL_FAILURE) && int(PlayClip::OP_CHANNEL_START) == int(MSG_CHANNEL_START)
        && int(PlayClip::OP_CHANNEL_UPDATE) == int(MSG_CHANNEL_UPDATE) && int(PlayClip::OP_ATTACK_START) == int(SMSG_ATTACK_START)
        && int(PlayClip::OP_ATTACK_STOP) == int(SMSG_ATTACK_STOP) && int(PlayClip::OP_ATTACKER_STATE_UPDATE) == int(SMSG_ATTACKERSTATEUPDATE)
        && int(PlayClip::OP_PLAY_SPELL_VISUAL) == int(SMSG_PLAY_SPELL_VISUAL) && int(PlayClip::OP_PLAY_SPELL_IMPACT) == int(SMSG_PLAY_SPELL_IMPACT)
        && int(PlayClip::OP_SPELL_FAILED_OTHER) == int(SMSG_SPELL_FAILED_OTHER) && int(PlayClip::OP_AURA_UPDATE) == int(SMSG_AURA_UPDATE)
        && int(PlayClip::OP_AURA_UPDATE_ALL) == int(SMSG_AURA_UPDATE_ALL));
    static_assert(PlayClip::FIELD_GUID == int(OBJECT_FIELD_GUID) && PlayClip::FIELD_TYPE == int(OBJECT_FIELD_TYPE)
        && PlayClip::FIELD_UNIT_CHARM == int(UNIT_FIELD_CHARM) && PlayClip::FIELD_UNIT_SUMMON == int(UNIT_FIELD_SUMMON)
        && PlayClip::FIELD_UNIT_CHARMEDBY == int(UNIT_FIELD_CHARMEDBY) && PlayClip::FIELD_UNIT_SUMMONEDBY == int(UNIT_FIELD_SUMMONEDBY)
        && PlayClip::FIELD_UNIT_CREATEDBY == int(UNIT_FIELD_CREATEDBY) && PlayClip::FIELD_UNIT_TARGET == int(UNIT_FIELD_TARGET)
        && PlayClip::FIELD_UNIT_CHANNEL_OBJECT == int(UNIT_FIELD_CHANNEL_OBJECT)
        && PlayClip::FIELD_PLAYER_DUEL_ARBITER == int(PLAYER_DUEL_ARBITER) && PlayClip::FIELD_DYNOBJ_CASTER == int(DYNAMICOBJECT_CASTER));
    static_assert(PlayClip::TypeUnit == TYPEID_UNIT && PlayClip::TypePlayer == TYPEID_PLAYER && PlayClip::TypeDynamicObject == TYPEID_DYNAMICOBJECT);
    static_assert(MSG_MOVE_START_FORWARD == 0x0B5 && MSG_MOVE_SET_PITCH == 0x0DB && SMSG_SPLINE_SET_RUN_SPEED == 0x2FE
        && SMSG_SPLINE_MOVE_SET_WALK_MODE == 0x30E && SMSG_SPLINE_MOVE_ROOT == 0x31A && MSG_MOVE_GRAVITY_CHNG == 0x4D2);

    // Clients that show plays. Asked for on the world's thread, looked up on the maps' threads.
    std::mutex _watchersLock;
    GuidUnorderedSet _watchers;
    std::atomic<uint32> _serial{ 0 };

    std::atomic<bool> _enabled{ false };                    // Centurion.PlayOfTheGame.Enable
    std::atomic<uint32> _minScore{ 200 };                   // Centurion.PlayOfTheGame.MinScore

    bool Watches(ObjectGuid guid)
    {
        std::lock_guard<std::mutex> guard(_watchersLock);
        return _watchers.count(guid) != 0;
    }

    // Matches that end some other way than with one side having won over the other: the same as have no podium.
    bool HasPlay(Battleground* bg)
    {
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

    // Two numbers of a field's value in one: the second half of a GUID is never left out.
    bool IsGuidField(uint8 type, uint16 index)
    {
        switch (index)
        {
            case OBJECT_FIELD_GUID:
            case UNIT_FIELD_CHARM:
            case UNIT_FIELD_SUMMON:
            case UNIT_FIELD_CHARMEDBY:
            case UNIT_FIELD_SUMMONEDBY:
            case UNIT_FIELD_CREATEDBY:
            case UNIT_FIELD_TARGET:
            case UNIT_FIELD_CHANNEL_OBJECT:
                return true;
            case PLAYER_DUEL_ARBITER:
                return type == TYPEID_PLAYER;
            default:
                return false;
        }
    }

    // What everybody may see of a unit, in order.
    std::vector<uint16> const& FieldsOf(uint8 type)
    {
        auto const collect = [](uint16 end)
        {
            std::vector<uint16> fields;
            for (uint16 index = 0; index < end; ++index)
            {
                switch (index)
                {
                    // A pet goes by its creature's name: nobody could tell the client the name of a stand-in's pet.
                    case UNIT_FIELD_PETNUMBER:
                    case UNIT_FIELD_PET_NAME_TIMESTAMP:
                        continue;
                    case UNIT_DYNAMIC_FLAGS:
                        fields.push_back(index);
                        continue;
                    default:
                        if (UnitUpdateFieldFlags[index] & UF_FLAG_PUBLIC)
                            fields.push_back(index);
                        break;
                }
            }
            return fields;
        };

        static std::vector<uint16> const ofUnits = collect(UNIT_END);
        static std::vector<uint16> const ofPlayers = collect(PLAYER_END);
        return type == TYPEID_PLAYER ? ofPlayers : ofUnits;
    }

    // As Unit::BuildValuesUpdate would send it to somebody who has nothing to do with the unit.
    uint32 ValueOf(Unit const* unit, uint16 index)
    {
        if (index >= UNIT_FIELD_BASEATTACKTIME && index <= UNIT_FIELD_RANGEDATTACKTIME)
            return uint32(std::max(unit->GetFloatValue(index), 0.f));
        if (index == UNIT_DYNAMIC_FLAGS)
            return unit->GetUInt32Value(index) & ~uint32(UNIT_DYNFLAG_TAPPED | UNIT_DYNFLAG_TAPPED_BY_PLAYER | UNIT_DYNFLAG_LOOTABLE | UNIT_DYNFLAG_TRACK_UNIT);
        if (index >= PLAYER_VISIBLE_ITEM_1_ENTRYID && index < PLAYER_VISIBLE_ITEM_1_ENTRYID + EQUIPMENT_SLOT_END * 2 && !((index - PLAYER_VISIBLE_ITEM_1_ENTRYID) % 2))
            if (Player const* player = unit->ToPlayer())
                return player->GetVisibleItemEntryFor(player, uint8((index - PLAYER_VISIBLE_ITEM_1_ENTRYID) / 2));
        return unit->GetUInt32Value(index);
    }

    // Rises and falls all the time and shows nowhere in a clip.
    bool IsPower(uint16 index)
    {
        return index >= UNIT_FIELD_POWER1 && index <= UNIT_FIELD_POWER7;
    }

    float HealthPct(Unit const* unit)
    {
        return unit->GetMaxHealth() ? 100.f * float(unit->GetHealth()) / float(unit->GetMaxHealth()) : 0.f;
    }
}

BattlegroundPlay::BattlegroundPlay(Battleground* bg) : _bg(bg), _started(GameTime::GetGameTimeMS()),
    _judge(_numbers, float(_minScore) * (bg->isArena() ? _numbers.ArenaMinScore : 1.f))
{
    ++PlayOfTheGame::Recorders;
}

BattlegroundPlay::~BattlegroundPlay()
{
    --PlayOfTheGame::Recorders;
}

uint32 BattlegroundPlay::Now() const
{
    return GameTime::GetGameTimeMS() - _started;
}

bool BattlegroundPlay::SomebodyWatches() const
{
    std::lock_guard<std::mutex> guard(_watchersLock);
    if (_watchers.empty())
        return false;

    for (auto const& [guid, participant] : _bg->GetPlayers())
        if (_watchers.count(guid))
            return true;
    for (Player const* spectator : _bg->GetSpectators())
        if (_watchers.count(spectator->GetGUID()))
            return true;
    return false;
}

void BattlegroundPlay::Forget()
{
    _pages.clear();
    _tracks.clear();
    _areas.clear();
}

Unit* BattlegroundPlay::FindActor(ObjectGuid guid) const
{
    if (guid.IsPlayer())
    {
        Player* player = ObjectAccessor::FindPlayer(guid);
        return player && player->FindMap() == _bg->FindBgMap() ? player : nullptr;
    }

    BattlegroundMap* map = _bg->FindBgMap();
    if (!map)
        return nullptr;
    if (guid.IsPet())
        return map->GetPet(guid);
    return map->GetCreature(guid);
}

// Its fields that have changed since they were last written down.
void BattlegroundPlay::WriteDown(ObjectGuid guid, Track& track, Unit const* unit)
{
    std::vector<uint16> const& fields = FieldsOf(track.Type);
    std::vector<uint8> changes;
    auto const note = [&](std::size_t i)
    {
        uint8 raw[6];
        std::memcpy(raw, &fields[i], 2);
        std::memcpy(raw + 2, &track.Values[i], 4);
        changes.insert(changes.end(), raw, raw + 6);
    };

    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        if (IsPower(fields[i]))
            continue;

        uint32 const value = ValueOf(unit, fields[i]);
        if (IsGuidField(track.Type, fields[i]))
        {
            uint32 const upper = ValueOf(unit, fields[i + 1]);
            if (value != track.Values[i] || upper != track.Values[i + 1])
            {
                track.Values[i] = value;
                track.Values[i + 1] = upper;
                note(i);
                note(i + 1);
            }
            ++i;
        }
        else if (value != track.Values[i])
        {
            track.Values[i] = value;
            note(i);
        }
    }

    if (!changes.empty())
        _pages.back().Add(Now(), PlayClip::OP_VALUES, guid.GetRawValue(), changes.data(), changes.size());
}

// How it stands right now, as for somebody who sees it for the first time.
PlayClip::Actor BattlegroundPlay::Portrait(ObjectGuid guid, Track const& track, Unit const* unit) const
{
    PlayClip::Actor actor;
    actor.Time = Now();
    actor.Guid = guid.GetRawValue();
    actor.Type = track.Type;

    // As Object::BuildMovementUpdate. On a vehicle or a ship it stands where that is right now.
    MovementInfo movementInfo = unit->m_movementInfo;
    bool const walks = movementInfo.HasMovementFlag(MOVEMENTFLAG_SPLINE_ENABLED) && unit->IsSplineEnabled()
        && !movementInfo.HasMovementFlag(MOVEMENTFLAG_ONTRANSPORT);
    if (!walks)
        movementInfo.RemoveMovementFlag(MOVEMENTFLAG_SPLINE_ENABLED);
    movementInfo.RemoveMovementFlag(MOVEMENTFLAG_ONTRANSPORT);

    ByteBuffer movement;
    Unit::BuildMovementPacket(*unit, *unit, movementInfo, &movement);
    for (UnitMoveType const type : { MOVE_WALK, MOVE_RUN, MOVE_RUN_BACK, MOVE_SWIM, MOVE_SWIM_BACK, MOVE_FLIGHT, MOVE_FLIGHT_BACK, MOVE_TURN_RATE, MOVE_PITCH_RATE })
        movement << unit->GetSpeed(type);
    if (walks)
    {
        std::size_t const way = movement.size();
        Movement::PacketBuilder::WriteCreate(*unit->movespline, movement);
        if (movement.read<uint32>(way) & Movement::MoveSplineFlag::Final_Target)
            actor.FacingTarget = uint32(way + sizeof(uint32));
    }
    actor.Movement.assign(movement.contents(), movement.contents() + movement.size());

    std::vector<uint16> const& fields = FieldsOf(track.Type);
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        uint32 const value = IsPower(fields[i]) ? ValueOf(unit, fields[i]) : track.Values[i];
        if (IsGuidField(track.Type, fields[i]))
        {
            if (value || track.Values[i + 1])
            {
                actor.Fields.emplace_back(fields[i], value);
                actor.Fields.emplace_back(fields[i + 1], track.Values[i + 1]);
            }
            ++i;
        }
        else if (value)
            actor.Fields.emplace_back(fields[i], value);
    }

    ByteBuffer auras;
    for (auto const& [slot, aura] : unit->GetVisibleAuras())
        aura->BuildUpdatePacket(auras, false);
    if (!auras.empty())
        actor.Auras.assign(auras.contents(), auras.contents() + auras.size());
    return actor;
}

void BattlegroundPlay::Follow(Unit const* unit)
{
    ObjectGuid const guid = unit->GetGUID();
    Track& track = _tracks[guid];
    track.Type = unit->GetTypeId();
    track.Heard = Now();
    for (uint16 const index : FieldsOf(track.Type))
        track.Values.push_back(ValueOf(unit, index));

    if (Player const* player = unit->ToPlayer())
        _people[guid.GetRawValue()] = { Battleground::GetPlayerDisplayName(player), player->GetRace(), uint8(player->GetGender()),
            player->GetClass(), _bg->IsBotParticipantSession(player->GetSession()) };

    // From the next page on it is there from the start.
    track.Lies = unit->GetTypeId() == TYPEID_PLAYER && unit->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);
    if (!track.Lies)
        _pages.back().Actors.push_back(Portrait(guid, track, unit));
}

void BattlegroundPlay::Update()
{
    uint32 const now = Now();
    if (_over || (_sampled && now - _sampled < SampleMs))
        return;

    // Whether anybody would see it is asked with every page: they may come, go and change their mind.
    if (!_writing || _pages.empty() || now - _pages.back().Time >= PageMs)
    {
        bool const wanted = _enabled && SomebodyWatches();
        if (wanted != _writing)
        {
            Forget();
            _writing = wanted;
        }
    }
    if (!_writing)
    {
        _sampled = now;
        return;
    }

    Sample();
    SettleSaves(false);
    if (std::optional<PlayScore::Play> const play = _judge.Take(now))
        Keep(*play);
}

// Everybody's fields, and with a new page everybody as they stand.
void BattlegroundPlay::Sample()
{
    uint32 const now = Now();
    _sampled = now;

    if (_pages.empty())
        _pages.emplace_back().Time = now;

    for (auto const& [guid, participant] : _bg->GetPlayers())
        if (!_tracks.count(guid))
            if (Unit const* unit = FindActor(guid))
                Follow(unit);

    for (auto itr = _tracks.begin(); itr != _tracks.end();)
    {
        ObjectGuid const guid = itr->first;
        Track& track = itr->second;
        Unit const* const unit = FindActor(guid);
        bool const left = !unit || !unit->IsInWorld() || (guid.IsPlayer() && !_bg->IsPlayerInBattleground(guid));
        if (left)
            _pages.back().Add(now, PlayClip::OP_GONE, guid.GetRawValue(), nullptr, 0);
        if (left || (!guid.IsPlayer() && now - track.Heard > SilenceMs && !unit->GetCharmerOrOwnerPlayerOrPlayerItself()))
        {
            itr = _tracks.erase(itr);
            continue;
        }

        if (Player const* player = unit->ToPlayer())
            track.Lies = player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);
        if (!track.Lies)
            WriteDown(guid, track, unit);
        ++itr;
    }

    NoteCarriers();

    if (now - _pages.back().Time < PageMs)
        return;

    PlayClip::Page page;
    if (_pages.size() >= PagesKept)                         // the oldest is written over
    {
        page = std::move(_pages.front());
        _pages.pop_front();
        page.Actors.clear();
        page.Events.clear();
        page.Data.clear();
    }
    page.Time = now;
    for (auto const& [guid, track] : _tracks)
        if (!track.Lies)
            if (Unit const* unit = FindActor(guid))
                page.Actors.push_back(Portrait(guid, track, unit));
    for (auto& [guid, area] : _areas)
    {
        area.Time = now;
        page.Actors.push_back(area);
    }
    _pages.push_back(std::move(page));
}

// Who carries what everybody is after, and how far they still have to go. A carrier who dies has dropped it before
// the match hears of the death.
void BattlegroundPlay::NoteCarriers()
{
    _carriers.clear();
    std::vector<ObjectGuid> carriers;
    _bg->GetObjectiveCarriers(carriers);
    for (ObjectGuid const guid : carriers)
    {
        Player const* const carrier = ObjectAccessor::FindPlayer(guid);
        if (!carrier)
            continue;

        Position goal;
        _carriers[guid] = _bg->GetFlagCapturePosition(guid, goal) ? carrier->GetExactDist2d(goal) : -1.f;
    }
}

void BattlegroundPlay::OnPacket(WorldObject const* source, WorldPacket const& packet)
{
    // Between two rounds nobody turns the pages.
    if (!_writing || _over || _pages.empty() || Now() - _pages.back().Time > 2 * PageMs || !PlayClip::Records(uint16(packet.GetOpcode())))
        return;

    Unit const* const unit = source->ToUnit();
    if (!unit || !unit->IsInWorld())
        return;

    auto itr = _tracks.find(unit->GetGUID());
    if (itr == _tracks.end())
    {
        // Players are followed because they take part, creatures because they do something.
        if (unit->GetTypeId() != TYPEID_UNIT || _tracks.size() >= _bg->GetPlayersSize() + CreaturesMost)
            return;

        Follow(unit);
        itr = _tracks.find(unit->GetGUID());
    }

    itr->second.Heard = Now();
    // Whoever lets go of the body leaves it lying in the picture: the ghost and its way are nobody's business.
    if (Player const* player = unit->ToPlayer())
        if (itr->second.Lies || player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
            return;

    _pages.back().Add(Now(), uint16(packet.GetOpcode()), unit->GetGUID().GetRawValue(), packet.contents(), packet.size());
}

void BattlegroundPlay::OnArea(DynamicObject const* area, bool added)
{
    if (!_writing || _over || _pages.empty())
        return;

    ObjectGuid const guid = area->GetGUID();
    if (!added)
    {
        if (_areas.erase(guid))
            _pages.back().Add(Now(), PlayClip::OP_GONE, guid.GetRawValue(), nullptr, 0);
        return;
    }

    PlayClip::Actor actor;
    actor.Time = Now();
    actor.Guid = guid.GetRawValue();
    actor.Type = TYPEID_DYNAMICOBJECT;
    ByteBuffer place;
    place << area->GetPositionX() << area->GetPositionY() << area->GetPositionZ() << area->GetOrientation();
    actor.Movement.assign(place.contents(), place.contents() + place.size());
    for (uint16 index = 0; index < DYNAMICOBJECT_END; ++index)
        if (uint32 const value = area->GetUInt32Value(index); value || index == OBJECT_FIELD_GUID || index == OBJECT_FIELD_GUID + 1
            || index == DYNAMICOBJECT_CASTER || index == DYNAMICOBJECT_CASTER + 1)
            actor.Fields.emplace_back(index, value);

    _pages.back().Actors.push_back(actor);
    _areas[guid] = std::move(actor);
}

PlayScore::Moment BattlegroundPlay::MomentOf(PlayScore::Deed deed, Player const* star, Player const* target, float yards) const
{
    PlayScore::Moment moment;
    moment.Time = Now();
    moment.What = deed;
    moment.Star = star->GetGUID().GetRawValue();
    moment.StarIsBot = _bg->IsBotParticipantSession(star->GetSession());
    moment.StarHealthPct = HealthPct(star);
    if (target)
    {
        moment.Target = target->GetGUID().GetRawValue();
        moment.TargetIsBot = _bg->IsBotParticipantSession(target->GetSession());
    }

    for (auto const& [guid, participant] : _bg->GetPlayers())
    {
        Player const* const other = ObjectAccessor::FindPlayer(guid);
        // The one who has just been killed was one of the enemies.
        if (!other || other == star || (!other->IsAlive() && other != target) || !star->IsWithinDistInMap(other, yards))
            continue;

        ++(_bg->AreTeammates(guid, star->GetGUID()) ? moment.FriendsNear : moment.EnemiesNear);
    }
    return moment;
}

void BattlegroundPlay::OnKill(Player const* victim, Player const* killer)
{
    if (!_writing || _over)
        return;

    // Whoever is dead was not saved.
    std::erase_if(_saves, [&](Save const& save) { return save.Done.Target == victim->GetGUID().GetRawValue(); });

    if (!killer || killer == victim || !_bg->IsPlayerInBattleground(killer->GetGUID()) || _bg->AreTeammates(victim->GetGUID(), killer->GetGUID()))
        return;

    PlayScore::Moment moment = MomentOf(PlayScore::Deed::Kill, killer, victim, _numbers.NearYards);
    auto const carried = _carriers.find(victim->GetGUID());
    if (carried != _carriers.end())
    {
        moment.TargetCarried = true;
        moment.CarrierToCapture = carried->second;
    }
    _judge.Add(moment);
}

void BattlegroundPlay::OnHeal(Player const* healer, Player const* victim, uint32 gain)
{
    if (!_writing || _over || healer == victim || !victim->IsAlive() || !victim->IsInCombat() || !victim->GetMaxHealth())
        return;

    float const share = 100.f / float(victim->GetMaxHealth());
    float const before = (float(victim->GetHealth()) - float(gain)) * share;
    if (before > _numbers.SaveHealthPct || float(gain) * share < _numbers.SaveGainPct || !_bg->AreTeammates(healer->GetGUID(), victim->GetGUID()))
        return;

    uint32 const now = Now();
    auto const last = _lastSaved.find(victim->GetGUID());
    if (last != _lastSaved.end() && now - last->second < _numbers.SaveAgainMs)
        return;

    _lastSaved[victim->GetGUID()] = now;
    Save save;
    save.Done = MomentOf(PlayScore::Deed::Save, healer, victim, _numbers.NearYards);
    save.Done.TargetHealthPct = std::max(before, 0.f);
    save.Due = now + _numbers.SaveSurviveMs;
    _saves.push_back(save);
}

void BattlegroundPlay::OnScore(Player const* player, uint32 type)
{
    if (!_writing || _over)
        return;

    switch (type)
    {
        case SCORE_FLAG_CAPTURES:
            _judge.Add(MomentOf(PlayScore::Deed::Capture, player, nullptr, _numbers.ContestedYards));
            break;
        case SCORE_FLAG_RETURNS:
            _judge.Add(MomentOf(PlayScore::Deed::FlagReturn, player, nullptr, _numbers.NearYards));
            break;
        case SCORE_BASES_ASSAULTED:
        case SCORE_GRAVEYARDS_ASSAULTED:
        case SCORE_TOWERS_ASSAULTED:
            _judge.Add(MomentOf(PlayScore::Deed::BaseTaken, player, nullptr, _numbers.NearYards));
            break;
        case SCORE_BASES_DEFENDED:
        case SCORE_GRAVEYARDS_DEFENDED:
        case SCORE_TOWERS_DEFENDED:
            _judge.Add(MomentOf(PlayScore::Deed::BaseDefended, player, nullptr, _numbers.NearYards));
            break;
        default:
            break;
    }
}

// Those who are still alive some seconds after the heal were saved by it.
void BattlegroundPlay::SettleSaves(bool last)
{
    uint32 const now = Now();
    for (auto itr = _saves.begin(); itr != _saves.end();)
    {
        if (!last && now < itr->Due)
        {
            ++itr;
            continue;
        }

        Player const* const victim = ObjectAccessor::FindPlayer(ObjectGuid(itr->Done.Target));
        if (victim && victim->IsAlive() && _bg->IsPlayerInBattleground(victim->GetGUID()))
            _judge.Add(itr->Done);
        itr = _saves.erase(itr);
    }
}

void BattlegroundPlay::Keep(PlayScore::Play const& play)
{
    PlayClip::Request request;
    request.From = play.From;
    request.To = play.To;
    request.Star = play.Star;
    request.Target = play.Target;
    request.Reason = uint8(play.Why);
    request.Value = uint16(play.Value);
    request.Carried = _bg->GetTypeID(true) == BATTLEGROUND_TOK ? 1 : 0;
    for (PlayScore::Moment const& moment : play.Moments)
        if (moment.Target)
            request.Keys.emplace_back(moment.Time, moment.Target);

    PlayClip::Bytes clip = PlayClip::Cut(_pages, _people, request, ++_serial);
    if (clip.empty())
    {
        TC_LOG_DEBUG("bg.battleground", "Play of the Game: map {} instance {} has no recording of {} to {} ms.", _bg->GetMapId(),
            _bg->GetInstanceID(), play.From, play.To);
        return;
    }

    TC_LOG_DEBUG("bg.battleground", "Play of the Game: map {} instance {}, {} points for {} (reason {}, {} deeds), {} bytes.", _bg->GetMapId(),
        _bg->GetInstanceID(), play.Points, ObjectGuid(play.Star).ToString(), uint32(play.Why), play.Moments.size(), clip.size());
    _clip = std::move(clip);
    _clipLength = play.To - std::max(play.From, _pages.front().Time);
}

uint32 BattlegroundPlay::End()
{
    if (_over)
        return 0;

    if (_writing)
    {
        // The moment that decided it, before the dead are raised and everybody is healed.
        Sample();
        SettleSaves(true);
        _judge.EndMatch(Now(), _bg->isArena());
        if (std::optional<PlayScore::Play> const play = _judge.TakeLast(Now()))
            Keep(*play);
    }
    _over = true;
    _writing = false;
    Forget();
    if (_clip.empty() || !_enabled)
        return 0;

    uLongf packedSize = compressBound(uLong(_clip.size()));
    PlayClip::Bytes packed(packedSize);
    if (compress2(packed.data(), &packedSize, _clip.data(), uLong(_clip.size()), Z_DEFAULT_COMPRESSION) != Z_OK)
        return 0;
    packed.resize(packedSize);

    std::vector<WorldPacket> packets;
    for (PlayClip::Bytes const& piece : PlayClip::Pieces(packed, _clip.size(), uint16(_serial)))
    {
        packets.emplace_back(SMSG_PROFILEDATA_RESPONSE, piece.size());
        packets.back().append(piece.data(), piece.size());
    }

    uint32 sent = 0;
    auto const send = [&](Player const* player)
    {
        if (!player || !Watches(player->GetGUID()))
            return;
        for (WorldPacket const& packet : packets)
            player->SendDirectMessage(&packet);
        ++sent;
    };
    for (auto const& [guid, participant] : _bg->GetPlayers())
        send(ObjectAccessor::FindPlayer(guid));
    for (Player const* spectator : _bg->GetSpectators())
        if (!_bg->IsPlayerInBattleground(spectator->GetGUID()))
            send(spectator);

    TC_LOG_INFO("bg.battleground", "Play of the Game: map {} instance {}, {} points, {} bytes ({} packed) to {} players.", _bg->GetMapId(),
        _bg->GetInstanceID(), _judge.Best(), _clip.size(), packed.size(), sent);
    _clip.clear();
    return sent && !packets.empty() ? TitleMs + _clipLength + OutroMs : 0;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
    BattlegroundPlay* RecorderOf(WorldObject const* object)
    {
        Map const* const map = object->FindMap();
        BattlegroundMap const* const bgMap = map ? map->ToBattlegroundMap() : nullptr;
        Battleground* const bg = bgMap ? const_cast<BattlegroundMap*>(bgMap)->GetBG() : nullptr;
        return bg ? bg->GetPlay() : nullptr;
    }
}

void PlayOfTheGame::Broadcast(WorldObject const* source, WorldPacket const* packet)
{
    if (BattlegroundPlay* play = RecorderOf(source))
        play->OnPacket(source, *packet);
}

void PlayOfTheGame::Area(DynamicObject const* area, bool added)
{
    if (BattlegroundPlay* play = RecorderOf(area))
        play->OnArea(area, added);
}

void PlayOfTheGame::Heal(Unit const* healer, Unit const* victim, uint32 gain)
{
    Player const* const saved = victim ? victim->ToPlayer() : nullptr;
    Player const* const by = saved && healer ? healer->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    if (!by)
        return;
    if (BattlegroundPlay* play = RecorderOf(victim))
        play->OnHeal(by, saved, gain);
}

void PlayOfTheGame::Update(Battleground* bg, std::unique_ptr<BattlegroundPlay>& play)
{
    if (!play)
    {
        if (!_enabled || !HasPlay(bg))
            return;
        play = std::make_unique<BattlegroundPlay>(bg);
    }
    play->Update();
}

void PlayOfTheGame::OnConfigLoad()
{
    _enabled = sConfigMgr->GetBoolDefault("Centurion.PlayOfTheGame.Enable", false);
    _minScore = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PlayOfTheGame.MinScore", 200), 0));
}

void PlayOfTheGame::OnLogout(Player* player)
{
    std::lock_guard<std::mutex> guard(_watchersLock);
    _watchers.erase(player->GetGUID());
}

void PlayOfTheGame::HandleRequest(Player* player, std::string_view argument)
{
    std::lock_guard<std::mutex> guard(_watchersLock);
    if (argument == "1")
        _watchers.insert(player->GetGUID());
    else
        _watchers.erase(player->GetGUID());
}
