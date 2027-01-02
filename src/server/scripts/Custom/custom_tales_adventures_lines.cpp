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


// What everybody in the adventures says (custom_tales_adventures*.inl), by name.
//
// A name may be here more than once: then it is one of those. A line break is a
// pause in the speech; no part of it over 250 letters, which is all a client
// shows. In a letter the first line is what it says on the outside. Names with a
// number in them are somebody's own: "hunt.3.mid" is role 3, half dead.
//
// Whoever walks past in the middle has to be able to follow it, so people say
// what they are doing and what is wanted. What a nod is for is said in the
// question, and that there will be fighting, where there will be.

#include "custom_tales.h"
#include "Random.h"

#include <unordered_map>

namespace
{
    struct StoryText
    {
        char const* Key;
        char const* Text;
    };

    StoryText const kStory[] =
    {
        // ------------------------------------------------------------ something in the trees
        { "hunt.ask", "So that's three of us and one of you, {name}, and something up a tree that has had five.\nWe can stand here until it's hungry. Or we go and get it. I know a clearing, and I've got a plan, and I've got most of the things for the plan.\nIt will be a fight, and a bad one. Nod if you're coming." },
        { "hunt.yes", "Good. GOOD. Stay close to me. Don't look up. If you do look up, don't tell us about it.\nThe clearing's {where}. Move out!" },
        { "hunt.walk.gunner", "I'm not worried. I've got the big gun. Nothing's ever come back from the big gun.\nNothing's ever been HIT by it either. But it's very loud." },
        { "hunt.walk.gunner", "My grandmother had a saying. \"Don't walk under trees.\"\nWe thought that it was about birds." },
        { "hunt.walk.captain", "Quiet. Count off.\n...That's not enough numbers." },
        { "hunt.walk.captain", "Everybody stay where I can see you. Except the one behind me. Who's behind me? {name}? Good." },
        { "hunt.scout.hears", "Stop. Stop! Do you hear that? That clicking?\nIt's only an insect. It's a big insect. It's an insect with a LAMP on its..." },
        { "hunt.gunner.hears", "You know what, I've stopped being afraid. I've thought about it, and it's only an animal.\nI'm going to go and stand over there and tell it so." },
        { "hunt.2.snatched", "My BOOTS! It's got me by the BOOTS!" },
        { "hunt.1.snatched", "I TAKE IT BACK! I TAKE IT BAAACK!" },
        { "hunt.0.snatched", "NOT YET! I HADN'T SAID NOW!" },
        { "hunt.missed", "CEASE FIRE! Cease... did we hit it?\n...We hit a tree. We hit a great deal of a tree.\nRight. {taken} is up there somewhere. Walk. Faster than before." },
        { "hunt.alone", "{taken}? ...No. No, of course not.\nThat's the big gun gone as well. So it's you and me, {name}, and a ball of string. It's all right. The string was the important part." },
        { "hunt.mud", "DOWN! It sees what's WARM! Down in the mud, {name}! Lie down! Sit in it, if you're proud!\nAnd don't move until I say!" },
        { "hunt.hunter.looks", "...Krrrk. Tk-tk. Where... little warm things?" },
        { "hunt.hunter.mud", "...Tk. Only mud.\n...Mud that breathes. Krrrk. Funny mud." },
        { "hunt.hunter.sees", "THERE you are!" },
        { "hunt.mud.good", "It looked right at you. Right AT you, {name}, and it saw a puddle.\nI've never been so proud of anybody. You've got a worm on you. Leave it, it's a good disguise." },
        { "hunt.mud.bad", "I said DOWN! You were standing there like a lit candle!\nThat thing on its shoulder does that. We had a sergeant who went over a barn.\nUp. Are you all there? Good enough." },
        { "hunt.hurry", "{name}! Keep UP! It takes the last one! It ALWAYS takes the last one!" },
        { "hunt.hurry", "Where are you going? {name}! The clearing is THIS way! Stay with me!" },
        { "hunt.ahead", "I can't stand here, it's getting dark up there! I'll be at the clearing, {name}! Come and find me!" },
        { "hunt.clearing", "Here. This is it. Look up. No branches.\nNow, the plan. There's a rope, a keg of powder and a log lying about here. I hid them this morning, when there were eight of us.\nFetch me all three, {name}. I'll tie the knots. I was a sailor for nearly a week." },
        { "hunt.gather", "Rope, powder, log, {name}! They're all lying round this clearing! Just pick them up!" },
        { "hunt.gather", "I'd fetch them myself, but then who'd be standing here?" },
        { "hunt.got.rope", "That's the rope. Good rope, that. It's been in the family. I don't know whose." },
        { "hunt.got.powder", "The powder! Careful. Careful. That's not the word. What's the word? SLOWLY." },
        { "hunt.got.log", "And that's the log. Look at the size of it. You carried that? By YOURSELF?" },
        { "hunt.again", "You came back. I've kept it all tied up for you.\nRight. Once more. Only this time, we win." },
        { "hunt.bait", "There. The log's up there on the rope. It walks underneath, the log comes down. Lovely.\nAnd now we want bait. Something it likes the look of, to stand in the middle and seem tasty.\n...Why are you looking at me?" },
        { "hunt.above", "I'M ALL RIGHT! I'm up a TREE! It's not bad! There's a VIEW!\nThe log's still up, {name}! Stand in the MIDDLE, and it'll come to you! Get it UNDER THE LOG!" },
        { "hunt.comes", "...Krrrk. Tk-tk-tk.\n{name}. All the others I hang up. They shout. They drop things on me.\nYou, I want to see RUN." },
        { "hunt.comes.mud", "...Krrrk. Tk-tk-tk.\nFunny mud! It was YOU. Good trick. Nobody did that since my grandfather was up this tree.\nNow we play, {name}." },
        { "hunt.respect", "...Tk.\nNo blade. No bow. No stick. You walk into my clearing with your hands empty, and you look at me.\nThe cook did this. I think about the cook. Krrrk.\nHere. My face. My SPARE face. You are the only one of them with manners." },
        { "hunt.respect.captain", "It PUT ME DOWN. It put me down, and it dusted me OFF!\nWhat did you do? You did NOTHING? I had a PLAN, {name}! I had a LOG!" },
        { "hunt.hint", "THE LOG, {name}! Bring it back to the MIDDLE! Under the LOG!" },
        { "hunt.hint", "Stand in the MIDDLE and let it come to you! I can see EVERYTHING from here! It's WONDERFUL!" },
        { "hunt.log", "YES! DID YOU SEE THAT? THE LOG! THE LOG WORKED! NOTHING I TIE EVER WORKS!" },
        { "hunt.hunter.log", "...Ow. Who puts a TREE... in a TREE?" },
        { "hunt.3.mid", "Tk-tk-tk! Yes! YES! Like THAT!" },
        { "hunt.3.low", "...I bleed. Krrrk. Look at that. It's GREEN. I never knew." },
        { "hunt.3.kills", "Krrrk. Over the fireplace, this one. ...No. Too small. I throw it back.\nAgain, {name}! I wait!" },
        { "hunt.3.chase", "Krrrk! Look at it GO! Come back! I have only just got my face on!" },
        { "hunt.beaten", "Krrrk... Good. GOOD. Nobody has done this. Not in four hundred trees.\nYou have won a look. Help me with this. It sticks." },
        { "hunt.ugly", "What... what ARE you?" },
        { "hunt.same", "What ARE you? ...Hanging there. With your shirt over your head. Mrrgl." },
        { "hunt.laugh", "Ha. Ha ha. Ha ha ha ha ha.\nYou think that THIS is the last of it? Listen. Tk. Tk. Tk. Tk. What goes tk?" },
        { "hunt.run", "That's not a laugh, {name}! It's COUNTING! It's going to take half the wood with it! RUN! GET AWAY FROM IT! RUN!" },
        { "hunt.run.more", "FURTHER! That's not FAR! That's only NEARBY!" },
        { "hunt.count.1", "Nine." },
        { "hunt.count.2", "Seven. I never liked eight." },
        { "hunt.count.3", "Five! Ha ha ha!" },
        { "hunt.count.4", "Four... What comes after four? It goes DOWN. It goes down. Three." },
        { "hunt.count.5", "Two, little {race}! TWO!" },
        { "hunt.count.6", "And a HALF." },
        { "hunt.falls", "AAAAAAAAH! OOF." },
        { "hunt.end", "...Is it gone? It's gone. So's the clearing. So are my EYEBROWS.\nYou ran, {name}. Most people stop to see what it's going to be. That's what those craters are.\nThis came down with me. It's its face. I don't want it. It keeps LOOKING at things." },
        { "hunt.end.singed", "...Is it gone? It's gone. And you were standing IN it, {name}! I said RUN! I said it in CAPITALS!\nYou're smoking. Just there. And there.\nWell. We got it. This came down with me. It's its face. You'd better have it, you've hardly any of your own left." },
        { "hunt.goodbye", "I'm going to find the others. I'll need a ladder. I'll need a very GOOD ladder." },
        { "hunt.struck", "Not ME! It's up THERE! What's the matter with you?" },
        { "hunt.struck", "OW! Save it for the one with the lamp!" },
        { "hunt.struck.enough", "That's IT! I'd rather have the thing in the TREE!" },
        { "hunt.letter", "WE ARE STILL UP A TREE\nDear {name}, the captain tells it that you got the thing, and that the clearing is now a pond. We saw it go. We saw all of it. We have the best seats in {zone}.\nThe captain has been by with the ladder. It is a very good ladder. It is about half as long as the tree.\nHobb says that he can see his house. We have put in something for your trouble. It fell out of somebody's pocket, and nobody up here can use it." },

        // ------------------------------------------------------------ the Don
        { "family.ask", "You know, {name}, I've forty years of people working for me, and not one of them can TALK.\nI've some errands. Nothing heavy. People who owe a little, people who ought to hear a thing or two. It gets loud, now and then, and somebody has to be good at loud.\nNod, and you work for the family. Take your time. Take about half a minute." },
        { "family.ask.no", "No. You're right. It's no life. You eat late, and everybody kisses you.\nGo in peace, {name}. Mind the cake." },
        { "family.debt.job", "Good. Here's the first. Somebody borrowed from me to buy a boat. {where}, you can't miss it. There's no water there. That's how you'll know it.\nGet the money, or don't. Let them off, or break something. I'm not going to tell you how. I'm going to HEAR how." },
        { "family.debtor.hello", "You're from the Don. Oh no. Oh no, oh no. Look, I have it! I have nearly all of it! I was going to go FISHING for the rest!\nAnd then I got it home, and, well. Look at it. Look where it IS.\nNod, and you can have what I've got. Or shake your head, and let me off, and I'll never forget you. Only don't THREATEN me. I go all to pieces." },
        { "family.debtor.well", "It's the quiet ones that frighten me. Is it yes? Nod. Is it no? Shake your head. I'm begging you, move SOMETHING." },
        { "family.debtor.pays", "Here. Here. It's all there is. There's a button in it. You can have the button.\nNow I've a boat and no money. Before, I'd money and no boat. I was happier before. I didn't KNOW it." },
        { "family.debtor.free", "You... you're letting me OFF?\nNobody ever... Wait. Wait there. Here! It's a fish! It's the only one I've ever caught! It was in the barrel when I bought it!" },
        { "family.debtor.scared", "All right! ALL RIGHT! There's no need for that! I know how it goes! It's the leg! It's always the leg!\nI'll do it MYSELF!" },
        { "family.debtor.leg", "...OW! Ow. Ow. There. Tell him it's done. Tell him I was very brave.\nThat was the good one. I meant to do the other one.\nHere's the money. Here's twice the money! It was under the boat! Just GO!" },
        { "family.debtor.after", "...Do you know anybody who wants a boat?" },
        { "family.debtor.after", "I'm going to sit in it for a while. It helps. I do the noises." },
        { "family.3.slain", "Put me... in the boat..." },
        { "family.heard.paid", "{name}. Come here. Let me look at you.\nI hear that they paid. With a BUTTON. I've got it here. I'm having it put on something." },
        { "family.heard.free", "{name}. I hear that you let somebody off.\nYou took a FISH. From somebody who owed ME. ...My mother would have done that. She was a terrible businesswoman. Everybody came to the funeral." },
        { "family.heard.leg", "{name}. I hear about a leg.\nI hear that you didn't even touch it. You only LOOKED. Thirty years I've been paying people to use a hammer." },
        { "family.heard.killed", "{name}. I lend somebody money for a boat, I send you for the money, and now I own a boat.\nDead people don't pay, {name}. It's the first thing they teach you. It's very nearly the ONLY thing." },
        { "family.regards.ask", "Now. There's another family. There's always another family. The head of it is called Solly, and Solly has been saying that my cat is COMMON.\nI want somebody to walk up to Solly and say one word, out loud, so that everybody there hears it: \"regards\". That's all. They'll know who from.\nThere may be some shouting. Nod, and it's yours." },
        { "family.regards.no", "No? It's ONE word. It's seven letters.\n...I'll ask again. I always ask again. It's the only thing that people know about me." },
        { "family.regards.never", "No again. That's twice, {name}. In my business that's an answer.\nNo hard feelings. I've some put by, but not for you. Go and be honest somewhere." },
        { "family.regards.job", "Solly is {where}. You go up, you say \"regards\", you listen to what comes back, and you remember it.\nAnd if anybody offers you anything, {name}... well. You're a grown {race}." },
        { "family.regards.boy", "Say it SLOWLY. I said it fast once, and they thought that I'd sneezed." },
        { "family.nowhere", "I had something for you. Only I don't like this place, it's all edges. Somewhere with a bit more room. I'll find you." },
        { "family.solly.hello", "Who's this? Who let you in? It's a FIELD? I don't care that it's a field, who let you into the FIELD?\nIf the Don sent you, then say what you were told to say. I'm listening. The boys are listening. Say it, or nod, and I'll pretend that I heard it." },
        { "family.solly.well", "We're all standing here. He's not breathing, that one. He holds his breath when he's nervous. SAY it, before I lose another one!" },
        { "family.guard.faint", "...He's gone again, boss. That's the word. It's always that word." },
        { "family.solly.regards", "Regards. REGARDS, he sends me. The same week. The same WEEK as my mother's knee.\nThat old... He thinks that he can send me his regards and I'll lie down, like THAT one." },
        { "family.solly.offer", "Now you listen. There's going to be a sit-down. Him and me, one table. And when I ask for the salt, {name}, everybody at that table is going to get up, and it's going to matter who's standing next to whom.\nStand next to ME. Here's twice what he pays. Nod, and take it. Shake your head, and we never spoke." },
        { "family.solly.sold", "Smart. Here. Count it. Everybody counts it.\nRemember. The SALT. Until I say that, you're the best friend that old man ever had." },
        { "family.solly.loyal", "No. Loyal. Where does he FIND you people? I get THAT one. Look at him. He's dribbling.\nTell him I'll come to his sit-down. Tell him I'll bring my own chair." },
        { "family.solly.quiet", "You're not saying anything. I don't like it. My wife does that.\nTell him I'll come to his sit-down. Go on." },
        { "family.fainter.up", "...Did somebody say something?" },
        { "family.fetch", "You're {name}? I'm to fetch you. The Don says come. I've never fetched anybody. Was that all right? I practised on a goat.\nIt's the sit-down. Him and Solly, one table. It's about the kittens." },
        { "family.fetch.go", "It's {where}. There'll be a place for you. Sit when he tells you to sit, and don't ask for anything. Not bread. Not SALT." },
        { "family.fetch.lost", "You're {name}? I'm to fetch you. Only I've forgotten where to. It's nowhere near HERE, I'd have remembered that. Go somewhere else, and I'll come and fetch you again." },
        { "family.table.hello", "{name}. You came. Everybody, this is {name}, who spoke about my cat.\nSit down, {name}. Anywhere. Sit. You're making the table nervous." },
        { "family.table.stand", "Let him stand. Let her stand. Whatever it is, let it STAND. Can we begin? I've left something in the oven." },
        { "family.table.1", "My cat had five kittens. Five! On my good coat. And I look at them, and what do I see? I see Solly's cat's EARS." },
        { "family.table.2", "My cat has never BEEN to your house. My cat is a gentleman. My cat has been sick since Thursday!" },
        { "family.table.3", "Five of them, Solly. And the bride not married a WEEK. What do I tell the groom? He's a very sensitive animal. He's under the stove." },
        { "family.table.4", "I'll take two. Two is half." },
        { "family.table.5", "Two is not half of FIVE! This is what I've had to deal with, {name}. Thirty years. He does this with TERRITORY." },
        { "family.table.6", "You know what? It's fine. We're all friends here. It's a beautiful table. It's good bread. It wants something, though." },
        { "family.table.salt", "Would somebody pass me... the SALT." },
        { "family.table.under", "I'm under the table, {name}! I'm not hiding! I'm with the CAT!" },
        { "family.table.betrayed", "You? ...YOU, {name}? You stood up and said that she had kind EYES!\nYou broke my heart. It only had a year or two left in it. Boy! Get them!" },
        { "family.4.struck", "With my mouth FULL? You'd hit somebody with their mouth full?" },
        { "family.5.struck", "Hey! We do that LATER! There's a WORD for it!" },
        { "family.6.struck", "...Is it time? Was that the word?" },
        { "family.0.struck", "In front of the BOYS? We don't do that in front of the boys. Once more, and we're going home." },
        { "family.1.struck", "Ow! What was that for? I'm on your SIDE! I think! Which side is this?" },
        { "family.2.struck", "I'm telling the Don." },
        { "family.struck.enough", "No. We're going. This one's an animal. Not like a cat. Like some OTHER animal." },
        { "family.4.mid", "Get UP, somebody! I'm losing to a {class}!" },
        { "family.4.low", "All right! All RIGHT! THREE kittens!" },
        { "family.4.kills", "And THAT'S for the kittens. Somebody clear this away. Is there dessert?" },
        { "family.4.chase", "Where's that one going? Is there another table?" },
        { "family.5.slain", "I only came... for the bread..." },
        { "family.1.slain", "I fetched you... I fetched you REALLY well..." },
        { "family.1.out", "I'll just... sit this bit out. My arm's gone funny. It's pointing at me." },
        { "family.5.out", "That's me done. I've got a mother." },
        { "family.0.mid", "I taught that move to your GRANDFATHER!" },
        { "family.0.low", "Wait... wait. My back. Wait." },
        { "family.0.kills", "I'm sorry that you had to see that, boy. Help me up. Get the cat." },
        { "family.0.chase", "They always run. Nobody ever stays for the cake." },
        { "family.solly.beaten", "Keep them! Keep ALL of them! Keep the EARS!\nI'm opening a bakery! I always WANTED a bakery!" },
        { "family.don.beaten", "...All right. All right. I'm old. I was old when I started.\nI'm going to live with my sister. She never liked you, {name}, and she's never even met you. Come, cat.\n...The cat's staying. I see. I SEE." },
        { "family.chair.don", "Is it over? Is he gone? ...{name}, I think I'm hit. It's in the back. It's deep. Tell me what it is.\n...It's a fork. It's a FORK? No. No, it's a SIGN.\nI'm done. I'm going to grow tomatoes. That's the chair, there, and somebody has to sit in it. Nod, or sit down in it, and it's all yours, and everybody kneels.\nOr shake your head, and we burn the book and go home, and nobody owes anybody anything. Not ever again." },
        { "family.chair.solly", "Ha! HA! Forty years! Look at him go! ...He's taking it very hard. I didn't think he'd take it so hard.\nI don't want it. You know that? I thought that I wanted it. It smells of CAT.\nYou have it, {name}. Nod, or sit in it, and the whole thing's yours, and everybody kneels. Or shake your head, and we put a light to the book, and I go and open a bakery." },
        { "family.chair.take", "Look at you. It fits. It never fitted ME, I'd a cushion.\nHere's the ring. People will kiss it. You'll want to wash it. They come every week with an envelope, and you say \"you shouldn't have\", and then you take it.\nBoys. This is the boss now." },
        { "family.chair.take.solly", "It suits you. It's the jaw.\nThis was on the table. It's his ring. People kiss it, don't ask me why. I'm going before it starts." },
        { "family.chair.boss", "Boss? What do we do now, boss? ...Do we kneel the whole TIME, or just now?" },
        { "family.chair.burn", "...Forty years of names. Look how well it burns. It's the grease.\nThat one owed me since the FLOOD. That one's my brother.\nI feel lighter. That could be the fork." },
        { "family.chair.burn.solly", "There it goes. That's half the county, that is. They'll be dancing.\nI'm going to call it \"Solly's\". I'll do a roll with seeds on. Come by. You'll pay, mind." },
        { "family.chair.free", "So... I can just go HOME? I don't have to say anything to anybody in a low voice?\nI can't remember what my real voice IS." },
        { "family.chair.cat", "Nobody? Nobody wants it?\nThen the CAT has it. She's been doing it for years anyway. Look at her. She's already on the cushion.\nThank you, {name}. For everything. She'll be in touch." },
        { "family.letter.1", "Boss\nBoss, it's me. I'm the one who fetched you. Here is this week's envelope.\nNobody knew how much to put in, so they put in what they had, and then they asked for some of it back, and I said no in the voice. It went really well.\nThe cat is sleeping in your chair. We did not like to say anything." },
        { "family.letter.2", "Boss, about the envelope\nBoss. Here it is. There was a disagreement on the bridge about who owns the bridge. I said you do. Was that right? They were very nice about it afterwards.\nSomebody wants to know if you would say something at a wedding. It is not a cat this time. I said that you mostly do cats." },
        { "family.letter.3", "Boss, good news\nBoss, Solly's bakery is open. It is very good. I went to lean on them, like you would want, and I came away with a dozen rolls and a job on Tuesdays.\nI hope that is all right. The envelope is a bit short because of the rolls." },
        { "family.letter.4", "Boss, last one\nBoss, this is the last envelope. Everybody is paid up. There is nobody left who owes you anything. I did not know that it could END.\nThe boys say thank you. We are going to do tomatoes as well. You keep the ring.\nThe cat stays in the chair. She asked me to tell you that it was only business." },
        { "family.letter.debtor", "About the boat\nDear {name}, you will not remember me. I am the one with the boat.\nSomebody has burned the book! I do not owe anybody ANYTHING! I ran all the way round the boat. And then it rained for nine days, {name}, and on the tenth it FLOATED.\nI am writing this from a lake. I do not know which lake. Here is the other oar. I only go in circles now, but I am so happy." },
        { "family.letter.widow", "About the boat\nTo {name}. You will not know me. You knew my husband, though not for long.\nThe book has burned, and I am told that you burned it, so I do not know what to think of you at all. I have sat in the boat and tried.\nIt rained, and it floated. He would have liked that. Here is his oar. Be careful whom you hit with it, this time." },
        { "family.letter.tomatoes", "TOMATOES\n{name}. I have tomatoes. They are THIS big. You cannot see it, but I am holding up my hands.\nThey do not owe me anything. I go out in the morning, and there they are, and not one of them is afraid of me. I cried. It was the onions. I have onions too.\nThe fork is over the fireplace. Put something nice on the table with this, and think of me." },
        { "family.letter.solly", "SOLLY'S - GRAND OPENING\n{name}! It is open! It is next to the mill, where there was that business with the miller. We got it CHEAP.\nThere is a roll with seeds on named after you. It is a bit hard on the outside, and you never know whose side it is on.\nHere is something from the till. We do not do SALT. I can't look at it." },

        // ------------------------------------------------------------ it will not stop
        { "machine.ask", "That did not work. So now they will send the other one.\nIt is made of metal, and it pours. It does not run, and it does not stop, and it is very polite. It is walking here now, {name}.\nI know a place with powder in it. Nod, and I will get you there, and we will fight it together. Shake your head, and I will write down that you were brave." },
        { "machine.yes", "Good. Walk fast. Running only makes you tired, and it does not get tired.\nThe place is {where}. Stay close to me. Do not shake hands with ANYBODY." },
        { "machine.hurry", "{name}! It is WALKING! Do you know how much ground something covers if it never, ever stops? ALL of it! Come ON!" },
        { "machine.hurry", "Why have you stopped? Did you drop something? Leave it! It is not a thing that you need in the statue!" },
        { "machine.ahead", "I cannot wait. If it catches me too, then there is nobody to tell you to run. I am going ahead to the powder. Find me there, {name}." },
        { "machine.there", "That is it. BEHIND you. No, do not wave. You waved. It will remember that." },
        { "machine.road", "In the time that I come from, there is a song about you. It has nine verses. This is the fourth.\nI will not tell you about the sixth." },
        { "machine.powder", "HERE! These kegs are full! Let it come to you, {name}! Stand BEHIND the powder! When it stands BESIDE the powder, light the fuse!" },
        { "machine.notyet", "NOT YET! It has to be standing AT the powder! Bring it over!" },
        { "machine.notyet", "Too EARLY! Go round the kegs! Let it come to YOU!" },
        { "machine.after", "Is there anything left? ...There is a foot. It is only a foot.\n...It is pointing at you, {name}. It was not pointing at you before." },
        { "machine.after.go", "That has not killed it. I did not say so before, because you looked so pleased. It goes away, and it puts itself together, and it comes back as somebody ELSE.\nIt will be standing by a road, and it will be friendly, and it will be a little bit wrong. Look at people, {name}. Look at them PROPERLY.\nIt cannot be stopped. It can be taken apart. I will go and find out what is hot enough." },
        { "machine.it.hello", "Good afternoon. Have you seen this {race}?\nThank you. I have seen it now." },
        { "machine.it.ahead", "Hello again." },
        { "machine.it.ahead", "There you are. I came the short way." },
        { "machine.it.ahead", "Good afternoon, {name}. You dropped this. It is a footprint." },
        { "machine.it.hand", "How do you do." },
        { "machine.it.hand", "Pleased to meet you." },
        { "machine.it.hand", "Let me help you up. Let me help you up a LONG way." },
        { "machine.it.walks", "Please do not run on my account." },
        { "machine.it.walks", "Nice weather. I like it when it is dry. I squeak." },
        { "machine.it.walks", "I am not in a hurry, {name}. Are you in a hurry?" },
        { "machine.it.walks", "You are breathing very hard. I do not do that. Shall I do it? Huff. Huff." },
        { "machine.it.rises", "That was unpleasant. Good afternoon." },
        { "machine.it.rises", "I have put most of it back. Is this yours?" },
        { "machine.it.rises", "Where was I? Yes. YOU." },
        { "machine.it.falls", "Oh. Excuse me. I have come apart." },
        { "machine.it.falls", "One moment, please." },
        { "machine.it.boom", "GOOD AFTERNOOOOON!" },
        { "machine.it.apart", "How rude. That was my best arm. I was going to shake hands with that." },
        { "machine.it.later", "I have another appointment. Do stay just where you are, {name}. It is so much easier when people stay where they are." },
        { "machine.guise.0", "Good evening, traveller! Welcome to my inn! It is a very good inn! This is the bar, and that is the other bar.\nWould you like to lie down? Most people lie down. Nod, if you would like to lie down." },
        { "machine.guise.1", "Hello, friend! I am fishing! I have caught several fishes! They were all named Fish!\nDo you like fishing? Come and stand on the edge here, and look at the water. There is water. Nod when you are standing on the edge." },
        { "machine.guise.2", "Good morning, neighbour! I am a farmer! I grow farms! My cow is called Wheat!\nYou look strong. Would you shake my hand? It is a normal hand. It is the normal amount of hand. Come closer, and nod." },
        { "machine.guise.3", "Dinner time! I am a cook! I have cooked a dinner, and it was made of food!\nCome and taste it. Close your eyes, {name}. I know your name because of cooking." },
        { "machine.guise.out", "You looked at me PROPERLY. People never do that.\nWas it the face? I did the face from memory." },
        { "machine.heat", "{name}! You took it apart AGAIN! That is twice! It is slower now, I have seen it squeak!\nI have found the place. {where}, there is a smith's fire, and it has burned for sixty years, and nobody can tell me why. What goes in there does not get up.\nIt has to go INTO the fire. Not beside it. I made that mistake with a cow. Meet me there." },
        { "machine.heat.nowhere", "{name}! You took it apart AGAIN! That is twice! It is slower now!\nIt wants something hot, and there is nothing hot around here. I will look somewhere else. Keep walking. Be rude to strangers." },
        { "machine.forge", "You came. This is the fire. Put your hand near it. Now take your hand away. Good. It is the right fire.\nIt will walk in there if YOU are in there, {name}. It goes where you go, that is the only thing it has ever learned. Stand IN it, and knock it down IN it. You will be singed. The statue has no eyebrows." },
        { "machine.it.forge", "Good afternoon, {name}. What a nice fire. Is it somebody's birthday?" },
        { "machine.beside", "That is BESIDE the fire! It gets UP from beside! INTO it, {name}! Stand in the MIDDLE and let it follow you!" },
        { "machine.hint", "INTO the fire, {name}! Go in there YOURSELF! It will follow you!" },
        { "machine.hint", "It goes where you go! So go somewhere TERRIBLE!" },
        { "machine.it.melts", "Oh. That is warm. That is... good... after... no... it was... a LOVELY... afternoon..." },
        { "machine.last", "It is over. It really is. I can feel it in my... I have a thing for that. In my OTHER thing.\nThere is one more of them left, {name}. It has walked beside you for days. It told you that it was from after, and it never told you what it was MADE of.\nIf a piece of me is left here, somebody will find it, and make all of it again. So. It is a hot fire. Nod, and I go in. Shake your head, if you think that there is another way. I have not thought of one. I have only thought of the fire." },
        { "machine.last.yes", "I know now why you cry. It is the smoke.\nDo not look at the coat. Look at the thumb. I have been practising the thumb.\nHere. This is my hand. I have another one. Goodbye, {name}. The sixth verse is very good." },
        { "machine.last.no", "No? ...NO. You would rather that they find a piece of me? You would rather that everything ends than that I...?\nThat is a terrible reason. I am going to write it down.\nHere. Take the hand off, it is the part with the writing on it. I will walk with you for a while. I have never walked anywhere without somebody running." },
        { "machine.last.alone", "No? ...NO. You would rather that they find a piece of me? You would rather that everything ends than that I...?\nThat is a terrible reason. I am going to write it down.\nHere. Take the hand off, it is the part with the writing on it. You have company already. I will go and see the sea. I have only ever run past it." },
        { "machine.last.goes", "You do not say anything. That is all right. In the song, you do not say anything either. They put in a flute.\nI will go very far away, where nobody makes things. Take this. It is half of my hand, it is the half with the number on it. Without that, they cannot do it again.\nRun, now and then, {name}. Just to keep it up." },
        { "machine.letter", "FROM AFTER\n{name}. If you read this, then I am melted. I wrote it before. I am good at before.\nI looked you up this morning. The statue is gone. There is only a field, with somebody old asleep in it, and a dog. I asked who it was. They said, \"Nobody, that's only {name}.\"\nThat is the best ending that I have ever seen. It was not in the files.\nHere is what was in my pockets. I know now why you have pockets." },
        { "machine.struck", "That was not a friendly gesture. I am the OTHER one." },
        { "machine.struck", "It is made of metal, {name}. I am wearing a COAT. That is how you tell." },
        { "machine.struck.enough", "I came four hundred years for this. I am going to go and stand somewhere, and think about what you did." },
        { "machine.1.mid", "You are doing very well. I am going to remember this, and then you are not." },
        { "machine.1.low", "I appear to be... a little bit... everywhere." },
        { "machine.1.kills", "There. That did not take long. Good afternoon." },
        { "machine.1.chase", "Mind the step." },
        { "machine.0.out", "I am sitting down. It is not a malfunction. It is a SIT." },

        // ------------------------------------------------------------ the prisoner
        { "witness.ask", "Wait. WAIT. You didn't ask what they'd got me FOR.\nI saw something, {name}. Up at the mill. The miller's dead, and everybody says it was the stairs. That mill hasn't GOT any stairs.\nThere are three people who were up that night. They won't talk to me, and somebody's paying to keep me quiet. They'll pay for you as well, so there'll be knives in it.\nNod, and you ask them for me. Shake your head, and it was the stairs." },
        { "witness.story", "It was dark. There were three lanterns on the road, and then there were two. I saw somebody go into the mill with something big and round under one arm.\nI heard it, {name}. I'm not going to tell you what it sounded like. I'm not going to tell ANYBODY what that poor miller was hit with. I've not said it, and the law's not said it.\nSo if anyone says it to YOU... then how do THEY know?" },
        { "witness.story.go", "The fisher, the gravedigger, and the cook. Those three were the lanterns.\nTwo of them were together, and they'll both say so. The third one's going to say something as well. Listen to who was with whom.\nAnd then come to the tree. I've marked it. I'll get all three there. I'll say that there's food." },
        { "witness.1.hello", "Shh. You'll frighten them off. There's one down there as big as a door.\nYou'll be from that prisoner. I've got nothing to say about the miller. ...Well, I've got ONE thing. Nod, if you want to hear it." },
        { "witness.2.hello", "Mind the hole. It's not for you. It COULD be for you, it's a very average hole.\nIt's about the miller, is it? Everybody's very sorry and nobody's brought a shovel. Nod, and I'll tell you where I was that night." },
        { "witness.3.hello", "If it's about the stew, it's meant to be grey.\nIf it's about the miller, I've been crying into it all morning, and that's why it's salty. Do you want to hear about that night? Nod, then. I can't stop stirring." },
        { "witness.what.then", "Then what did you come for? You walked all this way, and you've got a face like a question.\nGo on. Nod, and I'll tell you." },
        { "witness.scared", "All right! All RIGHT! Put it down! I'll tell you! I was going to tell you ANYWAY, that's what the nod was for!" },
        { "witness.1.says", "I was with {alibi}, the whole night. We were playing cards. I lost a boat. It wasn't my boat.\nWe heard a noise up at the mill, round about midnight. {alibi} said that it was an owl. I said, that's a big owl. And then we didn't say anything for a bit." },
        { "witness.2.says", "I was with {alibi}. All night. We take turns being frightened of the dark, and it was my turn.\nI buried the miller the next day. Lovely man. Flat on one side. I thought, those are funny stairs. But I don't ask. If I asked, I'd never get anybody under." },
        { "witness.3.says", "I was with {alibi}, from supper until it got light. I'd done a pie. There were two of us and one pie, and nobody left that table, I can promise you that.\nThere was a thump, up the hill. {alibi} looked at me. I looked at the pie." },
        { "witness.1.lies", "Me? I was with {alibi}. All night. Ask {alibi}. No, don't ask. {alibi} forgets things.\nIt's terrible. That poor miller. You go up in the dark to look at your flour, and somebody does THAT to you, with your own cheese.\n...Anyway. I've a bite. There's a fish. You should go." },
        { "witness.2.lies", "I was with {alibi}. The whole night. I remember because it was dark.\nI dug the hole myself. I had it ready. I mean, I had it ready AFTER. What a waste. He was a good miller, and it was a perfectly good cheese.\n...Don't you have somewhere to be? This hole won't fill itself. That's what people are for." },
        { "witness.3.lies", "I was with {alibi}, dear. All night long. You can ask anybody, only I'd rather that you didn't.\nI cried so much. You don't expect it, do you? You hang a cheese up to ripen, and you never think that anyone's going to go and swing it.\n...Would you look at that, it's boiling over. Off you go. Take some stew. Take a LOT of stew." },
        { "witness.ropes", "You're {name}. You've been going round asking about a miller.\nSomebody's paid us to ask YOU something. It's, can you swim with a rock on." },
        { "witness.ropes.other", "We haven't got a rock. He forgot the rock. So it's going to have to be this." },
        { "witness.tree", "They all came! I said that there was food! {name}, this is the tree. That's the rope. There's only the one, so we've got to be right.\nNow they're going to say it again, in front of each other." },
        { "witness.1.tree", "I told them already. I was playing cards. Is there food?" },
        { "witness.2.tree", "It's good soil, this. I'm only saying." },
        { "witness.3.tree", "I've left a pot on. If it burns, that's on YOUR conscience, all of you." },
        { "witness.which", "Well, {name}? One of them's lying, and one of them KNOWS something. Which?\nPoint at whoever it was. Or say it out loud: the fisher, the gravedigger, or the cook." },
        { "witness.sure", "Everybody stand still! {name} says that it was {accused}.\nAre you sure? I mean SURE? You can't say sorry to somebody afterwards, I've seen it tried. Nod, and it's the rope. Shake your head, and think again." },
        { "witness.not.sure", "No. Good. Take your time. Nobody's going anywhere. That one's legs are shaking, but that's only the soup.\nWho was with whom, {name}? And who said something that I never told you?" },
        { "witness.waits", "We can't stand under a tree all night, {name}. Somebody's going to come along and want to USE it.\nPoint at one of them. The fisher, the gravedigger, or the cook." },
        { "witness.1.confesses", "...I only wanted a taste. I've had fish every day for thirty years. FISH. And there it was, hanging in the window, round and yellow like the sun.\nHe said no. He said that it was for the FAIR. So I picked it up, and I... It was heavier than it looked. So was he.\nYou're not putting ME on a hook!" },
        { "witness.2.confesses", "...Do you know how quiet it gets, in my job? Nobody comes. Nobody dies for WEEKS. I had such a nice hole, and nobody for it.\nAnd there he was, and there was the cheese.\nI've still got the shovel, you know. And there's room in there for more." },
        { "witness.3.confesses", "...He said that my sauce was THIN. In front of people. MY sauce!\nI said, it wants cheese. He said, you're not having any. And I said, oh, I think that I am.\nIt went everywhere. I've had it in the stew ever since. You've all been EATING it! Come here!" },
        { "witness.1.innocent", "Me? I was playing CARDS! I... oh. Oh, you're all looking at me like that.\nSomebody put the big one back in the water. He's called Gerald. He only bites because he's shy." },
        { "witness.2.innocent", "It's me, is it? Well. I always said it would be somebody.\nThere's a hole ready. It's a bit short. Bend my knees." },
        { "witness.3.innocent", "I never... I had a PIE. There were two of us and one PIE.\nTake it off the heat after an hour. Somebody write that down. An HOUR." },
        { "witness.whistles", "Well! That's that, then! Very sad! What a shame! And all over a bit of cheese." },
        { "witness.never.said", "...{name}.\nI never said that it was a cheese.\nI never told ANYBODY that it was a cheese." },
        { "witness.bolts", "Ah. ...Is that the time?" },
        { "witness.cornered", "All RIGHT! It was ME! It was a very HARD cheese!" },
        { "witness.beaten", "All right... all right. It was me. It was the best cheese in the county, and I only ever got the one corner of it." },
        { "witness.justice", "There. THAT'S what I saw. I've been saying it for a week, and everybody hit me for it.\nYou listened to all three, {name}. Nobody listens to all three. They listen to one, and then they fetch a rope.\nThis is the cheese. It's evidence. I don't want it. There's a bit of the miller's hat in it." },
        { "witness.late", "There. That's the right one. That's the one we SHOULD have...\nDon't look up, {name}. I keep looking up.\nWe can't tell anybody that it was the stairs. Here. This is the cheese. Somebody ought to have it who won't forget what it was." },
        { "witness.led.away", "Can I have a bit of it? For the walk? ...No. No, all right. That's fair." },
        { "witness.gone", "...Gone. Over the hill, and never even ran out of breath. You can't catch a clean conscience, {name}, and that one hasn't got a mark on it.\nAnd this one's still up there. And it was us who did that. It wasn't the stairs.\nGo home. I'll cut the rope. Somebody will come asking. There's always somebody who was waiting with a dinner." },
        { "witness.letter", "No hard feelings\nDear {name}, I am writing from abroad. I am not going to say where. The cheese here is very poor.\nI think about that evening under the tree quite often. You were so SURE. I nearly believed it myself.\nI wanted to say thank you, and I asked about, but nobody sells a card for it. So I am sending you nothing, because that is what you have on me.\nYours, the one you did not point at." },
        { "witness.struck", "Not ME! I'm the WITNESS!" },
        { "witness.struck", "Ow! Is this how you ask people things?" },
        { "witness.struck.enough", "That's enough! You're as bad as the ones who did it! I'm going to go and not tell you ANYTHING!" },
        { "witness.1.mid", "I've fought PIKE that were harder than you!" },
        { "witness.1.low", "Throw me back... throw me back, I'm too small..." },
        { "witness.1.kills", "You should have seen the one that got away. That's going to be me." },
        { "witness.1.chase", "That's it! Run! I'll say that you were THIS big!" },
        { "witness.1.slain", "I can see... the big one..." },
        { "witness.2.mid", "Hold STILL! How am I meant to measure you?" },
        { "witness.2.low", "I know this bit. I've only ever seen it from the OTHER side." },
        { "witness.2.kills", "Six foot. By two. I can do that in my sleep." },
        { "witness.2.chase", "You'll be back! They ALL come back to me!" },
        { "witness.2.slain", "Not... a shallow one... please..." },
        { "witness.3.mid", "Ooh, you're going to be TENDER when I've finished!" },
        { "witness.3.low", "I'm done. I'm done on BOTH sides..." },
        { "witness.3.kills", "And leave it to rest for ten minutes." },
        { "witness.3.chase", "You haven't had your PUDDING!" },
        { "witness.3.slain", "Turn... the pot... down..." },
        { "witness.4.mid", "He didn't say that you'd hit BACK! Did he say that? Did we ask?" },
        { "witness.4.slain", "Keep... my half..." },
        { "witness.4.kills", "See? Didn't need a rock." },
        { "witness.5.mid", "I'm going to be sore tomorrow. I've got a christening tomorrow." },
        { "witness.5.slain", "I should have brought... the rock..." },
        { "witness.5.kills", "That one's done. What do we do with the... oh. We needed the rock for AFTER." },
    };

    // By name, built once.
    std::unordered_map<std::string, std::vector<char const*>> const& Names()
    {
        static std::unordered_map<std::string, std::vector<char const*>> const names = []()
        {
            std::unordered_map<std::string, std::vector<char const*>> built;
            for (StoryText const& line : kStory)
                built[line.Key].push_back(line.Text);
            return built;
        }();
        return names;
    }
}

char const* Tales::StoryLine(std::string const& key)
{
    auto const itr = Names().find(key);
    return itr == Names().end() ? nullptr : itr->second[urand(0, uint32(itr->second.size()) - 1)];
}
