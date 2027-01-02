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

#ifndef CUSTOM_TALES_H
#define CUSTOM_TALES_H

#include "Define.h"
#include "ObjectGuid.h"

#include <string>
#include <vector>

class Player;

// The realm's tales: some thirty small things that happen to people on the road.
//
// Most are CHARACTERS - a world bot given a voice, a reason and a memory. The
// one that hunts you in limericks is the same bot every time, and it remembers
// how the last meeting ended: who died, with what, who ran, who was let go. The
// rest are SCENES - two bots settling something with steel, a last stand, a
// captive on the road, a camp, a grave. Some of either end with a bot walking
// beside you for half an hour: it fights what you fight, and then it goes.
//
// About half of them hide something. What a bot says in passing is meant: lie
// down where the seer saw you, sit with the drunk, burn the one who begs for it,
// and there is a story in it and a purse. Nothing ever announces one.
//
// Nobody in a tale is protected. A bot with a part to play is neutral to
// everybody near it whatever their War Mode says (PairStance::Peace), so it
// starts nothing unannounced - and it can be cut down at any moment, which is
// something the tale notices.
//
// Some are out of other people's stories: a gunslinger at noon, somebody with two
// cups, something up a tree. Those wear a costume, which a bot may do while it has
// a part to play and until nobody is near enough to see it taken off.
//
// Nothing happens where nobody is. A tale is staged around one person, in the
// zone they are standing in, and is over when the last person leaves it.
//
// Everything is a Centurion.Tales.* switch, applied on .reload config.
namespace Tales
{
    enum class Tale : uint8
    {
        Any = 0,            // lines anybody may use

        // The characters.
        Rhymer,             // hates you in limericks
        Scorekeeper,        // keeps the tally between you
        Coward,             // all threat, until it hurts
        Herald,             // announces a champion who never speaks
        Preacher,           // Scarlet, and certain about you
        Collector,          // wants what you are carrying
        Mimic,              // repeats you
        Twins,              // finish each other's sentences
        Deathless,          // remembers exactly how you killed it
        Duelist,            // will not strike before you have bowed
        Drunk,              // has forgotten which of you it was angry with
        Seer,               // has seen how you die
        Cultist,            // the Twilight's Hammer has your name
        Sellsword,          // somebody paid for your head; you can pay more
        Whisperer,          // you hear it long before you see it
        Beastmaster,        // speaks for the animal
        Berserker,          // knows one word, and it is your name
        Friend,             // walks with you, and then does not

        // The scenes.
        Duel,               // a matter of honour, gone too far
        LastStand,          // one against three
        Captive,            // a prisoner, two captors and a short rope
        Deserter,           // running from both sides
        BloodDebt,          // the friends of somebody you killed
        DebtRepaid,         // somebody you let live, when it matters
        LastWords,          // what a dying bot has to say
        Camp,               // a fire by the road
        Grave,              // somebody buried here
        Tavern,             // two drinkers, and what they have heard
        Stranger,           // one question, asked at dusk
        Traveller,          // hurt, and asking

        // The errand: it wants one thing, and walks with you until it is done
        // or the time is up. It can be betrayed.
        Grudge,             // help it kill a rival, who tells it differently

        // Small strange things. No two of them go the same way.
        Marked,             // hides behind you, and then somebody asks
        Homeward,           // cannot get past the last hill; later, sits across from the door
        Census,             // counts everybody, and takes your word for it
        Statue,             // there is a silver on it not moving
        House,              // lives in one that burned down
        Double,             // is you, it says
        Funeral,            // for a fish
        Auction,            // one hole, never been fallen in
        Countdown,          // to what, it does not say
        Tomorrow,           // has met you already, from the other end
        Egg,                // somebody has to sit on it; anybody may take it
        Unseen,             // wants to know whether it is dead
        Apprentice,         // is to stab you, and has only got the book
        Blade,              // it is the sword that wants to
        Toll,               // for a bridge that is not there
        Verdict,            // is a murloc a fish?
        Challenge,          // three of them, a booked arena, and nobody to fight in it
        Wagon,              // has lost a wheel, just north of here (custom_tales_wagon.inl)

        // The pictures: strangers out of somebody else's story, in costume
        // (custom_tales_pictures.inl).
        Crate,              // nobody has told it that the war is over
        Kingpin,            // wants somebody to say hello to its little friend
        Standoff,           // three of them, and nobody can blink
        Quickdraw,          // this zone is not big enough
        Wiseguys,           // funny how?
        Father,             // somebody's, it says
        Protector,          // come with it, if you want to live
        Flesh,              // it is only a wound
        Agents,             // there was nothing to see
        Trophy,             // something in the trees, and it is taking them
        Sisters,            // come and play
        Wits,               // two cups
        Pills,              // red or blue, and what it knows about itself
        Master,             // do as it does
        Race,               // to the fire and no further
        Favour,             // some day it will ask for one
        Gentleman,          // knows them, though they have not met

        // What four of those go on with, over days, with a quest in the log
        // (custom_tales_adventures.inl). Each begins as the small one.
        Hunt,               // Trophy: out after it, and it after them
        Family,             // Favour: the Don has work
        Machine,            // Protector: it does not stop
        Witness,            // Captive: a miller, and what he was hit with

        // Whoever is at the other end of one. Never set out by themselves.
        Rival,
        Hunters,

        Max
    };

    // What is being said, and when.
    enum class Moment : uint8
    {
        First,              // it has never met you
        ItWon,              // it killed you last time
        YouWon,             // you killed it last time
        YouSpared,          // you let it go
        YouMocked,          // you let it go and laughed
        YouFled,            // you ran from it
        ItFled,             // it ran from you
        YouHelped,          // you did it a kindness, or it walked with you
        Hates,              // this has been going on for a while

        NoWar,              // you are not at war, so it will not start one
        Attack,             // it starts the fight
        Struck,             // you did
        Mid,                // half dead
        Low,                // nearly
        Yield,              // on its knees
        Spared,             // and you let it live
        Mocked,             // and you let it live and laughed
        Slain,              // its last words
        Kills,              // yours
        Chase,              // you are running
        Leave,              // it goes its own way

        Offer,              // its sword, for a while
        Accept,
        Refuse,
        Road,               // walking with you
        KillShared,         // you two won a fight
        Farewell,           // its time is up
        Turned,             // you turned on it
        Betray,             // it turned on you
        Fallen,             // it died beside you

        A, B, C, D, E, F, G, H,   // a scene's own beats, in the scene's order

        // The wagon's, which has more of them than that. Three stories each.
        Slip, SlipTwo, SlipThree,       // not what it said before
        Worse, WorseTwo, WorseThree,    // and that is worse
        True, TrueTwo, TrueThree,       // the same walk, by somebody honest
        Stitch, StitchTwo, StitchThree, // and the second half of it
        Hurry,              // you have fallen behind
        Ditched,            // you said that you would come
        Accused,            // it has been caught out
        Innocent,           // and this one has not
        Bolt,               // caught, and alone
        Calls,              // from under the wagon
        Sprung,             // which it gets up from
        Sorry,              // says the one who fetched you
        Robbed,             // and blades
        Demand,             // you are not at war, so they ask
        Paid,               // nobody ever has
        Broke,              // you have less than they do
        Nerve,              // and you said no
        Surrender,          // it only does the running
        Wounded,            // struck, and it had only asked for help
        Wronged,            // its last words
        Bereft,             // what is heard from under the wagon after that
        Sorrow,             // it won, and did not want to
        Lift,               // on three
        Heave,
        Freed,
        Adopted,            // they do not look alike
        Alone,              // it will have to do it by itself

        Secret,             // somebody took it at its word: who it is, and why it said that
        Letter,             // the same from one who died of it, by post
        YouFound,           // meeting whoever did
        NotYou,             // it was asking somebody else
        Max
    };

    // Small things by the road, that ask nothing of anybody
    // (custom_tales_asides.inl).
    enum class Aside : uint8
    {
        Any = 0,
        // One bot, alone.
        Blade,              // draws it beautifully, twice
        Horse,              // and who carries whom
        Sneak,              // a shadow, or possibly a bush
        Steps,              // has lost count
        Bury,               // is it still there?
        Dance,              // it was putting the fire out
        Rabbit,             // reports to the captain
        Puddle,             // there was one this morning
        Speech,             // to a tree
        // Two.
        Bows,               // after you
        Eulogy,             // and the deceased has notes
        Scary,              // from the stomach
        Proposal,           // only wanted the way to town
        Waving,             // have never met
        Map,                // of here
        Rock,               // is being guarded
        Followed,           // by somebody about your height
        MapUp,              // up is where the sky is
        // More.
        Band,               // without the instruments
        Search,             // for one of the searchers
        Cult,               // it is ten past
        Ambush,             // who says what
        Procession,         // the other left
        // In costume.
        Droids,             // not the gnomes you are looking for
        Boulder,            // it dropped its hat
        Coconuts,           // nobody is asking
        Ring,               // are they there yet
        Max
    };

    struct AsideLine
    {
        Aside What;
        uint8 Number;
        uint8 Who;          // which of them says it
        char const* Text;
    };

    // The scenes that only happen in one zone, as they are written down
    // (custom_tales_zone_scenes_*.cpp, read by custom_tales_zones.inl).
    struct ZoneText
    {
        uint32 Zone;
        char const* Key;    // "westfall"
        char const* Text;
    };

    struct Zone
    {
        uint32 Id;
        char const* Foe;    // "the Defias"
        char const* Place;  // "Sentinel Hill"
        char const* Deed;   // a sentence somebody by a fire would say about it
    };

    // --- the words (custom_tales_lines.cpp) ---------------------------------

    char const* KeyOf(Tale tale);                    // "rhymer", for switches and commands
    Tale FromKey(std::string const& key);            // Any when there is no such tale
    // One line for this moment, or null. Its own first, then anybody's. A line
    // break in it is a pause in the speech.
    char const* PickLine(Tale tale, Moment moment);
    Zone const& ZoneLore(uint32 zoneId);
    // One of the adventures' lines of that name ("hunt.bait"), or null
    // (custom_tales_adventures_lines.cpp).
    char const* StoryLine(std::string const& key);

    char const* KeyOf(Aside aside);                  // "blade"
    Aside AsideFromKey(std::string const& key);      // Any when there is no such aside
    std::vector<ZoneText> ZoneTexts();
    // One of the aside's lines of this number, or null.
    AsideLine const* PickAsideLine(Aside aside, uint8 number);

    // --- for the rest of the realm ------------------------------------------

    // Playing a part right now, or walking with somebody: other features leave
    // it to it. Any thread.
    bool IsInTale(ObjectGuid bot);

    // One is being played for this person right now. World thread.
    bool IsWith(ObjectGuid person);
}

#endif // CUSTOM_TALES_H
