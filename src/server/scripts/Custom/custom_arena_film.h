#ifndef CUSTOM_ARENA_FILM_H
#define CUSTOM_ARENA_FILM_H

#include "ObjectGuid.h"
#include "Position.h"
#include "QueryCallback.h"
#include "WorldPacket.h"
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class GridMap;
namespace VMAP { class VMapManager2; }

// What BGReplay.cpp keeps of an arena match: what the clients of its players were sent.
namespace ArenaTape
{
    struct Who
    {
        uint32 Ms = 0;              // from when on
        ObjectGuid Guid;
        std::string Name;
        uint8 Race = 0;
        uint8 Class = 0;
        uint8 Gender = 0;
        uint32 Team = 0;
    };

    struct Frame
    {
        uint32 Ms = 0;              // since the gates opened
        WorldPacket Packet;
    };

    struct Tape
    {
        std::vector<Who> People;    // as they were at the beginning
        std::vector<Who> Changes;   // other sides in the next round, another life
        std::vector<Frame> Frames;
    };

    // Reads character_arena_replays.contents, on any thread. BGReplay.cpp is compiled into the script loader and once more by
    // itself, so nothing may call into it: it puts its function here.
    extern bool (*Read)(std::string const& contents, Tape& tape);
}

// A saved match, played back on the realm: everybody in it as he was at a moment, for custom_arena_live.cpp to point its
// camera at. It has the walls and the ground of its arena itself, so no map of the realm is touched.
class ArenaFilm
{
public:
    static constexpr uint32 LAST_LOOK_MS = 5 * IN_MILLISECONDS;    // who won, after the last blow

    struct Cast
    {
        uint32 Spell = 0;
        bool Channels = false;
        uint32 Ends = 0;
        ObjectGuid Target;
    };

    struct Aura
    {
        uint32 Spell = 0;
        uint32 Longest = 0;         // 0: until it is taken away
        uint32 Ends = 0;
    };

    struct Somebody
    {
        ObjectGuid Guid;
        ArenaTape::Who Is;
        bool Plays = false;         // else an animal or a totem
        bool There = false;
        std::vector<uint32> Values;
        Cast Casts;
        std::map<uint8, Aura> Auras;

        uint32 Value(uint32 field) const { return field < Values.size() ? Values[field] : 0; }
        uint8 Byte(uint32 field, uint8 offset) const { return uint8(Value(field) >> (offset * 8)); }
        ObjectGuid GuidAt(uint32 field) const { return ObjectGuid(uint64(Value(field + 1)) << 32 | Value(field)); }
        float Scale() const;
        bool OnStage() const;       // neither gone nor a ghost
        bool Alive() const;
    };

    // A place somebody is known to have been at.
    struct Step
    {
        uint32 Ms = 0;
        Position At;
        uint32 Moves = 0;           // movement flags
        float Up = 0.0f;            // yards a second, while he falls
        bool Leaps = false;         // he did not walk here: a blink, another round
        bool Led = false;           // from here he is moved along a path of the realm's: a charge, an animal
    };

    struct Event
    {
        enum What { KILL, SPELL, SWING } Type;
        ObjectGuid First;           // who does it
        ObjectGuid Second;
        uint32 Spell = 0;
        bool Left = false;
    };

    // `seconds`: only the last of it, the last look included; 0: all of it.
    ArenaFilm(ArenaTape::Tape&& tape, uint32 mapId, std::vector<uint64> const& winners, uint32 seconds, std::string const& dataPath);
    ~ArenaFilm();

    uint32 MapId() const { return _mapId; }
    uint32 Begins() const { return _begins; }
    uint32 Length() const { return _length; }                       // without the last look
    std::string const& Names() const { return _names; }             // "A, B vs C, D", as they stood at the beginning
    std::string Winners() const;                                    // empty: a draw, or nobody knows

    void Run(uint32 ms);                                            // forward only
    uint32 Now() const { return _now; }
    std::vector<Event> TakeEvents() { return std::move(_events); }
    std::unordered_map<ObjectGuid, Somebody> const& Everybody() const { return _everybody; }
    Somebody const* Find(ObjectGuid guid) const;
    Somebody const* OwnerOf(Somebody const& animal) const;          // nullptr: not one that fights beside somebody
    Step Where(ObjectGuid guid) const;                              // now, between the two places that are known

    bool InView(Position const& from, Position const& to) const;
    float Height(float x, float y, float z) const;

private:
    struct Track
    {
        std::vector<Step> Steps;
        int64 Late = 0;             // the realm's clock less the one in his packets
        uint32 Stamp = 0;
        bool Timed = false;
    };

    void Scout();
    void Assemble();
    void Put(ObjectGuid guid, Step step);
    static Step Between(Track const& track, uint32 ms);
    void Moved(WorldPacket& packet);
    void Play(WorldPacket& packet);
    void Update(ByteBuffer& data);
    void Movement(ByteBuffer& data, Somebody* who);
    void Values(ByteBuffer& data, Somebody* who);
    void Walk(WorldPacket& packet);
    void SpellPacket(WorldPacket& packet);
    void AuraPacket(WorldPacket& packet);
    void Hurt(ObjectGuid attacker, ObjectGuid victim);
    Somebody* Known(ObjectGuid guid);
    void LoadArena(std::string const& dataPath);

    uint32 _mapId;
    uint32 _begins = 0;
    uint32 _length = 0;
    uint32 _now = 0;
    std::string _names;
    std::vector<uint64> _winners;
    ArenaTape::Tape _tape;
    size_t _frame = 0;
    size_t _change = 0;
    std::unordered_map<ObjectGuid, Somebody> _everybody;
    std::unordered_map<ObjectGuid, Track> _tracks;                  // of the whole match, found before it is shown
    bool _scouts = false;
    std::unordered_map<ObjectGuid, ObjectGuid> _lastHurt;           // by whom
    std::vector<Event> _events;
    std::unique_ptr<VMAP::VMapManager2> _walls;
    std::unordered_map<uint32, std::unique_ptr<GridMap>> _ground;
};

// Gets one film at a time from the database and holds it; neither reading nor unpacking holds the realm up.
class ArenaProjector
{
public:
    // The film of the last `seconds` of a replay (0: all of it), from some later moment on. Ask as often as you like; while
    // another one is still on its way this does nothing.
    void Ask(uint32 replay, uint32 seconds);
    void Drop();
    void Update();
    bool Busy() const { return _query || _work.valid(); }
    uint32 Replay() const { return _replay; }
    bool Failed() const { return _failed; }
    std::shared_ptr<ArenaFilm> const& Film() const { return _film; }

private:
    uint32 _replay = 0;
    uint32 _seconds = 0;
    bool _failed = false;
    std::optional<QueryCallback> _query;
    std::future<std::shared_ptr<ArenaFilm>> _work;
    std::shared_ptr<ArenaFilm> _film;
};

// The replays that can be shown, newest first.
namespace ArenaFilms
{
    struct Saved
    {
        uint32 Id = 0;
        uint32 Length = 0;          // ms
        std::string Arena;
        std::string Day;
        std::string Names;
    };

    void Load();                    // once, before the rest
    void Update();                  // twice a second
    std::vector<Saved> const& List();
    Saved const* Find(uint32 id);
    // How long it is on the screen if no more than `most` seconds are, the last look included.
    uint32 Seconds(Saved const& saved, uint32 most);
}

#endif
