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

#ifndef TRINITYCORE_BATTLEGROUND_PLAY_H
#define TRINITYCORE_BATTLEGROUND_PLAY_H

// Centurion: Play of the Game. When a battleground or arena is decided, everybody who asked for it (the Mados client's
// option) is sent the best few seconds of the match and sees them played by stand-ins, before the podium and the
// scoreboard.
//
// The match writes itself down while it runs, the last twelve seconds or so of it: once a second how everybody
// stands, and in between the movement, spell, swing and aura packets as they are sent to everybody around. When a play
// that beats all before it is over, its seconds are cut out and kept; the rest is forgotten. Which play that is,
// BattlegroundPlayScore decides; what a clip looks like, BattlegroundPlayClip.
//
// As the match ends everybody who is to see it gets a card, one small packet: who it is about and what they did. The
// clip follows in small pieces behind the final scores and all the rest, no faster than a slow line can take.
//
// Nothing is written down, and nothing here costs more than a look at one number, unless
// Centurion.PlayOfTheGame.Enable is on and somebody in the match has asked for plays. (But clutch heals and interrupts are
// counted in every match, for the podium: Battleground::NoteHeal and NoteInterrupt.) Then the work is done by the
// thread that updates the match's map, right after each update: no other match waits for it, and no lock is taken that
// another map might hold. What was written down 13 seconds ago is written over, so in the long run nothing is
// allocated either. Centurion.PlayOfTheGame.Measure tells how much time and memory it comes to.
//
// Nothing of it outlives the match. Decided: what was written down goes at once, the clip and the recorder with the last
// piece sent, under a second later (Battleground::EndBattleground, AfterMapUpdate). Broken off: all at once
// (Battleground::EndNow). Everybody gone, or the realm shut down: with the match itself (~Battleground). Switched off:
// after the next update of the map. It is kept in memory only, never on disk.

#include "BattlegroundPlayClip.h"
#include "BattlegroundPlayScore.h"
#include "ByteBuffer.h"
#include "Define.h"
#include "ObjectGuid.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

class Battleground;
class DynamicObject;
class Player;
class SpellInfo;
class Unit;
class WorldObject;
class WorldPacket;

// The recorder of one match. All it does it does on the thread that updates the match's map, or on the world's while no
// map is being updated: they never meet, so there is no lock.
class BattlegroundPlay
{
    using Clock = std::chrono::steady_clock;

public:
    explicit BattlegroundPlay(Battleground* bg);
    ~BattlegroundPlay();

    BattlegroundPlay(BattlegroundPlay const&) = delete;
    BattlegroundPlay& operator=(BattlegroundPlay const&) = delete;

    // After every update of the match's map, by the thread that did it; when that began.
    void Tick(Clock::time_point mapBegan);
    void OnPacket(WorldObject const* source, WorldPacket const& packet);
    void OnArea(DynamicObject const* area, bool added);
    void OnKill(Player const* victim, Player const* killer);
    // What a heal would be if it saves somebody, nobody's while nothing is written down; and that it did.
    PlayScore::Moment SaveBy(Player const* healer, Player const* victim, float healthPct);
    void OnSaved(PlayScore::Moment const& moment);
    void OnInterrupt(Player const* player, Player const* target, bool wasHeal);
    // A hit of `attacker`'s was on its way to somebody who has vanished from it; about what it would have done.
    void OnVanished(Player const* player, Player const* attacker, uint32 damage);
    // Damage that did something to an enemy, or healing to somebody of the same side.
    void OnEffort(PlayScore::Deed what, Player const* player, Player const* target, uint32 amount);
    void OnScore(Player const* player, uint32 type);

    // The match is decided, everybody still stands where they stood. Sends the card and returns how long the clients
    // are busy with the play, in milliseconds; 0: there is none.
    uint32 End();
    bool IsOver() const { return _over; }
    // Over, and nothing left to send: whoever holds it lets it go.
    bool IsDone() const { return _over && !_packer; }

private:
    struct Track
    {
        uint8 Type = 0;
        std::vector<uint32> Values;                         // as last written down, one for each of its fields
        uint32 Heard = 0;                                   // when it last did something
        bool Lies = false;                                  // a ghost: the body stays where it fell
        Unit const* Here = nullptr;                         // only within Sample
    };

    // Somebody kept in hard crowd control by somebody.
    struct Hold
    {
        ObjectGuid Holder;
        ObjectGuid Held;
        uint32 Began = 0;
        uint32 Seen = 0;                                    // the last time it was still so
        bool Carried = false;
        bool Told = false;
    };

    // The damage or the healing somebody is doing, until it is told to the judge.
    struct Effort
    {
        PlayScore::Moment Done;
        uint32 Began = 0;
        uint32 Hardest = 0;                                 // the most at once: its target is the one it is about
    };

    // Somebody with the objective, and how far they still have to go.
    struct Carrier
    {
        ObjectGuid Guid;
        float Goal[2] = { 0.f, 0.f };
        bool HasGoal = false;
        float Yards = -1.f;
    };

    // A flag let go by somebody alive with enemies around: a handoff once a teammate has it.
    struct Handoff
    {
        PlayScore::Moment Done;                             // as it was let go
        uint32 Team = 0;
        float At[2] = { 0.f, 0.f };
        ObjectGuid Receiver;                                // empty until then
    };

    // Centurion.PlayOfTheGame.Measure. In nanoseconds and bytes.
    struct Cost
    {
        uint32 Ticks = 0;                                   // updates of the map while the match ran
        uint64 Map = 0, MapMost = 0;                        // all they took
        uint64 Own = 0, OwnMost = 0;                        // the recorder's part of that
        uint32 OwnLong = 0;                                 // how often that was more than a millisecond
        uint64 Tick = 0;                                    // of the update under way
        uint32 Packets = 0;
        uint64 PacketBytes = 0;
        uint32 Cuts = 0;
        uint64 CutMost = 0;
        uint64 Memory = 0;                                  // at most, of all there is of the match
        uint32 Length = 0, Recorded = 0;                    // of the match, milliseconds
        uint32 PageSeen = 0;
        uint32 Players = 0, People = 0;                     // at the end
        uint32 Clip = 0, Packed = 0, Pieces = 0, Sending = 0;
        uint64 Pack = 0, PackMost = 0;                      // after the match, all of it and the longest at once
    };

    // Counts the time until it goes.
    class Spent
    {
    public:
        Spent(bool measure, uint64& sum) : _sum(measure ? &sum : nullptr), _began(measure ? Clock::now() : Clock::time_point()) { }
        ~Spent()
        {
            if (_sum)
                *_sum += Since(_began);
        }

        Spent(Spent const&) = delete;
        Spent& operator=(Spent const&) = delete;

    private:
        uint64* _sum;
        Clock::time_point _began;
    };

    static uint64 Since(Clock::time_point began);

    uint32 Now() const;
    bool SomebodyWatches() const;
    void SetWriting(bool writing);
    void Forget();
    Player* FindPlayer(ObjectGuid guid) const;
    Track& Follow(Unit const* unit);
    void WriteDown(ObjectGuid guid, Track& track, Unit const* unit);
    void Portrait(ObjectGuid guid, Track const& track, Unit const* unit, PlayClip::Actor& actor);
    PlayClip::Actor& NewActor(PlayClip::Page& page);
    void TurnPage();
    void Record();
    void Sample();
    void NoteCarriers(bool newPage);
    void NoteDrops();
    void NoteCatch(Player const* player);
    PlayScore::Moment MomentOf(PlayScore::Deed deed, Player const* star, Player const* target, float yards) const;
    bool Carries(ObjectGuid guid) const;
    void NoteHolds(bool last);
    void NoteEfforts(bool last);
    void Keep(PlayScore::Play const& play);
    uint32 SendCard();
    void SendPieces();
    void Count(Clock::time_point mapBegan);
    void CountOwn();
    void Report() const;

    Battleground* _bg;
    uint32 const _mapId;
    uint32 const _instanceId;
    PlayScore::Numbers _numbers;
    uint32 _started;                                        // GameTime::GetGameTimeMS()
    uint32 _sampled = 0;
    bool _writing = false;
    bool _over = false;

    std::deque<PlayClip::Page> _pages;
    std::unordered_map<ObjectGuid, Track> _tracks;
    std::unordered_map<ObjectGuid, PlayClip::Actor> _areas; // of spells, on the ground right now
    std::unordered_map<uint64, PlayClip::Person> _people;
    std::vector<Carrier> _carriers;                         // a moment ago
    std::vector<Handoff> _handoffs;                         // the last seconds'
    std::vector<Hold> _holds;                               // right now
    PlayScore::Chains _chains;
    std::vector<Effort> _efforts;                           // the last second's

    // Used again and again.
    std::vector<PlayClip::Actor> _spareActors;
    PlayClip::Bytes _changes;
    ByteBuffer _scratch;
    std::vector<ObjectGuid> _carrierGuids;

    PlayScore::Judge _judge;
    PlayClip::Bytes _clip;                                  // of the best play so far
    uint16 _clipSerial = 0;
    uint32 _clipLength = 0;

    std::unique_ptr<PlayClip::Packer> _packer;              // the clip on its way
    GuidVector _receivers;
    uint32 _nextPiece = 0;

    bool const _measure;
    Cost _cost;
};

namespace PlayOfTheGame
{
    // How many matches are writing themselves down.
    extern std::atomic<int32> Recorders;
    // How many matches have a recorder at all, also one that waits, or sends its clip.
    extern std::atomic<int32> Existing;

    void Broadcast(WorldObject const* source, WorldPacket const* packet);
    void Area(DynamicObject const* area, bool added);
    void Heal(Unit const* healer, Unit const* victim, uint32 gain);
    void Interrupt(Unit const* caster, Unit const* target, SpellInfo const* spell);
    void Vanished(Unit const* caster, Unit* target, SpellInfo const* spell, uint32 damage, bool crit);
    void Damage(Player const* attacker, Unit const* victim, uint32 damage);

    // Something was sent to everybody around `source`.
    inline void OnBroadcast(WorldObject const* source, WorldPacket const* packet)
    {
        if (Recorders.load(std::memory_order_relaxed))
            Broadcast(source, packet);
    }

    // A spell's area came to lie on the ground, or went.
    inline void OnArea(DynamicObject const* area, bool added)
    {
        if (Recorders.load(std::memory_order_relaxed))
            Area(area, added);
    }

    // `victim` has just been healed by `gain`. Clutch heals are counted whether or not any match writes itself down.
    inline void OnHeal(Unit const* healer, Unit const* victim, int32 gain)
    {
        if (gain > 0 && healer && victim)
            Heal(healer, victim, uint32(gain));
    }

    // `attacker` is about to take `damage` of `victim`'s health.
    inline void OnDamage(Player const* attacker, Unit const* victim, uint32 damage)
    {
        if (damage && Recorders.load(std::memory_order_relaxed))
            Damage(attacker, victim, damage);
    }

    // An interrupt of `caster`'s has just cut off `spell`, which `target` was casting. Counted likewise.
    inline void OnInterrupt(Unit const* caster, Unit const* target, SpellInfo const* spell)
    {
        if (caster && target && spell)
            Interrupt(caster, target, spell);
    }

    // `spell` of `caster`'s has reached `target`, whose Vanish made them immune to it meanwhile: `damage` before armour and
    // the like, and without what a critical hit adds.
    inline void OnVanished(Unit const* caster, Unit* target, SpellInfo const* spell, int32 damage, bool crit)
    {
        if (damage > 0 && caster && target && spell && Recorders.load(std::memory_order_relaxed))
            Vanished(caster, target, spell, uint32(damage), crit);
    }

    // Whether any match may have a recorder: one of the settings is on.
    extern std::atomic<bool> Wanted;

    void AfterMapUpdate(Battleground* bg, std::chrono::steady_clock::time_point began);

    // Stands in BattlegroundMap::Update for as long as that takes.
    class MapTick
    {
    public:
        explicit MapTick(Battleground* bg) : _bg(Wanted.load(std::memory_order_relaxed) || Existing.load(std::memory_order_relaxed) ? bg : nullptr)
        {
            if (_bg)
                _began = std::chrono::steady_clock::now();
        }

        ~MapTick()
        {
            if (_bg)
                AfterMapUpdate(_bg, _began);
        }

        MapTick(MapTick const&) = delete;
        MapTick& operator=(MapTick const&) = delete;

    private:
        Battleground* _bg;
        std::chrono::steady_clock::time_point _began;
    };

    // For the script half (custom_play_of_the_game.cpp).
    TC_GAME_API void OnConfigLoad();
    // CCGAMEREQ PLAY:1 - this client shows plays - and PLAY:0.
    TC_GAME_API void HandleRequest(Player* player, std::string_view argument);
    // CCGAMEREQ PLAYEND:... - how a play went on this client, for the log: why somebody did not see it.
    TC_GAME_API void HandleEnd(Player* player, std::string_view argument);
}

#endif
