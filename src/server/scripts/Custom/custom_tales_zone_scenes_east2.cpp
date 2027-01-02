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

// Ten scenes for each zone: Swamp of Sorrows, Blasted Lands, Deadwind Pass, Dun
// Morogh, Loch Modan, Wetlands, Arathi, Hillsbrad.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsEast2()
{
    static std::vector<ZoneText> const texts =
    {

{ 8, "swamp", R"ZONE(
@sinking 2
go 0 0 -1 front
go 1 2 3 left
size 0 0.8
0: Keep walking, {1}. Don't mind me. I've only stepped in a bit of bog.
1: You're shorter than you were.
size 0 0.65
0: It's very comfortable. It's warm. They say the Swamp of Sorrows takes you slowly so you can think.
1: Shall I get a rope?
0: What I think is that I should have been nicer to my sister. And yes, a rope.
size 0 0.5
1: I've got string.
0: How MUCH string?
1: Hold my hand, you daft lump. One, two...
size 0 1
fling 0 -1 6 3
wait 1600
0: My boots are still in there.
1: So's the last fellow's. You can see the hat.
wait 1500

@lostone 2
as 1 759
0: You're one of the Lost Ones. What is it you've lost?
1: Cannot remember. That is the... that is the losing.
0: Was it big?
1: Was blue. We were blue. There was a city made of light, and it could fly.
0: You don't forget a thing like that.
1: No. You forget one small piece every day, and on the last day somebody asks.
0: Well. Blue. City. Light. Flying. I'll remember it, and you ask ME.
1: ...Was I tall?
0: You were enormous.
1 bow: Good. Good. Thank you. I will come by tomorrow and be told again.
go 1 -6 24
wait 4000

@temple 2
0: There's a temple in the lake, and it's upside down.
1: It isn't upside down. It sank.
0: Then why do you go down the stairs to get to the top?
1: You go down the stairs to get to the bottom, which used to be the... hang on.
0: The dragon's at the bottom. The green ones put her there to guard the thing that was at the top.
1: So the top's in the mud.
0: And if you get lost, you go up, which is down.
1: {0}, how many times have you been in the Temple of Atal'Hakkar?
0: Once. In the spring. I'm not entirely sure I've come out.
look 0 away
wait 1500
0: Is that the sky? It's very wet for a sky.
wait 1500

@jaguar 1
beast a 767 0 3 left
go 0 0 -3 right
look 0 a
0: I have been running from you since Stonard. I've run out of swamp and I've run out of breath.
0: So let's be sensible. What do you want? Is it the sausage?
a: Mrow.
0: It's the sausage. Two days, two DAYS, I have been chased across a bog, and it was for a sausage.
do 0 throw
wait 1500
do a eat
0: I left my tent behind. I left my HORSE behind.
a: Purrr.
0: No, there is not another one. ...All right, there is one more.
go 0 -4 26
go a -4 23
wait 5500

@stonard 2 h at=75,76,1798
as 0 866
0: Stonard, last stop before the Dark Portal! Hot food! Soft beds! No questions!
1: What's the hot food?
0: That's a question.
1: Are the beds really soft?
0: They're swamp. It's all swamp. They're the softest beds in the Horde. We've lost two warlocks in them.
1: Has anybody ever come here on purpose?
0: The gnolls. They went home.
1: I'll just have a drink, then.
0: It's green. That's not the flavor, I'm only telling you so you don't think it's a different one each time.
1 laugh: I like it here.
0: You're the first. I'm going to carve your name on something, if it floats.
wait 1500

@greendragon 1
beast a 740 2 3 left 0.7
pose a sleep
0: Shh. He's asleep. He's a green dragon. They guard the Dream, so they have to do a lot of sleeping.
0: I've been watching his feet. He's running. He's chasing something. I think it's a cow.
0: I used to dream like that, before the war.
a: Mmf. ...Moo.
0: HA. I KNEW it was a cow.
0 you: It'd be a shame to wake him. But I haven't slept right in a year, and they say if you lie down beside one, you share it. Lie down and sleep a moment. Tell me if it works.
ask 20 sleep
yes
pose 0 sleep
wait 3500
0: ...There's so much GRASS.
pose 0 stand
0: Did you see it as well? With the hills? I caught the cow. We both did. Take this, I dreamt I owed it you.
coins 90
no
0: No, you're right. One of us had better keep a look out. It's nice just knowing that it's in there.
then
wait 2000

@crocjaw 2
beast a 1087 0 0 front
go 0 -1 -2.5 right
go 1 1 3 left
0: Is he dead?
1: He's a log.
0: He's got teeth.
1: It's an old log.
0: {1}, poke it.
1: YOU poke it.
0: We'll settle it properly. Rock, blade, parchment.
do 0 punch
do 1 punch
wait 1600
0: Parchment. I win. Poke the log.
hit 1 a
wait 900
a! roar: SNAP!
1! : IT'S GOT MY SLEEVE! IT'S NOT A LOG!
0: Best of three?
run 1 -3 28
run a -3 25
wait 5000

@exile 1 at=657,1798,300
beast a 11198 0 3 left
beast b 11198 -1.5 4 left
go 0 0 -2 right
prop campfire 1 0.5
look 0 a
0: I come to the Harborage on fifth days. They don't say much. I bring fish, and they make room.
a: You came.
0: I always come.
a: You could have gone home.
0: So could you, I used to think. Then one of them showed me on the map, and there was no map.
pose 0 sit
b: This one sings. It is not a happy song. Sit.
0 you: They mean you as well. They'd like it if you sat. Nobody sits with them.
ask 20 sit
yes
a: Krokul. It means broken. It also means: still here.
0: You see? He's never told ME that part.
give 4593 Bristle Whisker Catfish
no
b: It is well. The road is a good place too. It is going somewhere.
then
wait 1800

@rumor 3
0: I heard there's a green dragon here who's three hundred feet long.
1: I heard there's a knight in a cave who's really a dragon.
2: I heard there's an old man in a cave, and he's a dragon.
0: That's the same one.
1: So where is he?
beast a 5353 -4 16 left
go a -3 2
2: Somewhere round here. They say you'd know him at once. His eyes, you know. Ancient. Terrible.
wait 2500
a: Good afternoon.
0: Afternoon. Have you seen a dragon?
a: Not since I last shaved.
1: Thanks anyway!
go a -5 -28
wait 2000
2: Nice old man. Did you see his eyes?
0: ...We're not going to talk about this, are we?
1: No.
wait 1500

@deadmuseum 1
prop skull 1 -1
prop bones 1 1
go 0 -0.5 0 front
0: Welcome to the Sorrows Museum of Things I Found In It. Entry is free, it's the boots that cost you.
0 point: That's an orc helmet, from the first war. That's a human one, from the same day. They were holding hands.
0: I don't put that on the sign. People argue.
0 point: And those are the bones of the man who said "it's only ankle deep".
0 you: I'm looking for something cheerful to put in the middle. Would you flex? I could say I had a hero. Go on, flex!
ask 18 flex
yes
0 cheer: Oh, that's PERFECT. Hold that. Hold it for about a hundred years.
0: I'm joking. Here, this was stuck to the helmet. It's yours.
coins 80
no
0: No, no. Nobody wants to be in the museum. That's what makes them so hard to find.
then
wait 1500
)ZONE" },

{ 4, "blasted", R"ZONE(
@portal 2
0: So that's the Dark Portal. I thought it would be bigger.
1: It let the whole Horde through.
0: One at a time, or all at once?
1: I don't know. I wasn't born.
0: Because if it's one at a time you only need ONE man. You stand him at the side, with a stick.
1: {0}, they came through for three weeks.
0: He'd need a lunch.
1: The demons, the warlocks, the ogres with two heads...
0: Two lunches.
1: You should be running this war.
0: I've written to Nethergarde about it. They said they'd got a man. I said, has he got a STICK?
wait 1500

@felboar 2
beast a 5993 1 0 left
0: There's two things wrong with this boar.
1: He's on fire.
0: That's the first thing.
1: He's glowing green on the inside.
0: No, that's the same one. The second is that the surgeon up at Nethergarde wants six of his lungs.
1: How many lungs has he got?
0: With fel ones, you don't know until you've looked. Could be six.
a: Snort.
1: He looks proud of them.
0: So would I be. Look at him breathing. In, out, in, in, in, out.
1: I can't do it, {0}. He's too good at it.
0: We'll tell them we couldn't find a boar with a lung to spare.
go a -4 22
wait 2500

@cultist 3
as 0 6004
as 1 6006
go 0 -2 0
go 1 0.5 -2.5
go 2 0.5 2.5
keep 0 cast
0! : BY THE WILL OF RAZELIKH THE DEFILER! LET THE NEW ONE STEP FORWARD!
2: Hello. I'm here about the cook's job.
keep 0 none
0: ...The sign said SHADOWSWORN.
2: It said "sworn, shadow, hot meals". I thought it was a list.
1: Can you do a roast?
0: We do not want a ROAST! We want the end of all flesh!
2: So it's a vegetable thing.
1: {0}, we've had scorpok every night since the spring.
0: ...Kneel, mortal. And swear by the eternal shadow.
pose 2 kneel
2: I swear. Is there an onion?
1! cheer: HE'S GOT AN ONION!
wait 1500

@basilisk 2
beast a 5990 -1 3 left
go 0 0 -2 right
go 1 3 4 left
0: They turn you to stone if you look them in the eye. So I'm looking at its feet.
1: What about its feet?
0: They're lovely feet. {1}? You've gone very quiet.
keep 1 stun
wait 1500
0: {1}, are you looking at its eyes?
wait 2000
0: I TOLD you. I said feet. Now I've got to carry you back to Nethergarde, and you're made of ROCK.
hit 0 1
wait 1200
keep 1 none
1: Ow! I was only thinking!
0: You don't do that. How was I supposed to know?
1: I was thinking, they're lovely feet.
wait 1500

@bloodelf 1 at=1438,73,2517,72
beast a 17689 0 3 left
0: I dug here for the Alliance. Then the man who paid us left, and the digging didn't.
0: You get the sand out of a hole, and the next morning there's a hoof in it. It's the size of a door. It isn't a horse.
0 you: You want to know what's down there? So did I. Put your ear on the ground. Kneel, and listen.
ask 20 kneel
yes
sky doom 9
wait 2500
0: You heard it. Slow, like that. One... and then one.
0: I counted it against my own, and it's the same. That's why I can't leave.
0: Take my pay. I'm not going to be needing it in town.
coins 110
no
0: That's wise. I wish I'd had my ears full of wax that day. I'd be a baker.
then
gone a
wait 1800

@scorpok 2
beast a 5988 0 0 left 0.6
go 0 0 -2.5 right
go 1 0 2.5 left
0: Ladies first, gentlemen first, place your bets! Will the scorpok go left, or will it go right?
1: Two silver on left.
0: He's going right. I've been feeding him on the right for a week.
1: You're not supposed to TELL me that.
0: I'm an honest man, {1}. That's why I lose everything.
go a 0 12
wait 2500
0: That's left.
1: That's MY left. You said right.
0: I've had my back to him all week! I've been feeding him on the LEFT!
1 laugh: Two silver, please.
0: I've only got scorpok.
wait 1500

@ogre2heads 2
as 0 5977
as 1 5974
go 0 0 -1.4 front
go 1 0 1.4 front
0 you: We are two-headed ogre.
1: Mighty two-headed ogre. Very magic.
0: Two heads, so two dinners. Bring to us.
1: Him says it like him is in charge. Me is in charge. Me is LEFT head.
0: You is not left head. Me is standing on left.
1: Depends where you look from.
0: We do not argue! Two-headed ogre have one BODY!
hit 1 0
wait 900
0: OW! See? Did you feel that?
1: ...No.
0: Then you is a BAD head.
go 1 -2 16
wait 1000
0 cry: Come back! Me have no LEGS!
wait 2500

@wardens 1 at=1438,1439,72
go 0 0 0 away
keep 0 ready
0: Halt. Who goes... oh. You're from that side. I'm supposed to face this way, and everybody comes from behind me.
0: I've been watching the Portal for nine years. I've never once looked away. My wife sends me drawings of the children.
look 0 you
keep 0 none
0: I've just looked away.
wait 1500
0: Nothing happened.
0: NINE YEARS, and nothing ha... you're tall. Are people still that tall? What year is it?
look 0 away
keep 0 ready
0: No. No, that's how it gets you. But thank you. That was a very nice face.
wait 2000

@imp 1
beast a 14527 -2 3 left
gone a
beast b 416 0 2.5 left
look 0 b
0: I summoned him when I was nineteen. I thought it would be a big one.
b: I'm right here.
0: I said "come forth, doom of worlds", and up he came, and he said "is there anything to eat?"
b: There wasn't.
0: I've had him twelve years. I've a house, and a bad knee. He does the fire in the mornings.
b: You do it wrong. You start with the big wood.
0: I can send him home from here. It's just over there. I promised him when we were young.
b: ...It's very HOT over there.
0: It is.
b: And they've probably let my room.
0: Come on, then. You can do the fire.
go 0 -3 22
go b -3 20
wait 4500

@brokenpath 3
0: We are the first expedition to go through the Dark Portal and come back with a MAP of it.
1: Did you bring the paper?
0: I brought the ink. {2} brought the paper.
2: I brought the sandwiches. You said, "{2}, you're on sandwiches".
0: So we have ink and sandwiches.
1: I could draw it on the bread.
0: We are NOT going to present the High Command with a map of Outland on BREAD.
2: It's flat. It's brown. It'll break up into pieces that float about. From what I've heard that's quite a good likeness.
0: ...Put a bit of cheese where the demons are.
wait 1500
)ZONE" },

{ 41, "deadwind", R"ZONE(
@invitation 1
prop table 0.8 0
0: "Dear guest. The master requests the pleasure of your company at Karazhan. Dinner at eight, followed by an opera."
0: It's addressed to my grandfather. He's been dead for thirty years.
0: It came this morning. The ink was wet.
0 you: I've got a good coat and nowhere to be. You don't turn down an opera, do you? Nod if you think I should go.
ask 18
yes
0 bow: That's what I thought. You had better have this. Money's no use where they don't change the year.
coins 120
go 0 -10 20
0: I'll tell them you're on the list!
no
0: No. No, he always said the same. "It's not that I mind the dead," he said. "It's that they never finish a story."
then
wait 3500

@barnes 2
as 0 16812
0: Good evening, ladies and gentlemen! Welcome to this evening's presentation!
1: There's nobody here. It's a road.
0: Tonight things are not what they seem! For tonight, your eyes may not be trusted!
1: My eyes are all right. It's the knees.
0: Take, for instance, this quiet, elderly lady...
1: I'm thirty-four, {0}.
0: Waiting for a visit from her granddaughter! Surely there's nothing to FEAR from this sweet, grey-haired old...
1: I will push you off this cliff.
0: And we're ON! It's a stage trick. You keep talking, and they don't notice that the door's locked behind them.
1: There isn't a door. It's a ROAD.
0: Look again.
sky dim 10
wait 2500
1: ...Where's the road gone?
0 bow: On with the show.
wait 2000

@vultures 2
go 0 0 -1
go 1 1.5 1
0: What does the word "deadwind" mean to you?
1: Nothing good.
0: They say nothing grows here because the tower drinks it. All the roads in the world go under here, the magic ones, and he tied a knot in them.
1: Who did?
0: Medivh. The last Guardian. He had a demon in him from before he was born. Nobody noticed, because he was clever.
1: Was there nobody who could have told him?
0: There was a boy, his apprentice. He told him with a sword.
1: What happened to the boy?
0: He got old in one afternoon. He's got a white beard, and he's younger than me. So when I see a clever man who's tired, I ask him how he is. That's all. I just ask.
wait 2000

@chess 4
go 0 -1 -4 right
go 1 -1 4 left
go 2 0 -1.5 right
go 3 0 1.5 left
0: Pawn to the left.
go 2 1 -1 right
wait 1200
1: Knight takes pawn.
3: What does "takes" mean?
1: It means you hit {2}.
2: It means WHAT?
hit 3 2
wait 700
pose 2 dead
0: Your knight's in the way of your own king.
1: I did it on purpose.
0: They play this up at the tower with real ghosts. If nobody's there it plays by itself.
3: And who wins?
1: Whoever's not one of the pieces.
2: I want to be the one who points next time.
pose 2 stand
wait 1500

@ogre 2
beast a 7369 -4 24 left
0: Nothing lives in Deadwind Pass. I want you to put that on the map. Nothing.
go a -3 3
1: What about the ogres?
0: There are no ogres. What would they eat? There's not a blade of grass.
wait 2500
a: Who you?
0: We're making a map. Do you live here?
a: No.
0 cheer: There we are! He doesn't live here!
a: Me lost. Was walk to shop. Twenty year ago. All road look same.
1: ...The shop's that way, big fellow.
a: Oh! Is still open?
1: I shouldn't think so.
a: Me go look. Me promise wife turnip.
go a -4 -30
0: I'll put "nothing, and a turnip". That's fair.
wait 2500

@shade 2
ghost 1
go 0 0 -2 right
go 1 0 2 left
0: You're one of the guests, aren't you. From the party at the tower.
1: I only came for the evening. It was such a lovely evening. There was dancing.
0: It's been thirty years, miss.
1: I know. I keep thinking, one more dance, and then I'll ask someone for my coat.
0: Would you like one? A dance? I'm not very good.
1: Nobody in there has FEET, dear. I'm sure you're wonderful.
keep * dance
wait 7000
keep * none
1: Thank you. I think I'll get my coat now.
fx 1 arrive
hide 1
wait 2000
0: ...I never asked her name.
wait 1800

@echo 1 at=2558,2561
go 0 0 0 left
0! : HELLO!
wait 1400
0: They say the echo here's wrong. Listen. It comes back a bit late. HELLO!
wait 1800
0: I asked it my name yesterday, and it said it. That's what they do. That's an echo.
0: Then I asked it where my brother was, and it took a long time. And then it said, "under the tower".
0: I don't HAVE a brother.
wait 1500
0 you: Well, I asked my mother. And she sat down.
go 0 -12 14
wait 5500

@kirintor 3
as 0 18253
as 1 18255
go 0 0 0
go 1 -1 -2.5
go 2 2 2.5 left
0: The Kirin Tor has the situation at Karazhan entirely under control.
2: That's good. I saw a light in the top window.
0: There is no light in the top window.
1: There is a light in the top window, Archmage.
0: There WAS no light in the top window.
2: It waved at me.
1 cower: It waved at me yesterday. I thought it was just me.
0: Nobody waves back. That is an ORDER. What did you do, when it waved?
2: ...Well, I was brought up properly.
0: Oh no.
1: It'll be wanting to know if you got home safe. They're very polite, the first time.
wait 1800

@sack 2
prop bones 0 0
0: These are fresh, {1}.
1: There's nothing about here to have made them.
0: Nothing we've seen. Did you leave the camp last night?
1: No. Did you?
0: I dreamt I did.
1: ...I dreamt I followed you.
0: What was I doing?
1: You were digging, with your hands. And you were ever so happy.
0: Show me your hands, {1}.
1: Show me YOURS.
wait 2000
0: Right. We'll both wear gloves, and we'll be out of this pass by dark.
1: Agreed.
run * -6 30
wait 4500

@charlie 1
beast a 17613 -2 18 left
ghost 0
0: Excuse me. I've been trying to get somebody's attention for a while.
go a -2 2
wait 2500
look a 0
0: There's a violet light on top of that tower, and every time it goes round I'm back at the bottom of the hill. I have climbed it four thousand times.
a: And what do you do at the top?
0: I knock.
a: Has it occurred to you to knock at the BOTTOM?
wait 1500
0: ...No.
a: It's what I told the other one. There's a side door.
0! laugh: FOUR THOUSAND TIMES!
a: You'll find the rest of them in the kitchen. They're very nice about it.
go 0 -12 -12
go a -6 -26
wait 4500
)ZONE" },

{ 1, "dunmorogh", R"ZONE(
@brew 2 a
go 0 0 -2 right
go 1 0 2 left
prop keg 0 0
0: Thunderbrew. Now there's an ale. You can taste the barley.
1: BARLEYBREW. You can taste the brewer.
0: My father drank Thunderbrew, and he lived to three hundred.
1: My father drank Barleybrew, and he's STILL living. You can't get near him.
0 you: We'll put it to somebody with no clan in it. Nod, and you can have a free taste, and tell us which is best.
ask 16
yes
0: There. Hold it on your tongue. What is it?
give 2686 Thunder Ale
1: They've gone red. That's Thunder Ale! That's neither one!
0: I ran out on the hill. I didn't want to say.
no
1: They won't drink in front of us. They've got manners.
0: They've got no THIRST, is what it is.
then
wait 1500

@snowman 2
go 0 0 -2 right
go 1 0 3 left
as 1 1135
0: There! That's the best snowman in Dun Morogh. He's got shoulders and everything.
0: I've given him a carrot. I've given him my second-best hat.
wait 1000
1: ...
0: I've even done the teeth. I don't REMEMBER doing the teeth.
1: Nice hat.
0: Thank you.
wait 1500
0! : THE SNOWMAN'S A WENDIGO!
1: Don't run. Nobody ever makes me anything.
0: ...Does it fit?
1: Little tight.
0: I could do you a scarf.
1 cheer: GRAH! Scarf!
wait 1500

@troggcount 3 a
go 0 -1 0
draw *
0: There's an ambush waiting at Shimmer Ridge. Count off, so I know that we're all here. One!
1: Two!
2: Three!
beast a 707 0.5 6 left
a: Four!
0: Good. Four of us. Now, when we... four?
a: Four!
1: I thought we brought three.
2: I'm fairly sure we brought three.
0: Well, they're wearing the same hat as you, {2}. What's your name, soldier?
a: TROGG!
0: Trog. That's a Bronzebeard name. Good family.
1: {0}...
0: Trog, you're on point. You seem to know the ground.
go a -5 24
go * -5 20
a cheer: TROGG KNOW GROUND!
wait 5500

@gnomemech 1
beast a 7553 0 2 front 0.5
gone a
prop crate 0.5 1.5
go 0 0 0
0: It's a boot-warmer. You put it in your boot, and it warms your boot.
0: It's very simple. There's only eleven moving parts, and one that's not supposed to.
0: I'll give it just a quarter turn.
do 0 loot
wait 1400
fx 0 boom
fling 0 -2 -12 9
wait 2600
0: ...It was WARM, though. You can't say it wasn't warm.
0 you: Did you feel that from over there? You did? That's twenty yards! That's a boot-warmer for a whole TOWN!
wait 1500

@leper 2
as 1 1211
go 0 0 -2 right
go 1 0 2.5 left
0: Stay there. Stay right there. Are you dangerous?
1: I'm an accountant.
0: You're green.
1: I was an accountant in Gnomeregan. I went back for the ledger.
0: Everybody was told to run.
1: It had everyone's NAMES in it. I thought, somebody will want to know who was here.
0: ...Is that it?
1: I've kept it up. Births and all. There's been two.
0: Come as far as the gate with me. There's a High Tinker who's been trying to remember those names for years.
1: I glow a bit, in the dark.
0: We'll not need the lantern, then.
go * -4 26
wait 5000

@yeti 1 at=136,801,131
beast a 1131 2 3 left
pose a sit
0: The bait is in the trap. The trap is under the snow. I'm up here. And in comes the wolf.
0: And he goes straight to the trap, and he digs it up, and he carries it over here and he puts it down by my foot.
0: Every day! He thinks it's his JOB!
a: Woof.
0: So now I hide it a bit better every time. He's so pleased when he finds it.
0 you: He likes it if you make a fuss. He won't bite. Pat him.
ask 18 pat
yes
a! : WOOF! WOOF!
0 laugh: Look at his TAIL! Here, there was a boar in it once. By accident. You have the ribs.
give 2687 Dry Pork Ribs
no
0: That's all right, boy. They're shy. You did ever so well.
then
wait 1500

@rampic 2 a
as 0 1123
0: Dis be our mountain, mon! It be Frostmane land since before da dwarves be born!
1: Aye? And what did your folk call it, before?
0: We called it... Dis Mountain.
1: We called it Dun Morogh. It means "the mountain".
0: So it be da same name.
1: It's the same name.
0: Ya could have SAID. My whole family been shoutin' dat from a cave for a thousand years.
1: We could never hear you over the wind. We thought you wanted the ham.
0: ...We also wanted da ham.
1 you: And that's how the peace talks broke down.
draw *
brawl 0 1 3
wait 1000

@race 3
go 0 0 -12 right
go 1 1.5 -12 right
go 2 -2 3 front
2: Ironforge airfield to here, first one past me gets the ham! Ready?
0: Ready!
1: I've got a stone in my boot!
2! : GO!
run 0 0 12
go 1 1.5 -6
wait 1200
1! : IT WAS IN MY BOOT, I SAID!
wait 1500
2! cheer: {0} WINS!
0 cheer: I am the WIND!
2: The ham's in the barrel.
0: The barrel's rolled down the hill, {2}.
2: ...Then that ham has won.
wait 1500

@sled 2
as 1 1125
size 1 1.1
go 0 0 -3 right
go 1 0 0 right
0: This is how we got about before the gryphons. One boar. You just sit on him and hold the ears.
1: I don't want to.
0: The boar can TALK?
1: It's me, {0}. The boar ran off. You said "put the skin on and nobody will know".
0: Right. Yes. Well, the crowd's here now. I'm going to sit on you.
1: You are NOT.
0: Two silver.
1: Three.
0: Done. Giddy up!
run 1 -2 28
wait 500
run 0 -2 24
0! : NOT WITHOUT ME ON! {1}! COME BACK!
wait 5000

@memorial 1 a
prop candle 1 -0.6
prop candle 1 0.6
pose 0 kneel
0: I was on the gate at Gnomeregan, when they shut it. On this side.
0: There was a knock. I had my orders, so I didn't open it. And then there was another knock, a smaller one.
0: I've thought about it a good while. It was lower down. That's how you'd know it was smaller.
0: I come out on the day with two candles. People say, why two?
wait 1500
0 you: Salute them, if you've a mind to. Both of them. They would have liked somebody so important.
ask 20 salute
yes
pose 0 stand
do 0 salute
wait 1500
0: Thank you. That's the first time anybody's done the second one.
coins 60
no
0: It's all right. You weren't there. I keep having to tell myself the same.
then
wait 1800
)ZONE" },

{ 38, "loch", R"ZONE(
@threshadon 2 at=556,144,146
0: There! In the loch! Did you see the hump?
1: It's a log.
0: It had an EYE.
1: It's a log with a knot in it.
0: My uncle saw her in the year of the big thaw. He said she put her head out as high as the dam, and she looked at him, and she said...
1: She never said anything.
0: She said, "Have you got three copper fifty?"
1: And what did he do?
0: He gave it to her.
1: {0}! That's why she keeps COMING here! You can't go giving the loch monster MONEY!
wait 1500

@dam 2
0: The dam's held for three hundred years. That's proper dwarven stone.
1: What's that drip?
0: That's a drip. All dams drip. Chief Hinderweir puts a bucket under it.
1: That's not a drip, it's a trickle.
0: A trickle's only a drip in a hurry.
1: And what's a trickle in a hurry?
0: ...That'd be a stream.
1: Because there's a dwarf down there with a red beard and a barrel, and he's lighting something, and he's in a hurry as well.
0! : THAT'S A DARK IRON!
draw 0
run 0 -4 30
1: I'll get a bigger bucket!
run 1 3 -28
wait 5000

@troggspeech 1
beast a 1161 -1 2.5 left
look 0 a
0: My name is {0}. I come in PEACE. I have studied your people for eleven months.
a: Grog.
0: We both come from the stone! The titans made the earthen, and some of them turned into dwarves, and some of them turned into... you.
0: We are COUSINS!
a: Cousin?
0 cheer: Yes! Cousins!
a: Cousin owe Grog FIVE ROCK.
0: ...I see we have a history after all.
hit a 0
wait 900
hit a 0
0: OW! They keep RECORDS! That's wonderful! OW!
wait 2000

@dighole 2 at=142,923,924
prop earth 0 0
prop shovel 0.5 1.5
pose 0 kneel
0: Slowly, now. We're into the titan layer. It's got to be ten thousand years old.
1: What have you found?
0: It's a disc, and it's perfectly round. There's writing round the edge. Nobody's touched this since the world was made.
1: Read it out.
0: "If... found... return to Prospector Ironband".
1: He's been looking for that.
0: It's his PLATE, {1}. It's his lunch plate.
pose 0 stand
1: Well, it's a very old lunch.
0: I'm going to bury it again, a bit deeper, and we'll let the next lot have the thrill.
wait 1500

@bearbet 2
beast a 1186 -2 5 left
0: A black bear's as scared of you as you are of him. That's a fact.
1: How scared are you?
0: Oh, terribly.
1: So he's terribly scared.
0: Exactly. We're all equals here.
go a -1 1
wait 1800
a: Grrr?
1: He's come over for a closer look.
0: That's because he's frightened.
1: He's sniffing your pocket.
0: He's BESIDE himself, poor thing.
1: Is there a fish in that pocket, {0}?
0: There was. Well done, bear. That was very brave.
go a -5 24
wait 2500

@farstrider 3 at=147,556,925
go 0 0 0
0: Welcome to the Farstrider Lodge hunting competition! What did you shoot, {1}?
1: A boar. He came at me from behind a tree, tusks like scythes.
0 cheer: Good! Very good. And {2}?
2: I got a boar as well. He came from behind a tree.
1: Which tree?
2: The one with the face on it.
1: THAT'S MY BOAR!
2: He was facing my way.
0: Gentlemen. Is there a boar here that either of you actually killed?
beast a 1190 -3 16 left
go a -3 -20
wait 2500
a: Snort.
0: And the winner for the third year running is the boar.
do 0 clap
wait 1500

@lanternkobold 1
beast a 1202 0 2.5 left
prop lantern 0.3 1.2
go 0 0 -2 right
look 0 a
0: I gave him a lantern. I thought, they only fight because of the candles. So I gave him a LANTERN.
a: Is big candle in little house.
0: That's right. It doesn't go out in the wind.
a: Candle... safe?
0: The candle's safe.
a cry: Candle is SAFE!
0 you: He's been like this for an hour. He's told all his friends. I've got forty of them down Silver Stream, and I need forty lanterns. I could do with a cheer, if you've got one.
ask 18 cheer
yes
a cheer: BIG ONE IS HAPPY FOR CANDLE!
0 laugh: He wants you to have this. It's very waxy.
coins 60
no
a: Is all right. Is happy inside. Like candle.
then
wait 1500

@ogreboss 2
as 0 1179
go 0 0 -2 right
go 1 0 2 left
0: Me Mo'grosh ogre. You pay toll.
1: What for?
0: For bridge.
1: There's no bridge here.
0: ...Me take toll first. Then build bridge.
1: That's not a toll. That's an investment.
0: What is "in-vest-ment"?
1: You take money from lots of people, and you say there'll be a bridge. And then you go on holiday.
0: There is no BRIDGE?
1: There's never a bridge.
0: Is very bad. Little people get hurt. Me build REAL bridge.
1: You'd be the first. Here. Here's two silver, big fellow. I believe in you.
0 cheer: ME HAVE INVEST-MENT!
wait 1500

@rammoun 3
beast a 2098 -1 -9 right 1.3
go 0 0 0 front
go 1 2 5 left
go 2 3 -5 right
0: Today I'll show you how a mountaineer greets a ram. You lower your head, like this, and you show him you're the boss.
1: {0}, he's lowering his as well.
0: That means he's understood.
2: He's scraping his foot.
0: He's BOWING, {2}.
run a 0 -1
wait 1300
fling 0 1 16 7
wait 2300
pose 0 dead
2: He understood something.
1 clap: Do it again! I missed the bow!
0: Tell Thelsamar... he's the boss.
wait 1500

@letterhome 2 a
prop table 0.6 0
0: "Dear mother. I am a mountaineer at Loch Modan now. I am warm and there is plenty to eat."
1: There's three of us to one blanket.
0: "I have made friends."
1: That's true.
0: "We have hardly seen a trogg." I don't want her to worry.
1: There's one in your bedroll right now.
0: That's Dougal. He's all right.
1: What about the dam? What about the Dark Irons?
0: "PS. If you hear a loud noise from the south, go upstairs."
1: ...That's good. That's a good letter.
0: Aye. She'll sit on the stairs with her knitting. She'll not go up without me.
wait 1800
)ZONE" },

{ 11, "wetlands", R"ZONE(
@wet 2
0: Do you know why they call it the Wetlands?
1: Is it because it's wet?
0: No. It's named after an explorer. Sir Humphrey Wet.
1: Really?
0: He came over the pass from Loch Modan, and stuck a flag in the ground, and sank.
1: You're making that up.
0: And his brother went looking for him, and that's the Green Belt.
1: Because he'd got a green belt on.
0: They found it, yes. They didn't find anything IN it.
1: What about Menethil Harbor?
0: That's after Menethil. Don't be silly, {1}, he was a KING.
wait 1500

@whelps 2
beast a 1069 -1 2.5 left 0.7
beast b 1069 -1.5 4 left 0.6
go 0 0 -2 right
0: There's a tiny crimson whelp in this world that'll follow you home. I've been at it for six weeks.
1: There's two just there.
0: Those are the wrong ones.
1: They're crimson. They're tiny.
0: They're not the KIND that follows you home. You can tell by the eyes.
a: Rawr?
1: {0}, this one's holding my sleeve.
0: They all do that. Ignore it. Six weeks, I've been looking. Six WEEKS.
go 0 -5 24
wait 2500
look 1 a
1: ...You can come with me. But if {0} asks, you're a cat.
go 1 -2 -22
go a -2 -20
wait 5000

@fleet 1 at=1039,150,1020,298
ghost 0
0: Permission to come ashore?
0: We were the Third Fleet. We were bringing blankets, mostly. And then the sky came down and it had WINGS.
0: I told the lads to hold their breath. Just till it's gone over, I said. Just hold your breath, lads.
0 you: They're still holding it. They won't stop until somebody says. It has to be somebody alive, I've tried. Would you salute them, and tell them it's over?
ask 20 salute
yes
sky dusk 12
do 0 salute
wait 2000
0: Stand down, lads. Breathe out. All of you... breathe out.
0: That's what that wind is. Here. It was for the blankets.
coins 110
no
0: No. I suppose it isn't over, is it. Not till it is. I'll ask the next one.
then
fx 0 smoke
hide 0
wait 2500

@crocdentist 2
beast a 1400 1 0 front 1.2
go 0 2.2 -1.5 right
go 1 -1 3 left
0: Open wide. That's it. Say "aaah".
a: Aaaah.
1: What is it you're DOING?
0: He came into camp with his mouth open. I thought he was going to eat me. He's got a toothache!
1: So he didn't eat you because it hurts to chew.
0: That's right. And when I've got this out, he'll be right as rain.
1: {0}. Think about that again.
do 0 loot
wait 1200
0! cheer: GOT IT!
a: ...
1: {0}?
0: He's smiling! Look at that smile! Every one of them's per... oh.
run 0 -3 -30
run a -3 -25
1: I TOLD him!
wait 5000

@raptors 3
as 1 1018
as 2 1020
go 0 0 0
go 1 -3 -3
go 2 -3 3
0: Clever beasts, raptors. They steal. They bury things. I wouldn't be surprised if they can count.
1: We'd better do the voices, {2}. Rawr.
2: Rawr. Hiss.
0: They're behind me now, aren't they. Two of them. One on the left...
1: Rawr.
0: ...and the other on the right.
2: Yes. I mean, hiss!
0: I know it's you two.
1: How?
0: Raptors don't wear BOOTS, {1}.
2: I told you that we should have taken off the boots.
1: You take off YOUR boots in the Wetlands. I've seen what's in it.
wait 1500

@thandol 2 at=205,1017,1036,836
go 0 0 -2 left
0: The Thandol Span. Half of it's in the river.
1: And there's a dwarf on the other side with a letter for his wife. He's been shouting across for two years.
0: What does the letter say?
1: I don't know. You'd have to swim.
0: And where's the wife?
1: In Menethil. She says, if he's got time to shout, he's got time to walk round.
0: There IS a way round. There's another bridge. It's right next to it. It's whole.
1: I know. He knows. She knows.
0: So why doesn't he just...
1: Have you ever been married, {0}?
wait 1800

@dragonmaw 2
as 0 1034
0: Dragonmaw clan say this land OURS!
1: You can have it.
0: ...What?
1: It's a bog. Take it. I've got one dry sock and I'm saving it.
0: You are supposed to say "never". And then we fight with great honor.
1: I'm from Menethil. We're below the sea at high tide. I've got a fish in my bed. Would you like a fish?
0: We have fish in bed also.
1: Is yours a big one?
0: It is the biggest fish of the clan! His name is Grok.
1: Mine's Susan.
0 laugh: HAR! ...Would Susan like to meet Grok?
1: I think she'd like that very much.
go * -5 24
wait 4500

@bagpipe 1
beast a 1418 -4 -10 right
beast b 1418 -4 10 left
beast c 1024 -6 0 front
keep 0 use
0: The pipes! The great war pipes! They carry for eleven miles over water!
do 0 roar
go a -1 -4
go b -1 4
go c -3 0
wait 2500
0: The murlocs come out to hear them every time. You'd never say they had an ear.
a: Mrrrgl glrgl glrglrgl!
b: Mmmrrglll, glrglglglglgl!
c: RwlRwlRwl!
0: That's the chorus! They're doing the CHORUS! In three PARTS!
keep a dance
keep b dance
keep c dance
0 cheer: A whole career I've had in Ironforge, and never one encore!
wait 6000

@ooze 2
beast a 1030 0 0 front 0.5
go 0 0 -2.5 right
go 1 0 2.5 left
0: That's a black slime. It eats anything.
1: Anything at all?
0: Anything. Go on, give it something.
do 1 throw
wait 1200
size a 0.8
1: That was my sandwich. It likes it! Give it another.
do 0 throw
wait 1200
size a 1.2
0: That was my hat. What else have you got?
do 1 throw
wait 1200
size a 1.8
1: That was the map.
0: The map to get OUT of here?
1: ...Anything at ALL, you said.
0: Well, we know where the map is. It's just the one way of reading it now.
1: After you.
wait 1800

@bronzebeard 1
beast a 2098 -2 3 left
prop lantern 1 0.8
0: I lost the road an hour ago. Then I lost the other road. That ram's been going the right way the whole time, and I've been pulling him back.
a: Baa.
0: I said, who's the dwarf here? I said, which of us can read?
0: And there's the sign for the harbor, and he's standing next to it.
a: Baa.
0: He's not even smug. That's what gets me. He's just waiting for me to be ready.
0 you: Were you lost as well? Nod if you are, and he'll take the pair of us. I'll not say who led.
ask 16
yes
0: Good. It's better with two. Have a bite, it's what I was saving for when we were found.
give 3770 Mutton Chop
0: ...Don't show HIM it. That was a cousin.
no
0: No, you look like you know your way. Or you look like I did, an hour ago.
then
go a -3 -26
go 0 -3 -23
wait 5000
)ZONE" },

{ 45, "arathi", R"ZONE(
@thoradin 2
0: This was the first kingdom of men. Arathor. Thoradin united all the tribes, from right here.
1: How did he do it?
0: He beat every chief in single combat, and then he gave them all a castle.
1: I'd have taken the castle first.
0: And now it's all sheep, and ogres, and a prince who's locked in a city with a hundred bandits. Galen Trollbane.
1: So there's still a king.
0: There's still a king who can't get out of his own KITCHEN.
1: How many tribes is it now?
0: There's you, and me, and that turkey.
1: I'll not fight you for it.
0: The turkey might.
wait 1500

@peonbattle 3
as 0 2618
as 1 2582
go 0 0 -3 right
go 1 0 3 left
go 2 -2 0 front
2: And what we have here is the lumber mill. He wants it. HE wants it. Every day it's the same.
0: Me chop now. Zug zug.
1: It was my turn to chop!
2: Two minutes to cap it, and then the other lot come and there's a fight. There's bodies all down the hill.
0: Yesterday you chop ALL day.
1: Because you had the gold mine!
2: I've never seen a single plank come out of it.
0: ...What is plank?
1: I don't think we've ever had a tree, mate.
wait 1500

@elemental 2 at=335,333,336,334
beast a 2762 -3 0 front
go 0 0 -2.5
go 1 0 2.5
0: It's an exile. Somebody called it out of its home, and chained it up in those stones, and died.
a: BOUND. BOUND. BOUND.
1: What does it want?
0: It wants to go home. That's all any of these things want. People think they're angry.
1: How do we send it back?
0: There's three keys in three circles, and a princess under the ground. It's a lot of walking.
1: Could we not just open a window?
0: {1}, it's lightning.
1 wave: Shoo! Off you go! Home time!
a: ...
fx a lightning
kill a
wait 2500
0: ...How did you do THAT?
1: I've got a cat.
wait 1500

@boulderfist 2
as 0 2562
go 0 0 -2 right
go 1 0 2 left
1: So you've got one rock, and I give you another rock. How many rocks have you got?
0: Me got ROCK.
1: How many?
0: Me got BIG rock, and new rock.
1: And what's that together?
0: ...Him friends?
1: I suppose they are. Let's say they are. And then an adventurer comes and takes one away.
0 roar: WHY HIM TAKE ROCK?
1: It's just an example...
0! : WHO TAKE ROCK? WHERE HIM GO?
1: And that's how we got the ogres to guard the farm. You only have to get as far as subtraction.
wait 1500

@trolls 2 at=317,324,314,320
go 0 0 -1
go 1 -1 1.5
0: Them trolls in Witherbark village have got a shadow hunter, and he's put a voodoo on me.
1: How can you tell?
0: I came out to fight them, and I've been friendly all morning. I HELPED one of them. I carried her water.
1: That doesn't sound like voodoo.
0: She said "thank you, mon". And I said "no trouble at all".
1: {0}...
0: I've still got the sword! I've not used it! I went to shout "for the king", and it came out as "how's your mother"!
1: And how is she?
0: Much better! It was only her chest! You see? It's AWFUL!
wait 1500

@stormbuzzard 1
beast a 2578 -1 3 left
beast b 2578 -1 -3 right
beast c 2579 -2 0 front 1.2
pose 0 sit
0: Hello again. Is it today?
a: Kraa.
0: I've got a leg that won't carry me, and it's two miles to Refuge Pointe and two to Hammerfall. So I'm in the exact middle.
0: I've told these three, I'll not die while there's anyone to talk to. They've been very patient.
0 you: And here you are. They'll be furious. Would you give me your hand? Nod, and pull.
ask 18
yes
pose 0 stand
c: KRAAA!
0 laugh: I told you they'd be furious! Look at their FACES! Sorry, ladies! Here, friend, they can have my lunch. No they can't. YOU can.
give 117 Tough Jerky
gone a
gone b
go c -8 12
no
0: That's all right, you're busy. Where was I, girls? So I was born in a barn...
then
wait 2500

@gate 2 at=324,313,321,320
go 0 -0.5 0 front
draw 0
0: None shall enter Stromgarde Keep without the password.
1: I don't know the password.
0: Neither do I. They changed it, and then the Syndicate killed the man who changed it.
1: So nobody can come in.
0: Nobody. I've been shut out since harvest.
1: Who's in there, then?
0: The Syndicate. And an ogre. The two of them both GUESSED it.
1: Have you tried "password"?
wait 2000
0: ...
run 0 -4 30
0! : I'M HOME! MARGARET! I'M HOME!
wait 4500

@sheepdog 2
beast a 1933 0 4 left
beast b 1933 1 5 left
beast c 1933 -1 5 left
go 0 0 -4 right
go 1 -3 0 right
0: Right, {1}. You're the dog.
1: I'm the what?
0: I've whistled for a dog for two days. I have three sheep and no dog. You go round behind them and you be low.
go 1 -2 9
wait 2500
1: They're not moving.
0: You have to BARK.
1: Woof.
0: Like you mean it! Like you've got a family to feed!
1! roar: WOOF! WOOF WOOF WOOF!
run a 0 -24
run b 1 -23
run c -1 -23
0! cheer: GOOD BOY! That's a GOOD BOY!
1: ...Nobody has ever said that to me before.
wait 3500

@crusadeband 4
go 0 0 -3 right
go 1 -1 -1 front
go 2 -1 1 front
go 3 0 3 left
0: Here's how we beat them at the farm. One on the flag, one at the road, and two at the stables.
1: There's fifteen of them.
0: They'll be at the blacksmith. They're ALWAYS at the blacksmith. Nobody knows why.
2: Who's on the flag?
0: You are.
2: What do I do if they come?
0: You shout "inc farm". And then you shout how many.
2: And then you come?
0: And then we all say "where", and you've been dead for a minute and a half.
3: I'd like to be at the blacksmith, please.
1: Me too.
0: ...You see? It GETS you.
wait 1500

@wallwalker 1
go 0 0 -14 right
0: Seven hundred and nine. Seven hundred and ten.
go 0 0 8 right
0: I'm pacing it out. The whole of Thoradin's Wall. Somebody told me that it kept the trolls out.
0: I said, where does it END? Because a wall only works if they can't walk round it.
0: And do you know where it ends? It ends at the sea. They walked to the SEA. With STONES.
0: Nobody was after them any more by then. They just wanted to know that it was finished.
0 you: I never finished anything in my life. Seven hundred and eleven.
go 0 -3 32
0: Seven hundred and twelve!
wait 5500
)ZONE" },

{ 267, "hillsbrad", R"ZONE(
@southshore 3
as 1 2405
as 2 2386
go 0 -2 0 front
go 1 0 -3 right
go 2 0 3 left
0: Good morning, and welcome to the Southshore and Tarren Mill war. It's the four hundredth day.
1! roar: FOR THE HORDE!
2! roar: FOR THE ALLIANCE!
0: They run up to the field. Then they run back to their own guards. Then somebody gets a friend.
1: I'll get my friend! He's sixty!
2: MY friend's sixty, and he's on his way!
0: And nobody has won it. Nobody has ever won it. I asked one what they would do if they did.
1: ...We'd have to go home.
2: I don't know what I'd DO all evening.
0: So they're very careful. Same time tomorrow?
do 1 salute
do 2 salute
wait 1500

@farmer 2
as 0 2266
0: They want every farmer in Hillsbrad dead. It's up on a notice in Tarren Mill. There's a NUMBER on it.
1: What did you do?
0: I grow barley!
1: It must be very good barley.
0: They come once an hour. They say, "where's Farmer Ray? Where's Farmer Getz?" I say he's in the field. He's ALWAYS in the field. He's a farmer!
1: Have you thought about not being a farmer?
0: ...I could be a councilman.
1: They've got a notice for that as well.
0: Blacksmith?
1: That one too. What about "stranger passing through"?
0: What does he grow?
1: Nothing, {0}.
0 cry: NOTHING?
wait 1500

@yeti 1
beast a 2248 -3 22 left
0: There's a cave full of yetis above Tarren Mill. I go up there when it's cold. They're very warm, and they don't talk.
go a -1 3
wait 3000
0: That's Gerald. He's come to see where I'd got to.
a: Grrmph.
0: I said an hour, Gerald. I know it's been two.
a: GRRMPH.
0: He worries. He's had eleven brothers go out of that cave and come back as boots.
0 you: I've told him you're all right. He'd like a hug. Everybody wants to hug him, and nobody's ever asked. Hug him, would you?
ask 18 hug
yes
a cheer: HRRRRM!
0 laugh: He likes you! He's giving you the fish! He doesn't give ANYBODY the fish!
give 4594 Rockscale Cod
no
0: No? It's the smell, isn't it. He knows. He bathes, you know. He just can't find his own back.
then
go a -4 24
go 0 -4 21
wait 4500

@durnholde 2 at=275,272,286
pose 0 kneel
prop rock 1 1.5
0: There was an orc brought up in that castle. They called him a slave, because it's what the word means. Thrall.
1: I know who Thrall is.
0: There was a girl who used to smuggle him letters inside of his books. Taretha. She was human.
1: What happened to her?
0: She told him to go. And when he came back with an army, they threw her head off the wall at him.
pose 0 stand
0: And he still let the prisoners walk. The whole of Durnholde came down that day, and he let them WALK.
1: I've never heard our side tell it like that.
0: It isn't sides. It's just what happened. I come and move the nettles off her, when I'm passing.
wait 2000

@torches 2
go 0 0 -1.5
go 1 0 1.5
fx 1 flash
1: I've just come from the future. Don't look at me like that.
0: You went behind that bush a minute ago, {1}.
1: There was a dragon. He gave me a hat. He said I had to burn down five sheds at Durnholde so that Thrall would get out.
0: Thrall's been out for years.
1: ONLY BECAUSE I BURNT THE SHEDS, {0}.
0: How long were you gone?
1: Two hours. We waited one of them for a healer.
0: And what happens in the future?
1: ...Buy barrels.
0: Barrels?
1: They're going to be very worried about barrels.
wait 1500

@bearhug 2
beast a 2354 -1 0 front
go 0 1.5 -1 away
go 1 2 3 left
0: I've got to bring Tarren Mill the tongue out of a gray bear. Have you ever asked a bear to put out his tongue?
1: I've never had to.
0: Watch. You do it first, and they copy. Bleh.
a: Grr?
0: Bleeeh.
a: Blrrr.
1 laugh: He's DOING it!
0: Now I just take hold of... no. No, he's smiling at me. That's not fair.
1: What's it for, this tongue?
0: Soup.
1: We could buy soup.
0: We could, couldn't we? Good bear. In you go. Put it away.
go a -5 22
wait 2500

@syndicate 4
as 1 2260
as 2 2244
as 3 2261
go 0 1 0 away
go 1 -1 -3
go 2 -2 0
go 3 -1 3
draw 1
draw 3
1: This is a Syndicate road. Everything you've got, friend. In the bag.
0: I've been robbed already.
2: By who?
0: By the Syndicate, about a mile back.
3: Which one? Was he tall?
0: He had an orange mask.
1: We've all got orange masks.
0: He gave me a slip of paper, so that it wouldn't happen twice.
2: Let me see that. ...It's stamped. He STAMPED it.
3: Since when have we got a STAMP?
1: I've been doing this nine years, and nobody told me that there was a stamp.
0: Can I go?
1: Yes, yes. Go on. Sorry about that. Mind the bears.
wait 1500

@apples 1 at=286,271,290
prop barrel 0.8 1.2
beast a 620 1 -1.6 right
0: The Forsaken poisoned my well, and the Alliance drank my cellar. I have one barrel of apples that neither of them has found.
a: Cluck.
0: SHE knows. She's not said a word.
0 you: I'd sooner it went to a person than an army. Nod, and take one. Eat it slowly. That's the whole of the harvest.
ask 16
yes
give 4536 Shiny Red Apple
0: There. Now there's three of us in it.
a: Cluck.
0: Good girl.
no
0: No? You're the first one that's ever been through here and not wanted something. Sit down, you've made me feel peculiar.
then
wait 1500

@undeadlove 2
as 0 2405
0: I used to live in this house. My wife's name was on the gate.
1: There's people living there now.
0: I know. I went and looked through the window. There was a little girl, and she waved to me.
1: Did you wave back?
0: I did. My hand came off.
1: ...Oh no.
0 laugh: She laughed so much that she fell off the chair. So I took off the other one.
1: Did her mother see?
0: Her mother's got my eyes. I think that's my granddaughter's girl. I think that's my house, and it's still got my people in it.
1: Are you going to tell them?
0: No, no. But I'm on tonight at the window. I'm going to do the head.
wait 2000

@dalaranspy 2
as 1 107
0: I hear there's a dreadlord in Hillsbrad. Dressed up as one of us. He could be anybody.
1: You'd never know.
0: He'd give himself away. They can't help it, they get grand.
1: I am but a humble farmer of turnips.
0: See, that's normal. That's how people talk.
1: I toil in the soil of this doomed and FESTERING world.
0: It has been a wet year.
1: Soon the crops will rise. ALL will rise.
0: Well, you have to thin them out first.
1! roar: AND THE THINNING SHALL BE GLORIOUS!
0: ...You want to enter those turnips at the fair, {1}. You've got the passion for it.
wait 1500
)ZONE" },

    };
    return texts;
}
}
