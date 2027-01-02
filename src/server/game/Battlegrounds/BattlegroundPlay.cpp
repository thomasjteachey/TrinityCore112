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
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "UpdateFieldFlags.h"
#include "UpdateFields.h"
#include "Util.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "Zones/BattlegroundTRT.h"
#include <zlib.h>
#include <algorithm>
#include <cstring>
#include <iterator>

std::atomic<int32> PlayOfTheGame::Recorders{ 0 };
std::atomic<int32> PlayOfTheGame::Existing{ 0 };
std::atomic<bool> PlayOfTheGame::Wanted{ false };

namespace
{
    // A clip ends a second and a half after a play's last deed and is at most eight seconds long, and that somebody was held
    // or saved may be known only four and a half seconds after it.
    constexpr uint32 PagesKept = 13;
    constexpr uint32 PageMs = 1000;
    constexpr uint32 SampleMs = 100;
    // A creature nobody commands is forgotten when it has done nothing for so long.
    constexpr uint32 SilenceMs = 12000;
    constexpr std::size_t CreaturesMost = 64;
    // What the client does around the clip: a title card before it, the last picture held and faded after it.
    constexpr uint32 TitleMs = 1500;
    constexpr uint32 OutroMs = 1500;
    // A client whose clip is not whole when the title card is over does without it. A piece every so often is what a line
    // of a megabit and a half takes; most clips need a dozen. Packing one costs a fraction of a millisecond.
    constexpr uint32 PieceMs = 40;
    constexpr uint32 PiecesAtOnce = 4;
    constexpr std::size_t PackBytes = 64 * 1024;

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

    std::atomic<uint32> _serial{ 0 };

    std::atomic<bool> _enabled{ false };                    // Centurion.PlayOfTheGame.Enable
    std::atomic<uint32> _minScore{ 0 };                     // Centurion.PlayOfTheGame.MinScore
    std::atomic<bool> _measuring{ false };                  // Centurion.PlayOfTheGame.Measure

    // Everybody on the match's map: participants and spectators. The map's own list, so nobody else is asked.
    template<typename Do>
    void EachPlayer(Battleground const* bg, Do&& act)
    {
        if (BattlegroundMap const* map = bg->FindBgMap())
            for (MapReference const& reference : map->GetPlayers())
                if (Player const* player = reference.GetSource(); player && player->IsInWorld())
                    act(player);
    }

    // Whether what somebody does is counted for them: the matches whose scores the podium looks at, too.
    bool CountsDeeds(Battleground* bg)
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

    // Not where a match ends some other way than with one side having won over the other: the same as have no podium.
    bool HasPlay(Battleground* bg)
    {
        return CountsDeeds(bg) && !bg->IsSoloShuffle() && !bg->IsAllStar();
    }

    // What takes a character out of its player's hands; the same as the scoreboard's column (BattlegroundPodium.cpp).
    constexpr AuraType HoldingAuras[] =
    {
        SPELL_AURA_MOD_STUN, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_CHARM, SPELL_AURA_MOD_POSSESS, SPELL_AURA_AOE_CHARM
    };

    // Another rank or look of the same spell (a sheep and a pig) is no different crowd control.
    bool SameControl(uint32 spellId, uint32 otherId)
    {
        SpellInfo const* const spell = sSpellMgr->GetSpellInfo(spellId);
        SpellInfo const* const other = sSpellMgr->GetSpellInfo(otherId);
        if (!spell || !other || spell->GetFirstRankSpell() == other->GetFirstRankSpell())
            return true;
        return spell->SpellFamilyName != SPELLFAMILY_GENERIC && spell->SpellFamilyName == other->SpellFamilyName
            && spell->Mechanic == other->Mechanic && (spell->SpellFamilyFlags & other->SpellFamilyFlags);
    }

    // By itself or by what it sets off every so often.
    bool IsHeal(SpellInfo const* spell, bool andTriggered = true)
    {
        for (SpellEffectInfo const& effect : spell->GetEffects())
        {
            if (effect.IsEffect(SPELL_EFFECT_HEAL) || effect.IsEffect(SPELL_EFFECT_HEAL_PCT) || effect.IsEffect(SPELL_EFFECT_HEAL_MAX_HEALTH)
                || effect.IsAura(SPELL_AURA_PERIODIC_HEAL))
                return true;
            if (andTriggered && effect.IsAura(SPELL_AURA_PERIODIC_TRIGGER_SPELL))
                if (SpellInfo const* triggered = sSpellMgr->GetSpellInfo(effect.TriggerSpell); triggered && IsHeal(triggered, false))
                    return true;
        }
        return false;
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

BattlegroundPlay::BattlegroundPlay(Battleground* bg) : _bg(bg), _mapId(bg->GetMapId()), _instanceId(bg->GetInstanceID()), _started(GameTime::GetGameTimeMS()),
    _chains(_numbers, SameControl), _judge(_numbers, float(_minScore) * (bg->isArena() ? _numbers.ArenaMinScore : 1.f)), _measure(_measuring)
{
    ++PlayOfTheGame::Existing;
}

// The match itself may be half gone by now: nothing here asks it anything.
BattlegroundPlay::~BattlegroundPlay()
{
    SetWriting(false);
    int32 const others = --PlayOfTheGame::Existing;
    if (_measure)
        TC_LOG_INFO("server.play", "Play of the Game, map {} instance {}: all that was recorded is thrown away, {}. Recorders left: {}.", _mapId, _instanceId,
            !_over ? "the match was not decided" : _packer ? "in the middle of sending" : "the match is over", others);
}

uint32 BattlegroundPlay::Now() const
{
    return GameTime::GetGameTimeMS() - _started;
}

uint64 BattlegroundPlay::Since(Clock::time_point began)
{
    return uint64(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - began).count());
}

bool BattlegroundPlay::SomebodyWatches() const
{
    bool somebody = false;
    EachPlayer(_bg, [&](Player const* player) { somebody |= player->ShowsPlays(); });
    return somebody;
}

void BattlegroundPlay::SetWriting(bool writing)
{
    if (_writing != writing)
        PlayOfTheGame::Recorders += writing ? 1 : -1;
    _writing = writing;
}

void BattlegroundPlay::Forget()
{
    _pages.clear();
    _tracks.clear();
    _areas.clear();
    _carriers.clear();
    _handoffs.clear();
    _holds.clear();
    _chains.Clear();
    _efforts.clear();
    _spareActors = {};
}

Player* BattlegroundPlay::FindPlayer(ObjectGuid guid) const
{
    Player* found = nullptr;
    EachPlayer(_bg, [&](Player const* player)
    {
        if (player->GetGUID() == guid)
            found = const_cast<Player*>(player);
    });
    return found;
}

// Its fields that have changed since they were last written down.
void BattlegroundPlay::WriteDown(ObjectGuid guid, Track& track, Unit const* unit)
{
    std::vector<uint16> const& fields = FieldsOf(track.Type);
    _changes.clear();
    auto const note = [&](std::size_t i)
    {
        uint8 raw[6];
        std::memcpy(raw, &fields[i], 2);
        std::memcpy(raw + 2, &track.Values[i], 4);
        _changes.insert(_changes.end(), raw, raw + 6);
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

    if (!_changes.empty())
        _pages.back().Add(Now(), PlayClip::OP_VALUES, guid.GetRawValue(), _changes.data(), _changes.size());
}

// How it stands right now, as for somebody who sees it for the first time.
void BattlegroundPlay::Portrait(ObjectGuid guid, Track const& track, Unit const* unit, PlayClip::Actor& actor)
{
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

    ByteBuffer& movement = _scratch;
    movement.clear();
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

    ByteBuffer& auras = _scratch;
    auras.clear();
    for (auto const& [slot, aura] : unit->GetVisibleAuras())
        aura->BuildUpdatePacket(auras, false);
    if (!auras.empty())
        actor.Auras.assign(auras.contents(), auras.contents() + auras.size());
}

// One more on the page, with the memory of one that is no longer needed.
PlayClip::Actor& BattlegroundPlay::NewActor(PlayClip::Page& page)
{
    if (_spareActors.empty())
        return page.Actors.emplace_back();

    PlayClip::Actor& actor = page.Actors.emplace_back(std::move(_spareActors.back()));
    _spareActors.pop_back();
    actor.Movement.clear();
    actor.FacingTarget = 0;
    actor.Fields.clear();
    actor.Auras.clear();
    return actor;
}

BattlegroundPlay::Track& BattlegroundPlay::Follow(Unit const* unit)
{
    ObjectGuid const guid = unit->GetGUID();
    Track& track = _tracks[guid];
    track.Type = unit->GetTypeId();
    track.Heard = Now();
    track.Values.reserve(FieldsOf(track.Type).size());
    for (uint16 const index : FieldsOf(track.Type))
        track.Values.push_back(ValueOf(unit, index));

    if (Player const* player = unit->ToPlayer())
        _people[guid.GetRawValue()] = { Battleground::GetPlayerDisplayName(player), player->GetRace(), uint8(player->GetGender()),
            player->GetClass(), _bg->IsBotParticipantSession(player->GetSession()) };

    // From the next page on it is there from the start.
    track.Lies = unit->GetTypeId() == TYPEID_PLAYER && unit->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);
    if (!track.Lies)
        Portrait(guid, track, unit, NewActor(_pages.back()));
    return track;
}

void BattlegroundPlay::Tick(Clock::time_point mapBegan)
{
    if (_over)
    {
        if (!_packer)
            return;

        uint64 took = 0;
        {
            Spent const spent(_measure, took);
            SendPieces();
        }
        _cost.Pack += took;
        _cost.PackMost = std::max(_cost.PackMost, took);
        if (_measure && !_packer)
            Report();
        return;
    }

    if (_bg->GetStatus() != STATUS_IN_PROGRESS)
        return;

    {
        Spent const spent(_measure, _cost.Tick);
        Record();
    }
    if (_measure)
        Count(mapBegan);
}

void BattlegroundPlay::Record()
{
    uint32 const now = Now();
    if (_sampled && now - _sampled < SampleMs)
        return;

    // Whether anybody would see it is asked with every page: they may come, go and change their mind.
    if (!_writing || now - _pages.back().Time >= PageMs)
    {
        bool const wanted = _enabled && SomebodyWatches();
        if (wanted != _writing)
        {
            Forget();
            SetWriting(wanted);
        }
    }
    if (!_writing)
    {
        _sampled = now;
        return;
    }

    Sample();
    NoteHolds(false);
    NoteEfforts(false);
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

    EachPlayer(_bg, [&](Player const* player)
    {
        if (!_bg->IsPlayerInBattleground(player->GetGUID()))
            return;

        auto const itr = _tracks.find(player->GetGUID());
        (itr != _tracks.end() ? itr->second : Follow(player)).Here = player;
    });

    BattlegroundMap* const map = _bg->FindBgMap();
    for (auto itr = _tracks.begin(); itr != _tracks.end();)
    {
        ObjectGuid const guid = itr->first;
        Track& track = itr->second;
        if (!guid.IsPlayer() && map)
            track.Here = guid.IsPet() ? map->GetPet(guid) : map->GetCreature(guid);

        Unit const* const unit = track.Here;
        bool const left = !unit || !unit->IsInWorld();
        if (left)
            _pages.back().Add(now, PlayClip::OP_GONE, guid.GetRawValue(), nullptr, 0);
        if (left || (!guid.IsPlayer() && now - track.Heard > SilenceMs && !unit->GetCharmerOrOwnerGUID().IsPlayer()))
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

    bool const newPage = now - _pages.back().Time >= PageMs;
    NoteCarriers(newPage);
    if (newPage)
        TurnPage();

    // Nobody is held on to between two samples.
    for (auto& [guid, track] : _tracks)
        track.Here = nullptr;
}

void BattlegroundPlay::TurnPage()
{
    uint32 const now = Now();
    PlayClip::Page page;
    if (_pages.size() >= PagesKept)                         // the oldest is written over
    {
        page = std::move(_pages.front());
        _pages.pop_front();
        std::move(page.Actors.begin(), page.Actors.end(), std::back_inserter(_spareActors));
        page.Actors.clear();
        page.Events.clear();
        page.Data.clear();
    }
    else
    {
        page.Actors.reserve(_tracks.size() + _areas.size() + 8);
        page.Events.reserve(_pages.back().Events.size() * 3 / 2);
        page.Data.reserve(_pages.back().Data.size() * 3 / 2);
    }

    page.Time = now;
    for (auto const& [guid, track] : _tracks)
        if (!track.Lies)
            Portrait(guid, track, track.Here, NewActor(page));
    for (auto& [guid, area] : _areas)
    {
        area.Time = now;
        NewActor(page) = area;
    }
    _pages.push_back(std::move(page));
}

// Who carries what everybody is after, and how far they still have to go. A carrier who dies has dropped it before
// the match hears of the death.
void BattlegroundPlay::NoteCarriers(bool newPage)
{
    _carrierGuids.clear();
    _bg->GetObjectiveCarriers(_carrierGuids);
    NoteDrops();
    std::erase_if(_carriers, [&](Carrier const& carrier)
    {
        return std::find(_carrierGuids.begin(), _carrierGuids.end(), carrier.Guid) == _carrierGuids.end();
    });

    for (ObjectGuid const guid : _carrierGuids)
    {
        auto const track = _tracks.find(guid);
        if (track == _tracks.end() || !track->second.Here)
            continue;

        auto carrier = std::find_if(_carriers.begin(), _carriers.end(), [&](Carrier const& known) { return known.Guid == guid; });
        bool const first = carrier == _carriers.end();
        if (first)
        {
            _carriers.emplace_back().Guid = guid;
            carrier = std::prev(_carriers.end());
            if (Player const* player = track->second.Here->ToPlayer())
                NoteCatch(player);
        }
        // Where to does not change from one moment to the next, and some battlegrounds look through all their bases for it.
        if (first || newPage)
        {
            Position goal;
            carrier->HasGoal = _bg->GetFlagCapturePosition(guid, goal);
            carrier->Goal[0] = goal.GetPositionX();
            carrier->Goal[1] = goal.GetPositionY();
        }
        carrier->Yards = carrier->HasGoal ? track->second.Here->GetExactDist2d(carrier->Goal[0], carrier->Goal[1]) : -1.f;
    }
}

// Who had a flag a moment ago, has none now, and lives: it was let go, in a fight if it is to count. (Or brought home; then
// there is nothing to catch.) Orbs are no flags: there are four of them, and they go back to where they came from.
void BattlegroundPlay::NoteDrops()
{
    uint32 const now = Now();
    std::erase_if(_handoffs, [&](Handoff const& handoff)
    {
        return now - handoff.Done.Time > (handoff.Receiver.IsEmpty() ? _numbers.HandoffMs : _numbers.HandoffScoredMs);
    });
    if (_bg->GetTypeID(true) == BATTLEGROUND_TOK)
        return;

    for (Carrier const& carrier : _carriers)
    {
        if (std::find(_carrierGuids.begin(), _carrierGuids.end(), carrier.Guid) != _carrierGuids.end())
            continue;

        auto const track = _tracks.find(carrier.Guid);
        Player const* const player = track != _tracks.end() && track->second.Here ? track->second.Here->ToPlayer() : nullptr;
        if (!player || !player->IsAlive())
            continue;

        Handoff handoff;
        handoff.Done = MomentOf(PlayScore::Deed::Handoff, player, nullptr, _numbers.NearYards);
        if (!handoff.Done.EnemiesNear)
            continue;
        handoff.Team = _bg->GetPlayerTeam(carrier.Guid);
        handoff.At[0] = player->GetPositionX();
        handoff.At[1] = player->GetPositionY();
        _handoffs.push_back(handoff);
    }
}

// Somebody has a flag who had none a moment ago.
void BattlegroundPlay::NoteCatch(Player const* player)
{
    ObjectGuid const guid = player->GetGUID();
    for (Handoff& handoff : _handoffs)
    {
        if (!handoff.Receiver.IsEmpty() || handoff.Done.Star == guid.GetRawValue() || handoff.Team != _bg->GetPlayerTeam(guid)
            || player->GetExactDist2d(handoff.At[0], handoff.At[1]) > _numbers.HandoffYards)
            continue;

        handoff.Receiver = guid;
        handoff.Done.Target = guid.GetRawValue();
        handoff.Done.TargetIsBot = _bg->IsBotParticipantSession(player->GetSession());
        handoff.Done.HeldMs = Now() - handoff.Done.Time;
        handoff.Done.Time = Now();
        _judge.Add(handoff.Done);
        return;
    }
}

void BattlegroundPlay::OnPacket(WorldObject const* source, WorldPacket const& packet)
{
    // Between two rounds nobody turns the pages.
    if (!_writing || !PlayClip::Records(uint16(packet.GetOpcode())) || _pages.empty() || Now() - _pages.back().Time > 2 * PageMs)
        return;

    Unit const* const unit = source->ToUnit();
    if (!unit || !unit->IsInWorld())
        return;

    Spent const spent(_measure, _cost.Tick);
    auto const itr = _tracks.find(unit->GetGUID());
    // Players are followed because they take part, creatures because they do something.
    if (itr == _tracks.end() && (unit->GetTypeId() != TYPEID_UNIT || _tracks.size() >= _bg->GetPlayersSize() + CreaturesMost))
        return;

    Track& track = itr != _tracks.end() ? itr->second : Follow(unit);
    track.Heard = Now();
    // Whoever lets go of the body leaves it lying in the picture: the ghost and its way are nobody's business.
    if (Player const* player = unit->ToPlayer())
        if (track.Lies || player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
            return;

    _pages.back().Add(Now(), uint16(packet.GetOpcode()), unit->GetGUID().GetRawValue(), packet.contents(), packet.size());
    ++_cost.Packets;
    _cost.PacketBytes += packet.size();
}

void BattlegroundPlay::OnArea(DynamicObject const* area, bool added)
{
    if (!_writing || _pages.empty())
        return;

    Spent const spent(_measure, _cost.Tick);
    ObjectGuid const guid = area->GetGUID();
    if (!added)
    {
        if (_areas.erase(guid))
            _pages.back().Add(Now(), PlayClip::OP_GONE, guid.GetRawValue(), nullptr, 0);
        return;
    }

    PlayClip::Actor& actor = _areas[guid];
    actor = {};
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

    NewActor(_pages.back()) = actor;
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

    EachPlayer(_bg, [&](Player const* other)
    {
        // The one who has just been killed was one of the enemies.
        if (other == star || (!other->IsAlive() && other != target) || !_bg->IsPlayerInBattleground(other->GetGUID()) || !star->IsWithinDistInMap(other, yards))
            return;

        ++(_bg->AreTeammates(other->GetGUID(), star->GetGUID()) ? moment.FriendsNear : moment.EnemiesNear);
    });
    return moment;
}

void BattlegroundPlay::OnKill(Player const* victim, Player const* killer)
{
    if (!_writing)
        return;

    Spent const spent(_measure, _cost.Tick);
    PlayScore::Moment death;
    death.Time = Now();
    death.What = PlayScore::Deed::Death;
    death.Star = victim->GetGUID().GetRawValue();
    death.StarIsBot = _bg->IsBotParticipantSession(victim->GetSession());
    _judge.Add(death);

    if (!killer || killer == victim || !_bg->IsPlayerInBattleground(killer->GetGUID()) || _bg->AreTeammates(victim->GetGUID(), killer->GetGUID()))
        return;

    PlayScore::Moment moment = MomentOf(PlayScore::Deed::Kill, killer, victim, _numbers.NearYards);
    for (Carrier const& carrier : _carriers)
    {
        if (carrier.Guid == victim->GetGUID())
        {
            moment.TargetCarried = true;
            moment.CarrierToCapture = carrier.Yards;
        }
    }
    _judge.Add(moment);
}

PlayScore::Moment BattlegroundPlay::SaveBy(Player const* healer, Player const* victim, float healthPct)
{
    if (!_writing)
        return {};

    Spent const spent(_measure, _cost.Tick);
    PlayScore::Moment moment = MomentOf(PlayScore::Deed::Save, healer, victim, _numbers.NearYards);
    moment.TargetHealthPct = healthPct;
    return moment;
}

// The recorder may have been switched off and on since the heal: that one's time is not this one's.
void BattlegroundPlay::OnSaved(PlayScore::Moment const& moment)
{
    if (_writing && moment.Star && moment.Time <= Now())
        _judge.Add(moment);
}

void BattlegroundPlay::OnInterrupt(Player const* player, Player const* target, bool wasHeal)
{
    if (!_writing)
        return;

    Spent const spent(_measure, _cost.Tick);
    PlayScore::Moment moment = MomentOf(PlayScore::Deed::Interrupt, player, target, _numbers.NearYards);
    moment.WasHeal = wasHeal;
    moment.TargetCarried = Carries(target->GetGUID());
    _judge.Add(moment);
}

void BattlegroundPlay::OnVanished(Player const* player, Player const* attacker, uint32 damage)
{
    bool const deadly = damage >= player->GetHealth();
    if (!_writing || !player->IsAlive() || (!deadly && float(damage) * 100.f < float(player->GetMaxHealth()) * _numbers.VanishHitPct))
        return;

    Spent const spent(_measure, _cost.Tick);
    PlayScore::Moment moment = MomentOf(PlayScore::Deed::Vanish, player, attacker, _numbers.NearYards);
    moment.Deadly = deadly;
    _judge.Add(moment);
}

bool BattlegroundPlay::Carries(ObjectGuid guid) const
{
    return std::any_of(_carriers.begin(), _carriers.end(), [&](Carrier const& carrier) { return carrier.Guid == guid; });
}

// Whose stuns, fears and the like hold an enemy right now. What has lasted counts once it is over, or as soon as it has
// lasted for as long as makes a difference.
void BattlegroundPlay::NoteHolds(bool last)
{
    uint32 const now = Now();
    EachPlayer(_bg, [&](Player const* held)
    {
        ObjectGuid const guid = held->GetGUID();
        if (!held->IsAlive() || !_bg->IsPlayerInBattleground(guid))
            return;

        for (AuraType const type : HoldingAuras)
        {
            for (AuraEffect const* effect : held->GetAuraEffectsByType(type))
            {
                Unit const* const caster = effect->GetCaster();
                Player const* const holder = caster ? caster->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
                if (!holder || holder == held || !_bg->IsPlayerInBattleground(holder->GetGUID()) || _bg->AreTeammates(holder->GetGUID(), guid))
                    continue;

                auto hold = std::find_if(_holds.begin(), _holds.end(), [&](Hold const& known) { return known.Held == guid && known.Holder == holder->GetGUID(); });
                if (hold == _holds.end())
                {
                    _holds.push_back({ holder->GetGUID(), guid, now });
                    hold = std::prev(_holds.end());
                }
                hold->Seen = now;
                hold->Carried |= Carries(guid);
                _chains.Note(holder->GetGUID().GetRawValue(), guid.GetRawValue(), effect->GetId(), now);
            }
        }
    });

    for (Hold& hold : _holds)
    {
        uint32 const lasted = std::min(hold.Seen - hold.Began, _numbers.ControlLongMs);
        bool const over = last || now - hold.Seen > _numbers.ControlGapMs;
        if (hold.Told || lasted < _numbers.ControlFromMs || (!over && lasted < _numbers.ControlLongMs))
            continue;

        hold.Told = true;
        Player const* const holder = FindPlayer(hold.Holder);
        Player const* const held = FindPlayer(hold.Held);
        if (!holder || !held || !_bg->IsPlayerInBattleground(hold.Holder) || !_bg->IsPlayerInBattleground(hold.Held))
            continue;

        PlayScore::Moment moment = MomentOf(PlayScore::Deed::HardControl, holder, held, _numbers.NearYards);
        moment.Time = hold.Began + lasted / 2;
        moment.HeldMs = lasted;
        moment.TargetCarried = hold.Carried;
        _judge.Add(moment);
    }

    std::erase_if(_holds, [&](Hold const& hold) { return now - hold.Seen > _numbers.ControlGapMs; });

    for (PlayScore::Chains::Link const& link : _chains.Take(now))
    {
        ObjectGuid const holderGuid(link.Holder);
        ObjectGuid const heldGuid(link.Held);
        Player const* const holder = FindPlayer(holderGuid);
        Player const* const held = FindPlayer(heldGuid);
        if (!holder || !held || !_bg->IsPlayerInBattleground(holderGuid) || !_bg->IsPlayerInBattleground(heldGuid))
            continue;

        PlayScore::Moment moment = MomentOf(PlayScore::Deed::ControlChain, holder, held, _numbers.NearYards);
        moment.Time = link.Time;
        _judge.Add(moment);
    }
}

void BattlegroundPlay::OnEffort(PlayScore::Deed what, Player const* player, Player const* target, uint32 amount)
{
    if (!_writing || !target->GetMaxHealth())
        return;

    Spent const spent(_measure, _cost.Tick);
    uint64 const star = player->GetGUID().GetRawValue();
    auto effort = std::find_if(_efforts.begin(), _efforts.end(), [&](Effort const& known) { return known.Done.Star == star && known.Done.What == what; });
    if (effort == _efforts.end())
    {
        effort = _efforts.insert(_efforts.end(), Effort());
        effort->Began = Now();
        effort->Done.What = what;
        effort->Done.Star = star;
        effort->Done.StarIsBot = _bg->IsBotParticipantSession(player->GetSession());
    }

    effort->Done.Time = Now();
    effort->Done.Amount += amount;
    effort->Done.Bars += float(amount) / float(target->GetMaxHealth());
    if (amount > effort->Hardest)
    {
        effort->Hardest = amount;
        effort->Done.Target = target->GetGUID().GetRawValue();
        effort->Done.TargetIsBot = _bg->IsBotParticipantSession(target->GetSession());
    }
}

void BattlegroundPlay::NoteEfforts(bool last)
{
    uint32 const now = Now();
    std::erase_if(_efforts, [&](Effort const& effort)
    {
        if (!last && now - effort.Began < _numbers.EffortMs)
            return false;
        _judge.Add(effort.Done);
        return true;
    });
}

void BattlegroundPlay::OnScore(Player const* player, uint32 type)
{
    if (!_writing)
        return;

    Spent const spent(_measure, _cost.Tick);
    switch (type)
    {
        case SCORE_FLAG_CAPTURES:
            _judge.Add(MomentOf(PlayScore::Deed::Capture, player, nullptr, _numbers.ContestedYards));
            for (Handoff const& handoff : _handoffs)
            {
                if (handoff.Receiver != player->GetGUID() || Now() - handoff.Done.Time > _numbers.HandoffScoredMs)
                    continue;

                PlayScore::Moment scored = handoff.Done;
                scored.What = PlayScore::Deed::HandoffScored;
                scored.Time = Now();
                scored.HeldMs = 0;
                _judge.Add(scored);
            }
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

void BattlegroundPlay::Keep(PlayScore::Play const& play)
{
    PlayClip::Request request;
    request.From = play.From;
    request.To = play.To;
    request.Star = play.Star;
    request.Target = play.Target;
    request.Reason = uint8(play.Why);
    request.Value = uint16(std::min(play.Value, uint32(UINT16_MAX)));
    request.Carried = _bg->GetTypeID(true) == BATTLEGROUND_TOK ? 1 : 0;
    // Whom they were hitting or healing meanwhile only matters where that is all there is.
    bool const effort = play.Why == PlayScore::Reason::Damage || play.Why == PlayScore::Reason::Healing;
    for (PlayScore::Moment const& moment : play.Moments)
        if (moment.Target && (effort || (moment.What != PlayScore::Deed::Damage && moment.What != PlayScore::Deed::Healing)))
            request.Keys.emplace_back(moment.Time, moment.Target);

    uint16 const serial = uint16(++_serial);
    PlayClip::Bytes clip;
    uint64 took = 0;
    {
        Spent const spent(_measure, took);
        clip = PlayClip::Cut(_pages, _people, request, serial);
    }
    ++_cost.Cuts;
    _cost.CutMost = std::max(_cost.CutMost, took);
    if (clip.empty())
    {
        TC_LOG_DEBUG("bg.battleground", "Play of the Game: map {} instance {} has no recording of {} to {} ms.", _bg->GetMapId(),
            _bg->GetInstanceID(), play.From, play.To);
        return;
    }

    TC_LOG_DEBUG("bg.battleground", "Play of the Game: map {} instance {}, {} points for {} (reason {}, {} deeds), {} bytes.", _bg->GetMapId(),
        _bg->GetInstanceID(), play.Points, ObjectGuid(play.Star).ToString(), uint32(play.Why), play.Moments.size(), clip.size());
    _clip = std::move(clip);
    _clipSerial = serial;
    _clipLength = play.To - std::max(play.From, _pages.front().Time);
}

uint32 BattlegroundPlay::End()
{
    if (_over)
        return 0;

    uint32 length = 0;
    {
        Spent const spent(_measure, _cost.Tick);
        if (_writing)
        {
            // The moment that decided it, before the dead are raised and everybody is healed.
            Sample();
            NoteHolds(true);
            NoteEfforts(true);
            _judge.EndMatch(Now(), _bg->isArena());
            if (std::optional<PlayScore::Play> const play = _judge.TakeLast(Now()))
                Keep(*play);
        }
        _over = true;
        SetWriting(false);
        Forget();
        if (!_clip.empty() && _enabled)
            length = SendCard();
    }

    if (_measure)
    {
        CountOwn();
        _cost.Length = Now();
        _cost.Players = _bg->GetPlayersSize();
        EachPlayer(_bg, [&](Player const* player)
        {
            if (_bg->IsPlayerInBattleground(player->GetGUID()) && !_bg->IsBotParticipantSession(player->GetSession()))
                ++_cost.People;
        });
        if (!_packer)
            Report();
    }
    return length;
}

// In front of everything else the end of the match has to say: the client's screen goes black before the scoreboard is up.
uint32 BattlegroundPlay::SendCard()
{
    PlayClip::Bytes const card = PlayClip::Card(_clip, _clipSerial);
    if (card.empty())
        return 0;

    WorldPacket packet(SMSG_PROFILEDATA_RESPONSE, card.size());
    packet.append(card.data(), card.size());
    EachPlayer(_bg, [&](Player const* player)
    {
        if (!player->ShowsPlays())
            return;
        player->SendDirectMessage(&packet);
        _receivers.push_back(player->GetGUID());
        TC_LOG_DEBUG("bg.battleground", "Play of the Game: map {} instance {} goes to {}.", _bg->GetMapId(), _bg->GetInstanceID(), player->GetName());
    });

    TC_LOG_INFO("bg.battleground", "Play of the Game: map {} instance {}, {} points, {} bytes to {} players.", _bg->GetMapId(),
        _bg->GetInstanceID(), _judge.Best(), _clip.size(), _receivers.size());
    if (_receivers.empty())
        return 0;

    _cost.Clip = uint32(_clip.size());
    _packer = std::make_unique<PlayClip::Packer>(std::exchange(_clip, {}), _clipSerial);
    _nextPiece = Now();
    return TitleMs + _clipLength + OutroMs;
}

// Whoever has left the map meanwhile is not bothered with the rest.
void BattlegroundPlay::SendPieces()
{
    uint32 const now = Now();
    for (uint32 sent = 0; sent < PiecesAtOnce && int32(now - _nextPiece) >= 0; ++sent, _nextPiece += PieceMs)
    {
        bool const ready = _packer->Next(PackBytes);
        if (ready)
        {
            WorldPacket packet(SMSG_PROFILEDATA_RESPONSE, _packer->Piece().size());
            packet.append(_packer->Piece().data(), _packer->Piece().size());
            EachPlayer(_bg, [&](Player const* player)
            {
                if (std::find(_receivers.begin(), _receivers.end(), player->GetGUID()) != _receivers.end())
                    player->SendDirectMessage(&packet);
            });
        }
        if (_packer->Done())
        {
            _cost.Packed = uint32(_packer->Sent());
            _cost.Pieces = _packer->Count();
            _cost.Sending = now - _cost.Length;
            _packer.reset();
            return;
        }
        if (!ready)
            return;
    }
}

void BattlegroundPlay::CountOwn()
{
    _cost.Own += _cost.Tick;
    _cost.OwnMost = std::max(_cost.OwnMost, _cost.Tick);
    if (_cost.Tick > 1000000)
        ++_cost.OwnLong;
    _cost.Tick = 0;
}

void BattlegroundPlay::Count(Clock::time_point mapBegan)
{
    uint64 const map = Since(mapBegan);
    ++_cost.Ticks;
    _cost.Map += map;
    _cost.MapMost = std::max(_cost.MapMost, map);
    CountOwn();

    // With every new page: how much there is of it all.
    if (!_writing || _pages.back().Time == _cost.PageSeen)
        return;

    if (_cost.PageSeen)
        _cost.Recorded += _pages.back().Time - _cost.PageSeen;
    _cost.PageSeen = _pages.back().Time;

    auto const ofActor = [](PlayClip::Actor const& actor)
    {
        return uint64(sizeof(actor) + actor.Movement.capacity() + actor.Fields.capacity() * sizeof(actor.Fields[0]) + actor.Auras.capacity());
    };
    uint64 bytes = sizeof(*this) + _clip.capacity();
    for (PlayClip::Page const& page : _pages)
    {
        bytes += sizeof(page) + page.Data.capacity() + page.Events.capacity() * sizeof(PlayClip::Event);
        for (PlayClip::Actor const& actor : page.Actors)
            bytes += ofActor(actor);
    }
    for (PlayClip::Actor const& actor : _spareActors)
        bytes += ofActor(actor);
    for (auto const& [guid, track] : _tracks)
        bytes += 32 + sizeof(track) + track.Values.capacity() * sizeof(uint32);
    for (auto const& [guid, area] : _areas)
        bytes += 32 + ofActor(area);
    _cost.Memory = std::max(_cost.Memory, bytes);
}

void BattlegroundPlay::Report() const
{
    auto const ms = [](uint64 nanoseconds) { return double(nanoseconds) / 1000000.0; };
    uint32 const ticks = std::max(_cost.Ticks, 1u);
    float const seconds = std::max(float(_cost.Recorded) / 1000.f, 1.f);
    TC_LOG_INFO("server.play", "Play of the Game {}, map {} instance {}: {} participants, {} of them people, {} s, {} of them recorded. "
        "The map's updates: {}, {:.3f} ms on average, {:.2f} ms at most. The recorder's part: {:.4f} ms on average, {:.2f} ms at most, {} times over 1 ms; "
        "{:.0f} packets and {:.1f} KB a second; {} clips cut, {:.2f} ms at most; {} KB of memory at most.", _enabled ? "on" : "off", _bg->GetMapId(),
        _bg->GetInstanceID(), _cost.Players, _cost.People, _cost.Length / 1000, _cost.Recorded / 1000, _cost.Ticks, ms(_cost.Map) / ticks, ms(_cost.MapMost),
        ms(_cost.Own) / ticks, ms(_cost.OwnMost), _cost.OwnLong, float(_cost.Packets) / seconds, float(_cost.PacketBytes) / 1024.f / seconds, _cost.Cuts,
        ms(_cost.CutMost), _cost.Memory / 1024);
    if (_cost.Pieces)
        TC_LOG_INFO("server.play", "Play of the Game, map {} instance {}: a clip of {} KB went out as {} KB in {} pieces within {} ms, to {} players; "
            "{:.2f} ms of work, {:.2f} ms at most at once.", _bg->GetMapId(), _bg->GetInstanceID(), _cost.Clip / 1024, _cost.Packed / 1024, _cost.Pieces,
            _cost.Sending, _receivers.size(), ms(_cost.Pack), ms(_cost.PackMost));
}

// ---------------------------------------------------------------------------------------------------------------------
// Counted in every match, whether or not there is a recorder.

namespace
{
    constexpr PlayScore::Numbers DeedNumbers{};
}

void Battleground::NoteHeal(Unit const* healer, Player const* victim, uint32 gain)
{
    if (GetStatus() != STATUS_IN_PROGRESS || !victim->IsAlive() || !victim->IsInCombat() || !victim->GetMaxHealth())
        return;

    float const share = 100.f / float(victim->GetMaxHealth());
    float const before = (float(victim->GetHealth()) - float(gain)) * share;
    if (before > DeedNumbers.SaveHealthPct || float(gain) * share < DeedNumbers.SaveGainPct || !CountsDeeds(this))
        return;

    // A totem or a pet heals for whoever it belongs to.
    Player const* const player = healer->GetCharmerOrOwnerPlayerOrPlayerItself();
    if (!player || player == victim || !AreTeammates(player->GetGUID(), victim->GetGUID()))
        return;

    // Once in a while for each of them.
    ObjectGuid const guid = victim->GetGUID();
    if (std::any_of(m_ClutchHeals.begin(), m_ClutchHeals.end(), [&](ClutchHeal const& heal) { return heal.Victim == guid; }))
        return;

    m_ClutchHeals.push_back({ player->GetGUID(), guid, GameTime::GetGameTimeMS(), false,
        m_Play ? m_Play->SaveBy(player, victim, std::max(before, 0.f)) : PlayScore::Moment() });
}

void Battleground::SettleClutchHeals(bool last)
{
    if (m_ClutchHeals.empty())
        return;

    uint32 const now = GameTime::GetGameTimeMS();
    for (ClutchHeal& heal : m_ClutchHeals)
    {
        if (heal.Settled || (!last && now - heal.Time < DeedNumbers.SaveSurviveMs))
            continue;

        heal.Settled = true;
        Player const* const victim = FindBgMap() ? ObjectAccessor::GetPlayer(FindBgMap(), heal.Victim) : nullptr;
        if (!victim || !victim->IsAlive() || !IsPlayerInBattleground(heal.Victim))
            continue;

        if (auto const itr = PlayerScores.find(heal.Healer.GetCounter()); itr != PlayerScores.end())
            ++itr->second->ClutchHeals;
        if (m_Play)
            m_Play->OnSaved(heal.Done);
    }

    if (last)
        m_ClutchHeals.clear();
    else
        std::erase_if(m_ClutchHeals, [&](ClutchHeal const& heal) { return now - heal.Time >= DeedNumbers.SaveAgainMs; });
}

void Battleground::NoteInterrupt(Unit const* caster, Player const* target, bool wasHeal)
{
    if (GetStatus() != STATUS_IN_PROGRESS || !IsPlayerInBattleground(target->GetGUID()) || !CountsDeeds(this))
        return;

    // A pet's is its owner's.
    Player const* const player = caster->GetCharmerOrOwnerPlayerOrPlayerItself();
    if (!player || player == target || !IsPlayerInBattleground(player->GetGUID()) || AreTeammates(player->GetGUID(), target->GetGUID()))
        return;

    if (auto const itr = PlayerScores.find(player->GetGUID().GetCounter()); itr != PlayerScores.end())
        ++itr->second->Interrupts;
    if (m_Play)
        m_Play->OnInterrupt(player, target, wasHeal);
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
    Battleground* MatchOf(WorldObject const* object)
    {
        Map const* const map = object->FindMap();
        BattlegroundMap const* const bgMap = map ? map->ToBattlegroundMap() : nullptr;
        return bgMap ? const_cast<BattlegroundMap*>(bgMap)->GetBG() : nullptr;
    }

    BattlegroundPlay* RecorderOf(WorldObject const* object)
    {
        Battleground* const bg = MatchOf(object);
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
    Player const* const healed = victim->ToPlayer();
    Battleground* const bg = healed ? MatchOf(healed) : nullptr;
    if (!bg)
        return;

    bg->NoteHeal(healer, healed, gain);

    // Not what is done about it after a fight. A totem or a pet heals for whoever it belongs to.
    BattlegroundPlay* const play = bg->GetPlay();
    Player const* const player = play && healed->IsInCombat() ? healer->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    if (player && bg->IsPlayerInBattleground(player->GetGUID()) && bg->IsPlayerInBattleground(healed->GetGUID())
        && (player == healed || bg->AreTeammates(player->GetGUID(), healed->GetGUID())))
        play->OnEffort(PlayScore::Deed::Healing, player, healed, gain);
}

void PlayOfTheGame::Damage(Player const* attacker, Unit const* victim, uint32 damage)
{
    Player const* const hurt = victim->ToPlayer();
    Battleground* const bg = hurt && hurt != attacker ? MatchOf(hurt) : nullptr;
    if (bg && bg->GetPlay() && bg->IsPlayerInBattleground(attacker->GetGUID()) && bg->IsPlayerInBattleground(hurt->GetGUID())
        && !bg->AreTeammates(attacker->GetGUID(), hurt->GetGUID()))
        bg->GetPlay()->OnEffort(PlayScore::Deed::Damage, attacker, hurt, std::min(damage, hurt->GetHealth()));
}

void PlayOfTheGame::Interrupt(Unit const* caster, Unit const* target, SpellInfo const* spell)
{
    if (Player const* interrupted = target->ToPlayer())
        if (Battleground* bg = MatchOf(interrupted))
            bg->NoteInterrupt(caster, interrupted, IsHeal(spell));
}

void PlayOfTheGame::Vanished(Unit const* caster, Unit* target, SpellInfo const* spell, uint32 damage, bool crit)
{
    Player const* const vanished = target->ToPlayer();
    Battleground* const bg = vanished ? MatchOf(vanished) : nullptr;
    // A pet's hit is its owner's.
    Player const* const attacker = bg && bg->GetPlay() ? caster->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    if (!attacker || attacker == vanished || !bg->IsPlayerInBattleground(attacker->GetGUID()) || !bg->IsPlayerInBattleground(vanished->GetGUID())
        || bg->AreTeammates(attacker->GetGUID(), vanished->GetGUID()))
        return;

    // About what it would have done. Not by way of Unit::CalculateSpellDamageTaken: that uses up absorbs and charges, and
    // nothing has hit anybody.
    if (Unit::IsDamageReducedByArmor(spell->GetSchoolMask(), spell))
        damage = Unit::CalcArmorReducedDamage(caster, target, damage, nullptr);
    if (crit)
        damage += spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE || spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED ? damage : damage / 2;
    bg->GetPlay()->OnVanished(vanished, attacker, damage);
}

void PlayOfTheGame::AfterMapUpdate(Battleground* bg, std::chrono::steady_clock::time_point began)
{
    std::shared_ptr<BattlegroundPlay>& play = bg->GetPlayHolder();
    bool const wanted = Wanted.load(std::memory_order_relaxed);
    if (!play)
    {
        if (!wanted || bg->GetStatus() != STATUS_IN_PROGRESS || !HasPlay(bg))
            return;
        play = std::make_shared<BattlegroundPlay>(bg);
    }
    if (wanted || play->IsOver())
        play->Tick(began);
    if (play->IsDone() || (!wanted && !play->IsOver()))
        play.reset();                                       // sent, or switched off meanwhile
}

void PlayOfTheGame::OnConfigLoad()
{
    _enabled = sConfigMgr->GetBoolDefault("Centurion.PlayOfTheGame.Enable", false);
    _minScore = uint32(std::max(sConfigMgr->GetIntDefault("Centurion.PlayOfTheGame.MinScore", 0), 0));
    _measuring = sConfigMgr->GetBoolDefault("Centurion.PlayOfTheGame.Measure", false);
    Wanted = _enabled || _measuring;
}

void PlayOfTheGame::HandleRequest(Player* player, std::string_view argument)
{
    player->SetShowsPlays(argument == "1");
}

// How it went there: "<ms seen>:<ms from the card to the whole clip, -1: it never was>:<1: the interface was put away by
// force>:<why it ended>". Only for the log, and only while there can be one to see: words from a client.
void PlayOfTheGame::HandleEnd(Player* player, std::string_view argument)
{
    Battleground const* const bg = MatchOf(player);
    if (!bg || bg->GetStatus() != STATUS_WAIT_LEAVE)
        return;

    std::vector<std::string_view> const parts = Trinity::Tokenize(argument, ':', true);
    if (parts.size() != 4 || parts[3].empty() || parts[3].size() > 40
        || !std::all_of(parts[3].begin(), parts[3].end(), [](char letter) { return letter == ' ' || (letter >= 'a' && letter <= 'z'); }))
        return;

    Optional<uint32> const seen = Trinity::StringTo<uint32>(parts[0]);
    Optional<int32> const whole = Trinity::StringTo<int32>(parts[1]);
    if (!seen || !whole)
        return;

    TC_LOG_INFO("bg.battleground", "Play of the Game: map {} instance {}, {} saw {} ms of it: {}. Clip whole {} ms after the card{}.", bg->GetMapId(),
        bg->GetInstanceID(), player->GetName(), *seen, parts[3], *whole, parts[2] == "1" ? ", interface put away by force in combat" : "");
}
