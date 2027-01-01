/*
 * Centurion: saved arena replays as something the screen over the Gurubashi Arena can show, see custom_arena_film.h.
 *
 * A replay is what two of its players were sent, so this reads the realm's own packets back: who is there and what he wears
 * (object updates), where everybody goes, casts, swings, auras and who hurt whom. What it does not know it skips.
 *
 * Their length and who was in them is in arena_screen_replay in the characters database: a replay must be unpacked to know
 * it, and is only once.
 */

#include "custom_arena_film.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "Log.h"
#include "Map.h"
#include "Opcodes.h"
#include "SpellAuraDefines.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Timer.h"
#include "UnitDefines.h"
#include "UpdateData.h"
#include "UpdateFields.h"
#include "Player.h"
#include "Util.h"
#include "VMapManager2.h"
#include "World.h"
#include "MoveSplineFlag.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <zlib.h>

bool (*ArenaTape::Read)(std::string const& contents, ArenaTape::Tape& tape) = nullptr;

namespace
{
    constexpr uint32 SHORTEST_MS = 20 * IN_MILLISECONDS;    // what ended sooner is nothing to look at
    constexpr uint32 MOST_LISTED = 50;
    constexpr uint32 REFRESH_MS = 60 * IN_MILLISECONDS;

    Position ReadPlace(ByteBuffer& data)
    {
        float x, y, z;
        data >> x >> y >> z;
        return Position(x, y, z);
    }

    ObjectGuid ReadGuid(ByteBuffer& data)
    {
        ObjectGuid guid;
        data >> guid.ReadAsPacked();
        return guid;
    }

    bool IsMovement(uint16 opcode)
    {
        switch (opcode)
        {
            case MSG_MOVE_START_FORWARD:
            case MSG_MOVE_START_BACKWARD:
            case MSG_MOVE_STOP:
            case MSG_MOVE_START_STRAFE_LEFT:
            case MSG_MOVE_START_STRAFE_RIGHT:
            case MSG_MOVE_STOP_STRAFE:
            case MSG_MOVE_JUMP:
            case MSG_MOVE_START_TURN_LEFT:
            case MSG_MOVE_START_TURN_RIGHT:
            case MSG_MOVE_STOP_TURN:
            case MSG_MOVE_START_PITCH_UP:
            case MSG_MOVE_START_PITCH_DOWN:
            case MSG_MOVE_STOP_PITCH:
            case MSG_MOVE_SET_RUN_MODE:
            case MSG_MOVE_SET_WALK_MODE:
            case MSG_MOVE_TELEPORT:
            case MSG_MOVE_FALL_LAND:
            case MSG_MOVE_START_SWIM:
            case MSG_MOVE_STOP_SWIM:
            case MSG_MOVE_SET_RUN_SPEED:
            case MSG_MOVE_SET_RUN_BACK_SPEED:
            case MSG_MOVE_SET_WALK_SPEED:
            case MSG_MOVE_SET_SWIM_SPEED:
            case MSG_MOVE_SET_SWIM_BACK_SPEED:
            case MSG_MOVE_SET_TURN_RATE:
            case MSG_MOVE_SET_FACING:
            case MSG_MOVE_SET_PITCH:
            case MSG_MOVE_ROOT:
            case MSG_MOVE_UNROOT:
            case MSG_MOVE_HEARTBEAT:
            case MSG_MOVE_KNOCK_BACK:
            case MSG_MOVE_FEATHER_FALL:
            case MSG_MOVE_WATER_WALK:
            case MSG_MOVE_HOVER:
                return true;
            default:
                return false;
        }
    }

    // The names here have two parts; the first is what people call each other.
    std::string FirstName(std::string const& name)
    {
        return name.substr(0, name.find(' '));
    }

    uint32 Tile(float x, float y)
    {
        // As Map::GetGrid does it.
        int32 const gx = int32(CENTER_GRID_ID - x / SIZE_OF_GRIDS);
        int32 const gy = int32(CENTER_GRID_ID - y / SIZE_OF_GRIDS);
        return uint32(std::clamp<int32>(gx, 0, MAX_NUMBER_OF_GRIDS - 1)) * MAX_NUMBER_OF_GRIDS + uint32(std::clamp<int32>(gy, 0, MAX_NUMBER_OF_GRIDS - 1));
    }
}

// ---------------------------------------------------------------- somebody on it

float ArenaFilm::Somebody::Scale() const
{
    uint32 const bits = Value(OBJECT_FIELD_SCALE_X);
    float scale;
    std::memcpy(&scale, &bits, sizeof(scale));
    return std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
}

bool ArenaFilm::Somebody::OnStage() const
{
    return There && (!Plays || !(Value(PLAYER_FLAGS) & PLAYER_FLAGS_GHOST));
}

bool ArenaFilm::Somebody::Alive() const
{
    return Value(UNIT_FIELD_HEALTH) > 0;
}

// ---------------------------------------------------------------- where everybody goes

namespace
{
    constexpr uint32 WALKS = MOVEMENTFLAG_FORWARD | MOVEMENTFLAG_BACKWARD | MOVEMENTFLAG_STRAFE_LEFT | MOVEMENTFLAG_STRAFE_RIGHT | MOVEMENTFLAG_FALLING;
    constexpr float GRAVITY = 19.29110527f;
    constexpr uint32 LOST_MS = 1500;                        // without news for longer: he was out of sight
    constexpr float FASTEST = 60.0f;                        // yards a second

    float TurnTo(float from, float to, float part)
    {
        float way = Position::NormalizeOrientation(to - from);
        if (way > float(M_PI))
            way -= 2.0f * float(M_PI);
        return Position::NormalizeOrientation(from + way * part);
    }
}

// A client tells where it is when it starts, turns and stops, and twice a second in between. All of it is known here, so
// nobody has to wait for the next news: he is on his way to where he will be.
ArenaFilm::Step ArenaFilm::Between(Track const& track, uint32 ms)
{
    auto const& steps = track.Steps;
    auto const next = std::upper_bound(steps.begin(), steps.end(), ms, [](uint32 value, Step const& step) { return value < step.Ms; });
    if (next == steps.begin())
        return steps.front();

    Step step = *std::prev(next);
    if (next == steps.end() || next->Leaps)
        return step;

    uint32 const all = next->Ms - step.Ms;
    float const away = step.At.GetExactDist(next->At);
    bool const goes = step.Led || (step.Moves & WALKS);
    // Who stood still and is elsewhere left late rather than slowly.
    uint32 const takes = goes && all <= LOST_MS ? all : std::min<uint32>(all, uint32(away / 7.0f * IN_MILLISECONDS) + 1);
    if (away > 9.0f && away * IN_MILLISECONDS > FASTEST * takes)
        return step;

    uint32 const left = next->Ms - ms;
    float const facing = step.Led ? step.At.GetOrientation()
        : TurnTo(step.At.GetOrientation(), next->At.GetOrientation(), left >= std::min<uint32>(all, 500) ? 0.0f : 1.0f - float(left) / std::min<uint32>(all, 500));
    float const part = left >= takes ? 0.0f : 1.0f - float(left) / takes;
    float z = step.At.GetPositionZ() + (next->At.GetPositionZ() - step.At.GetPositionZ()) * part;
    if ((step.Moves & MOVEMENTFLAG_FALLING) && !step.Led && all <= LOST_MS)
    {
        // The way of a jump; what it misses the next place by is spread over it.
        auto const flight = [&step](uint32 time)
        {
            float const t = float(time) / IN_MILLISECONDS;
            return step.At.GetPositionZ() + step.Up * t - GRAVITY * t * t / 2.0f;
        };
        z = flight(ms - step.Ms) + (next->At.GetPositionZ() - flight(all)) * part;
    }
    step.At.Relocate(step.At.GetPositionX() + (next->At.GetPositionX() - step.At.GetPositionX()) * part,
        step.At.GetPositionY() + (next->At.GetPositionY() - step.At.GetPositionY()) * part, z, facing);
    return step;
}

ArenaFilm::Step ArenaFilm::Where(ObjectGuid guid) const
{
    auto const track = _tracks.find(guid);
    return track != _tracks.end() && !track->second.Steps.empty() ? Between(track->second, _now) : Step();
}

// What was to come on a path is no longer so when there is news.
void ArenaFilm::Put(ObjectGuid guid, Step step)
{
    Track& track = _tracks[guid];
    auto& steps = track.Steps;
    if (!steps.empty() && steps.back().Ms >= step.Ms)
    {
        Step now = Between(track, step.Ms);
        while (!steps.empty() && steps.back().Ms >= step.Ms)
            steps.pop_back();
        if (!step.Leaps && step.Ms && (steps.empty() || steps.back().Ms < step.Ms - 1))
        {
            now.Ms = step.Ms - 1;
            now.Led = false;
            steps.push_back(now);
        }
    }
    steps.push_back(step);
}

// Object::BuildMovementPacket, and what players' clients say of themselves.
void ArenaFilm::Moved(WorldPacket& packet)
{
    ObjectGuid const guid = ReadGuid(packet);
    if (!_scouts || !Known(guid))
        return;

    Step step;
    packet >> step.Moves;
    uint16 const more = packet.read<uint16>();
    uint32 const stamp = packet.read<uint32>();
    step.At = ReadPlace(packet);
    step.At.SetOrientation(packet.read<float>());
    step.Ms = _now;
    step.Leaps = packet.GetOpcode() == MSG_MOVE_TELEPORT;
    Track& track = _tracks[guid];
    switch (packet.GetOpcode())
    {
        // The realm says these, with the last place it knows: that is an old one while he runs.
        case MSG_MOVE_SET_RUN_SPEED:
        case MSG_MOVE_SET_RUN_BACK_SPEED:
        case MSG_MOVE_SET_WALK_SPEED:
        case MSG_MOVE_SET_SWIM_SPEED:
        case MSG_MOVE_SET_SWIM_BACK_SPEED:
        case MSG_MOVE_SET_TURN_RATE:
        case MSG_MOVE_ROOT:
        case MSG_MOVE_UNROOT:
        case MSG_MOVE_FEATHER_FALL:
        case MSG_MOVE_WATER_WALK:
        case MSG_MOVE_HOVER:
            if (!track.Steps.empty())
                return;
            break;
        case MSG_MOVE_TELEPORT:
            track.Timed = false;
            break;
        default:
        {
            // Both of those who were recorded were told.
            if (track.Timed && track.Stamp == stamp && !track.Steps.empty() && track.Steps.back().Moves == step.Moves && track.Steps.back().At.GetExactDist(step.At) < 0.01f)
                return;

            // His own clock knows better than the network when it was.
            int64 const late = int64(_now) - int64(stamp);
            track.Late = track.Timed && std::abs(late - track.Late) < 400 ? track.Late + (late - track.Late) / 8 : late;
            track.Timed = true;
            track.Stamp = stamp;
            step.Ms = uint32(std::max<int64>(int64(stamp) + track.Late, 0));
            // Two of his own do not change places.
            if (!track.Steps.empty() && !track.Steps.back().Led && track.Steps.back().Ms >= step.Ms && track.Steps.back().Ms < step.Ms + 400)
                step.Ms = track.Steps.back().Ms + 1;
            break;
        }
    }

    if (step.Moves & MOVEMENTFLAG_ONTRANSPORT)
    {
        ReadGuid(packet);
        packet.read_skip(4 * 4 + 4 + 1);
        if (more & MOVEMENTFLAG2_INTERPOLATED_MOVEMENT)
            packet.read_skip<uint32>();
    }
    if ((step.Moves & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING)) || (more & MOVEMENTFLAG2_ALWAYS_ALLOW_PITCHING))
        packet.read_skip<float>();
    uint32 const fell = packet.read<uint32>();
    if (step.Moves & MOVEMENTFLAG_FALLING)
        step.Up = -packet.read<float>() - GRAVITY * std::min<uint32>(fell, 5000) / IN_MILLISECONDS;
    Put(guid, step);
}

// ---------------------------------------------------------------- the film

ArenaFilm::ArenaFilm(ArenaTape::Tape&& tape, uint32 mapId, std::vector<uint64> const& winners, uint32 seconds, std::string const& dataPath)
    : _mapId(mapId), _winners(winners), _tape(std::move(tape))
{
    if (!_tape.Frames.empty())
        _length = _tape.Frames.back().Ms;
    if (seconds && _length + LAST_LOOK_MS > seconds * IN_MILLISECONDS)
        _begins = _length + LAST_LOOK_MS - seconds * IN_MILLISECONDS;

    Assemble();

    std::string sides[2];
    for (ArenaTape::Who const& who : _tape.People)
    {
        ArenaTape::Who const& is = _everybody[who.Guid].Is;
        std::string& side = sides[is.Team == ALLIANCE ? 0 : 1];
        side += (side.empty() ? "" : ", ") + FirstName(is.Name);
    }
    // In a solo shuffle everybody is on another side in the next round.
    bool const shuffled = std::any_of(_tape.Changes.begin() + _change, _tape.Changes.end(), [this](ArenaTape::Who const& later)
    {
        Somebody const* one = Find(later.Guid);
        return one && one->Plays && one->Is.Team != later.Team;
    });
    if (sides[0].empty() || sides[1].empty())
        _names = sides[0] + sides[1];
    else if (shuffled)
        _names = "Shuffle: " + sides[0] + ", " + sides[1];
    else
        _names = sides[0] + " vs " + sides[1];

    LoadArena(dataPath);
    Scout();
    Run(_begins);
    _events.clear();
}

// Everybody as he was when the gates opened.
void ArenaFilm::Assemble()
{
    _everybody.clear();
    _lastHurt.clear();
    _events.clear();
    _frame = _change = 0;
    _now = 0;
    for (ArenaTape::Who const& who : _tape.People)
    {
        Somebody& one = _everybody[who.Guid];
        one.Guid = who.Guid;
        one.Is = who;
        one.Plays = true;
    }
    for (; _change < _tape.Changes.size() && !_tape.Changes[_change].Ms; ++_change)
        if (Somebody* one = Known(_tape.Changes[_change].Guid))
            one->Is = _tape.Changes[_change];
}

// Goes through all of it once to learn the ways of everybody, and back to the beginning.
void ArenaFilm::Scout()
{
    _scouts = true;
    Run(std::numeric_limits<uint32>::max());
    _scouts = false;
    Assemble();
}

ArenaFilm::~ArenaFilm() = default;

// The pieces of the map they set foot on.
void ArenaFilm::LoadArena(std::string const& dataPath)
{
    _walls = std::make_unique<VMAP::VMapManager2>();
    for (ArenaTape::Frame& frame : _tape.Frames)
    {
        if (!IsMovement(frame.Packet.GetOpcode()))
            continue;

        try
        {
            frame.Packet.rpos(0);
            ReadGuid(frame.Packet);
            frame.Packet.read_skip(4 + 2 + 4);
            Position const at = ReadPlace(frame.Packet);
            uint32 const tile = Tile(at.GetPositionX(), at.GetPositionY());
            auto const [place, fresh] = _ground.try_emplace(tile);
            if (!fresh)
                continue;

            uint32 const gx = tile / MAX_NUMBER_OF_GRIDS;
            uint32 const gy = tile % MAX_NUMBER_OF_GRIDS;
            place->second = std::make_unique<GridMap>();
            if (!place->second->loadData(Trinity::StringFormat("{}maps/{:03}{:02}{:02}.map", dataPath, _mapId, gx, gy).c_str()))
                place->second.reset();
            _walls->loadMap((dataPath + "vmaps").c_str(), _mapId, int(gx), int(gy));
        }
        catch (ByteBufferException const&)
        {
        }
    }
}

bool ArenaFilm::InView(Position const& from, Position const& to) const
{
    return _walls->isInLineOfSight(_mapId, from.GetPositionX(), from.GetPositionY(), from.GetPositionZ(), to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(),
        VMAP::ModelIgnoreFlags::Nothing);
}

// As Map::GetHeight.
float ArenaFilm::Height(float x, float y, float z) const
{
    float ground = VMAP_INVALID_HEIGHT_VALUE;
    if (auto const tile = _ground.find(Tile(x, y)); tile != _ground.end() && tile->second)
        if (float const height = tile->second->getHeight(x, y); z >= height - GROUND_HEIGHT_TOLERANCE)
            ground = height;

    float const floor = _walls->getHeight(_mapId, x, y, z, DEFAULT_HEIGHT_SEARCH);
    return floor > INVALID_HEIGHT ? std::max(floor, ground) : ground;
}

std::string ArenaFilm::Winners() const
{
    std::string names;
    uint32 count = 0;
    for (ArenaTape::Who const& who : _tape.People)
        if (std::find(_winners.begin(), _winners.end(), who.Guid.GetRawValue()) != _winners.end())
        {
            names += (names.empty() ? "" : ", ") + FirstName(_everybody.at(who.Guid).Is.Name);
            ++count;
        }

    return !count || count == _tape.People.size() ? std::string() : names + (count > 1 ? " win!" : " wins!");
}

ArenaFilm::Somebody const* ArenaFilm::Find(ObjectGuid guid) const
{
    auto const one = _everybody.find(guid);
    return one != _everybody.end() ? &one->second : nullptr;
}

ArenaFilm::Somebody* ArenaFilm::Known(ObjectGuid guid)
{
    auto const one = _everybody.find(guid);
    return one != _everybody.end() ? &one->second : nullptr;
}

ArenaFilm::Somebody const* ArenaFilm::OwnerOf(Somebody const& animal) const
{
    for (uint32 field : { uint32(UNIT_FIELD_SUMMONEDBY), uint32(UNIT_FIELD_CREATEDBY) })
        if (Somebody const* owner = Find(animal.GuidAt(field)); owner && owner->Plays)
            return animal.Guid.IsPet() || owner->GuidAt(UNIT_FIELD_SUMMON) == animal.Guid ? owner : nullptr;

    return nullptr;
}

void ArenaFilm::Run(uint32 ms)
{
    for (; _frame < _tape.Frames.size() && _tape.Frames[_frame].Ms <= ms; ++_frame)
    {
        ArenaTape::Frame& frame = _tape.Frames[_frame];
        _now = frame.Ms;
        for (; _change < _tape.Changes.size() && _tape.Changes[_change].Ms <= _now; ++_change)
            if (Somebody* one = Known(_tape.Changes[_change].Guid))
                one->Is = _tape.Changes[_change];

        // One that is not as expected costs what was in it, nothing else.
        try
        {
            frame.Packet.rpos(0);
            Play(frame.Packet);
        }
        catch (ByteBufferException const&)
        {
        }
    }
    if (!_scouts)
        _now = std::max(_now, ms);
}

void ArenaFilm::Play(WorldPacket& packet)
{
    uint16 const opcode = packet.GetOpcode();
    if (IsMovement(opcode))
    {
        Moved(packet);
        return;
    }

    switch (opcode)
    {
        case SMSG_UPDATE_OBJECT:
            Update(packet);
            break;
        case SMSG_COMPRESSED_UPDATE_OBJECT:
        {
            uint32 const size = packet.read<uint32>();
            if (size < 5 || size > 0x400000 || packet.rpos() >= packet.size())
                break;

            std::vector<uint8> plain(size);
            uLongf length = size;
            if (uncompress(plain.data(), &length, packet.contents() + packet.rpos(), uLong(packet.size() - packet.rpos())) != Z_OK || length != size)
                break;

            ByteBuffer data(size);
            data.append(plain.data(), plain.size());
            Update(data);
            break;
        }
        case SMSG_DESTROY_OBJECT:
            // Whoever plays only got out of the sight of one of the two who were recorded.
            if (Somebody* who = Known(ObjectGuid(packet.read<uint64>())); who && !who->Plays)
                who->There = false;
            break;
        case SMSG_MONSTER_MOVE:
            Walk(packet);
            break;
        case SMSG_SPELL_START:
        case SMSG_SPELL_GO:
            SpellPacket(packet);
            break;
        case SMSG_SPELL_FAILURE:
        case SMSG_SPELL_FAILED_OTHER:
            if (Somebody* who = Known(ReadGuid(packet)))
            {
                packet.read_skip<uint8>();
                if (who->Casts.Spell == packet.read<uint32>())
                    who->Casts = Cast();
            }
            break;
        case SMSG_SPELL_DELAYED:
            if (Somebody* who = Known(ReadGuid(packet)); who && who->Casts.Spell)
                who->Casts.Ends += packet.read<uint32>();
            break;
        case MSG_CHANNEL_START:
            if (Somebody* who = Known(ReadGuid(packet)))
            {
                uint32 const spell = packet.read<uint32>();
                uint32 const duration = packet.read<uint32>();
                who->Casts = { spell, true, _now + duration, who->Casts.Spell == spell ? who->Casts.Target : who->GuidAt(UNIT_FIELD_CHANNEL_OBJECT) };
            }
            break;
        case MSG_CHANNEL_UPDATE:
            if (Somebody* who = Known(ReadGuid(packet)); who && who->Casts.Channels)
            {
                if (uint32 const left = packet.read<uint32>())
                    who->Casts.Ends = _now + left;
                else
                    who->Casts = Cast();
            }
            break;
        case SMSG_AURA_UPDATE:
        case SMSG_AURA_UPDATE_ALL:
            AuraPacket(packet);
            break;
        case SMSG_ATTACKERSTATEUPDATE:
        {
            uint32 const how = packet.read<uint32>();
            ObjectGuid const attacker = ReadGuid(packet);
            ObjectGuid const victim = ReadGuid(packet);
            _events.push_back({ Event::SWING, attacker, victim, 0, (how & HITINFO_OFFHAND) != 0 });
            if (packet.read<uint32>())
                Hurt(attacker, victim);
            break;
        }
        case SMSG_SPELLNONMELEEDAMAGELOG:
        {
            ObjectGuid const victim = ReadGuid(packet);
            ObjectGuid const attacker = ReadGuid(packet);
            packet.read_skip<uint32>();
            if (packet.read<uint32>())
                Hurt(attacker, victim);
            break;
        }
        case SMSG_PERIODICAURALOG:
        {
            ObjectGuid const victim = ReadGuid(packet);
            ObjectGuid const attacker = ReadGuid(packet);
            packet.read_skip(4 + 4);
            uint32 const aura = packet.read<uint32>();
            if (aura == SPELL_AURA_PERIODIC_DAMAGE || aura == SPELL_AURA_PERIODIC_DAMAGE_PERCENT || aura == SPELL_AURA_PERIODIC_LEECH)
                Hurt(attacker, victim);
            break;
        }
        default:
            break;
    }
}

// What his animal does he has done.
void ArenaFilm::Hurt(ObjectGuid attacker, ObjectGuid victim)
{
    Somebody const* who = Find(attacker);
    if (who && !who->Plays)
        for (uint32 field : { uint32(UNIT_FIELD_SUMMONEDBY), uint32(UNIT_FIELD_CREATEDBY) })
            if (Somebody const* owner = Find(who->GuidAt(field)))
                who = owner;

    if (who && who->Plays && attacker != victim)
        _lastHurt[victim] = who->Guid;
}

// UpdateData::BuildPacket.
void ArenaFilm::Update(ByteBuffer& data)
{
    uint32 const blocks = data.read<uint32>();
    for (uint32 i = 0; i < blocks; ++i)
    {
        uint8 const type = data.read<uint8>();
        if (type == UPDATETYPE_OUT_OF_RANGE_OBJECTS || type == UPDATETYPE_NEAR_OBJECTS)
        {
            for (uint32 count = data.read<uint32>(); count; --count)
                if (Somebody* who = Known(ReadGuid(data)); who && !who->Plays && type == UPDATETYPE_OUT_OF_RANGE_OBJECTS)
                    who->There = false;
            continue;
        }

        ObjectGuid const guid = ReadGuid(data);
        if (type == UPDATETYPE_VALUES)
        {
            Values(data, Known(guid));
            continue;
        }
        if (type == UPDATETYPE_MOVEMENT)
        {
            Movement(data, Known(guid));
            continue;
        }

        uint8 const kind = data.read<uint8>();
        Somebody* who = Known(guid);
        if (!who && (kind == TYPEID_UNIT || kind == TYPEID_PLAYER))
        {
            who = &_everybody[guid];
            who->Guid = guid;
        }
        if (who)
        {
            who->There = true;
            who->Values.assign(PLAYER_END, 0);
        }
        Movement(data, who);
        // What is in it is how he is now, not how he died.
        Values(data, who);
    }
}

// Object::BuildMovementUpdate.
void ArenaFilm::Movement(ByteBuffer& data, Somebody* who)
{
    uint16 const flags = data.read<uint16>();
    if (flags & UPDATEFLAG_LIVING)
    {
        uint32 const moves = data.read<uint32>();
        uint16 const more = data.read<uint16>();
        data.read_skip<uint32>();
        Position at = ReadPlace(data);
        at.SetOrientation(data.read<float>());
        if (moves & MOVEMENTFLAG_ONTRANSPORT)
        {
            ReadGuid(data);
            data.read_skip(4 * 4 + 4 + 1);
            if (more & MOVEMENTFLAG2_INTERPOLATED_MOVEMENT)
                data.read_skip<uint32>();
        }
        if ((moves & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING)) || (more & MOVEMENTFLAG2_ALWAYS_ALLOW_PITCHING))
            data.read_skip<float>();
        data.read_skip<uint32>();
        if (moves & MOVEMENTFLAG_FALLING)
            data.read_skip(4 * 4);
        if (moves & MOVEMENTFLAG_SPLINE_ELEVATION)
            data.read_skip<float>();
        data.read_skip(9 * 4);

        Position to = at;
        int32 left = 0;
        if (moves & MOVEMENTFLAG_SPLINE_ENABLED)
        {
            // PacketBuilder::WriteCreate.
            uint32 const spline = data.read<uint32>();
            if (spline & Movement::MoveSplineFlag::Final_Angle)
                data.read_skip<float>();
            else if (spline & Movement::MoveSplineFlag::Final_Target)
                data.read_skip<uint64>();
            else if (spline & Movement::MoveSplineFlag::Final_Point)
                data.read_skip(3 * 4);
            int32 const passed = data.read<int32>();
            left = data.read<int32>() - passed;
            data.read_skip(4 + 4 + 4 + 4 + 4);
            uint32 const nodes = data.read<uint32>();
            data.read_skip(size_t(nodes) * 3 * 4 + 1);
            to = ReadPlace(data);
            to.SetOrientation(at.GetAbsoluteAngle(&to));
        }
        if (who && _scouts)
        {
            // Of somebody whose own client tells where he is this is only the last of it, unless he comes from elsewhere.
            Track const& track = _tracks[who->Guid];
            Step step;
            step.Ms = _now;
            step.At = at;
            step.Leaps = true;
            if (left > 0)
            {
                step.Led = true;
                step.At.SetOrientation(at.GetAbsoluteAngle(&to));
                Put(who->Guid, step);
                step.Ms = _now + uint32(left);
                step.At = to;
                step.Led = step.Leaps = false;
                Put(who->Guid, step);
            }
            else if (!who->Plays || track.Steps.empty() || _now > track.Steps.back().Ms + LOST_MS || Between(track, _now).At.GetExactDist(at) > 15.0f)
            {
                step.Moves = moves & ~WALKS;
                Put(who->Guid, step);
            }
        }
    }
    else if (flags & UPDATEFLAG_POSITION)
    {
        ReadGuid(data);
        data.read_skip(8 * 4);
    }
    else if (flags & UPDATEFLAG_STATIONARY_POSITION)
        data.read_skip(4 * 4);

    if (flags & UPDATEFLAG_UNKNOWN)
        data.read_skip<uint32>();
    if (flags & UPDATEFLAG_LOWGUID)
        data.read_skip<uint32>();
    if (flags & UPDATEFLAG_HAS_TARGET)
        ReadGuid(data);
    if (flags & UPDATEFLAG_TRANSPORT)
        data.read_skip<uint32>();
    if (flags & UPDATEFLAG_VEHICLE)
        data.read_skip(8);
    if (flags & UPDATEFLAG_ROTATION)
        data.read_skip(8);
}

void ArenaFilm::Values(ByteBuffer& data, Somebody* who)
{
    uint8 const blocks = data.read<uint8>();
    std::vector<uint32> masks(blocks);
    for (uint32& mask : masks)
        data >> mask;

    bool const lived = who && who->Alive();
    bool told = false;
    for (uint32 block = 0; block < blocks; ++block)
        for (uint32 bit = 0; bit < 32; ++bit)
            if (masks[block] >> bit & 1)
            {
                uint32 const value = data.read<uint32>();
                uint32 const field = block * 32 + bit;
                if (who && field < who->Values.size())
                {
                    who->Values[field] = value;
                    told |= field == UNIT_FIELD_HEALTH;
                }
            }

    if (told && lived && !who->Alive() && who->Plays)
    {
        who->Casts = Cast();
        if (auto const killer = _lastHurt.find(who->Guid); killer != _lastHurt.end())
            _events.push_back({ Event::KILL, killer->second, who->Guid });
    }
}

// PacketBuilder::WriteMonsterMove.
void ArenaFilm::Walk(WorldPacket& packet)
{
    Somebody const* who = Known(ReadGuid(packet));
    if (!who || !_scouts)
        return;

    packet.read_skip<uint8>();
    Step step;
    step.Ms = _now;
    step.At = ReadPlace(packet);
    packet.read_skip<uint32>();
    uint8 const kind = packet.read<uint8>();
    if (kind == 1)
    {
        Track const& track = _tracks[who->Guid];
        step.At.SetOrientation(track.Steps.empty() ? 0.0f : Between(track, _now).At.GetOrientation());
        Put(who->Guid, step);
        return;
    }

    Optional<float> facing;
    Position spot;
    if (kind == 2)
        spot = ReadPlace(packet);
    else if (kind == 3)
        packet.read_skip<uint64>();
    else if (kind == 4)
        facing = packet.read<float>();

    uint32 const flags = packet.read<uint32>();
    if (flags & Movement::MoveSplineFlag::Animation)
        packet.read_skip(1 + 4);
    uint32 const duration = packet.read<uint32>();
    if (flags & Movement::MoveSplineFlag::Parabolic)
        packet.read_skip(4 + 4);
    uint32 const points = packet.read<uint32>();
    if (!points || points > 1000)
        return;

    std::vector<Position> path = { step.At };
    if (flags & Movement::MoveSplineFlag::Mask_CatmullRom)
        for (uint32 i = 0; i < points; ++i)
            path.push_back(ReadPlace(packet));
    else
    {
        // The last one first, the others as what they are away from the middle, in quarters of a yard.
        Position const to = ReadPlace(packet);
        for (uint32 i = 1; i < points; ++i)
        {
            uint32 const packed = packet.read<uint32>();
            auto const part = [packed](uint32 from, uint32 bits) { return float(int32(packed << (32 - from - bits)) >> (32 - bits)) * 0.25f; };
            path.emplace_back((step.At.GetPositionX() + to.GetPositionX()) / 2.0f - part(0, 11), (step.At.GetPositionY() + to.GetPositionY()) / 2.0f - part(11, 11),
                (step.At.GetPositionZ() + to.GetPositionZ()) / 2.0f - part(22, 10));
        }
        path.push_back(to);
    }

    float all = 0.0f;
    for (size_t i = 1; i < path.size(); ++i)
        all += path[i].GetExactDist(path[i - 1]);

    float gone = 0.0f;
    for (size_t i = 0; i < path.size(); ++i)
    {
        gone += i ? path[i].GetExactDist(path[i - 1]) : 0.0f;
        bool const last = i + 1 == path.size();
        step.Ms = _now + (last ? std::max<uint32>(duration, 1) : all > 0.0f ? uint32(duration * (gone / all)) : 0);
        step.At = path[i];
        step.Led = !last;
        step.At.SetOrientation(!last ? path[i].GetAbsoluteAngle(&path[i + 1]) : facing ? *facing : kind == 2 ? path[i].GetAbsoluteAngle(&spot)
            : path[i - 1].GetAbsoluteAngle(&path[i]));
        if (!i)
            Put(who->Guid, step);
        else if (auto& steps = _tracks[who->Guid].Steps; step.Ms > steps.back().Ms)
            steps.push_back(step);
    }
}

// WorldPackets::Spells::SpellCastData.
void ArenaFilm::SpellPacket(WorldPacket& packet)
{
    ReadGuid(packet);
    Somebody* who = Known(ReadGuid(packet));
    if (!who)
        return;

    packet.read_skip<uint8>();
    uint32 const spell = packet.read<uint32>();
    uint32 const flags = packet.read<uint32>();
    uint32 const time = packet.read<uint32>();
    bool const goes = packet.GetOpcode() == SMSG_SPELL_GO;
    ObjectGuid hit;
    if (goes)
    {
        for (uint8 count = packet.read<uint8>(); count; --count)
            if (ObjectGuid const one(packet.read<uint64>()); !hit && one != who->Guid)
                hit = one;
        for (uint8 count = packet.read<uint8>(); count; --count)
        {
            if (ObjectGuid const one(packet.read<uint64>()); !hit && one != who->Guid)
                hit = one;
            if (packet.read<uint8>() == SPELL_MISS_REFLECT)
                packet.read_skip<uint8>();
        }
    }

    ObjectGuid target;
    if (packet.read<uint32>() & (TARGET_FLAG_UNIT | TARGET_FLAG_CORPSE_ALLY | TARGET_FLAG_GAMEOBJECT | TARGET_FLAG_CORPSE_ENEMY | TARGET_FLAG_UNIT_MINIPET))
        target = ReadGuid(packet);
    if (!target)
        target = hit;

    // What a spell sets off is no gesture of its own.
    if (flags & CAST_FLAG_PENDING)
        return;

    if (!goes)
    {
        if (time)
            who->Casts = { spell, false, _now + time, target };
        return;
    }

    if (who->Casts.Spell == spell && !who->Casts.Channels)
        who->Casts = Cast();
    _events.push_back({ Event::SPELL, who->Guid, target, spell });
}

// AuraApplication::BuildUpdatePacket.
void ArenaFilm::AuraPacket(WorldPacket& packet)
{
    Somebody* who = Known(ReadGuid(packet));
    if (!who)
        return;

    if (packet.GetOpcode() == SMSG_AURA_UPDATE_ALL)
        who->Auras.clear();
    while (packet.rpos() < packet.size())
    {
        uint8 const slot = packet.read<uint8>();
        uint32 const spell = packet.read<uint32>();
        if (!spell)
        {
            who->Auras.erase(slot);
            continue;
        }

        uint8 const flags = packet.read<uint8>();
        packet.read_skip(1 + 1);
        if (!(flags & AFLAG_CASTER))
            ReadGuid(packet);
        Aura aura;
        aura.Spell = spell;
        if (flags & AFLAG_DURATION)
        {
            aura.Longest = packet.read<uint32>();
            aura.Ends = _now + packet.read<uint32>();
        }
        who->Auras[slot] = aura;
    }
}

// ---------------------------------------------------------------- getting one

void ArenaProjector::Ask(uint32 replay, uint32 seconds)
{
    if (Busy() || (replay == _replay && seconds == _seconds))
        return;

    _replay = replay;
    _seconds = seconds;
    _failed = false;
    _film.reset();
    _query.emplace(CharacterDatabase.AsyncQuery(Trinity::StringFormat("SELECT contents, mapId, winnerPlayerGuids FROM character_arena_replays WHERE id = {}", replay).c_str())
        .WithCallback([this, seconds](QueryResult result)
    {
        if (!result || !ArenaTape::Read)
            return;

        std::vector<uint64> winners;
        for (std::string_view guid : Trinity::Tokenize((*result)[2].GetStringView(), ',', false))
        {
            guid.remove_prefix(std::min(guid.find_first_not_of(" b"), guid.size()));    // b<guid>.<class>.<name> is a bot
            if (Optional<uint64> const raw = Trinity::StringTo<uint64>(guid.substr(0, guid.find('.'))))
                winners.push_back(*raw);
        }

        _work = std::async(std::launch::async, [contents = (*result)[0].GetString(), map = uint32((*result)[1].GetInt32()), winners = std::move(winners), seconds,
            path = sWorld->GetDataPath()]() -> std::shared_ptr<ArenaFilm>
        {
            try
            {
                ArenaTape::Tape tape;
                if (!ArenaTape::Read(contents, tape) || tape.People.empty())
                    return nullptr;

                return std::make_shared<ArenaFilm>(std::move(tape), map, winners, seconds, path);
            }
            catch (std::exception const&)
            {
                return nullptr;
            }
        });
    }));
}

void ArenaProjector::Drop()
{
    _replay = 0;
    _seconds = 0;
    _failed = false;
    _film.reset();
}

void ArenaProjector::Update()
{
    if (_query)
    {
        if (!_query->InvokeIfReady())
            return;

        _query.reset();
        if (!_work.valid())
            _failed = true;
    }

    if (_work.valid() && _work.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        std::shared_ptr<ArenaFilm> film = _work.get();
        // Nobody wants it any more if it was dropped on its way.
        if (!_replay)
            return;

        _film = std::move(film);
        _failed = !_film;
        if (_failed)
            TC_LOG_ERROR("arena.replay", "Arena screen: replay {} cannot be read", _replay);
    }
}

// ---------------------------------------------------------------- what there is

namespace
{
    std::vector<ArenaFilms::Saved> _saved;
    std::vector<uint32> _unknown;           // nobody has looked at them yet
    std::optional<QueryCallback> _listing;
    uint32 _listed = 0;
    ArenaProjector _meter;

    std::string NameOfArena(uint32 type, uint32 mapId)
    {
        if (BattlemasterListEntry const* entry = sBattlemasterListStore.LookupEntry(type))
            if (char const* name = entry->Name[LOCALE_enUS]; name && *name)
                return name;

        MapEntry const* map = sMapStore.LookupEntry(mapId);
        char const* name = map ? map->MapName[LOCALE_enUS] : nullptr;
        return name && *name ? name : "Arena";
    }

    void List(QueryResult result)
    {
        _saved.clear();
        _unknown.clear();
        if (!result)
            return;

        do
        {
            Field const* fields = result->Fetch();
            uint32 const id = uint32(fields[0].GetInt32());
            if (fields[4].IsNull())
            {
                _unknown.push_back(id);
                continue;
            }

            if (uint32 const length = fields[4].GetUInt32(); length >= SHORTEST_MS)
                _saved.push_back({ id, length, NameOfArena(uint32(fields[1].GetInt32()), uint32(fields[2].GetInt32())), fields[3].GetString(), fields[5].GetString() });
        } while (result->NextRow());
    }
}

void ArenaFilms::Load()
{
    CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS arena_screen_replay ("
        "replay INT UNSIGNED NOT NULL COMMENT 'character_arena_replays.id', length INT UNSIGNED NOT NULL COMMENT 'ms; 0: cannot be shown', "
        "names VARCHAR(255) CHARACTER SET utf8mb4 NOT NULL, PRIMARY KEY (replay)) ENGINE=InnoDB");
}

void ArenaFilms::Update()
{
    if (_listing)
    {
        if (_listing->InvokeIfReady())
            _listing.reset();
        return;
    }

    uint32 const now = getMSTime();
    if (!_listed || now - _listed > REFRESH_MS)
    {
        _listed = std::max<uint32>(now, 1);
        _listing.emplace(CharacterDatabase.AsyncQuery(Trinity::StringFormat("SELECT r.id, r.typeId, r.mapId, DATE_FORMAT(r.timestamp, '%e %b'), s.length, s.names "
            "FROM character_arena_replays r LEFT JOIN arena_screen_replay s ON s.replay = r.id ORDER BY r.id DESC LIMIT {}", MOST_LISTED).c_str()).WithCallback(&::List));
        return;
    }

    _meter.Update();
    if (_unknown.empty() || _meter.Busy())
        return;

    if (_meter.Replay() != _unknown.back())
    {
        _meter.Ask(_unknown.back(), 0);
        return;
    }

    ArenaFilm const* film = _meter.Film().get();
    std::string names = film ? film->Names().substr(0, 250) : std::string();
    CharacterDatabase.EscapeString(names);
    CharacterDatabase.Execute(Trinity::StringFormat("REPLACE INTO arena_screen_replay (replay, length, names) VALUES ({}, {}, '{}')", _unknown.back(),
        film ? film->Length() : 0, names).c_str());
    _unknown.pop_back();
    _meter.Drop();
    if (_unknown.empty())
        _listed = 0;
}

std::vector<ArenaFilms::Saved> const& ArenaFilms::List()
{
    return _saved;
}

ArenaFilms::Saved const* ArenaFilms::Find(uint32 id)
{
    auto const one = std::find_if(_saved.begin(), _saved.end(), [id](Saved const& saved) { return saved.Id == id; });
    return one != _saved.end() ? &*one : nullptr;
}

uint32 ArenaFilms::Seconds(Saved const& saved, uint32 most)
{
    return std::min((saved.Length + ArenaFilm::LAST_LOOK_MS + 999) / IN_MILLISECONDS, most);
}
