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
// Nothing is written down, and nothing here costs more than a look at one number, unless
// Centurion.PlayOfTheGame.Enable is on and somebody in the match has asked for plays.

#include "BattlegroundPlayClip.h"
#include "BattlegroundPlayScore.h"
#include "Define.h"
#include "ObjectGuid.h"

#include <atomic>
#include <deque>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

class Battleground;
class DynamicObject;
class Player;
class Unit;
class WorldObject;
class WorldPacket;

// The recorder of one match. The map's thread writes to it, the world's thread looks after it while no map is being
// updated: they never meet, so there is no lock.
class BattlegroundPlay
{
public:
    explicit BattlegroundPlay(Battleground* bg);
    ~BattlegroundPlay();

    BattlegroundPlay(BattlegroundPlay const&) = delete;
    BattlegroundPlay& operator=(BattlegroundPlay const&) = delete;

    void Update();
    void OnPacket(WorldObject const* source, WorldPacket const& packet);
    void OnArea(DynamicObject const* area, bool added);
    void OnKill(Player const* victim, Player const* killer);
    void OnHeal(Player const* healer, Player const* victim, uint32 gain);
    void OnScore(Player const* player, uint32 type);

    // The match is decided, everybody still stands where they stood. Sends the play and returns how long the clients
    // are busy with it, in milliseconds; 0: there is none.
    uint32 End();

private:
    struct Track
    {
        uint8 Type = 0;
        std::vector<uint32> Values;                         // as last written down, one for each of its fields
        uint32 Heard = 0;                                   // when it last did something
        bool Lies = false;                                  // a ghost: the body stays where it fell
    };

    struct Save
    {
        PlayScore::Moment Done;
        uint32 Due = 0;
    };

    uint32 Now() const;
    bool SomebodyWatches() const;
    void Forget();
    Unit* FindActor(ObjectGuid guid) const;
    void Follow(Unit const* unit);
    void WriteDown(ObjectGuid guid, Track& track, Unit const* unit);
    PlayClip::Actor Portrait(ObjectGuid guid, Track const& track, Unit const* unit) const;
    void Sample();
    void NoteCarriers();
    PlayScore::Moment MomentOf(PlayScore::Deed deed, Player const* star, Player const* target, float yards) const;
    void SettleSaves(bool last);
    void Keep(PlayScore::Play const& play);

    Battleground* _bg;
    PlayScore::Numbers _numbers;
    uint32 _started;                                        // GameTime::GetGameTimeMS()
    uint32 _sampled = 0;
    bool _writing = false;
    bool _over = false;

    std::deque<PlayClip::Page> _pages;
    std::unordered_map<ObjectGuid, Track> _tracks;
    std::unordered_map<ObjectGuid, PlayClip::Actor> _areas; // of spells, on the ground right now
    std::unordered_map<uint64, PlayClip::Person> _people;
    std::unordered_map<ObjectGuid, float> _carriers;        // to the yards they still had to go a moment ago
    std::unordered_map<ObjectGuid, uint32> _lastSaved;
    std::vector<Save> _saves;

    PlayScore::Judge _judge;
    PlayClip::Bytes _clip;                                  // of the best play so far
    uint32 _clipLength = 0;
};

namespace PlayOfTheGame
{
    // How many matches are writing themselves down.
    extern std::atomic<int32> Recorders;

    void Broadcast(WorldObject const* source, WorldPacket const* packet);
    void Area(DynamicObject const* area, bool added);
    void Heal(Unit const* healer, Unit const* victim, uint32 gain);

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

    // `victim` has just been healed by `gain`.
    inline void OnHeal(Unit const* healer, Unit const* victim, int32 gain)
    {
        if (gain > 0 && Recorders.load(std::memory_order_relaxed))
            Heal(healer, victim, uint32(gain));
    }

    // With every update of a match under way. `play` is made when it is to have one.
    void Update(Battleground* bg, std::unique_ptr<BattlegroundPlay>& play);

    // For the script half (custom_play_of_the_game.cpp).
    TC_GAME_API void OnConfigLoad();
    TC_GAME_API void OnLogout(Player* player);
    // CCGAMEREQ PLAY:1 - this client shows plays - and PLAY:0.
    TC_GAME_API void HandleRequest(Player* player, std::string_view argument);
}

#endif
