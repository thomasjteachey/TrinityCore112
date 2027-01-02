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

// Ten scenes for each zone: Tanaris, Un'Goro Crater, Silithus, Azshara, Felwood,
// Winterspring, Moonglade.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsKalimdor3()
{
    static std::vector<ZoneText> const texts =
    {

{ 440, "tanaris", R"ZONE(
@noggenfogger 3
go 0 0 0
go 1 -1 -3 right
go 2 -1 3 left
0: Noggenfogger Elixir! Fresh from Gadgetzan! One sip, and who knows what'll happen?
1: I'll have a go.
do 1 eat
wait 900
size 1 0.5
1: I've gone small!
2: My turn.
do 2 eat
wait 900
fx 2 change
as 2 11560
2: I've gone all bones.
0: And now me.
do 0 eat
wait 1200
0: ...Nothing. I've been diddled.
1: {0}? Your feet aren't touching the floor.
fling 0 -3 10 12
0! : OH, I SEEEEEE!
wait 2200
2: He's going toward Un'Goro.
1: He'll love it there. He's just the right size for lunch.
wait 2000

@tooga 1
beast a 5955 -0.5 2.5 left
go 0 0 -1 right
0: No. No, don't tell me. You've lost your wife, haven't you?
a: Torta? Torta there?
0: No, Tooga. I'm not Torta. I'm {0}. I'm {0} every year. She's over at Steamwheedle. She's by the water. She's ALWAYS by the water.
a: Tooga lost.
0: You're not lost. You're just slow. She's been saying to everybody, "he'll be along". For eleven years.
a: Torta mad?
0: She's not mad. She's kept your dinner.
0 you: He does this every spring. He gets half way, and he falls asleep, and he forgets. Point him at the sea, would you? He listens better to strangers.
ask 20 point
yes
a: Ohhhh. THAT way.
go a 2 -24
0 laugh: Look at him go! Look at him GO! He'll be there by the winter! She always gives me this, for sending him.
coins 90
no
a: Tooga have nap.
0: No! No nap! ...He's having a nap.
then
wait 3500

@watercart 2
as 0 5617
go 0 0 -2 right
go 1 0 2.5 left
prop barrel -0.5 -1
0: Halt! This is a Wastewander robbery! Give us your water!
1: That's MY water. It's got my name on the barrel. You took it on Monday.
0: Then... give us it again!
1: YOU'VE got it!
0: Have we? Oh, good. Then it's worked.
1: I came to buy it back.
0: We're not a SHOP.
1: I've got a silver.
wait 1200
0: ...How much would you want?
1: One barrel.
0: That's a whole barrel for a silver. And then on Friday, we come round and we steal it again.
1: That's twice this month.
0: We could do you a weekly rate.
wait 1800

@pirates 3 at=1336,977,988,987,1940
as 0 7855
as 1 7857
as 2 7858
go 0 0 0
go 1 -1 -2.5
go 2 -1 2.5
0: Arr! Gather round, ye dogs! I've got the map! It's forty paces from the crooked palm!
1: There's no palms here, Captain. We burned 'em.
0: Then it's twenty from the big rock!
2: That was a turtle.
0: And then it's ten from Old Pete!
1: He got up.
wait 1500
0: Who drew this MAP?
2: You did, Captain. You said, "I'll know it when I see it."
0: And what did we bury there?
1: ...The other map.
0! roar: ARRRRRRR!
1: He only says that when he's sad.
wait 2000

@worm 2
go 0 0 0
go 1 0.5 3 left
0: Walk without rhythm. That's what they say, out here. If you walk in time, the big ones hear you.
1: How do you walk without rhythm?
0: Like this. Step. Step step. ...Step.
go 0 1 -2
wait 1200
1: You look as if you need the toilet.
0: You try it!
keep 1 dance
wait 2500
0! : THAT'S RHYTHM! THAT'S NOTHING BUT RHYTHM!
1: I can't help it! It's in my KNEES!
keep 1 none
fx 1 boom
fling 1 -2 14 9
wait 2200
pose 1 dead
0: ...Was it a big one?
1: It was a mole.
0: A MOLE?
1: He said "some of us work nights".
wait 2000

@zulfarrak 2 at=978,979,992,984
go 0 0 -1.5 right
go 1 0 1.5 left
0: You go up the big steps in Zul'Farrak, and there's some people in cages. You let them out, and then you run.
1: Why do you run?
0: Because there's two hundred trolls at the bottom who are quite cross about the cages.
1: Are they nice, the people in the cages?
0: They're lovely. There's a goblin who blows up a door. And when it's all over, they turn round and they try to kill you.
1: WHY?
0: I've asked. He said, "it's nothing personal". I said, "I've just been up two hundred stairs for you, Bly".
1: What did he say to that?
0: He said, "then you'll be tired".
wait 2000

@cactus 1
beast a 5485 0 2.5 left
prop rock 0 -2
go 0 0 0
0: I've been lost in this desert for three days. I've made a friend, though. He's a cactus. He's called Spike.
0: We've talked about everything. He agrees with me about the goblins.
a: ...Creak.
0: See? He's so wise. I offered him my water, and he wouldn't take it.
0: I told him, last night, that I didn't think that I'd make it. And this morning he'd MOVED. He was in between me and the sun.
wait 1500
0 you: I know what you're thinking. "It's the heat." But look at the sand. Those are FOOTPRINTS. Hug him, if you don't believe me. Go on.
ask 20 hug
yes
a: Creeeeeak.
0! laugh: HE HUGGED BACK! You FELT that! You've got the prickles to prove it!
a: Little one. Gadgetzan is that way. I have been pointing for two days.
0: ...Is THAT what that arm was?
coins 95
go 0 -5 22
no
0: No. You're right, he IS prickly. But he's soft inside. They all are. That's where the water is.
then
wait 3500

@caverns 3 at=2300,1938,990,982
go 0 0 0
go 1 -1.5 -3
fx 2 flash
go 2 -1.5 3
2: Don't go into the Caverns of Time!
0: Why not?
2: I'm YOU. I'm from next Tuesday.
1: You don't look like him.
2: It's been a very long week.
0: Prove it! What am I thinking of?
2: Soup.
wait 1200
0: ...It IS me.
1: What happens on Tuesday?
2: You say "how bad can it be?" You mustn't say it.
0: And if I DON'T go in, then how did you come out to tell me?
wait 1800
2: Oh, no.
fx 2 flash
hide 2
1: Where's he gone?
0: I don't know. I suppose that it worked. How bad can it be?
wait 2500

@roc 2
beast a 5428 -6 -20 right
go 0 0 0
go 1 0 3 left
0: Do you see that bird? It's a roc. It's got a nest the size of a house. They say that there's a goblin up there with a shop in it.
1: In the NEST?
0: He sells them things. Mirrors, mostly. They like a mirror.
run a -1 0
wait 1500
a! : SKREEEE!
fling 0 -8 -18 15
run a -8 -20
wait 1000
0! : I'M GOING UP THERE! I'LL ASK HIM! DO YOU WANT ANYTHING?
1! : WHAT'S HE GOT?
wait 1500
0! : MIRRORS!
1! : NO, THANK YOU!
wait 2500

@sandcastle 2 at=977,987,988,1940,1336
prop sign 0.8 0
go 0 0 -1.5 front
go 1 0 1.5 front
pose 0 kneel
0: Don't step there! That's the gatehouse.
1: We've been on holiday for two weeks. We're building Stormwind.
0: That bit's the cathedral. That bit's the Stockade. I've done every cell.
1: And there was a crab, and we've made him the king.
0: He's a very good king. He's lowered the taxes, and he bit the chancellor.
0 you: There's just one thing that it hasn't got. Every city has got a hero, standing on a plinth. Would you flex, by the gate? We'll put you in. You'll be there until the tide.
ask 20 flex
yes
1 clap: That's IT! That's just like the ones in the Valley!
0: I'll use a shell for the chin. There. You're a statue. They don't do that for just anybody.
give 4599 Cured Ham Steak
no
1: They're shy. Put the crab on the plinth.
0: He's the king, {1}. He can't be EVERYTHING.
then
wait 2200
)ZONE" },

{ 490, "ungoro", R"ZONE(
@devilsaur 2
beast a 6498 -14 -24 right
go 0 0 -1.5 right
go 1 0 1.5 left
0: It's the biggest thing in Un'Goro. It's forty feet tall. It's got a mouth like a barn.
1: And you'd hear it coming.
0: That's the thing. You DON'T. Nobody knows how it does it. It walks on tiptoe.
go a -7 20
1: Something forty feet tall, on TIPTOE?
wait 2500
fx 0 boom
0: What was that?
1: That was your stomach.
fx 0 boom
0: I had lunch.
1: So did... {0}. Don't look behind us.
0: It's behind us.
1: It's picking up its little feet.
run * 3 -28
wait 4500

@crystals 2
prop crystal 0 -1
prop crystal 0.5 1
go 0 0 -2 right
go 1 0.5 2.5 left
0: Red, blue, green, yellow. You put three reds and three blues on a pylon, and it gives you a thing.
1: What thing?
0: I don't know. Nobody reads it. You put it in the bank.
1: How many have you got?
0: Six hundred. I've had to buy a second bag.
1: And what do you need them for?
0: You don't NEED them. You see one, and it's glowing, and your hand just goes.
wait 1200
1: There's one behind that raptor.
0: I know. I've seen it. I'm trying to be strong.
wait 1200
0: ...It's a YELLOW.
run 0 -4 24
1: They always say that they can stop.
wait 3500

@adventurers 3 at=541,538,540
as 0 9999
as 1 9997
go 0 0 -2 right
go 1 0 2 left
go 2 2 0 away
0: I'm Ringo! I fainted in the volcano!
1: And I'm Spraggle! I've come to find him!
2: You've found him. He's next to you.
1: RINGO!
0: SPRAGGLE!
1: I've brought you a canteen!
0: I've drunk it! That's why I'm here!
2: So that's the whole story?
1: No! Now we've got to go back to the volcano!
2: Why?
0: I left my hat.
wait 1000
1: And then he'll faint.
0: I DO faint. It's the heat.
2: You could leave the hat.
wait 1500
0: ...He doesn't understand about the hat.
wait 1800

@gorilla 1 at=542,1942,543,1943
beast a 6514 -0.5 2.5 left
go 0 0 -1 right
0: I came here to study the gorillas. You have to earn their trust. On the first day I sat. On the second day he sat.
0: On the third day he put a hat on, and he started writing things down.
a: Hoo. Hm. Hoo.
0: He's got a notebook. I don't know where he got it. I had a look when he was asleep. It's got a drawing of ME in it. It's very good.
0: It says, "day nine. It is still talking."
wait 1200
0 you: I think that I might be the one being studied. Would you dance for him? I want to see if he writes it down.
ask 20 dance
yes
do a loot
a: Hoo HOO. Hm!
0: He's put a star by it! I've never had a STAR!
a cheer: HOO HOO HOO!
give 4537 Tel'Abim Banana
0: That's his own banana. Nobody gets the banana. You've made the front COVER.
no
do a loot
a: Hm.
0: He's put, "shy". He's very fair.
then
wait 2200

@tar 2 at=538,1942
beast a 6527 -3 3 left
go 0 0 -1 left
go 1 0.5 2.5 left
0: It's only tar. It's perfectly safe, as long as you don't stop moving.
1: You've stopped moving.
0: I stopped to tell you.
go a -1.5 2
1: I think there's somebody in there with you.
0: It's only a bubble.
a: Blorp.
1: It's got a face.
0: Hello? ...He's holding my ankle. He's got a very nice firm grip.
a: Blorp blorp.
1: What does he want?
0: I think that he's trying to climb OUT. Give him a hand!
1: How long do you think he's been down there?
a: Blorp... king... still Lane?
wait 2000
0: ...I'll put the kettle on, mate. You'd better sit down.
wait 2200

@pterrordax 2
beast a 9166 -4 -18 right
go 0 0 -1
go 1 0.5 1.5 left
0: If you hold on to its feet, it'll carry you right out of the crater. Over the top. It beats the walk.
1: Who told you that?
0: A man in Marshal's Refuge. He'd got it all worked out.
1: And did he do it?
0: He was in a lot of bandages.
run a -1 -1
wait 1500
0! : HUP!
fling 0 -6 16 13
run a -7 18
wait 1200
0! : IT WORKS! IT REALLY... IT'S GOT CHILDREN! {1}, IT'S GOT CHILDREN! THEY'RE ALL LOOKING AT ME!
wait 1500
1! : ARE THEY NICE?
wait 1200
0! : THEY'RE HUNGRY!
wait 2500

@bloodpetal 2
beast a 6509 0 0 front
go 0 0.5 -2.5 right
go 1 0.5 2.5 left
0: Isn't she pretty? I'm going to take her home and put her on the windowsill.
a: Hissss.
1: She's hissing at you.
0: She wants water.
1: She wants a leg.
0: Plants like it when you talk to them. Who's a beautiful girl? Who's got lovely petals?
a: Hisss... me?
1: ...She went a bit pink.
0: Yes, you! And those THORNS! I bet all the other bloodpetals are jealous!
a: Oh, STOP it.
size a 1.2
1: I've been coming here for years with a SWORD.
0: Well, did it ever cross your mind to be NICE?
a: He hit my sister with a shovel.
1: ...I'll wait over there.
go 1 2 20
wait 3500

@linken 1 at=541,537,539,540
as 0 8737
go 0 0 0
prop crate 0.5 1.2
0: I'm Linken. I've lost my memory. I've got a little green hat, and a boomerang, and I keep wanting to smash pots.
do 0 punch
fx 0 smoke
wait 800
0: HYAH! ...You see? There's never anything IN them. I thought there'd be money.
0: I've got a feeling that there's a princess. Or I might be thinking of somebody else. Everybody thinks that I'M the princess.
wait 1200
0 you: It's dangerous to go alone. I had something to give somebody, I know that I did. Was it you? Nod, if it was you.
ask 20
yes
0! cheer: I KNEW it! Hold it up over your head! You've got to hold it up over your head with both hands!
coins 110
0: Da da da DAAAAA! ...I don't know why I did that. It felt important.
no
0: No? Well, if you meet them, tell them that I've still got it. It's in one of these pots.
then
wait 2000

@shaper 2 at=4382,543,537,1943
go 0 0 -1.5 away
go 1 0 1.5 away
0: The titans built this whole crater to try things out. That's why there's dinosaurs. It was the workshop.
1: So everything in here was a first go?
0: The dinosaurs, and the big plants, and the apes.
1: And then they went and made us.
0: Yes.
wait 1800
1: Where do you think they put the ones that didn't work?
0: What do you mean?
1: There's always a shelf. My dad made chairs. He'd a whole shed full of wrong ones. He wouldn't burn them. He said that they'd tried.
wait 1500
0: ...Gnolls.
1: I was going to say, "goblins".
0: Somebody up there has got a shed, {1}. I find that quite a comfort.
wait 2200

@egghunt 2
beast a 6582 -6 22 left 1.2
prop haybale 0 0
go 0 0.5 -1.5 right
go 1 0.5 2 left
0: Eight silver an egg. That's what the goblin's paying. And here's a nest of eleven.
1: Where's the mother?
0: She's over on the other side. I saw her an hour ago. They've got a brain like a walnut.
go a -3 5
1: {0}? If you had a brain like a walnut, and you'd got eleven eggs, what would you think about?
0: The eggs.
1: ALL of the walnut, just about the eggs.
wait 1500
a: Hsssssss.
0: ...I'm going to put these back.
1: There's only ten there.
a! : HSSSSSS!
0! : IT'S IN MY TROUSERS! IT'S IN MY TROUSERS! I'M SORRY!
run 0 3 -28
run a 2 -25
wait 4500
)ZONE" },

{ 1377, "silithus", R"ZONE(
@bugs 2
beast a 11738 -2 -4 right 0.7
beast b 11738 -2 4 left 0.7
go 0 0 -1.5 right
go 1 0 1.5 left
0: I've counted. There's you, and me, and about nine billion bugs.
1: Have you thought about leaving?
0: I've got a bed at Cenarion Hold. The sheets move.
1: What do you eat here?
0: What do you THINK?
a: Chk chk.
1: No offense.
b: Chk.
0: You get used to it. They're a bit like nuts, if you shut your eyes, and somebody's hitting you with a nut.
1: And what do THEY eat?
wait 1500
0: ...I don't like to think about why they gave me such a big bed.
wait 2000

@gong 2 at=2740,2743,3097,3257,2742
go 0 0 -1.5 away
go 1 0 1.5 away
0: They say that somebody rang it. The gong, at the gates of Ahn'Qiraj. And everything that was shut up in there came out.
1: Who was it?
0: He spent a year getting the scepter. He had forty friends helping him, and none of them slept.
1: And what did he get for it?
0: He got a beetle.
1: A BEETLE?
0: He rides about on it. It's black. He stands it on the bridge in Orgrimmar, and he doesn't say anything.
wait 1200
1: So the whole world went to war.
0: Yes.
1: So that one man could sit on a beetle.
0: It's a very NICE beetle, {1}.
wait 2200

@sandbag 2 at=3425,2744,2743,2742
go 0 0 -2 right
go 1 0 2.5 left
prop sign 0.5 0
0: Name?
1: {1}.
0: And what do you want to do for the Cenarion Circle? It's combat, logistics, or tactical.
1: What's logistics?
0: You go and get a thing, and you give it to a man.
1: And what's combat?
0: You go and kill a thing, and you give it to a man.
1: What's tactical?
0: You go and find a man.
wait 1200
1: And then?
0: Then you've got a badge. When you've got enough badges, they give you a cloak.
1: And what's the cloak for?
0: It keeps the sand off, while you're looking for the man.
1: ...Put me down for the sandwiches.
0: That IS logistics.
wait 1800

@cultsuit 3 at=2739,3098,3099,3100,3426
as 0 11880
as 1 11882
go 0 0 -2 right
go 1 0 2 left
go 2 1.5 0 away
0: All hail the Twilight's Hammer! Let him who wears the robe approach!
2: Hello. I've got the robe. I've got the hood, and the shoulders.
1: Where did you get them?
2: Off a cultist.
0: And where's he?
2: He's not using them.
wait 1200
1: He could be an adventurer. They dress up, and they come in, and they summon things.
2: I'm not an adventurer. I'm called... Darkness. Darkness Robinson.
0: And what does the Hammer want, brother Darkness?
2: To... hit things?
1: ...It DOES want to hit things.
0: He's better than the last one. He said, "peace".
1: You're on the early shift, Robinson.
wait 2000

@silithid 1
beast a 11738 0 2.5 left 0.5
pose 0 sit
0: This is Number Four Thousand and Eleven. She fell in my tent.
a: Chk.
0: They've all got one mind, you know, the silithid. They're like the fingers on a hand. And she's been cut off. She's just the one finger, now.
0: She stood there for three days, waiting to be told what to do. Nobody had ever asked her what she WANTED.
0: So I asked her. It took her a week. Do you know what she said?
a: Chk chk.
0: She wants to see somebody dance. She's felt it in the ground, when the soldiers do it up at the Hold. She never knew what it was FOR.
0 you: I've two bad hips, and a wooden foot. Would you dance for her?
ask 20 dance
yes
wait 2000
keep a dance
a! cheer: CHK CHK CHK CHK!
0 laugh: She's doing it! Nobody told her to! That's HERS! That's all her own!
coins 120
wait 2500
no
a: Chk.
0: She says that it's all right. She says she WANTED to ask. That's two things, now, that she's wanted.
then
wait 2000

@sandstorm 2
sky dusk 25
go 0 0 -3 right
go 1 0 3 left
0! : IT'S GETTING UP A BIT!
1! : WHAT?
0! : I SAID, THE WIND'S GETTING UP!
1! : IT'S HALF PAST TWO!
0! : WE OUGHT TO FIND SOME SHELTER!
1! : SHE'S VERY WELL, THANK YOU! SHE'S GOT A NEW CAT!
0! : I CAN'T FEEL MY FACE!
1! : I'VE ALWAYS FELT THE SAME ABOUT YOU, {0}!
wait 1500
0! : ...WHAT?
1! : I SAID, I'VE ALWAYS... NOTHING! I SAID THE WIND'S GETTING UP!
wait 1800
0: It's stopped.
1: Yes.
0: What did you say, about a cat?
wait 2500

@tent 3 at=3425,3427,2738
as 1 15616
as 2 15441
go 0 -1 0 front
go 1 0 -2.5 right
go 2 0 2.5 left
0: The Horde and the Alliance, side by side, against the insects! A mighty army! One banner!
1: His side gets a better tent.
2: HIS side gets hot food.
0: Together we'll stand!
1: I can't stand next to him. He hums.
2: I hum because HE grinds his teeth!
0: United by... by what, lads?
1: I hate bugs.
2: I HATE bugs.
wait 1200
1: There was one in my helmet.
2: There was one in my MOUTH.
1: ...You can have my soup.
2: You can have half of the tent.
0 cry: I'm going to write this in the BOOK.
wait 2000

@geo 2
beast a 11746 -1.5 2.5 left 0.7
go 0 0 -2 right
go 1 1 -4 right
0: It's an elemental made out of sand. We've got to get rid of it. Fetch the broom.
1: You're going to SWEEP it?
0: It's sand!
do 0 chop
wait 700
do 0 chop
a: GRRR... hee.
1: It laughed.
0: No, it didn't.
do 0 chop
a laugh: HEE HEE. HEE. STOP. STOP IT.
1: You're TICKLING it!
0: Well, which way does it go if I do it on this side?
do 0 chop
a! laugh: HEE HEE HEE HEE HEE!
go a -5 24
0! : AND STAY OUT! And wipe your feet!
1: It hasn't got feet.
0: It hasn't got any MANNERS, either.
wait 3000

@southwind 1 at=2738,3426,2744
ghost 0
as 0 12178
prop flower 0.8 1
0: This was Southwind. There was a well, just here, and a bench round a tree. We'd made it all green. Right out here, in the sand.
0: The General's son came down the road with a few riders. He was a lovely boy. We gave him water.
0: They tore him in two, in front of his father. And then they came on to us.
wait 1500
0: I had a flower that only opens at night. I'd carried it from Hyjal, and I'd nursed it for three hundred years. I was waiting for it to open.
0 you: That's it there. I can't turn round. It's the way that I fell. Would you point, if it's opened? Just so I know which way to be looking.
ask 20 point
yes
look 0 away
wait 2200
0: ...Oh. It's blue.
0: I always thought that it would be white. It's BLUE.
fx 0 arrive
hide 0
coins 130
wait 1000
no
0: Not yet. That's all right. They take their time. I've got plenty.
then
wait 2500

@hivetour 4 at=2743,2742,2744,3097
go 0 0 0 away
go 1 -2 -2
go 2 -2 0
go 3 -2 2
0: Stay together, and mind your heads. This is Hive'Zora, or it might be Hive'Regal. They all look the same when you're in them.
1: What's that smell?
0: That's the nursery.
2: What's that clicking?
0: That's the other nursery.
3: What's that big one doing?
0: He's the doorman.
1: He's shutting the door.
wait 1500
0: Yes. He does that, when the tour's full.
2: Full of what?
beast a 11728 -5 0 front
0 you: There's always somebody who asks.
a! : CHKKKKKK!
0! : THE GIFT SHOP'S THIS WAY!
run * 3 28
wait 600
run a 2 24
wait 4500
)ZONE" },

{ 16, "azshara", R"ZONE(
@nobody 2
go 0 0 -2 right
go 1 0 3 left
0: ...Hello?
1: ...Hello?
0: Are you a person?
1: I think so. Are you?
0: I haven't seen anybody in Azshara for two YEARS.
1: I thought that it was only me!
0: What are you here for?
1: I got on the wrong gryphon. What are you here for?
0: There's a dragon. Everybody said that there was a dragon. I came to see him, and he was out.
1: It's beautiful, though, isn't it? The leaves.
0: It's the most beautiful place in the world. And nobody's got any REASON to come.
wait 1500
1: We could be the reason.
0: ...I've got a sandwich.
1: I'VE got a sandwich!
go * -3 22
wait 4000

@azuregos 2
go 0 0 -1.5 right
go 1 0 1.5 left
0: He's blue, he's enormous, and he's very polite. He's called Azuregos.
1: And what does he do?
0: He looks after magical things. If you come up with a magic sword, he says, "I'll be having that".
1: And if you fight him?
0: He takes you all, and he puts you down on top of himself. And then he breathes on you.
1: That's clever.
0: And if he kills you, then you've got the mark. If you come back while you've got the mark, you're frozen solid.
1: So you've just got the one try.
0: My friend Ned has been frozen solid since Thursday. We take it in turns to go and dust him.
1: Is he all right?
0: He's got a bird on him.
wait 2000

@nagaqueen 1 at=1221,1231,1228,1226,1223,2497
ghost 0
as 0 6116
sky strange 20
0: Her Majesty will be down in a moment. It takes a thousand brushes to do her hair. I held brush six hundred and four.
0: She was so beautiful that you couldn't look at all of her. You looked at a hand. And then you went home, and you lay awake thinking about the hand.
0: When the sea came in, she only laughed. She said, "I'll be back for you". She SAID it. I've still got the brush.
0 you: You haven't bowed. They take your head off, if you don't bow. I'm not being unkind. Quickly, before she looks. BOW!
ask 18 bow
yes
wait 1500
0: Good. Good, she didn't see. She's looking at the water.
0: Take this, and go out by the kitchens. Go a long way. I don't think that she's very well. I don't think she's been well for some time.
coins 130
no
0: No? You're very brave. They were all brave. It's just there's nobody left who knows your name.
then
fx 0 smoke
hide 0
wait 2200

@cliffgiant 2
beast a 6147 -6 0 front 0.6
go 0 0 -2 right
go 1 0 2 left
0: We're tying this rope to that big rock, and we'll go down the cliff to the beach.
1: Is it safe?
0: It's the biggest rock here. It's not going anywhere.
a: HM?
1: Did it say "hm"?
0: It's the wind. Tie it round that sticking-out bit.
a: THAT IS MY NOSE.
wait 1200
0: ...Excuse me, sir. Could we borrow your nose?
a: HOW LONG FOR?
1: Just till we're down.
a: AND WHAT IF I SNEEZE?
0: Is that likely?
a: THERE IS A ROPE IN IT.
run * 2 26
wait 800
a! : AH... AHHH... CHOOOOM!
fx a boom
wait 3000

@chicken 1 at=1222,1231,1228,1230,2497
beast b 620 -0.5 2.5 left
0: I've come all the way down the cliff to rescue a chicken. That's the job. "Find the chicken. Bring home the chicken."
b: Cluck.
0: And there's naga on that side, and there's naga on THAT side, and I've found her. She's made a nest in a dead naga's hat.
0: And I say, "come on, then". And she won't. Every time that I pick her up, she runs back to the hat.
b: Cluck cluck.
0 you: I've tried bread. I've tried being stern. I think that she needs to hear it from one of her own. Would you do a chicken? As if it was YOU that wanted to go home.
ask 20 chicken
yes
b! : BUK BUK BUK BUKAAAAW!
go b 2 -20
0! : SHE'S GOING! SHE'S GOING UP THE CLIFF! WHAT DID YOU SAY TO HER?
coins 120
run 0 1 -17
0! : YOU'RE A GENIUS! WAIT, GIRL!
no
b: Cluck.
0: No. She says she's seen it done better. We'll be here tomorrow.
then
wait 3500

@nagachoir 3 at=1231,1228,1221,2497,1222
as 0 6195
as 1 6190
go 0 0 -2 right
go 1 0 2 left
go 2 2 0 away
0: We were elvesss once. We had legsss. We had SSSHOES.
1: I had forty pairsss.
2: What happened to them?
0: They floated away. One by one. I watched them go.
2: And what do you wear now?
1: Braceletsss. It isss not the sssame.
2: I've got a spare pair of boots.
wait 1500
0: ...May I hold one?
do 2 loot
wait 1200
0 cry: Oh, it hasss a little HEEL.
1: Let me ssse! Let me SSSEE it!
0: You have to be GENTLE!
2: Keep them. I'll go barefoot. It's a beach.
wait 2000

@leaves 2
go 0 0 -2 right
go 1 0.5 2 left
keep 0 work
0: It's always autumn here. It's been autumn for ten thousand years.
1: What are you doing?
0: I'm sweeping up the leaves.
1: How long have you been doing it?
0: Three years. I've nearly finished this bit.
fx 0 smoke
wait 800
1: Some more have come down.
keep 0 none
wait 1800
0: ...They always do.
1: So why do you do it, then?
0: I was a soldier, before. I was good at it. I was very, VERY good at it.
wait 1800
0: I like a thing that comes back.
keep 0 work
wait 3500

@xylem 2 at=1229,1220,1222,1225,1233
go 0 0 0 left
go 1 0.5 3 left
0: There's an archmage who lives in a tower on that rock. You can't climb it. You have to step into a rune, and it takes you up.
1: What does he do up there?
0: He's in the middle of something. He's always in the middle of something. He makes you go and get him a demon's tooth, before he'll even say hello.
1: Is this the rune?
0: No, that's a drain.
fx 1 flash
hide 1
wait 1200
0: ...That was the rune.
wait 1200
fx 1 flash
show 1
1: He says he's in the middle of something.
0: What was he doing?
1: He was having a bath.
0: And what did he say?
1: He said "pass the sponge, and then get me a demon's tooth".
wait 2000

@hydraxis 2 at=1227,1230,1231,2497
as 0 13322
go 0 0 0
go 1 1.5 2.5 left
0: MORTAL. I AM A SERVANT OF THE WATERLORDS. FAR OUT UPON AN ISLAND, DUKE HYDRAXIS WAITS.
1: How far out?
0: VERY FAR.
1: Is there a boat?
0: THERE IS NO BOAT. ONE SWIMS.
1: There's sharks.
0: HE KNOWS ABOUT THE SHARKS.
1: And what does he want, when I get there?
0: HE WISHES YOU TO GO TO THE MOLTEN CORE, AND PUT OUT THE FIRES.
1: With what?
0: WITH THE WATER HE WILL GIVE YOU.
1: Could YOU not have brought the water?
wait 2000
0: ...NOBODY HAS MENTIONED THAT TO THE DUKE.
wait 2000

@timbermaw 2 at=1216,1224,1225,1235
as 0 6188
go 0 0 -2 right
go 1 0 2.5 left
0: Stop. Timbermaw not know you. Timbermaw hate you.
1: I've killed a lot of Deadwoods.
0: How many?
1: About four hundred.
0: Timbermaw hate you a BIT less.
1: I've got sixty feathers. And all these beads.
0: Timbermaw think you are "all right". You can go in tunnel.
1: I've been doing this for a month. I just want to go through the tunnel, and get to Winterspring.
0: Why not say so? Tunnel is open. Tunnel was always open.
wait 2000
1: ...What about the four hundred furbolgs?
0: Timbermaw thought it was a HOBBY.
wait 2200
)ZONE" },

{ 361, "felwood", R"ZONE(
@bearcure 1
beast a 8956 -1 2.5 left
prop bucket 0.5 0.8
pose 0 kneel
0: Hold still, big fellow. I know. I know it stings. It's water from the moonwell, and you've got fel in your fur.
a: Grrrr.
0: I do one a day. There's thousands. People say, "what's the use?" And I say, "ask THIS one what the use is".
0: His eyes were green on Monday. They're a sort of a brown, now. They've got a bit of bear in them.
0 you: The last part's the hard part. He has to remember what it's like to have somebody near who isn't frightened. Would you pat him? Slowly. On the clean side.
ask 20 pat
yes
a: ...Hrmmm.
wait 1500
pose a sleep
0: Look at that. Look. That's the first time he's slept since the Legion came.
0: That's ONE. Here, you take it. I'll do another one tomorrow.
coins 110
no
0: No, you're right to be careful. Brown-ish isn't brown. Come on, big fellow, other ear.
then
wait 2500

@slime 2 at=1764,1765,1766,2481
go 0 0 -1.5 away
go 1 0.5 2 left
0: Is the river supposed to be that color?
1: It's the Bloodvenom. It's been green since the demons got into it.
0: I've filled my flask.
1: Have you drunk any?
0: No.
1: Good.
0: It drank ME.
1: What?
0: I put the flask down, and it got up. It's over there. It's got the lid on. It's wearing it as a hat.
beast a 7132 -4 3 left 0.3
a: Gloop.
1: ...It's waving.
0: It's been very civil. It asked me what I do for a living.
wait 1200
1: And what did you tell it?
0: I said that I was between flasks.
wait 2000

@satyrjoke 3 at=2480,2618,1762,1763,1767
as 0 7105
as 1 7107
go 0 0 -2 right
go 1 0 2 left
go 2 2 0 away
0: We are the Jadefire. We were elves, and we gave up all that was good in us.
1: I miss the biscuits.
0: We do NOT miss the biscuits!
2: What do you do all day, when you're evil?
0: We lurk!
1: We do lurk. And there's the leaping out.
0: And then there's the laughing, in the evening. Mwahaha!
1: He does the laugh. I do the hand-rubbing.
2: Do you get time off?
0: Evil does not take time OFF!
wait 1200
1: There's Wednesdays.
0: ...There is Wednesdays.
1: He does pottery.
0: {1}!
1: He did me a lovely jug.
wait 2000

@niby 2 at=2479,1761,1998,1997
beast a 14470 -0.5 3 left
as 0 14469
go 0 0 0
go 1 1 -2.5 right
0: I am NIBY THE ALMIGHTY! Kneel! I can summon a doom beyond your worst dreams!
a: He can't.
0: Silence, Impsy!
a: He did it once. It was a boot.
0: It was a DEMON'S boot!
a: It was a left one. He's been waiting for the other foot for six years.
1: I've got all the time in the world. Go on.
0! cast: BY THE PIT! BY THE FLAME! COME FORTH!
fx 0 boom
beast b 721 1 0 left
wait 1200
1: It's a rabbit.
a: That's the best one he's ever done.
0: ...It's an ALMIGHTY rabbit.
a: I'm putting him down for a nap, now. Say goodnight, Niby.
0: Goodnight.
wait 2000

@treant 2 at=1767,1763,2478,1766
beast a 7138 -5 -3 front 0.8
go 0 0 -1.5
go 1 0 1.5
0: I don't trust these woods. I keep thinking that the trees are listening.
1: Trees haven't got ears.
go a -3 -1
0: I said to my wife, "if I don't come back, sell the cow".
1: Sell the COW? You love that cow.
0: I know. But she can't milk it. She's got cold hands.
go a -1.5 0
a: ...WHAT IS THE COW CALLED?
0: Buttercup.
wait 1500
1: I didn't say that.
0: I know that you didn't say that.
1: Don't turn round.
a: I LIKE BUTTERCUP.
run * 3 28
wait 1000
a: ...THEY NEVER STAY FOR THE END.
wait 4000

@songflower 2
prop flower 0 0
go 0 0 -2 right
go 1 0 2.5 left
0: That's a songflower. If you cleanse it, it makes you strong, and quick, and clever. For an hour.
1: And then it goes?
0: And then it's gone, and you've got to wait for the next one.
1: How long have you been sitting here?
0: Since half past four. I'm next.
1: There's no one else here.
0: There's an orc behind that stump. He thinks that I can't see him. He thinks that HE'S next.
1: What happens when it opens?
0: There'll be forty people from nowhere. They'll all click on it at once. One will get it. And thirty-nine will say a word.
wait 1200
1: It's opening!
run 0 0.5 0
run 1 0.5 0.5
fx 0 smoke
wait 1000
0: ...Who got it?
1: I don't know. But I heard the word.
wait 2000

@deadwood 2 at=1761,1762,1767
as 0 7153
go 0 0 -2 right
go 1 0 2.5 left
0! roar: DEADWOOD! DEADWOOD KILL!
1: Is that the only word you know?
0: DEADWOOD!
1: What's your name?
0: DEADWOOD!
1: What's wrong with your river?
wait 1800
0: ...Water burn. Cubs cry. Head hurt all the time. It hurt so loud that there only room for the one word.
1: Here. It's clean. It's from up the hill. It's only a skin of water.
do 1 loot
wait 1200
do 0 eat
wait 2000
0: ...Gorrik.
1: What?
0: Name is Gorrik.
wait 2000
1: There's more where that came from, Gorrik. Bring the cubs.
go * -4 24
wait 4000

@whipper 2
prop mushrooms 0 0
go 0 0.5 -2 right
go 1 0.5 2 left
0: You only pick the whipper root on the good side. If you get it from the wrong side, it whips.
1: Which side's the good side?
0: Opposite the wrong side.
do 1 loot
wait 900
hit 1 1
1: OW!
0: That's the wrong side.
1: You might have TOLD me!
0: I did tell you! I said "opposite"!
1: Right. So, it must be this side.
do 1 loot
wait 900
fling 1 2 10 5
wait 1800
0: ...Both of them were the wrong side.
1: How do you get them OUT?
0: I just wait until somebody's lying down, and it's busy.
do 0 loot
wait 800
0: There. Thank you, {1}.
wait 2000

@owlcrash 1 at=1998,2479,1767,2478,1997
beast a 7097 -1 1.5 left 0.8
pose 0 sit
0: This is the owl who's got Felwood's last good tree. That one, there. It's only got the one green branch.
0: Every other bird's gone to Moonglade. I said, "why don't you go too?" And she looked at me as if I was simple.
a: Hoo.
0: She's going to sit in it till it remembers.
wait 1000
0: I came here to cut it down. It's in the orders. "Burn what can't be saved." I've been sitting under it since Tuesday, with the torch in my bag.
0 you: I'm a soldier. I can't just not do it. Somebody else has got to say. Is it green, that branch? You've got better eyes than me. Nod, if it's green.
ask 20
yes
wait 1000
0: Green. That's what I thought. You can't burn green. It's in the same orders.
0 laugh: "The tree is ALIVE, sir. It was confirmed by a witness." Here, take the torch money.
coins 115
a cheer: HOO!
no
a: Hoo.
0: ...I'll look again in the morning. The light's bad. The light will be bad for a good long while, I should think.
then
wait 2500

@cursed 3 at=1766,2481,1763,1765
go 0 0 0
go 1 -1 -2.5
go 2 -1 2.5
0: This is the spot where Illidan ate the Skull of Gul'dan, and he turned into a demon.
1: He ATE it?
0: He... absorbed it. They don't say "ate".
2: Was there anything left?
0: Why?
2: I'm only asking.
1: {2}, what's that in your hand?
2: It's just a bit of bone. I found it. It was green.
0: Put it DOWN, {2}.
2: It tastes like...
fx 2 boom
size 2 1.5
as 2 7109
2! roar: POWER! AT LAST! I CAN SEE EVERYTHING! I CAN SEE THE ENDS OF THE WORLD!
wait 1200
off 2
size 2 1
fx 2 smoke
2: ...It was only a little bit.
1: What did you see?
2: {0} owes you four silver.
wait 2000
)ZONE" },

{ 618, "winter", R"ZONE(
@snowfight 4
go 0 0 -4 right
go 1 -1 -4.5 right
go 2 0 4 left
go 3 -1 4.5 left
0: This is a serious matter of honor.
2: We agree. To the last man.
0! : FIRE!
do 0 throw
do 1 throw
hit 0 2
wait 700
do 2 throw
do 3 throw
hit 3 1
wait 700
1! : THAT HAD A ROCK IN IT!
3! : THAT WASN'T A ROCK, THAT WAS A FROZEN FISH!
do 1 throw
hit 1 3
wait 700
hit 2 0
wait 600
pose 0 dead
2! cheer: VICTORY IS OURS!
0: Did anybody bring cocoa?
1: We've got the cocoa.
2: We've got the cups.
wait 1500
3: ...That's how all the wars ought to go.
wait 2000

@sabercub 1 at=2241,2253,2243,2250
beast a 7430 -0.5 2.5 left 0.5
pose 0 kneel
0: I've been coming up to Frostsaber Rock every day for a year. Every single day. I feed them. I keep the giants off.
0: They don't give you anything. You're just that idiot with the fish. And then you go home.
a: Mrrp.
0: And this morning this one followed me. He sat on my foot. He's never sat on ANYTHING.
0 you: I'm not allowed to make a fuss. Those are the rules. If you make a fuss, they go. But if I don't tell someone, I'm going to burst. Would you cheer? Quietly? For me?
ask 20 cheer
yes
0 cry: THANK you. Thank you. I know that it's only a cat. I KNOW.
a! : MRRRRAOW!
0 laugh: He's cheering TOO! Here, have the fish. He's having yours.
give 4592 Longjaw Mud Snapper
no
0: No. No fuss. That's right. I'm fine. I'm perfectly calm. ...He's on my FOOT.
then
wait 2500

@goblins 2 at=2255,2251,2246
as 0 20102
prop table 0.8 0
go 0 0 0 front
go 1 2 2 left
0: Welcome to Everlook, friend! It's free to come in!
1: That's very nice.
0: It's two gold to stop being cold.
1: I'll just stand near the fire.
0: That's the PREMIUM fire.
1: Have you got any that isn't?
0: There's the picture of one. That's fifty silver. You've got to believe in it.
1: And how much is a blanket?
0: It's ten. But for twelve, I'll tell you which one hasn't got the yeti in it.
wait 1500
1: ...How many have got a yeti in?
0: That's in the twelve.
wait 2200

@frozen 2 at=2251,2252,2246
ghost 1
as 1 7523
go 0 0.5 -2 right
go 1 0 2 left
0: You're standing on top of the lake.
1: I'm under it. I'm only standing on top of it at the moment.
0: How long have you been here?
1: There was a bell, and there was a great light. And then it was very cold. What's the year?
0: It wouldn't mean anything to you. It starts from something else.
wait 1500
1: I was on my way to meet someone. On the bridge, at Kel'Theril. I'm late. Do you know how late I am?
0: ...A bit.
1: He'll have waited. He's not the sort who'd go.
wait 1000
0: There's another one of you, on the other side. He stands on the ice where the bridge was. He asks everyone if they've seen a lady.
wait 2500
1: ...What does he look like?
0: Like he's been waiting. Come on. Give me your arm.
go * -5 24
wait 5000

@chimaera 2
beast a 7448 -2 0 front
go 0 0.5 -2.5 right
go 1 0.5 2.5 left
0: It's got two heads. So you've got to keep both of them talking.
1: Hello, left head.
a: Grr.
0: And hello, right head! What do you think of left head?
a: Hmph.
1: He said that you were the ugly one.
0: She said that YOU were.
a: GRRR?
wait 1000
1: He says that he does all the breathing.
0: She says that she does all the FLYING.
hit a a
do a attack
wait 900
a! : GRAAA! HISSSS! GRAAAA!
1: It works EVERY time.
0: I feel a bit bad. They've got to go home together.
go a -6 22
wait 3500

@yetitoy 2 at=2247,2255,2250,2246
as 1 7458
go 0 0 -2 right
go 1 0 2.5 left
0: Behold! My mechanical yeti! I built him for my friend, in Everlook. He's completely lifelike!
1: Grrr.
0: Listen to that! You wind him up at the back. He'll walk about, and he'll scare people, and he'll stop after a minute.
1: GRRRR.
0: He's been going for a bit longer than a minute. He's been going since breakfast.
wait 1200
1: ...You smell like ham.
0: I didn't put that in.
1: The little metal one's in the snow over there. He's very good. He's got my mother's eyes.
0: Ah.
1: Run now?
0: I think so, yes. Would that be all right?
1! cheer: GRAAAH!
run 0 2 -28
wait 500
run 1 1 -24
wait 4500

@umbranse 2 at=2246,2252,2244,2243
prop cauldron 0 0
go 0 0 -1.8 right
go 1 0 1.8 left
pose 0 sit
pose 1 sit
0: Ahhhh. There's nothing like a hot spring, in the snow.
1: Mmm. It's perfect. Is it always this hot?
0: It comes from deep in the mountain.
1: There's a carrot floating in it.
0: That'll be from the mountain.
1: And an onion.
wait 1500
0: {1}? Is that a furbolg over there, with a big spoon?
1: He's waving. Isn't he friendly?
0: He's putting pepper on you.
wait 1500
1: ...It DID seem a bit convenient, somebody leaving the towels.
pose 0 stand
pose 1 stand
run * 3 26
wait 4000

@firewater 3 at=2244,2243,2253
as 0 7442
as 1 7440
as 2 7438
go 0 0 0
go 1 -0.5 -2.5
go 2 -0.5 2.5
prop keg -1 0
0: This am Winterfall Firewater. Make you BIG. Make you STRONG.
1: Me have some!
do 1 eat
wait 800
size 1 1.4
1! roar: ME BIG!
2: Me have some!
do 2 eat
wait 800
size 2 1.5
2! roar: ME MORE BIG!
0: Me have two!
do 0 eat
wait 800
size 0 1.7
0! roar: ME BIGGEST!
wait 1200
1: ...Now everybody big.
2: So nobody big.
wait 1000
0: Hrm. Everything else am just small.
1: Where me put hat?
wait 2200

@artorius 2
as 0 14531
go 0 0 -2 right
go 1 0 3 left
0: Good day to you! I'm Artorius. They call me the Amiable.
1: That's nice. Who calls you that?
0: They used to. They go quiet, toward the end.
1: The end of what?
0: The conversation.
wait 1000
1: You've got no coat on. You're up to your knees in the snow. You're not cold?
0: I'm never cold! I was brought up somewhere warm. It was ever so crowded.
1: It's melted, all round your feet.
0: ...So it has! What sharp eyes you've got. I'd love to have them.
1: I've got to go and meet thirty-nine friends.
0: Is that so? They always SAY thirty-nine. And it's just ever the one, isn't it, {1}?
wait 1500
run 1 3 28
0 wave: See you later!
wait 4000

@angel 1 at=2251,2252,2249,2248,2247,2253
go 0 0 0 left
prop candle 0.8 0
0: I lost my dog up here. In the big blizzard. He went out to find me, and I'd gone out to find him.
0: They say that there's a place in the snow where you can still hear a thing that got lost. It goes round and round. It can't get down.
0: I come up every winter. I call him. I can't whistle any more, it's my teeth. He only ever came to a whistle.
wait 1000
0 you: I know that it's silly. Would you whistle? Just the once. He was called Biscuit.
ask 20 whistle
yes
wait 2500
beast b 2727 -6 18 left
ghost b
go b -0.5 1.2
wait 3500
b: Ruff!
0 cry: BISCUIT! Oh, you bad boy. You BAD boy. Where have you BEEN?
wait 2000
0: ...Look at him. He's got no breath. He's still wagging. He's not worked it out. Well, don't tell him.
coins 130
go 0 -4 -22
go b -4 -20
0: Come on, boy. Home.
no
0: No. I expect that I'd hear him, if he was there. Biscuit? ...Well. Next winter.
then
wait 3500
)ZONE" },

{ 493, "moonglade", R"ZONE(
@truce 2
go 0 0 -2 right
go 1 0 2 left
0: Nobody's allowed to fight in Moonglade.
1: I know.
0: I could say anything, and you couldn't hit me.
1: I know that.
0: Your mother's a kobold.
1: ...Yours takes candles.
0: Your hat looks as if it's trying to get away.
1: Your face looks like it lost.
wait 1200
0: This is great, isn't it?
1: I've not had so much fun in years. Out there, we just HIT each other.
0: We never talk.
1: We never TALK.
beast a 11822 -3 8 left
go a -1 3.5
wait 2000
a: Is there a problem here?
0: No, Warden.
1: He said that my mother's a kobold.
a: ...Is she?
wait 1000
1: On her father's side.
wait 2000

@druidnap 3 at=2363,2361,656
go 0 0 0
go 1 -1 -3
go 2 -1 3
pose 0 sleep
1: Shh. That's an archdruid. He went to sleep in the Long Vigil, and he's only to be woken if the world's ending.
2: And is it?
1: I don't think so. It's Tuesday.
2: He's been asleep for a thousand years. He'll miss his birthday.
1: He's missed a THOUSAND birthdays. We've kept the cards.
0: Zzz... is it... the Legion?
1: No, Archdruid. Go back to sleep.
0: Zzz... is it... the Scourge?
2: No, Archdruid. We've done that one.
0: Zzz... is it... breakfast?
wait 1500
1: ...It IS breakfast.
pose 0 stand
0: Then the world can look after ITSELF for half an hour.
go * -4 24
wait 4000

@lakelight 1 at=656,2361,2362
go 0 0 0 away
0: Lake Elune'ara. They say that it was here before the trees. They say she looked down, one night, and she liked her own face in it.
0: I bring people here when they can't put a thing down. Soldiers, mostly. We don't talk. We just look at it for a while.
look 0 you
0 you: You've been walking like somebody with something heavy. I won't ask you what. Sit down, if you like. You don't have to do anything else.
ask 25 sit
yes
pose 0 sit
sky dusk 15
wait 4000
0: ...
wait 3500
0: That's all it is. It's still going to be there, when you get up. But you've seen it with the moon on it now.
pose 0 stand
coins 60
0: That's from the last one who sat there. They said, "give it to the next one". Nobody's ever kept it yet.
no
0: Well. It doesn't go anywhere. That's the best thing about a lake.
then
wait 2000

@bearform 3 at=2361,2362,2363,656
as 2 883
go 0 0 -2 right
go 1 0.5 0 front
go 2 0 2.5 left
0: Right! Cenarion Circle, first lesson! Who can tell me what this is?
1: That's a deer.
0: Is it? Or is it {2}, who's been a druid for a year, and still can't change back?
2: It's all right, really. The grass is nice.
0: Concentrate, {2}. Think about your hands.
fx 2 change
off 2
2: I've done it! I'VE GOT HANDS!
0: Very good!
2: I've got... I've still got the...
1: He's still got the tail, sir.
0: You can't see it in trousers.
2: I've kept the TASTE for it, as well.
do 2 eat
1: He's eating the lawn, sir.
0: We've ALL eaten the lawn, {1}. That's the second lesson.
wait 2200

@bard 2
go 0 0 -1.5 front
go 1 0.5 2 left
0: I've written a song about Moonglade. It goes: "Oh, Moonglade. Nothing happens in Moonglade."
1: Is that it?
0: "There's some trees. And a lake. And some different trees."
1: It's very true to life.
0: "You can't have a fight, and the mailbox is in a funny place."
keep 1 dance
1: It's got a good beat.
0! : "AND IF YOU'RE NOT A DRUID, THEN WHY ARE YOU HEEEEERE?"
wait 1500
keep 1 none
1 clap: That's the best bit! That's what everybody thinks!
0: There's nine more verses.
1: What happens in them?
0: ...Nothing. It's MOONGLADE.
wait 2000

@wolfsheep 2
beast a 883 -1 3 left
beast b 721 -1.5 1.5 left
go 0 0 -1.5 right
go 1 0.5 -4 right
0: Everything's tame here. Even the animals know about the truce. Watch. Good morning, deer.
a: Good morning.
1: The deer said good morning!
0: That's Malvor. He's on his break.
a: Is that tea?
1: And what about the rabbit?
0: That's a rabbit.
b: Hmph. That's what THEY think.
wait 1500
1: ...Is ANYTHING here just an animal?
0: There's a squirrel, over by the inn. But we've got our doubts about him. He's very good at cards.
wait 2200

@greenguard 2 at=2361,656,2362,2363
as 0 11822
go 0 0 0 front
go 1 1.5 2.5 left
0: I'm a Warden of Moonglade. I've been on watch for four thousand years.
1: And what have you seen?
0: In the first thousand, a tree fell over.
1: And in the second?
0: We talked about the tree.
1: What about the third?
0: Somebody came in, and he drew a sword. I said, "we don't do that here". And he said, "oh, sorry".
wait 1200
1: And then what happened?
0: I think about him a lot. He had such a nice manner.
1: {0}, doesn't it ever get dull?
0: I've got a brother at Hyjal.
wait 2000
1: Oh.
0: I pray for dull. Every night. I give thanks for the tree.
wait 2500

@keeper 1 at=2362,656,2361
as 0 11832
ghost 0
size 0 1.1
0: Be welcome in this glade, {name}. I am only an echo of Remulos. He is asleep under the green, and he dreams that he is speaking to you.
0: He dreams of everyone who comes through. He has dreamed you before. You were smaller, and you had mud on your knees.
0: The Nightmare is a hungry thing. It eats the small dreams first. The one about the kitchen. The one where you could fly.
0 you: He would like to keep one of yours safe. It doesn't hurt. Sleep, here on the grass, for as long as it takes an owl to cross the water.
ask 22 sleep
yes
sky strange 10
wait 3500
0: There. It was the one about the kitchen. He will look after it. You'll find it's still there, when you're old.
fx 0 arrive
hide 0
give 1645 Moonberry Juice
no
0: Then keep it close. Tell it to somebody. They last longer, when they're told.
fx 0 arrive
hide 0
then
wait 2500

@lunarfest 4 at=2361,656,2362
go 0 0 -2
go 1 0 0
go 2 0 2
go 3 -1.5 1
prop lantern 0.8 -3
prop lantern 0.8 3
0: We're lighting one for everybody who's not here this year. You say the name, and you let it go.
1: For Hamm, who always knew a short cut.
fx 1 arrive
2: For my gran. She'd have hated this. She'd have said, "it's a waste of a candle".
fx 2 arrive
3: For the gnoll at Moonbrook. I never knew his name. He was only guarding a barrel.
fx 3 arrive
wait 1200
1: ...That's a good one, {3}.
0: And for whoever's reading ours out, one day. I hope that they've got the weather for it.
fx 0 arrive
wait 2500
2: Gran would've liked the gnoll one.
wait 2500

@flightpath 2 at=2361,2363,656
go 0 0 -1.5 right
go 1 0 2 left
0: Only druids can use the flight path to Darnassus.
1: Why's that?
0: Because the hippogryph's nephew is a druid. He doesn't like to talk to other people.
1: I've walked here. I walked through the Timbermaw tunnel. I've got no feathers. They threw a STEW at me.
0: You could become a druid.
1: How long does it take?
0: It's about a hundred years. And you've got to be kind to a tree.
wait 1000
1: Which tree?
0: That one there. It's Dennis.
go 1 -1 5
1: ...Hello, Dennis. You look well.
0: No, no. You've got to MEAN it.
1: I'm very TIRED, Dennis.
wait 1500
0: That's better. He likes it when you're honest. Ninety-nine years and a bit to go.
wait 2500
)ZONE" },

    };
    return texts;
}
}
