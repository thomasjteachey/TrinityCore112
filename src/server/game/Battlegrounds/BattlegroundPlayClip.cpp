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

#include "BattlegroundPlayClip.h"
#include <zlib.h>
#include <algorithm>
#include <cstring>

namespace
{
    using PlayClip::Bytes;

    class Writer
    {
    public:
        explicit Writer(Bytes& out) : _out(out) { }

        template<typename T>
        void Put(T value)
        {
            uint8_t raw[sizeof(T)];
            std::memcpy(raw, &value, sizeof(T));
            _out.insert(_out.end(), raw, raw + sizeof(T));
        }

        void Append(uint8_t const* data, std::size_t size) { _out.insert(_out.end(), data, data + size); }

        void Packed(uint64_t guid)
        {
            std::size_t const maskAt = _out.size();
            _out.push_back(0);
            for (int i = 0; i < 8; ++i, guid >>= 8)
            {
                if (guid & 0xFF)
                {
                    _out[maskAt] |= uint8_t(1 << i);
                    _out.push_back(uint8_t(guid));
                }
            }
        }

        void Text(std::string const& text)
        {
            Append(reinterpret_cast<uint8_t const*>(text.data()), text.size());
            _out.push_back(0);
        }

    private:
        Bytes& _out;
    };

    // Stops at the end: a packet shorter than it says is dropped, not guessed at.
    class Reader
    {
    public:
        Reader(uint8_t const* data, std::size_t size) : _at(data), _end(data + size) { }

        bool Ok() const { return _ok; }
        std::size_t Left() const { return std::size_t(_end - _at); }

        uint8_t const* Take(std::size_t size)
        {
            if (!_ok || Left() < size)
            {
                _ok = false;
                return nullptr;
            }
            uint8_t const* data = _at;
            _at += size;
            return data;
        }

        template<typename T>
        T Get()
        {
            T value{};
            if (uint8_t const* raw = Take(sizeof(T)))
                std::memcpy(&value, raw, sizeof(T));
            return value;
        }

        uint64_t Packed()
        {
            uint8_t const mask = Get<uint8_t>();
            uint64_t guid = 0;
            for (int i = 0; i < 8; ++i)
                if (mask & (1 << i))
                    guid |= uint64_t(Get<uint8_t>()) << (8 * i);
            return guid;
        }

        void CopyRest(Writer& out)
        {
            if (_ok)
                out.Append(_at, Left());
            _at = _end;
        }

    private:
        uint8_t const* _at;
        uint8_t const* _end;
        bool _ok = true;
    };

    uint64_t AliasOf(PlayClip::Aliases const& aliases, uint64_t guid)
    {
        auto const itr = aliases.find(guid);
        return itr != aliases.end() ? itr->second : 0;
    }

    template<typename T>
    T Copy(Reader& in, Writer& out)
    {
        T const value = in.Get<T>();
        out.Put(value);
        return value;
    }

    constexpr uint32_t MoveOnTransport = 0x00000200;
    constexpr uint16_t MoveInterpolated = 0x0400;

    // Movement info in front of a remote unit's packet: the transport is taken out, the place is the world's either way.
    void CopyMovement(Reader& in, Writer& out)
    {
        uint32_t const flags = in.Get<uint32_t>();
        uint16_t const extra = in.Get<uint16_t>();
        out.Put(uint32_t(flags & ~MoveOnTransport));
        out.Put(extra);
        if (uint8_t const* timeAndPlace = in.Take(4 + 4 * 4))
            out.Append(timeAndPlace, 4 + 4 * 4);

        if (flags & MoveOnTransport)
        {
            in.Packed();
            in.Take(4 * 4 + 4 + 1);
            if (extra & MoveInterpolated)
                in.Take(4);
        }

        // The rest is as it was, and what a kind of packet adds behind it.
        in.CopyRest(out);
    }

    bool CopyTargets(Reader& in, Writer& out, PlayClip::Aliases const& aliases)
    {
        uint32_t const flags = Copy<uint32_t>(in, out);
        if (flags & (0x0002 | 0x0200 | 0x0800 | 0x8000 | 0x10000))      // a unit, an object, a corpse
            out.Packed(AliasOf(aliases, in.Packed()));
        if (flags & (0x0010 | 0x1000))                                  // an item
        {
            in.Packed();
            out.Packed(0);
        }
        for (uint32_t const place : { 0x0020u, 0x0040u })               // from where, to where
        {
            if (flags & place)
            {
                in.Packed();                                            // a transport: the place would be on it
                out.Packed(0);
                if (uint8_t const* xyz = in.Take(3 * 4))
                    out.Append(xyz, 3 * 4);
            }
        }
        if (flags & 0x2000)
        {
            uint8_t letter;
            do
                letter = Copy<uint8_t>(in, out);
            while (in.Ok() && letter);
        }
        return in.Ok();
    }

    bool CopySpell(Reader& in, Writer& out, PlayClip::Aliases const& aliases, bool go)
    {
        uint64_t const from = AliasOf(aliases, in.Packed());            // an item, or the caster
        uint64_t const caster = AliasOf(aliases, in.Packed());
        if (!caster)
            return false;

        out.Packed(from ? from : caster);
        out.Packed(caster);
        if (uint8_t const* cast = in.Take(1 + 4 + 4 + 4))               // count, spell, flags, time
            out.Append(cast, 1 + 4 + 4 + 4);

        if (go)
        {
            std::vector<uint64_t> hits;
            for (uint8_t left = in.Get<uint8_t>(); left && in.Ok(); --left)
                if (uint64_t const alias = AliasOf(aliases, in.Get<uint64_t>()))
                    hits.push_back(alias);
            out.Put(uint8_t(hits.size()));
            for (uint64_t const hit : hits)
                out.Put(hit);

            Bytes misses;
            Writer missed(misses);
            uint8_t missCount = 0;
            for (uint8_t left = in.Get<uint8_t>(); left && in.Ok(); --left)
            {
                uint64_t const alias = AliasOf(aliases, in.Get<uint64_t>());
                uint8_t const why = in.Get<uint8_t>();
                uint8_t const reflected = why == 11 ? in.Get<uint8_t>() : uint8_t(0);
                if (!alias)
                    continue;

                missed.Put(alias);
                missed.Put(why);
                if (why == 11)
                    missed.Put(reflected);
                ++missCount;
            }
            out.Put(missCount);
            out.Append(misses.data(), misses.size());
        }

        if (!CopyTargets(in, out, aliases))
            return false;
        in.CopyRest(out);
        return in.Ok();
    }

    // One of the bars above a unit's portrait, over and over: SMSG_AURA_UPDATE and SMSG_AURA_UPDATE_ALL.
    void CopyAuras(Reader& in, Writer& out, PlayClip::Aliases const& aliases)
    {
        while (in.Ok() && in.Left())
        {
            Copy<uint8_t>(in, out);                                     // slot
            if (!Copy<uint32_t>(in, out))                               // spell, 0: the slot is empty now
                continue;

            uint8_t const flags = Copy<uint8_t>(in, out);
            Copy<uint8_t>(in, out);                                     // level
            Copy<uint8_t>(in, out);                                     // stacks
            if (!(flags & 0x08))
                out.Packed(AliasOf(aliases, in.Packed()));
            if (flags & 0x20)
            {
                Copy<uint32_t>(in, out);
                Copy<uint32_t>(in, out);
            }
        }
    }

    bool IsGuidField(uint8_t type, uint16_t index)
    {
        using namespace PlayClip;

        if (index == FIELD_GUID)
            return true;
        if (type == TypeDynamicObject)
            return index == FIELD_DYNOBJ_CASTER;

        switch (index)
        {
            case FIELD_UNIT_CHARM:
            case FIELD_UNIT_SUMMON:
            case FIELD_UNIT_CHARMEDBY:
            case FIELD_UNIT_SUMMONEDBY:
            case FIELD_UNIT_CREATEDBY:
            case FIELD_UNIT_TARGET:
            case FIELD_UNIT_CHANNEL_OBJECT:
                return true;
            case FIELD_PLAYER_DUEL_ARBITER:
                return type == TypePlayer;
            default:
                return false;
        }
    }

    // The mask of which fields come, then the fields.
    void PutFields(Writer& out, uint8_t type, PlayClip::FieldValues fields, PlayClip::Aliases const& aliases)
    {
        for (std::size_t i = 0; i + 1 < fields.size(); ++i)
        {
            if (!IsGuidField(type, fields[i].first) || fields[i + 1].first != fields[i].first + 1)
                continue;

            uint64_t const alias = AliasOf(aliases, uint64_t(fields[i].second) | uint64_t(fields[i + 1].second) << 32);
            fields[i].second = uint32_t(alias);
            fields[i + 1].second = uint32_t(alias >> 32);
            ++i;
        }

        std::vector<uint32_t> mask(fields.empty() ? 0 : fields.back().first / 32 + 1);
        for (auto const& field : fields)
            mask[field.first / 32] |= 1u << (field.first % 32);

        out.Put(uint8_t(mask.size()));
        for (uint32_t const bits : mask)
            out.Put(bits);
        for (auto const& field : fields)
            out.Put(field.second);
    }

    // Everything to be put in front of a client, in order.
    class Script
    {
    public:
        void Add(uint32_t time, uint16_t opcode, Bytes const& body)
        {
            Writer out(_out);
            out.Put(time);
            out.Put(opcode);
            out.Put(uint32_t(body.size()));
            out.Append(body.data(), body.size());
            ++_count;
        }

        uint32_t Count() const { return _count; }
        Bytes const& Data() const { return _out; }

    private:
        Bytes _out;
        uint32_t _count = 0;
    };

    void Enter(Script& script, uint32_t time, PlayClip::Actor const& actor, uint64_t alias, PlayClip::Person const* person,
        PlayClip::Aliases const& aliases)
    {
        using namespace PlayClip;

        Bytes body;
        if (actor.Type == TypePlayer && person)
        {
            Writer name(body);
            name.Packed(alias);
            name.Put(uint8_t(0));                                       // the name is known
            name.Text(person->Name);
            name.Text({});                                              // no other realm
            name.Put(person->Race);
            name.Put(person->Gender);
            name.Put(person->Class);
            name.Put(uint8_t(0));                                       // no declined names
            script.Add(time, OP_NAME_QUERY_RESPONSE, body);
            body.clear();
        }

        Writer create(body);
        create.Put(uint32_t(1));
        create.Put(uint8_t(2));                                         // UPDATETYPE_CREATE_OBJECT
        create.Packed(alias);
        create.Put(actor.Type);
        create.Put(uint16_t(actor.Type == TypeDynamicObject ? 0x40 : 0x20));    // UPDATEFLAG_STATIONARY_POSITION, _LIVING
        std::size_t const movementAt = body.size();
        create.Append(actor.Movement.data(), actor.Movement.size());
        if (actor.FacingTarget && actor.FacingTarget + 8 <= actor.Movement.size())
        {
            uint64_t target;
            std::memcpy(&target, actor.Movement.data() + actor.FacingTarget, 8);
            target = AliasOf(aliases, target);
            std::memcpy(body.data() + movementAt + actor.FacingTarget, &target, 8);
        }
        PutFields(create, actor.Type, actor.Fields, aliases);
        script.Add(time, OP_UPDATE_OBJECT, body);

        if (!actor.Auras.empty())
        {
            body.clear();
            Writer auras(body);
            auras.Packed(alias);
            Reader in(actor.Auras.data(), actor.Auras.size());
            CopyAuras(in, auras, aliases);
            if (in.Ok())
                script.Add(time, OP_AURA_UPDATE_ALL, body);
        }
    }
}

void PlayClip::Page::Add(uint32_t time, uint16_t opcode, uint64_t source, void const* data, std::size_t size)
{
    Events.push_back({ time, opcode, source, uint32_t(Data.size()), uint32_t(size) });
    uint8_t const* const bytes = static_cast<uint8_t const*>(data);
    Data.insert(Data.end(), bytes, bytes + size);
}

bool PlayClip::Records(uint16_t opcode)
{
    if (opcode >= 0x0B5 && opcode <= 0x0DB)                             // MSG_MOVE_*, without what only ever goes one way
    {
        switch (opcode)
        {
            case 0x0C4: case 0x0C6: case 0x0C7: case 0x0C8: case 0x0CC: case 0x0CE:
            case 0x0D0: case 0x0D2: case 0x0D4: case 0x0D6: case 0x0D7: case 0x0D9:
                return false;
            default:
                return true;
        }
    }

    if (opcode >= 0x2FE && opcode <= 0x30E)                             // SMSG_SPLINE_*
        return true;

    switch (opcode)
    {
        case OP_MONSTER_MOVE:
        case 0x0EC: case 0x0ED: case 0x0EE: case 0x0F1: case 0x0F7:     // root, unroot, heartbeat, knock back, hover
        case 0x2B0: case 0x2B1:                                         // feather fall, water walk
        case 0x31A:                                                     // SMSG_SPLINE_MOVE_ROOT
        case 0x34A: case 0x359: case 0x35A: case 0x37E: case 0x380:     // swim to fly, ascend, stop, flight speeds
        case 0x385: case 0x386: case 0x3A7: case 0x3AD:                 // ... of splines, descend, can fly
        case 0x422: case 0x423: case 0x45B: case 0x45E:                 // spline flying on and off, pitch rates
        case 0x4D2: case 0x4D3: case 0x4D4:                             // gravity
        case OP_EMOTE:
        case OP_SPELL_START:
        case OP_SPELL_GO:
        case OP_SPELL_FAILURE:
        case OP_SPELL_FAILED_OTHER:
        case OP_CHANNEL_START:
        case OP_CHANNEL_UPDATE:
        case OP_ATTACK_START:
        case OP_ATTACK_STOP:
        case OP_ATTACKER_STATE_UPDATE:
        case OP_PLAY_SPELL_VISUAL:
        case OP_PLAY_SPELL_IMPACT:
        case OP_AURA_UPDATE:
        case OP_AURA_UPDATE_ALL:
            return true;
        default:
            return false;
    }
}

bool PlayClip::PlaceOf(Actor const& actor, float (&place)[3])
{
    std::size_t const at = actor.Type == TypeDynamicObject ? 0 : 4 + 2 + 4;
    if (actor.Movement.size() < at + sizeof(place))
        return false;

    std::memcpy(place, actor.Movement.data() + at, sizeof(place));
    return true;
}

uint64_t PlayClip::StandInGuid(uint64_t guid, uint32_t serial, uint8_t index)
{
    if (!(guid >> 48))                                                  // a player: the whole lower half counts
        return 0xF0000000u | (serial & 0xFFFFF) << 8 | index;

    // A creature, a pet or a spell's area: 24 bits, and the real ones never count this far in one match.
    return (guid & ~uint64_t(0xFFFFFF)) | 0x800000u | (serial & 0x7FFF) << 8 | index;
}

bool PlayClip::Rewrite(uint16_t opcode, uint8_t const* data, std::size_t size, Aliases const& aliases, Bytes& out)
{
    out.clear();
    Reader in(data, size);
    Writer to(out);

    switch (opcode)
    {
        case OP_SPELL_START:
        case OP_SPELL_GO:
            return CopySpell(in, to, aliases, opcode == OP_SPELL_GO);
        case OP_EMOTE:
        {
            Copy<uint32_t>(in, to);
            uint64_t const who = AliasOf(aliases, in.Get<uint64_t>());
            to.Put(who);
            in.CopyRest(to);
            return who && in.Ok();
        }
        case OP_PLAY_SPELL_VISUAL:
        case OP_PLAY_SPELL_IMPACT:
        {
            uint64_t const who = AliasOf(aliases, in.Get<uint64_t>());
            to.Put(who);
            in.CopyRest(to);
            return who && in.Ok();
        }
        case OP_ATTACK_START:
        {
            uint64_t const attacker = AliasOf(aliases, in.Get<uint64_t>());
            uint64_t const victim = AliasOf(aliases, in.Get<uint64_t>());
            to.Put(attacker);
            to.Put(victim);
            return attacker && victim && in.Ok();
        }
        case OP_ATTACK_STOP:
        {
            uint64_t const attacker = AliasOf(aliases, in.Packed());
            to.Packed(attacker);
            to.Packed(AliasOf(aliases, in.Packed()));
            in.CopyRest(to);
            return attacker && in.Ok();
        }
        case OP_ATTACKER_STATE_UPDATE:
        {
            Copy<uint32_t>(in, to);
            uint64_t const attacker = AliasOf(aliases, in.Packed());
            uint64_t const victim = AliasOf(aliases, in.Packed());
            to.Packed(attacker);
            to.Packed(victim);
            in.CopyRest(to);
            return attacker && victim && in.Ok();
        }
        case OP_AURA_UPDATE:
        case OP_AURA_UPDATE_ALL:
        {
            uint64_t const who = AliasOf(aliases, in.Packed());
            to.Packed(who);
            CopyAuras(in, to, aliases);
            return who && in.Ok();
        }
        case OP_MONSTER_MOVE:
        {
            uint64_t const who = AliasOf(aliases, in.Packed());
            to.Packed(who);
            if (uint8_t const* start = in.Take(1 + 3 * 4 + 4))          // a flag, from where, the way's number
                to.Append(start, 1 + 3 * 4 + 4);
            if (Copy<uint8_t>(in, to) == 3)                             // turns to somebody at the end
                to.Put(AliasOf(aliases, in.Get<uint64_t>()));
            in.CopyRest(to);
            return who && in.Ok();
        }
        case OP_SPELL_FAILURE:
        case OP_SPELL_FAILED_OTHER:
        case OP_CHANNEL_START:
        case OP_CHANNEL_UPDATE:
        {
            uint64_t const who = AliasOf(aliases, in.Packed());
            to.Packed(who);
            in.CopyRest(to);
            return who && in.Ok();
        }
        default:
            break;
    }

    if (!Records(opcode))
        return false;

    uint64_t const who = AliasOf(aliases, in.Packed());
    to.Packed(who);
    bool const spline = (opcode >= 0x2FE && opcode <= 0x30E) || opcode == 0x31A || opcode == 0x385 || opcode == 0x386
        || opcode == 0x422 || opcode == 0x423 || opcode == 0x45E || opcode == 0x4D3 || opcode == 0x4D4;
    if (spline)
        in.CopyRest(to);
    else
        CopyMovement(in, to);
    return who && in.Ok();
}

PlayClip::Bytes PlayClip::Cut(std::deque<Page> const& pages, std::unordered_map<uint64_t, Person> const& people,
    Request const& request, uint32_t serial)
{
    // The last page that begins before the piece does: everybody's state is known there, and the rest is caught up with.
    std::size_t first = pages.size();
    for (std::size_t i = 0; i < pages.size(); ++i)
        if (first == pages.size() || pages[i].Time <= request.From)
            first = i;
    if (first == pages.size() || pages[first].Time >= request.To)
        return {};

    uint32_t const start = pages[first].Time;

    // Who is in it: the star, those the play is about, and whoever is near the star at any time.
    struct Candidate { uint64_t Guid; float Yards; };
    std::vector<Candidate> candidates;
    bool starFound = false;
    float place[3] = { 0.f, 0.f, 0.f };
    for (std::size_t i = first; i < pages.size() && pages[i].Time < request.To; ++i)
    {
        Page const& page = pages[i];
        auto const star = std::find_if(page.Actors.begin(), page.Actors.end(), [&](Actor const& a) { return a.Guid == request.Star; });
        float centre[3];
        if (star == page.Actors.end() || !PlaceOf(*star, centre))
            continue;

        // Where the star is when the piece begins is where the client has to load the land.
        if (!starFound || page.Time <= request.From)
            std::copy(std::begin(centre), std::end(centre), std::begin(place));
        starFound = true;

        for (Actor const& actor : page.Actors)
        {
            float at[3];
            if (!PlaceOf(actor, at))
                continue;

            float const dx = at[0] - centre[0], dy = at[1] - centre[1], dz = at[2] - centre[2];
            float yards = dx * dx + dy * dy + dz * dz;
            bool const matters = actor.Guid == request.Star || actor.Guid == request.Target
                || std::any_of(request.Keys.begin(), request.Keys.end(), [&](auto const& key) { return key.second == actor.Guid; });
            if (matters)
                yards = -1.f;
            else if (yards > request.Yards * request.Yards)
                continue;

            auto const known = std::find_if(candidates.begin(), candidates.end(), [&](Candidate const& c) { return c.Guid == actor.Guid; });
            if (known == candidates.end())
                candidates.push_back({ actor.Guid, yards });
            else
                known->Yards = std::min(known->Yards, yards);
        }
    }
    if (!starFound)
        return {};

    std::stable_sort(candidates.begin(), candidates.end(), [](Candidate const& a, Candidate const& b) { return a.Yards < b.Yards; });
    if (candidates.size() > std::min<std::size_t>(request.ActorsMost, 250))
        candidates.resize(std::min<std::size_t>(request.ActorsMost, 250));

    Aliases aliases;
    for (Candidate const& candidate : candidates)
        aliases[candidate.Guid] = StandInGuid(candidate.Guid, serial, uint8_t(aliases.size()));

    Script script;
    std::unordered_map<uint64_t, uint8_t> entered;                      // to its type, 0: it has left again
    Bytes body;
    for (std::size_t i = first; i < pages.size() && pages[i].Time <= request.To; ++i)
    {
        Page const& page = pages[i];
        auto actor = page.Actors.begin();
        auto const enter = [&](uint32_t until)
        {
            for (; actor != page.Actors.end() && actor->Time <= until; ++actor)
            {
                auto const alias = aliases.find(actor->Guid);
                if (alias == aliases.end() || !entered.emplace(actor->Guid, actor->Type).second)
                    continue;

                auto const person = people.find(actor->Guid);
                Enter(script, actor->Time - start, *actor, alias->second, person != people.end() ? &person->second : nullptr, aliases);
            }
        };

        for (Event const& event : page.Events)
        {
            if (event.Time > request.To)
                break;

            enter(event.Time);
            auto const source = entered.find(event.Source);
            if (source == entered.end() || !source->second)
                continue;

            uint32_t const time = event.Time - start;
            uint8_t const* const data = page.Data.data() + event.Offset;
            uint64_t const alias = aliases[event.Source];
            switch (event.Opcode)
            {
                case OP_VALUES:
                {
                    FieldValues fields;
                    Reader in(data, event.Size);
                    while (in.Left() >= 6)
                    {
                        uint16_t const index = in.Get<uint16_t>();
                        fields.emplace_back(index, in.Get<uint32_t>());
                    }
                    body.clear();
                    Writer out(body);
                    out.Put(uint32_t(1));
                    out.Put(uint8_t(0));                                // UPDATETYPE_VALUES
                    out.Packed(alias);
                    PutFields(out, source->second, std::move(fields), aliases);
                    script.Add(time, OP_UPDATE_OBJECT, body);
                    break;
                }
                case OP_GONE:
                {
                    body.clear();
                    Writer out(body);
                    out.Put(alias);
                    out.Put(uint8_t(0));
                    script.Add(time, OP_DESTROY_OBJECT, body);
                    source->second = 0;
                    break;
                }
                default:
                    if (Rewrite(event.Opcode, data, event.Size, aliases, body))
                        script.Add(time, event.Opcode, body);
                    break;
            }
        }
        enter(request.To);
    }

    Bytes clip;
    Writer out(clip);
    auto const star = people.find(request.Star);
    auto const target = people.find(request.Target);
    out.Put(Magic);
    out.Put(Version);
    out.Put(request.Reason);
    out.Put(request.Value);
    out.Put(request.Carried);
    out.Put(uint8_t(star != people.end() ? star->second.Race : 0));
    out.Put(uint8_t(star != people.end() ? star->second.Gender : 0));
    out.Put(uint8_t(star != people.end() ? star->second.Class : 0));
    out.Put(uint8_t(star != people.end() && star->second.Bot));
    out.Put(aliases[request.Star]);
    out.Text(star != people.end() ? star->second.Name : std::string());
    out.Text(target != people.end() ? target->second.Name : std::string());
    out.Put(uint32_t(request.From > start ? request.From - start : 0));
    out.Put(uint32_t(request.To - start));
    for (float const xyz : place)
        out.Put(xyz);

    std::size_t const keys = std::min<std::size_t>(request.Keys.size(), 255);
    out.Put(uint8_t(keys));
    for (std::size_t i = 0; i < keys; ++i)
    {
        out.Put(uint32_t(request.Keys[i].first > start ? request.Keys[i].first - start : 0));
        out.Put(AliasOf(aliases, request.Keys[i].second));
    }

    out.Put(uint16_t(candidates.size()));
    for (Candidate const& candidate : candidates)
        out.Put(aliases[candidate.Guid]);

    // The creatures by their real names: the client hides those that have a stand-in, and players, and leaves the
    // guards and healers that only stand there where they are.
    std::vector<uint64_t> creatures;
    for (Candidate const& candidate : candidates)
        if ((candidate.Guid >> 48) && (candidate.Guid >> 48) != 0xF100) // a player, a spell's area
            creatures.push_back(candidate.Guid);
    out.Put(uint16_t(creatures.size()));
    for (uint64_t const creature : creatures)
        out.Put(creature);

    out.Put(script.Count());
    out.Append(script.Data().data(), script.Data().size());

    // Too much going on: the ones furthest away stay out, those it is about never.
    std::size_t const needed = std::size_t(std::count_if(candidates.begin(), candidates.end(), [](Candidate const& c) { return c.Yards < 0.f; }));
    if (clip.size() > request.BytesMost && candidates.size() > needed)
    {
        Request fewer = request;
        fewer.ActorsMost = std::max(needed, candidates.size() / 2);
        return Cut(pages, people, fewer, serial);
    }
    return clip;
}

PlayClip::Bytes PlayClip::Card(Bytes const& clip, uint16_t serial)
{
    // As Cut begins a clip: up to the star's GUID everything has its size, then come the two names.
    std::size_t end = 4 + 1 + 1 + 2 + 5 * 1 + 8;
    for (int name = 0; name < 2; ++name)
    {
        while (end < clip.size() && clip[end])
            ++end;
        ++end;
    }
    if (end > clip.size())
        return {};

    Bytes card;
    Writer out(card);
    out.Put(uint32_t(0x44524143));                                      // "CARD"
    out.Put(serial);
    out.Append(clip.data(), end);
    return card;
}

PlayClip::Packer::Packer(Bytes clip, uint16_t serial) : _clip(std::move(clip)), _serial(serial), _stream(std::make_unique<z_stream_s>())
{
    // The fastest: what the better ones save is a few pieces, and they take several times as long.
    if (_clip.empty() || deflateInit(_stream.get(), Z_BEST_SPEED) != Z_OK)
    {
        _stream.reset();
        _done = true;
    }
}

PlayClip::Packer::~Packer()
{
    if (_stream)
        deflateEnd(_stream.get());
}

bool PlayClip::Packer::Next(std::size_t input)
{
    constexpr std::size_t Header = 12;

    if (_done)
        return false;

    if (!_used)
    {
        _piece.clear();
        Writer out(_piece);
        out.Put(uint32_t(0x47544F50));                                  // "POTG"
        out.Put(_serial);
        out.Put(uint8_t(_index));
        out.Put(uint8_t(0));                                            // not the last one
        out.Put(uint32_t(_clip.size()));
        _piece.resize(Header + PieceMost);
    }

    std::size_t const give = std::min(input, _clip.size() - _at);
    _stream->next_in = _clip.data() + _at;
    _stream->avail_in = uInt(give);
    _stream->next_out = _piece.data() + Header + _used;
    _stream->avail_out = uInt(PieceMost - _used);
    int const result = deflate(_stream.get(), _at + give == _clip.size() ? Z_FINISH : Z_NO_FLUSH);
    _at += give - _stream->avail_in;
    _used = PieceMost - _stream->avail_out;

    if (result == Z_STREAM_END || (result != Z_OK && result != Z_BUF_ERROR) || _index == 255)
    {
        _done = true;
        _piece[7] = 1;
        _piece.resize(Header + _used);
    }
    else if (_used < PieceMost)
        return false;

    _used = 0;
    ++_index;
    _sent += _piece.size();
    return true;
}
