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

// What the gossips say, see custom_gossip.h.
//
// {name} {he} {him} {his} {himself} {race} {class}   the one it is about, {misname} the name as somebody misheard it
// {other} {foe} {foes}        who it was with; "orc", "orcs", or what it is called
// {wrongfoe} {wrongfoes}      somebody else entirely
// {where}                     "in Westfall", or something vague when that would give somebody away
// {times} {n} {many}          "twice", "two", and a number that is too large
// {weapon} {wrongweapon}      {level} {match} {blows} ("no killing blows", "one killing blow"), {inn}
// {me} {you}                  the two who talk
//
// What stands in Right has to be true for everything that Kind can be.

#include "custom_gossip.h"
#include "Random.h"

#include <array>
#include <cstring>

namespace Gossip
{
namespace
{
    constexpr Claim CLAIMS[] =
    {
        // ------------------------------------------------------------ killed somebody
        { Kind::Slew, "{name} killed {many} {foes} {where}. {many}! And not a scratch on {him}.", "{other}. {he} killed {other}. {times}.", "{other} must have looked like more.", true },
        { Kind::Slew, "{name} got {other} with {wrongweapon}. From behind. In the dark.", "It was {weapon}. And it was {where}, in front of everybody.", "I prefer mine.", true },
        { Kind::Slew, "They say {other} went down on one knee and begged, and {name} did it anyway.", "I heard {other} never got as far as the knee.", "So a fast {race}. That's worse." },
        { Kind::Slew, "{name} and {other} fought for a day and a night {where}.", "I know somebody who was there. He had a sandwich in his hand. He hadn't finished it.", "It may have been a large sandwich." },
        { Kind::Slew, "You know {other}? Was going about {where} with that face. {name} did something about the face.", "The whole {foe}, I heard. Not just the face.", "I was coming to that." },
        { Kind::Slew, "{name} only tapped {other} on the shoulder to ask the way {where}.", "With {weapon}?", "{he} doesn't know {his} own strength." },
        { Kind::Slew, "There was a {wrongfoe}, and {name} walked up to it, and there wasn't a {wrongfoe}.", "{other} isn't a {wrongfoe}.", "Well, not any more.", true },
        { Kind::Slew, "I had it from a {foe} that {name} cheated.", "A dead {foe}?", "They're the ones who'd know." },
        { Kind::Slew, "{name} does it for the money. {other} owed somebody something.", "{name} does it because {other} was standing {where}.", "That's a kind of owing." },

        // ------------------------------------------------------------ was killed by somebody
        { Kind::SlainBy, "{name} was set on by {many} {foes} {where}. Went down swinging.", "One {foe}. {other}. I don't know about the swinging.", "You have to leave {him} the swinging.", true },
        { Kind::SlainBy, "{other} got {name}. Terrible thing. They only ever found a boot.", "They found all of {him}. {he}'s up and about again.", "On one boot?", true },
        { Kind::SlainBy, "{name} let {other} win. It's a trap. {he}'s playing a very long game.", "{he} was lying on {his} face {where}.", "How long a game, I said." },
        { Kind::SlainBy, "That {other} ought to be ashamed. {name} was picking flowers.", "{name} is a {class}. {he} wasn't picking flowers.", "It makes a better story with the flowers." },
        { Kind::SlainBy, "{name} challenged {other} to single combat, and read the terms aloud, and somewhere in the third term {other} got bored.", "There weren't any terms. {other} just walked up and did it.", "That's what comes of no terms.", true },
        { Kind::SlainBy, "I heard {name} died {times} {where} and learned something every time.", "{other} learned something. {name} died.", "It's still learning. It's just not yours." },
        { Kind::SlainBy, "They say a {wrongfoe} killed {name}.", "It was {other}. A {foe}. I'd have that right if I were you, {name} is touchy about it.", "A {wrongfoe} would be easier to live down, is what I thought.", true },

        // ------------------------------------------------------------ killed by something that lives there
        { Kind::Mauled, "{name} was eaten. {where}. By {many} of them.", "By {other}. Singular. And not eaten, just put down.", "It wasn't hungry?\nThat's hurtful.", true },
        { Kind::Mauled, "A dragon got {name}, I'm told.", "{other}.", "From where {name} was lying it will have looked like a dragon.", true },
        { Kind::Mauled, "{other} killed {name}. {where}. Everyone's very upset.", "{other} isn't.", "Has anybody asked?" },
        { Kind::Mauled, "{name} tried to make friends with {other}.", "{name} tried to hit {other} with {weapon}, and {other} had views on that.", "It's the same thing, if you do it with an open heart." },
        { Kind::Mauled, "If {name} can be killed by {other}, what chance have we got?", "We're in here. {other} is {where}. That's the chance we've got.", "And the door? Does it lock?" },
        { Kind::Mauled, "{name} gave {his} life so that others could run away.", "What others?", "I didn't say it was well organised." },
        { Kind::Mauled, "{other} has got {name}'s purse now. And {his} hat. It's been seen in the hat.", "{other} never wanted a hat. {name} got it all back.", "I'd still like to see the hat.", true },

        // ------------------------------------------------------------ fell
        { Kind::Fell, "{name} was pushed.", "By whom? {he} was alone up there.", "That's how good they were." },
        { Kind::Fell, "{name} can fly. I know somebody who saw it, {where}.", "How did it end?", "...He only saw the first part." },
        { Kind::Fell, "A great enemy of {name}, that cliff {where}. They'd met before.", "It's a cliff. {he} walked off it.", "And did the cliff say sorry? It did not." },
        { Kind::Fell, "{name} jumped off a height {where}, for a bet.", "For nothing. {he} thought it was lower.", "Then somebody ought to have taken the bet.", true },
        { Kind::Fell, "They say {name} landed on {his} feet.", "First. Yes.", "You see? First." },

        // ------------------------------------------------------------ drowned
        { Kind::Drowned, "{name} lives with the murlocs now. Has a little hut.", "{name} drowned. {where}. {he}'s all right again.", "Then who's in the hut?", true },
        { Kind::Drowned, "{name} went under {where} to fight something with {many} arms.", "{name} went under and forgot which way was up.", "It's easily done, with that many arms about." },
        { Kind::Drowned, "{name} held {his} breath for a whole day.", "For most of one breath, I heard. Then {he} stopped.", "The holding, or the breath?", true },

        // ------------------------------------------------------------ lava
        { Kind::Burned, "{name} took a bath {where} and never said how hot it was.", "{he} said. They heard {him} on the other side of the mountain.", "But were there words in it?", true },
        { Kind::Burned, "{name} walks on fire.", "In fire. {where}. Briefly.", "On, in. You're a pedant, {you}.", true },

        // ------------------------------------------------------------ duels
        { Kind::DuelWon, "{name} beat {other} in a duel, and now {other} has to carry {his} bags for a year.", "{name} beat {other}, and they shook hands.", "Nobody shakes hands. What's the bag arrangement?", true },
        { Kind::DuelWon, "{name} fought {other} with one hand behind {his} back.", "Both hands. I know who held the coats.", "It can't have been you. You've got my coat.", true },
        { Kind::DuelWon, "{other} beat {name} in a duel, easily.", "The other way round. {name} won.", "Oh.\nThen I owe somebody an apology. And four silver.", true },
        { Kind::DuelWon, "{name} only won against {other} because of the sun.", "It was a fair fight. {where}. {name} won it.", "Somebody has to speak for the sun.", true },
        { Kind::DuelLost, "{name} lost that duel with {other} on purpose, out of kindness.", "You didn't see {his} face.", "Kindness can look like that. From the front." },
        { Kind::DuelLost, "{name} wiped the floor with {other}.", "{other} won.", "With the floor, I said. I never said who was holding whom.", true },
        { Kind::DuelLost, "{name} tripped. That's why {other} won. There was a stone.", "I've been {where}. There's no stone.", "Of course not. {other} took it home.", true },
        { Kind::Mokgora, "{name} and {other} had it out to the death, and both of them died, and both of them won.", "{name} won. {other} is the one who died.", "You take all the poetry out of it.", true },
        { Kind::Mokgora, "Mak'gora, it was. {name} and {other}. I heard they drew straws for who'd win.", "They drew weapons. To the death. {name} walked away from it.", "I thought it was high stakes for straws.", true },

        // ------------------------------------------------------------ battlegrounds and arenas
        { Kind::MatchWon, "{name} won {match} alone. Walked in, said something, and the other side went home.", "{he} had help. {blows}, {he} had. I saw the board.", "And what did the board say {he} said?", true },
        { Kind::MatchWon, "You've heard about {match}. {name} lost it for everybody.", "They won.", "Then I've been rude to the wrong {race}.", true },
        { Kind::MatchWon, "{name} got {many} of them in {match}. Before lunch.", "{blows}. It's on the board.", "The board doesn't know when lunch was.", true },
        { Kind::MatchWon, "In {match}, {name} told them all what to do, and for once they did it.", "{name} shouted, everybody ran the other way, and the enemy was there. They won.", "That's leadership, {you}." },
        { Kind::MatchLost, "{name} won {match}. Single-handed.", "They lost.", "Single-handed, I said. Where were the others?", true },
        { Kind::MatchLost, "They'd have won {match} if everybody had listened to {name}.", "What did {name} say?", "Nobody knows. That's my point." },
        { Kind::MatchLost, "{match} was fixed. {name} told me.", "{name} told you that? {he} had {blows}.", "{he} told somebody who was standing near me.", true },
        { Kind::MatchLost, "{name} held the whole enemy in {match}. All of them. On {his} own.", "I heard all of them held {name}.", "However you look at it, they were busy." },

        // ------------------------------------------------------------ a level
        { Kind::Grew, "{name} turned {many} the other day.", "{level}. {name} turned {level}.", "Doesn't look it.", true },
        { Kind::Grew, "{name} is {level} now. That's old, for a {race}.", "It isn't that sort of number.", "It is if you've met {him}." },
        { Kind::Grew, "There was a light around {name}, a golden one, and a great noise, and {he} stood there looking pleased.", "{he}'s {level}. That's what happens.", "Nothing like that happened to me at {level}. I got a cold." },

        // ------------------------------------------------------------ small animals
        { Kind::Critter, "{name} fought {other} {where}. To the death! Claws, teeth, everything.", "{other} was about so high. It wasn't doing anything.", "That's when they're at their worst." },
        { Kind::Critter, "{name} killed {many} monsters {where}.", "It was {other}. Everybody saw.", "Did it have a family?\nThen there'll be more. You mark me.", true },
        { Kind::Critter, "There's nobody braver than {name}. Ask {other}.", "We can't ask {other}. It's dead.", "I rest my case." },

        // ------------------------------------------------------------ large ones
        { Kind::Giant, "{name} killed {other}. With a look.", "With {weapon}. And it took a good deal longer than a look.", "How long was the look?", true },
        { Kind::Giant, "{other} isn't dead at all. {name} pays it to lie down.", "I know somebody who stood on it.", "How much did that cost?" },
        { Kind::Giant, "Somebody killed {other}. A {wrongfoe}, I think. Small. Kept dropping things.", "It was {name}. {where}.", "And did {he} drop things?", true },
        { Kind::Giant, "{name} killed {many} of them {where}, each bigger than the last.", "One. {other}.", "Well, that will have been the last.", true },

        // ------------------------------------------------------------ what was settled some other way
        { Kind::Spared, "{name} cut {other} in half. Lengthways.", "{name} had {other} on both knees, and let it go.", "Both halves?", true },
        { Kind::Spared, "{name} could have killed {other}, and didn't. Forgot, I expect.", "It was mercy.", "{he} forgot, mercifully.", true },
        { Kind::Spared, "I'd sooner be {other} than {name} now. Somebody you let go comes back.", "To say thank you, sometimes.", "It's the other times I'd think about." },
        { Kind::Mocked, "{name} let {other} live, and gave it money for the way home.", "{he} let it live and laughed at it.", "That's not the same as money.", true },
        { Kind::Mocked, "Did you hear how {name} laughed? {other} was on its knees at the time.", "I heard {other} heard.", "I wouldn't turn my back on that, for a while. Not that one." },
        { Kind::Fled, "{name} chased {other} all over the place.", "{name} was in front.", "You can chase from the front. It's only harder.", true },
        { Kind::Fled, "{name} never ran from {other}. {he} remembered something at home.", "{he} remembered it very fast.", "It will have been on the fire." },
        { Kind::Kissed, "{name} is engaged to {other}.", "{he} blew it a kiss. In the middle of everything. I don't think it noticed.", "They never do. That's how it starts.", true },
        { Kind::Kissed, "There's something between {name} and {other}.", "About thirty yards, and {other} was trying to close it with an axe.", "So they want the same thing." },

        // ------------------------------------------------------------ in oil
        { Kind::Painted, "There's a statue of {name} in {inn}. Solid gold.", "It's a picture. On the wall. About so wide.", "Who's got the gold, then?", true },
        { Kind::Painted, "I've seen that picture of {name} in {inn}. The eyes follow you.", "You walked into the wall looking at it.", "And the eyes saw that." },
        { Kind::Painted, "{name} paid to hang in {inn}.", "Nobody pays. Somebody drew {him} while {he} was fighting, and {he} never noticed.", "Hm.\nWhich side do you suppose is my better one?", true },
    };

    struct Words
    {
        Part What;
        char const* Text;
    };

    constexpr Words WORDS[] =
    {
        { Part::Opener, "You've heard about {name}?" },
        { Part::Opener, "I shouldn't say this." },
        { Part::Opener, "Don't look so bored. I've got one." },
        { Part::Opener, "There's news, {you}. Drink up, you'll want your hands free." },
        { Part::Opener, "I got this from the cook, so it's true." },
        { Part::Opener, "You didn't hear it from me." },
        { Part::Opener, "Do you know a {race} called {name}?" },
        { Part::Opener, "Here. Move your mug. That's the hill, and this is {name}." },
        { Part::Opener, "I swear on your mother, {you}." },
        { Part::Opener, "Did I tell you this one yesterday?\nDoesn't matter. It's grown." },

        { Part::Closer, "I don't know why I sit with you." },
        { Part::Closer, "You should write that down. Then I could burn it." },
        { Part::Closer, "Every time you tell it I like {name} a little more, and you a little less." },
        { Part::Closer, "Next week it'll be a dragon." },
        { Part::Closer, "That's the last time I let you have the good chair." },
        { Part::Closer, "I'm having what you're having. No. I'm having the other one." },
        { Part::Closer, "Poor {name}. Does all the work, and then there's you." },
        { Part::Closer, "I'll tell it my way, and you tell it yours, and we'll see who gets a drink for it." },

        { Part::CloserPresent, "Don't look now. Isn't that {him}?\nIt can't be. {name} is taller, the way you tell it." },
        { Part::CloserPresent, "{me} never shuts up, {name}. If it's all wrong, I'd say so." },
        { Part::CloserPresent, "You know {name}'s sitting in this very room?\nEverybody knew but you." },
        { Part::CloserPresent, "And that's {him}, over there, pretending not to listen. Very well done, too." },
        { Part::CloserPresent, "Evening, {name}. We were talking about somebody else. Same name." },

        { Part::Witness, "I was there. I was as near to {name} as I am to you." },
        { Part::Witness, "You're looking at the only one who saw it." },
        { Part::Witness, "I held {his} horse. I saw it all from the horse.\nFrom next to the horse." },
        { Part::Witness, "I don't like to talk about what I saw.\nSo there I was." },

        { Part::Liar, "You've been on that stool since Tuesday." },
        { Part::Liar, "You were asleep. I know, because I was waiting for you to pay." },
        { Part::Liar, "You were under that table. I had my feet on you." },
        { Part::Liar, "The nearest you've been to that was the door, and it was shut." },

        { Part::BetA, "A silver says I'm right." },
        { Part::BetA, "I'll put my boots on it. They're good boots. One of them." },
        { Part::BetA, "Two drinks. Good ones." },
        { Part::BetB, "Done." },
        { Part::BetB, "Done. And don't cry this time." },
        { Part::BetB, "You still owe me from the last one. Done." },
        { Part::AskThem, "{name}! You there! Is that how it was? Yes or no." },
        { Part::AskThem, "Let's hear it from the horse's mouth. {name}, was it like that? Just nod." },
        { Part::TheySayYes, "Ha! From {his} own mouth! Pay up, {you}." },
        { Part::TheySayYes, "You see? It happened just as I made it up." },
        { Part::TheySayNo, "No? Were you really there, though? Looking properly?" },
        { Part::TheySayNo, "Some people don't know a good story when they've been in it." },
        { Part::TheySayNothing, "Says nothing. That's a yes.\nThat was a yes, {you}." },
        { Part::TheySayNothing, "Too modest to say it. I win." },
        { Part::NobodyToAsk, "We could ask {name}.\nNo. Let's not. I like it my way." },
        { Part::NobodyToAsk, "Right. Next time {name} comes through that door, you ask {him}." },

        { Part::ToastA, "To {name}." },
        { Part::ToastA, "Hats off, everybody. {name}." },
        { Part::ToastA, "A moment for {name}, who was with us, and then suddenly wasn't." },
        { Part::ToastB, "Why, is {he} dead?" },
        { Part::ToastB, "To {name}.\nWhat did {he} do?" },
        { Part::ToastB, "Again?" },
        { Part::ToastC, "{he} was. For a bit." },
        { Part::ToastC, "On and off." },
        { Part::ToastC, "It's the thought that counts." },

        { Part::CastA, "Get up, I'll show you. I'm {name}. You're {other}." },
        { Part::CastA, "It went like this. Stand there. You're {other}. No, more stupid." },
        { Part::CastB, "Why am I always {other}?" },
        { Part::CastB, "I was {other} last time. My back's still bad." },
        { Part::CastFall, "Now you fall down." },
        { Part::CastFall, "And then... you're supposed to be dead, {you}." },
        { Part::CastUp, "I'd like it known that I was good in that." },
        { Part::CastUp, "I think {other} would have said something at the end. I had something ready." },

        { Part::MisnameA, "Did you hear what {misname} did?" },
        { Part::MisnameA, "That {misname} is the talk of the kitchen." },
        { Part::MisnameB, "Who?" },
        { Part::MisnameB, "I don't know any {misname}." },
        { Part::MisnameC, "{misname}! A {race}. A {class}. Walks like this.\nEverybody knows {misname}." },
        { Part::MisnameC, "{misname}. You know. The {race}." },

        { Part::Caught, "...and do you know what they say about {name}? They say that" },
        { Part::Caught, "I'll tell you what's the trouble with {name}. The trouble is" },
        { Part::CaughtB, "Behind you.\nBehind you, {me}." },
        { Part::CaughtB, "Ahem. Lovely weather we're having. In here." },

        { Part::MoreB, "Why not {n}? One of them could have had wings." },
        { Part::MoreB, "You might as well say {n}, and give them wings." },
        { Part::MoreEnd, "There can't be that many {foes}. Somebody would have to feed them." },
        { Part::MoreEnd, "And at the end of the evening it was still {other}, and it was still {times}." },

        { Part::VerseWon, "Oh, {name} went out with the morning dew,\nand {other} was one, and then {other} was two," },
        { Part::VerseWon, "When {name} comes riding, the wise stay abed,\nfor {other} stayed up, and {other} is dead," },
        { Part::VerseWon, "Sing {name}, sing {name}, so bold and so bright,\nwho picked out poor {other} to pick for a fight," },
        { Part::VerseLost, "Oh, weep for poor {name}, who never came back.\nExcept that {he} did, with a pain in the back," },
        { Part::VerseLost, "Here's to brave {name}, who stood like a tower.\nAnd fell like a tower. It took half an hour," },
        { Part::VerseLost, "{name} went out walking one day in the sun,\nand out of two fighters, {he} wasn't the one," },
        { Part::VerseOther, "I'll sing you of {name}, a {class} so fair,\nwith wind in {his} ears and with leaves in {his} hair," },
        { Part::VerseOther, "There once was a {race} called {name}, they say,\nand something that happened, and then a display," },
        { Part::VerseB, "And then?" },
        { Part::VerseB, "Go on. How does it end?" },
        { Part::VerseA, "That's as far as I've got. Nothing rhymes with {name}." },
        { Part::VerseA, "...Then there's a part where everybody claps." },

        { Part::Idle, "This stool's got one leg too many." },
        { Part::Idle, "Is it me, or is this getting emptier from the top?" },
        { Part::Idle, "Somebody's coming. Look as if we've paid." },
        { Part::Idle, "I had something to tell you, and now I've sat on it." },
    };

    constexpr char const* KEYS[] = { "none", "slew", "slainby", "mauled", "fell", "drowned", "burned", "duelwon", "duellost", "mokgora", "matchwon", "matchlost",
        "grew", "critter", "giant", "spared", "mocked", "fled", "kissed", "painted" };
    static_assert(std::size(KEYS) == size_t(Kind::Max));
}

    char const* KeyOf(Kind kind)
    {
        return KEYS[size_t(kind)];
    }

    Kind FromKey(std::string const& key)
    {
        for (size_t i = 1; i < std::size(KEYS); ++i)
            if (key == KEYS[i])
                return Kind(i);

        return Kind::None;
    }

    std::vector<Claim const*> const& ClaimsOf(Kind kind)
    {
        static std::array<std::vector<Claim const*>, size_t(Kind::Max)> const all = []
        {
            std::array<std::vector<Claim const*>, size_t(Kind::Max)> sorted;
            for (Claim const& claim : CLAIMS)
                sorted[size_t(claim.What)].push_back(&claim);
            return sorted;
        }();
        return all[size_t(kind)];
    }

    char const* Pick(Part part)
    {
        static std::array<char const*, size_t(Part::Max)> last{};      // never the same one twice running
        uint32 count = 0;
        for (Words const& one : WORDS)
            count += one.What == part && one.Text != last[size_t(part)];
        uint32 chosen = count ? urand(0, count - 1) : 0;
        for (Words const& one : WORDS)
            if (one.What == part && (!count || one.Text != last[size_t(part)]) && !chosen--)
                return last[size_t(part)] = one.Text;

        return "";
    }
}
