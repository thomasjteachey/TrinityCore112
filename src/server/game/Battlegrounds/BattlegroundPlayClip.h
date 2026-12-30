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

#ifndef TRINITYCORE_BATTLEGROUND_PLAY_CLIP_H
#define TRINITYCORE_BATTLEGROUND_PLAY_CLIP_H

// Centurion: the few seconds of a match that its Play of the Game shows. A recording is what a player who saw
// everything would have been sent: once a second everybody's state, between that the packets as they went out.
// Cutting takes a piece of it, gives everybody in it a GUID that exists nowhere else (the client keeps its real
// units, and stand-ins under those GUIDs play the piece) and leaves the client a list of ordinary server packets
// with the time of each.
// Nothing here knows of the game's classes: clientedits/mados/test_play_of_the_game compiles it by itself, next to
// the client's reader. BattlegroundPlay.cpp fills the recording and checks the numbers below against the core's.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct z_stream_s;

namespace PlayClip
{
    using Bytes = std::vector<uint8_t>;

    enum Opcode : uint16_t
    {
        // Not packets: what the recorder notes itself.
        OP_VALUES                   = 0x000,    // fields that changed: (u16 index, u32 value) each
        OP_GONE                     = 0x001,    // a unit or a spell's area left the world

        OP_NAME_QUERY_RESPONSE      = 0x051,
        OP_UPDATE_OBJECT            = 0x0A9,
        OP_DESTROY_OBJECT           = 0x0AA,
        OP_MONSTER_MOVE             = 0x0DD,
        OP_EMOTE                    = 0x103,
        OP_SPELL_START              = 0x131,
        OP_SPELL_GO                 = 0x132,
        OP_SPELL_FAILURE            = 0x133,
        OP_CHANNEL_START            = 0x139,
        OP_CHANNEL_UPDATE           = 0x13A,
        OP_ATTACK_START             = 0x143,
        OP_ATTACK_STOP              = 0x144,
        OP_ATTACKER_STATE_UPDATE    = 0x14A,
        OP_PLAY_SPELL_VISUAL        = 0x1F3,
        OP_PLAY_SPELL_IMPACT        = 0x1F7,
        OP_SPELL_FAILED_OTHER       = 0x2A6,
        OP_AURA_UPDATE_ALL          = 0x495,
        OP_AURA_UPDATE              = 0x496
    };

    enum Field : uint16_t
    {
        FIELD_GUID                  = 0x000,
        FIELD_TYPE                  = 0x002,
        FIELD_UNIT_CHARM            = 0x006,
        FIELD_UNIT_SUMMON           = 0x008,
        FIELD_UNIT_CHARMEDBY        = 0x00C,
        FIELD_UNIT_SUMMONEDBY       = 0x00E,
        FIELD_UNIT_CREATEDBY        = 0x010,
        FIELD_UNIT_TARGET           = 0x012,
        FIELD_UNIT_CHANNEL_OBJECT   = 0x014,
        FIELD_PLAYER_DUEL_ARBITER   = 0x094,
        FIELD_DYNOBJ_CASTER         = 0x006
    };

    constexpr uint8_t TypeUnit = 3;
    constexpr uint8_t TypePlayer = 4;
    constexpr uint8_t TypeDynamicObject = 6;

    constexpr uint32_t Magic = 0x59414C50;      // "PLAY"
    constexpr uint8_t Version = 1;

    using FieldValues = std::vector<std::pair<uint16_t, uint32_t>>;     // in order of the index, both halves of a GUID

    // Somebody or something as they stood at one moment.
    struct Actor
    {
        uint32_t Time = 0;
        uint64_t Guid = 0;
        uint8_t Type = 0;
        // What follows the update flags where an object is created. For a unit: movement info (not on a transport),
        // nine speeds and, when the flags say so, the way it is walking. For a spell's area: x, y, z, facing.
        Bytes Movement;
        // Where in Movement the way names a unit to face at its end, 0: it does not.
        uint32_t FacingTarget = 0;
        FieldValues Fields;
        Bytes Auras;                            // SMSG_AURA_UPDATE_ALL behind the GUID
    };

    struct Event
    {
        uint32_t Time = 0;
        uint16_t Opcode = 0;
        uint64_t Source = 0;
        uint32_t Offset = 0;                    // into the page's data
        uint32_t Size = 0;
    };

    // About a second of the match.
    struct Page
    {
        uint32_t Time = 0;
        std::vector<Actor> Actors;              // everybody when it begins, then who came later, in order
        std::vector<Event> Events;              // in order
        Bytes Data;

        void Add(uint32_t time, uint16_t opcode, uint64_t source, void const* data, std::size_t size);
    };

    struct Person
    {
        std::string Name;
        uint8_t Race = 0;
        uint8_t Gender = 0;
        uint8_t Class = 0;
        bool Bot = false;
    };

    struct Request
    {
        uint32_t From = 0;
        uint32_t To = 0;
        uint64_t Star = 0;
        uint64_t Target = 0;                    // the one the reason speaks of
        uint8_t Reason = 0;                     // PlayScore::Reason
        uint16_t Value = 0;
        uint8_t Carried = 0;                    // what is carried in this kind of match, 0: a flag, 1: an orb
        std::vector<std::pair<uint32_t, uint64_t>> Keys;    // when who matters, for the camera
        float Yards = 60.f;                     // of the star, for those who only stand around
        std::size_t ActorsMost = 40;
        std::size_t BytesMost = 512 * 1024;     // a third of it or less once it is packed
    };

    // Whether a packet that is sent to everybody around somebody belongs in a recording.
    bool Records(uint16_t opcode);

    // Where a create block's movement says a unit is.
    bool PlaceOf(Actor const& actor, float (&place)[3]);

    // A GUID that no server hands out: the kind (and the creature's entry) of the real one, a counter of its own.
    uint64_t StandInGuid(uint64_t guid, uint32_t serial, uint8_t index);

    // The same packet between the stand-ins. False: nobody the clip knows did it.
    using Aliases = std::unordered_map<uint64_t, uint64_t>;
    bool Rewrite(uint16_t opcode, uint8_t const* data, std::size_t size, Aliases const& aliases, Bytes& out);

    // The clip, ready to be packed and sent. Empty: the recording has no such seconds or no such star.
    Bytes Cut(std::deque<Page> const& pages, std::unordered_map<uint64_t, Person> const& people, Request const& request,
        uint32_t serial);

    // The body of the packet that says what is to come: who it is about and what they did.
    Bytes Card(Bytes const& clip, uint16_t serial);

    // Packs a clip and cuts it into the bodies of the packets that carry it, a little at a time.
    class Packer
    {
    public:
        // Small enough not to hold up what the match's end has to say to a slow connection.
        static constexpr std::size_t PieceMost = 8 * 1024;

        Packer(Bytes clip, uint16_t serial);
        ~Packer();

        Packer(Packer const&) = delete;
        Packer& operator=(Packer const&) = delete;

        // Goes on with at most `input` bytes of the clip. True: `Piece` is ready to be sent.
        bool Next(std::size_t input);
        Bytes const& Piece() const { return _piece; }
        bool Done() const { return _done; }             // that was the last one
        std::size_t Sent() const { return _sent; }      // bytes of the pieces so far
        uint32_t Count() const { return _index; }

    private:
        Bytes _clip;
        uint16_t _serial;
        std::unique_ptr<z_stream_s> _stream;
        Bytes _piece;
        std::size_t _at = 0;                            // of the clip, already packed
        std::size_t _used = 0;                          // of the piece
        std::size_t _sent = 0;
        uint32_t _index = 0;
        bool _done = false;
    };
}

#endif
