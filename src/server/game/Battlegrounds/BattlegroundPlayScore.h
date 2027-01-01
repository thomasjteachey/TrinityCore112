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

#ifndef TRINITYCORE_BATTLEGROUND_PLAY_SCORE_H
#define TRINITYCORE_BATTLEGROUND_PLAY_SCORE_H

// Centurion: which moment of a match is its Play of the Game. Only the choosing: what happened comes from
// BattlegroundPlay.cpp, and nothing here knows of the game's classes, so clientedits/mados/test_play_of_the_game
// compiles it by itself.

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace PlayScore
{
    // Everything there is to tune. Points are compared with each other and with the least a play needs
    // (Centurion.PlayOfTheGame.MinScore, 0: there is always one); a plain killing blow is the 100 the rest is measured by,
    // in about the proportions of Heroes of the Storm's most valuable player, as on the podium (BattlegroundPodium.h).
    struct Numbers
    {
        // One play is what one player did within this time.
        uint32_t WindowMs = 6000;

        float Kill = 100.f;
        // The second kill of the play counts half as much again, the third twice as much, and so on.
        float KillStep = 0.5f;
        // On top of a killing blow.
        float CarrierKill = 80.f;               // the victim carried the flag (or an orb)
        float CarrierNearCapture = 120.f;       // ... and was about to score with it
        float CaptureCloseYards = 40.f;
        float LowHealth = 30.f;                 // the killer was nearly dead
        float LowHealthPct = 20.f;
        float Outnumbered = 20.f;               // each enemy near the player more than friends, themself included
        uint32_t OutnumberedMost = 3;
        float NearYards = 30.f;
        float LastBlow = 40.f;                  // it ended the match

        float Capture = 140.f;
        float CaptureContested = 20.f;          // each enemy that was next to them
        uint32_t CaptureContestedMost = 3;
        float ContestedYards = 20.f;
        float WinningCapture = 60.f;            // it ended the match, with an enemy next to them: a walk home is no feat

        // A heal that kept somebody alive: they were this low, got this much back, and lived on.
        float Save = 120.f;
        float SaveHealthPct = 20.f;
        float SaveCloseCall = 40.f;
        float SaveCloseCallPct = 10.f;
        float SaveGainPct = 15.f;
        uint32_t SaveSurviveMs = 3000;
        uint32_t SaveAgainMs = 5000;            // the same player is saved once in this time

        // A cast of an enemy's cut off. Alone it is no play, not even in an arena.
        float Interrupt = 40.f;
        float InterruptHeal = 30.f;             // it was a heal
        // An enemy kept in hard crowd control: this much for the shortest that counts, rising to ControlLong. One alone
        // is no play either; what one player holds within a play is worth ControlMost and no more, less than two kills.
        float Control = 30.f;
        float ControlLong = 70.f;
        float ControlMost = 200.f;
        uint32_t ControlFromMs = 4000;
        uint32_t ControlLongMs = 8000;
        uint32_t ControlGapMs = 500;            // from one stun into the next is one hold
        float HinderedCarrier = 30.f;           // either of them on the carrier

        float BaseTaken = 60.f;
        float BaseDefended = 60.f;
        float FlagReturn = 60.f;

        // Damage and healing, for as much as one player's whole health of it: what goes on between the kills lifts a play,
        // and is one itself when a match has nothing better. In one play each is worth EffortMost and no more.
        float Damage = 25.f;
        float Healing = 25.f;
        float EffortMost = 90.f;
        uint32_t EffortMs = 1000;               // what somebody does within this time is one deed

        // Who dies in the middle of it loses as much as a kill gives.
        float Death = -100.f;

        // Killing a bot is a kill like any other. Hurting, holding or interrupting one is worth this much of the same done to
        // a person, and what a bot does itself this much. A match without a human play worth showing still shows the bot's.
        float BotVictim = 0.75f;
        float BotStar = 0.5f;

        // Arenas have fewer players and no objectives: this much of the least a battleground play needs.
        float ArenaMinScore = 0.7f;

        // What is shown around it.
        uint32_t LeadMs = 2000;                 // before the first deed ...
        uint32_t LeadLastMs = 4000;             // ... and at least so long before the last
        uint32_t TailMs = 1500;                 // after the last deed
        uint32_t LongestMs = 8000;
    };

    enum class Deed : uint8_t
    {
        Kill,
        Capture,
        Save,
        BaseTaken,
        BaseDefended,
        FlagReturn,
        Interrupt,
        HardControl,                            // its time is the middle of it, so that a kill meanwhile is always near
        Damage,                                 // dealt to enemies within EffortMs
        Healing,                                // done to teammates in a fight, likewise
        Death                                   // the star's own
    };

    // One thing a player did.
    struct Moment
    {
        uint32_t Time = 0;
        uint64_t Star = 0;                      // who did it
        uint64_t Target = 0;                    // to whom, 0: nobody
        Deed What = Deed::Kill;
        bool StarIsBot = false;
        bool TargetIsBot = false;
        bool TargetCarried = false;
        float CarrierToCapture = -1.f;          // yards the carrier still had to go, below 0: unknown
        float StarHealthPct = 100.f;
        float TargetHealthPct = 100.f;          // Save: before the heal
        bool WasHeal = false;                   // Interrupt: of a heal
        uint32_t HeldMs = 0;                    // HardControl: how long, ControlLongMs at most
        uint32_t Amount = 0;                    // Damage and Healing: how much ...
        float Bars = 0.f;                       // ... and in whole healths of those it was done to
        uint32_t EnemiesNear = 0;               // within NearYards, or ContestedYards for a capture
        uint32_t FriendsNear = 0;               // the star not counted
        bool EndedMatch = false;
    };

    // What the title card says about it. The numbers are part of the clip format.
    enum class Reason : uint8_t
    {
        Kills = 1,                              // value: how many
        StoppedCarrier = 2,                     // value: how many kills in all
        Capture = 3,                            // value: enemies around
        Save = 4,                               // of the target
        BaseTaken = 5,
        BaseDefended = 6,
        FlagReturn = 7,
        LastBlow = 8,
        Interrupts = 9,                         // value: how many casts
        HardControl = 10,                       // value: how many enemies
        Damage = 11,                            // value: how much. Only when there was nothing else
        Healing = 12
    };

    struct Play
    {
        float Points = 0.f;
        uint64_t Star = 0;
        bool StarIsBot = false;
        Reason Why = Reason::Kills;
        uint32_t Value = 0;
        uint64_t Target = 0;                    // the one the reason speaks of, or the last
        uint32_t From = 0;                      // what to show
        uint32_t To = 0;
        std::vector<Moment> Moments;            // in order
    };

    // Points of a row of deeds by one player, in order.
    float Points(Numbers const& numbers, std::vector<Moment> const& moments);
    // The play a row of deeds makes, whatever it is worth.
    Play Describe(Numbers const& numbers, std::vector<Moment> const& moments);

    // Listens to a match and hands out each play that is better than all before it, once it is over.
    class Judge
    {
    public:
        explicit Judge(Numbers const& numbers, float least) : _numbers(numbers), _best(least) { }

        void Add(Moment const& moment);
        // A play that beats the best so far and whose last second has been recorded.
        std::optional<Play> Take(uint32_t now);
        // The match is over: whatever was done just now ended it (a kill only where killing wins).
        void EndMatch(uint32_t now, bool killsWin);
        // Take at the end of the match: nothing more will come, so nothing is waited for.
        std::optional<Play> TakeLast(uint32_t now);
        float Best() const { return _best; }

    private:
        std::optional<Play> TakeBest(uint32_t now, bool last);
        void Weigh(std::vector<Moment> const& moments, std::size_t index);
        void Lower(std::vector<Moment> const& moments, Moment const& death);

        Numbers _numbers;
        float _best;
        std::map<uint64_t, std::vector<Moment>> _recent;    // by star, in order
        std::map<uint64_t, Play> _pending;                  // the best of each star that is not handed out
    };
}

#endif
