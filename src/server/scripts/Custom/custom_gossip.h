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

#ifndef CUSTOM_GOSSIP_H
#define CUSTOM_GOSSIP_H

#include "Define.h"

#include <string>
#include <vector>

class Player;

// Tavern gossip: two bots in an inn talk about what real players did lately, and get some of it wrong.
//
// What happened is true and comes from the realm itself: whom somebody killed and by whom they were, what ate them, a fall, a
// duel, a match, a picture. Then one of the two tells it, and what it tells has a number, a foe or an ending of its own; as a
// rule the other knows better. Each thing that happened is told to the same account once.
//
// Nobody is given away. A story is at least a quarter of an hour old, a place is never named while the one it is about is in
// it, and nothing is kept of what staff does with .gm on, nor of what a tale keeps secret.
//
// Everything is a Centurion.Gossip.* switch, applied on .reload config.
namespace Gossip
{
    enum class Kind : uint8
    {
        None = 0,
        Slew,               // killed another player or a bot
        SlainBy,            // the other way round
        Mauled,             // by something that lives here
        Fell,
        Drowned,
        Burned,             // in lava, or in something green
        DuelWon,
        DuelLost,
        Mokgora,            // won one to the death
        MatchWon,           // a battleground or an arena
        MatchLost,
        Grew,               // a level with a 5 or a 0 at its end
        Critter,            // killed something small that had done nothing
        Giant,              // killed something large that had
        Spared,             // let somebody live
        Mocked,             // the same, and laughed
        Fled,
        Kissed,             // somebody who was an enemy
        Painted,            // hangs in an inn
        Max
    };

    // --- the words (custom_gossip_lines.cpp) --------------------------------

    // How one of the two has it, what the other says to that (it is the truth, as far as the realm knows), and what the first
    // has to say then.
    struct Claim
    {
        Kind What;
        char const* Wrong;
        char const* Right;
        char const* Back;
        bool Plain = false;             // Right flatly denies Wrong: there can be a bet on it
    };

    // What is said around it. A line break is a pause.
    enum class Part : uint8
    {
        Opener,             // A: have you heard
        Closer,             // B: the last word
        CloserPresent,      // B: and the one it is about sits there
        Liar,               // B: you were not there
        Witness,            // A: I was
        BetA, BetB,         // a silver on it
        AskThem,            // A: ask them, they are here
        TheySayYes, TheySayNo, TheySayNothing,
        NobodyToAsk,
        ToastA, ToastB, ToastC,         // to the dead
        CastA, CastB, CastFall, CastUp, // playing it with two
        MisnameA, MisnameB, MisnameC,
        Caught, CaughtB,                // it was about to say something, and there they are
        MoreB, MoreEnd,                 // each time there are more of them
        VerseWon, VerseLost, VerseOther, VerseB, VerseA,
        Idle,               // while nobody is near
        Max
    };

    char const* KeyOf(Kind kind);               // "slew", for commands
    Kind FromKey(std::string const& key);
    std::vector<Claim const*> const& ClaimsOf(Kind kind);
    char const* Pick(Part part);

    // --- for the rest of the realm ------------------------------------------

    // How a tale ended for somebody: Spared, Mocked or Fled, and with whom. World thread.
    void TaleEnded(Player* person, std::string const& other, Kind how);
    // Somebody's picture hangs in the inn of that place now. World thread.
    void Hung(uint32 person, std::string const& place);
    // Two of them are talking around this person, or about to. World thread.
    bool IsTalkingTo(Player const* person);
}

#endif
