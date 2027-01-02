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

// Ten scenes for each zone: Teldrassil, Darkshore, Ashenvale, Stonetalon,
// Desolace.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsKalimdor1()
{
    static std::vector<ZoneText> const texts =
    {

{ 141, "teldrassil", R"ZONE(
@immortal 2 a
as 0 3571
as 1 4262
go 0 0 -1.5
go 1 0 1.5
0: I miss being immortal.
1: We all do. What did you do with it?
0: I was going to learn the harp. I thought, there's no hurry.
1: How long did you have?
0: Eight thousand years.
1: And you never got round to it.
0: I bought the harp.
1: I've got a wrinkle. Look. Here. I showed it to my mother, and she asked what it was FOR.
0: It's rather nice. It makes you look as if you've finished a sentence.
1: So what are you going to do, with just the one lifetime left?
wait 1500
0: ...I think that I'll start the harp on Monday.
wait 1800

@fellout 2 a at=702,259,264,478
go 0 0 -1 away
go 1 0.5 2 away
0: How far down is it?
1: It's a tree the size of a country, {0}. It goes down until there's fish.
0: Do people ever fall off Teldrassil?
1: Oh, all the time. There was a warrior last week. He saw a flower growing on the edge.
0: What happened to him?
1: The spirit healer's put up a little bench.
0: ...Is that the flower?
1: Don't.
0: I'm only going to lean.
fling 0 -3 -16 3
wait 500
0! : AAAAAAAAaaaaaaa...
wait 2200
1: I'll tell her to put the kettle on.
wait 2000

@grells 1 a
beast a 1988 -2 -9 right
beast b 1989 -2 9 left
prop barrel 0 -1.2
pose 0 sit
0: There's a grell in this wood that steals my lunch every single day, and I have had ENOUGH.
go a -0.5 -2
wait 1500
do a loot
0: So today I've got a plan. I've brought TWO lunches. One of them's full of pepper.
go b -0.5 2
wait 1200
do b loot
0: They won't know which is which. That's the cleverest part. They'll... hold on.
wait 800
0: I don't know which is which.
run a -4 -22
run b -4 22
0: They've had both. Well, that's the plan's fault, not mine.
wait 1200
a! : ACHOOOO!
b cheer: Hee hee hee!
0! laugh: HA! THAT was the one!
wait 2500

@newsaber 1 a
as 0 3571
beast a 2031 -0.5 2.2 left
pose 0 kneel
look 0 a
0: Now, you hold very still, and you look at him from the side. That's manners, for a nightsaber.
0: My sister had one for three hundred years. He slept on her feet. When she went to Hyjal he walked down to the dock every night, and he waited.
0: And she's not coming. And nobody has found the word for it, in cat.
a: Mrrr.
0 you: He's picked you out, look. He's going by the way you stand. She stood like that. Would you pat him? Just once, so he can be sure it isn't her.
ask 20 pat
yes
a: Prrrrrrr.
wait 1800
pose 0 stand
0: ...Oh. He's not going to the dock tonight. Look at him. He's following me home.
0: Thank you. She'd have wanted you to have a little something.
coins 45
go 0 -4 22
go a -4 20
no
0: It's all right. Come on, old man. We'll go and have a look at the boats.
go 0 -4 -22
go a -4 -20
then
wait 3500

@furbolg 2 at=261,260,736,188,186
as 0 2008
go 0 0 -2 right
go 1 0 2 left
0! roar: GRAAAR! GNARLPINE! MAD WITH RAGE!
1: What's the matter?
0: GRAAAR! ...What?
1: I said, what's the matter. You look upset.
0: We are CORRUPTED! By the FEL moss!
1: Yes, but how do you FEEL?
0: ...Nobody asks that. They hit with sword.
1: Sit down. Start from the beginning.
pose 0 sit
pose 1 sit
0: Well. My father wanted me to be a shaman.
1: And what did you want?
0 cry: I wanted to do GARDENING!
1: There. There. Let it all out. Same time next week?
wait 2000

@acorn 2
as 0 12160
beast a 2022 0 2 left 0.5
go 0 0 -2 right
go 1 1.5 3 left
0: I planted an acorn at the new moon, and I talked to it every night, like the druids say to.
1: And did it come up?
0: It came up yesterday. And then it walked into the kitchen.
a: Creak.
1: That's a timberling, {0}.
0: I know! I said too MUCH to it! I told it about my job, and it's got opinions!
a: Creak creak.
0: He says that I ought to ask for more money.
1: He's got a point. You've been a sentinel for two thousand years, and you're on the same wage.
a: CREAK.
0: And he says I should leave Ralanar.
1: ...I was going to say. We ALL wanted to say.
wait 1800

@moonwell 2 a at=186,264,188,702
go 0 0 -1.5 right
go 1 0 1.5 left
1: What are you doing with that bucket?
0: I'm borrowing a little from the moonwell. It's for the baby. He won't sleep.
1: That's the sacred water of Elune!
0: It's two spoonfuls, in warm milk.
1: And does he sleep?
0: He sleeps. He also GLOWS.
1: He what?
0: It's very handy. I can find him in the dark. I read by him, sometimes.
1: {0}, you can't use your own child as a LAMP!
0: He's only dim. You have to hold him quite close to the page.
wait 1800

@horncow 2 a
beast a 883 -1 3 left
go 0 0 -1 right
go 1 0.5 -3.5 right
0: Archdruid, I've mastered it! I can take the form of any beast in Teldrassil!
1: Show me the bear.
fx 0 change
as 0 883
1: That's a deer.
off 0
fx 0 change
0: I was warming up. Bear!
fx 0 change
as 0 721
1: And that's a rabbit.
a: Snort.
0: I'm a very ANGRY rabbit.
1: The deer's laughing at you, {0}.
off 0
fx 0 change
0: It's the pressure! I can do it at home! I was a bear all weekend!
1: Were you, or were you only lying on the rug?
wait 1500
0: ...I was lying on the rug.
wait 1800

@spiderhat 2
go 0 0 -1.5 right
go 1 0 1.5 left
0: I don't want you to panic.
1: Why would I panic?
0: There's a spider on your head.
1: How big?
0: Do you remember that cake, at Lyrai's wedding?
1: With the tiers?
0: Without the bottom one.
1: ...Get it off, {0}.
0: I'm going to hit it with this stick. Shut your eyes.
hit 0 1
wait 900
1: OW! Did you get it?
0: No. It jumped. Don't panic.
1: Where is it now?
0: I can't see it. I can just sort of... feel it. On my...
wait 1200
0! : GET IT OFF! GET IT OFF ME! GET IT OFF!
run 0 2 -28
1: He did tell me not to panic.
wait 4000

@wisp 1 a
as 0 3571
ghost 0
0: Don't be afraid. I've only just gone, and I've not got the hang of it. I keep forgetting to be a wisp.
0: I was a sentinel. I had eleven thousand nights on the same branch. I used to grumble about it, can you believe that?
0: You go back into the tree, you know, when you've finished. All of us. That humming, in the leaves? It's everybody.
0 you: I've one thing left that I'm supposed to do, and I've been putting it off. I've got to say goodnight to somebody. Would you wave? Then I can go up.
ask 20 wave
yes
0 wave: Goodnight, {name}. It was a very nice branch.
fx 0 arrive
hide 0
coins 40
no
0: No, no. You're right. One more night wouldn't hurt.
then
wait 2500
)ZONE" },

{ 148, "darkshore", R"ZONE(
@fog 2
go 0 0 -1.5
go 1 0 1.5
0: I came to Darkshore for the beaches.
1: It's always like this. It's gray, and then at night it's a darker gray. That's how you know.
0: There was a picture at the inn. It had a lady in it, with a parasol.
1: I know the one. They painted it in Tanaris.
0: And what do people DO here?
1: They collect bits of dead sea monster. For a dwarf.
0: What does he do with them?
1: He looks at them. And he writes down "dead".
wait 1500
0: Is there a gift shop?
1: There's a murloc who sells shells. Well, he throws them.
wait 1800

@seamonster 2 at=453,442,2078,2077,456
prop bones 0 0
go 0 0 -2 right
go 1 0 2.5 left
0: Don't touch it. It's a beached sea creature, and we don't know what killed it.
1: It was the beach.
0: It could be a sickness. It could be something old that's woken up in the deep.
1: It's a sea monster, and it's on the land. I'm not an expert.
0: I've got to write something on the form.
1: Write "beach".
0: And what do I put for "what should be done"?
1: "More sea."
wait 1200
0: ...I've been doing this eight years. They're going to take away my job.
wait 1800

@bearcub 1
beast a 2163 -4 20 left 1.1
beast b 2163 -0.5 2 left 0.35
pose 0 kneel
0: Hello, little one! Are you lost? Where's your mother?
b: Mew.
0: Look at your tiny feet! Look at your little thistles! Well, you can come home with me, and I'll...
go a -0.5 4
wait 3200
a: HRRRRRRM.
0: ...Ah.
pose 0 stand
0: Madam. I was just saying. What a CREDIT he is to you.
a: HRRRM?
0: Very clean. Very well behaved. I'd better be off. I've a boat to catch, and it's in Stormwind.
go 0 2 -24
b: Mew!
a: Hrm.
go a -4 22
go b -4 20
wait 4500

@moonkin 3
as 1 10158
go 0 0 0
go 1 -1 -3 right
go 2 1.5 3 left
0: Behold, the moonkin! Sacred child of Elune! It is wise, it is ancient, and it is graceful as the night!
1: Hoo.
2: He's got a tummy.
0: It is the majestic build of the OWLBEAST.
2: Does he do anything?
0: He dances beneath the full moon, in a rite no mortal has ever been allowed to see.
keep 1 dance
wait 3500
2: ...Is that it? Is he doing it now?
0: We should look away. We should look away at ONCE.
2: He's wobbling in two directions.
0! cry: IT'S SO BEAUTIFUL!
keep 1 none
1 bow: Hoo.
wait 1800

@ruins 1 at=447,446,443
ghost 0
as 0 2176
0: You will address me as Highborne. My house had forty rooms. You are standing in the blue one.
0: We were having supper on the night the sky broke. Somebody said "what's that noise?", and my husband said, "it's only the servants".
0: Ten thousand years I've been waiting for somebody to clear the plates.
0 you: I was never taught how to ask for a thing. I believe one says "please". Would you bow, as the guests used to? Please. I should like to remember it properly.
ask 20 bow
yes
do 0 bow
wait 1800
0: ...You do it better than they did. You looked up afterwards.
0: There's a little put by. It was for the musicians. They never did get to play.
coins 60
no
0: No. I don't suppose I'd have bowed to you. It's only fair.
then
fx 0 smoke
hide 0
wait 2000

@crabrace 3
beast a 2231 -6 -3 front
beast b 2231 -6 0 front
beast c 2231 -6 3 front
go 0 0 -6 right
go 1 0 6 left
go 2 2 7 left
0! : And they're UNDER STARTER'S ORDERS! In lane one, it's Lord Pinchington! In lane two, Sidestep! In lane three, My Lovely Horse!
1: Come on, Sidestep!
2: I've got a silver on the horse!
0! : AND THEY'RE OFF!
go a -5 -14
go b -7 14
go c 1 3
wait 2500
0! : Lord Pinchington's gone for a WALK! Sidestep's gone SIDEWAYS! It's My Lovely Horse, all the way down the middle!
2! cheer: YES! YES! COME ON, MY LOVELY HORSE!
1: {2} has been coming here every day for a year. That crab has never gone forward before.
2 cry: I always said that he had it in him!
wait 2500

@oldgod 2 at=449,450,2077
go 0 0 -1 away
go 1 0 1.5 away
0: This is the Master's Glaive. There's a great big thing under the ground, and something put a sword through its head.
1: Is it dead?
0: They say it's not EXACTLY dead. They say, if you stand here and you're very quiet, it'll tell you your deepest fear.
wait 2500
sky doom 12
1: ...It says I left the stove on.
0: Is that your deepest fear?
1: It's a wooden house, {0}!
0: Mine says that nobody laughs at my jokes. That they only breathe out through their noses.
wait 1500
1: ...Ha.
0: Was that a real one?
1: The stove, {0}. We've got to see about the stove.
run * -4 28
wait 4000

@strider 2
beast a 2322 -1 0 left 1.2
go 0 0.5 -1.5 away
go 1 1 3.5 left
0: They ride these in Mulgore.
1: That's plainstriders. And they don't ride them, either.
0: I'll just hop up on his back, and he'll take me to Ashenvale.
do 0 punch
wait 500
fling 0 -1 0 3
wait 900
0! cheer: I'M UP! LOOK! HE LIKES IT!
a: Squawk?
run a -2 18
fling 0 3 -7 5
wait 2200
pose 0 dead
0: ...Is this Ashenvale?
1: You've gone about eight feet.
0: It felt further.
1: There's a boat, {0}.
0: I don't trust boats.
wait 1800

@lighthouse 1 at=442,453,2078,456
prop lantern 0.5 1
go 0 0 0 away
0: There's a light out there tonight. Do you see it? It's low down, past the reef.
0: There's no boat due. I've got the list here. I've been harbor watch in Auberdine since the Third War.
0: I had a girl on one of those boats. She said that she'd hold a lamp up when she was close, so that I'd have the tea on.
look 0 you
0: I put this one out every night, and I never like to wave at it. In case I've got it wrong. Would you do it? You'd only be being friendly.
ask 20 wave
yes
look 0 away
wait 2500
0: ...It went up and down. Did you see? It went UP and DOWN. Twice.
0! : I'LL PUT THE TEA ON!
coins 55
run 0 3 -28
no
0: No. Best not. It'll only be the moon, on the water. It was the moon last time.
then
wait 3500

@threshwack 2
beast a 6669 -1 2.5 left 0.6
go 0 0 -1.5 right
go 1 2 3.5 left
0: Meet the Threshwackonator four thousand one hundred! It threshes! It WACKS!
1: What does it thresh?
0: Whatever you point it at.
1: And what does it wack?
0: The same thing, a bit later.
a: THRESH.
1: And which way is it pointing now, {0}?
0: It's pointing at whoever's holding the remote.
1: You handed ME the remote.
0: Did I? That was very clever of me.
run 1 2 28
a: WACK. WACK. WACK.
run a 1 25
0: And it does HILLS!
wait 4500
)ZONE" },

{ 331, "ashenvale", R"ZONE(
@lumberwar 2
as 0 8015
as 1 11656
prop tree -1 0
go 0 0 -1.5 right
go 1 0 1.5 left
0: Put that axe down. This tree is nine thousand years old. I KNEW this tree.
1: Me need wood. For house.
0: This tree watched the sundering of the WORLD!
1: Me got three kids.
0: It has sheltered owls, and moon priestesses, and a great king once, who wept against it!
1: House got no roof. It rain on littlest one.
wait 2000
0: ...There's one over there that fell down in the storm.
1: It good wood?
0: It was a horrible tree. Nobody liked it. Take all of it.
1 cheer: Work, work!
0: Tell the littlest one it was from Ashenvale.
go 1 -4 24
wait 4000

@sentinels 3 at=415,426,413,420,2360,3319
as 0 8015
as 1 8015
as 2 8015
go 0 0 0
go 1 -1 -3
go 2 -1 3
hide 1
hide 2
0: You are alone in the forest, {race}. Or so you THINK. Sentinels! Show yourselves!
wait 800
show 1
fx 1 smoke
1: I've been behind you since the bridge!
0: And?
wait 1500
0: {2}?
wait 1200
0: {2}! Show yourself!
2: I don't want to.
0: Why not?
2: I've got a leaf stuck to me.
0: We've ALL got leaves, {2}, it's a forest!
2: It's in a bad place.
show 2
1: ...Oh, that IS a bad place.
0 you: And now you know fear.
wait 1800

@astranaar 2 at=415,431,437,2897,418
go 0 0 -1.5 right
go 1 0 1.5 left
0: Which way is it to Blackfathom Deeps?
1: It's at the Zoram Strand. You go west, until you're sad.
0: And what's down there?
1: Fish people, and some cultists. There's a big hydra, and a turtle.
0: Is the turtle bad?
1: The turtle's just there. Everybody kills the turtle. I've never found out why.
0: Is there any treasure?
1: There's a stick.
0: Is it a good stick?
1: I know people who've been down there ninety times for that stick.
0: And did they get it?
1: They got the turtle's bowl. They've got ninety bowls. You should see their kitchens.
wait 1800

@felguard 1 at=434,435,436,429,430
as 0 3772
go 0 0 0 left
0! roar: TREMBLE! FOR I AM OF THE BURNING LEGION, AND I COME TO UNMAKE YOUR...
look 0 you
0: Oh. Hello. I thought that you were someone else.
0: We lost, you know. Seven years ago, on that hill. The big tree went off like a firework. Nobody came back for us. Nobody sent a note.
0: I still do the shouting, in the mornings. It fills the time.
0 you: Would you cower? I know that you're not frightened. It would just be so nice to see it one more time.
ask 20 cower
yes
0! laugh: MWAHAHAHAHA! YES! YES! COWER BEFORE ME!
wait 1200
0 cry: Oh, that's lovely. That's taken years off me. Here. I've got no use for it, I've got hooves.
coins 80
no
0: No, no, it's fine. I wouldn't, either. ...Tremble, tree.
then
wait 1800

@satyr 2 at=429,430,416,2457
as 1 4788
go 0 0 -2 right
go 1 0 2 left
1: Sign here, little elf, and you shall have horns, and hooves, and the strength of ten.
0: And what's the catch?
1: There is no catch.
0: It says "soul" here.
1: That's a smudge.
0: It says "soul" here as well. And there's a drawing of a soul, with an arrow.
1: We had a boy in to do the drawings. He's very keen.
0: What do I get if I only sign half of it?
1: ...Nobody has ever asked. One hoof, I suppose.
0: I've got a bad knee on the left.
1: I could do you a left.
0: I'd walk in circles, {1}.
1: We all walk in circles. That's the DANCE.
wait 1800

@stag 1
beast a 3818 -5 -20 right 1.2
pose 0 sit
0: Shh. Sit by me. If you're quiet, he comes at this time. My grandmother showed me, and her grandmother showed her.
go a -2 -1
wait 4200
pose 0 kneel
0: There. That's him. That's the same one.
0: They say he's a bit of Malorne. They say there's a bit of Malorne in every stag that looks straight at you.
wait 1800
look a you
0 you: He's looking straight at YOU. Oh, my. Bow. You have to bow. Quick, before he thinks that we're rude.
ask 18 bow
yes
do a talk
wait 1500
0: He bowed BACK. He has never done that. Forty years, and I've had a nod.
0: My grandmother left me this, she said, "for whoever he bows to". I thought that was going to be me. ...It's all right. It's better, seeing it.
coins 90
no
0: It's all right. He knows that you meant to.
then
go a -4 22
wait 4500

@wsgflag 4 at=3319,2360,437,419
go 0 -2 -18 right
prop banner 0 6
go 1 -1 -2
go 2 0 2
go 3 -1 4
1: The flag's gone. Who's got our flag?
2: I thought that you were watching it.
1: I was in the middle of the field, having a fight.
3: I was in the middle, having the same fight.
run 0 1 24
0! : EXCUSE ME! COMING THROUGH! SORRY!
wait 1500
1: Who was that?
2: I don't know. He was going very fast.
3: He had a big pole on his back.
1: With a flag on it?
3: It did have a flag on it, yes.
wait 1500
2: Should we go after him?
1: Is he in the middle?
3: No.
1: Then I don't see what we can do.
wait 1800

@hunterbear 2
beast a 3809 -1 3 left
go 0 0 -2 right
go 1 1.5 -4 right
0: I'm going to tame him. You crouch, you hold out your hand, and you think of friendship.
keep 0 channel
a: Grrr.
0: It takes twenty seconds. He'll hit me a bit. That's him being shy.
hit a 0
wait 800
0: Friendship.
hit a 0
wait 800
0: FRIENDSHIP.
hit a 0
wait 800
1: You're bleeding, {0}.
0: FRIEND... SHIP!
keep 0 none
fx a arrive
wait 800
a: ...Hrm.
0 cheer: HE'S MINE! I'll call him...
1: Don't say "Bear".
0: ...I'll call him "Bear".
a: Hrmph.
1: He's asking if there's any way to put it BACK.
wait 1800

@tribes 3 at=2301,2359,412,2457
as 0 3925
as 1 3922
as 2 3924
go 0 0 -2.5 right
go 1 0 2.5 left
go 2 -2 0 front
0: Thistlefur is best tribe!
1: Foulweald tribe say THEY best tribe.
0: What Foulweald got?
1: Foulweald got totem.
0: WE got totem!
1: Foulweald got totem with BIRD on.
wait 1200
0: ...How big is bird?
2: Chieftain say, be calm. Thistlefur got something Foulweald not got.
0: What we got?
2: We got THISTLE. And we got FUR.
1: ...It in name all along.
0 cheer: IT IN NAME ALL ALONG!
keep * dance
wait 5000

@moonwisps 2
as 1 8015
go 0 0 -1.5
go 1 0 1.5
0: Archimonde himself climbed the World Tree, and it was wisps that killed him. Thousands of them. They all went up at once.
1: I know. My father was one.
0: Oh. I'm sorry. I didn't...
1: No, it's nice. I like it when people tell it. Most people say, "the wisps". They don't say that there was anybody in them.
0: What was he like?
1: He was afraid of heights.
wait 2000
0: ...But he went up.
1: Yes. I think about that, when there's something I don't want to do. I think, "well, Dad went up".
wait 1200
0: What's the thing today?
1: It's a centipede. It's in my boot. But it's a BIG one.
wait 2000
)ZONE" },

{ 406, "stonetalon", R"ZONE(
@shredder 2 at=461,464,1076
as 0 3989
go 0 0 -2 right
go 1 0 2.5 left
0: Welcome to Windshear Crag! The Venture Company is proud to bring you: a HOLE!
1: There was a forest here.
0: And now there's a VIEW! You couldn't see any of this before. There were trees in the way.
1: What about the animals?
0: They've been moved on, to a better place.
1: Where's that?
0: Lunch.
1: And what are you going to do when you've cut down the last tree?
0: We've thought of that. We're going to open a shop, and sell people SEEDS.
1: You're a monster.
0: I'm a SUPERVISOR. It's the same pay, but you get a hat.
wait 1800

@harpynest 1 at=467,465,468,460
beast a 4025 -2 3 left
beast b 4022 -3 -4 right
prop haybale 0 0
go 0 0 0
0: Ladies. I can explain.
a: It's sitting in our NEST, sister.
b: It's sitting on the EGGS.
0: I fell off the peak. I thought, hay! How lucky! It turns out that it's a nursery.
a: We should pluck it.
0: I've kept them warm! There's one that kicks! I've called her Patricia!
wait 1500
b: ...Patricia's a good name.
a: It IS a good name. We were going to call her Blood.
0: She can have both. Patricia Blood. She'll go far.
b: It can stay until Thursday.
wait 2000

@wyvern 2
beast a 4011 -0.5 2.5 left 0.6
beast b 4012 -5 22 left
go 0 0 -1 right
go 1 0.5 -3.5 right
0: He fell out of the nest at the Talon Den. He can't fly. So I've been teaching him.
1: YOU can't fly.
0: I know what it LOOKS like. Now. Arms out. Flap! Flap!
do 0 cheer
keep a dance
wait 1800
a: Mrrp?
0: Harder! Believe in it! Like this! Flap, flap, and...
fling 0 3 0 4
wait 1500
pose 0 dead
keep a none
a: Mrrp.
go b -2 3.5
wait 2000
1: I think that his mother's been showing him what NOT to do.
b: Hrmm.
0: ...Happy to help.
wait 2000

@grimtotem 2 at=2537,1076,2539,2538,460
as 0 11910
go 0 0 -2 right
go 1 0 2.5 left
0: This is Grimtotem land. All who walk here will DIE.
1: I'm only going to Camp Aparaje. It's just past that tree.
0: It is Grimtotem land up to the tree.
1: And after the tree?
0: After the tree, it is only land.
1: So if I walked round...
0: Round is also Grimtotem. Unless you go very far round.
1: How about if you turned your back, and I was quick?
0: A Grimtotem never turns his back!
1: There's a squirrel behind you with a little hat on.
wait 1000
look 0 away
run 1 -4 -24
0: Where? WHERE is the hat?
wait 2500
look 0 front
0: ...I would have liked to see the hat.
wait 2500

@charred 1 at=465,469,464
beast a 1412 0.5 2 left
prop tree -2 1
pose 0 kneel
0: This is the Charred Vale. It was all oaks. Then the fire came through, and it's never properly gone out.
0: I'm Cenarion Circle. They sent ten of us to plant it again. The others went to Silithus.
0: So I come out here with a sack of acorns, and I put one in, and HE comes after me and digs it up.
a: Chrrp.
0: He's not being bad. He's burying them for the winter. Somewhere else.
wait 1200
0: ...Somewhere else. Hold on. He's been putting them over THERE. Where the soil's good.
0 you: I've been doing it wrong for two years, and the squirrel's been putting it right. I think we ought to give him a round of applause. Clap!
ask 20 clap
yes
do 0 clap
a cheer: Chrrrrrrp!
0 laugh: That's the first review he's had! Here, take this. I'm not buying any more acorns. I'm buying NUTS.
coins 85
no
0: He's not doing it for the clapping. That's what makes him better than me.
then
wait 2000

@deephome 2 at=469,464,465
as 0 3999
go 0 0 -2 right
go 1 0 2 left
0: You no take... you no take... what was it?
1: Candle?
0: NO. Candle is OTHER kobold. We is Windshear. We is different kobold.
1: What is it that we're not taking?
0: Is rock.
1: You no take rock.
0: It don't sound right.
1: It's the two short words at the end. "Candle" has got a sort of a bounce.
0: Pebble?
1: You no take pebble!
0! cheer: YOU NO TAKE PEBBLE! Is GOOD! Is got BOUNCE!
1: You're very welcome. Could I have a pebble?
0: ...Is trap. Is very clever trap.
wait 1800

@kodotalk 3 h at=460,2539,2538
go 0 0 0
go 1 -1 -2.5
go 2 -1 2.5
prop campfire 1.2 0
pose * sit
0: I will tell you the story of the two mountains who fell in love.
1: Is it sad?
0: They stood on each side of a valley. They could see each other, but they could not touch.
2: Could they shout?
0: They were mountains. It took them a thousand years to say one word.
1: What was the word?
0: The first mountain said, "Hello".
2: And the other one?
0: She is still thinking about it. That rumbling that you hear in the night, at Sun Rock? That is her.
1: What do you think she's going to say?
wait 1800
0: My father said, "Hello." My mother said, "What time do you call this?"
wait 2000

@dryad 2
as 0 4061
go 0 0 -2 right
go 1 0.5 2 left
0: Hee hee! You smell of horse!
1: You ARE horse. From the middle.
0: I'm DEER. It's completely different. Horses are so stuck up.
1: Are you a daughter of Cenarius?
0: Granddaughter. He's got lots. He sends one card, and it goes round the whole forest.
1: What does it say?
0: "Be good, and don't eat the visitors."
1: Do you eat visitors?
0: It's not been a PROBLEM. But you do notice that he felt he had to say.
1: I think that I'll be getting along.
0: Oh, stay! It's nearly DINNER!
go 1 3 -26
0 laugh: It's NUTS! It's only NUTS! They always go!
wait 4000

@rocks 2
prop rock 0 0
go 0 0.5 -1.5 right
go 1 0.5 1.5 left
0: One of my ancestors is in this stone.
1: Which one?
0: I think that it's Great-Uncle Harn.
1: What makes you think so?
0: It's big, it's in the way, and it's never once moved to help.
1: Can you talk to him?
0: I ask him a thing, and I wait, and the answer comes up through my feet.
1: Ask him where he hid the money.
pose 0 kneel
wait 2500
0: ...He says, "what money?"
1: That's him, all right.
0: He says it was all spent on YOU, {1}.
wait 1800

@landslide 2 at=2540,461,463
prop rock -2 0
go 0 0 -1.5 right
go 1 0.5 1.5 left
0: This is Boulderslide Ravine. The kobolds roll rocks down on anybody who comes by.
1: Is that one of the rocks?
0: That's a very old one. That's from last year.
fx 0 boom
wait 600
0: And THAT'S from today.
fling 1 2 12 6
wait 2200
pose 1 dead
0: They've got a list, you know. They get ten points for a human, and fifteen for a tauren.
1: And how many did they get for me?
0: They're holding up a sign. It's a six.
1: A SIX?
0: They say that you didn't really commit to the landing.
pose 1 stand
1! : THROW ANOTHER ONE!
wait 2000
)ZONE" },

{ 405, "desolace", R"ZONE(
@graveyard 1 at=596,597,2617
beast a 4701 -1 3 left
prop bones -2 -2
pose 0 sit
0: This is where they come. The kodos. Nobody tells them. They only know that it's time, and they walk.
0: I've sat with a hundred of them. I don't do anything. I just sit, so there's somebody.
a: Hrrmmm.
0: This one pulled a wagon for thirty years. It was up and down the Gold Road. She's looking for the wagon.
0 you: I've told her that she can stop now. But I'm only an old fool with a hat. You look like someone who's been on that road. Would you pat her? So she knows that it got there.
ask 20 pat
yes
a: ...Hrrm.
pose a sleep
wait 2500
0: There. That's it. You got there, old girl. It all got there.
0: There was this on her harness. It's a driver's penny. It's for luck on the road.
coins 90
no
0: No. It's not for everybody. I'll tell her again in a minute.
then
wait 2500

@centaurs 2 at=606,604,609,602
as 0 4649
as 1 4640
go 0 0 -2.5 right
go 1 0 2.5 left
0: Gelkis is the first clan! We have honored Mother Theradras since the dawn!
1: Magram is the STRONGEST clan! Magram needs no mother!
0: EVERYBODY needs a mother!
1: Who did you kill today?
0: I killed five Magram. Who did YOU kill?
1: I killed five Gelkis. There was a stranger who helped.
0: ...Was he small? With a big bag?
1: He was helping US.
0: He was helping US!
wait 1500
1: What did he get from you?
0: He got a very good shield. And from you?
1: ...He asked what sort of shield WE had.
0: {1}, I think that we have been SHOPPED.
wait 2000

@hyena 2
beast a 4688 -2 -3 right
beast b 4688 -2 3 left
go 0 0 -1 right
go 1 0 1 left
0: So this tauren walks into an inn, and the innkeeper says, "why the long face?"
a laugh: Hee hee hee hee hee!
b laugh: Hee hee hee!
1: They LIKED that.
0: I've been telling that joke for twenty years, and I've never had a laugh that good.
1: They're hyenas, {0}.
0: They're a good CROWD. Two kobolds go into a mine...
a laugh: Hee hee hee!
0: I haven't got to the funny part!
1: I think the funny part is that we're lost, and we're out of water.
b laugh: HEE HEE HEE HEE!
0: Oh, they're saying it's all in the TIMING.
wait 2000

@naga 2 at=598,2405,2406,2408,2324,2404
as 0 4711
go 0 -0.5 -1.5
go 1 1 2 left
0: Sssurface dweller. You ssstand upon the beach of the Ssslitherblade.
1: Would you mind ssstepping off my towel?
0: ...Do you MOCK me?
1: No! No, I've got a loose tooth. It's sssince Tuesday.
0: Oh. I am sssorry. That mussst be sssore.
1: It isss. It's hard to sssay thingsss.
0: You ssshould sssee sssomebody.
1: There's a goblin, in Shadowprey, but he asssks for sssix sssilver.
0: SSSIX? For one tooth? That'sss ssscandalousss!
1: That'sss what I sssaid!
wait 1500
0: ...Take the beach. I will ssstand in the sssea for a bit.
wait 2000

@cult 2 at=599,603,2198,607
as 0 4665
go 0 0 -2 right
go 1 0 2.5 left
0: So I asked them for the power to DESTROY, and they gave me a robe. And then they gave me a broom.
1: A broom?
0: It's for the summoning circle. You've got to sweep it BEFORE. If there's a hair in it, the demon comes out with the hair.
1: And how's the destroying?
0: There's a waiting list. I did a wall in the spring.
1: What did your mother say?
0: She says at least I'm in out of the sun. What are you up to?
1: I'm an adventurer. I collect paws.
0: What do you do with them?
1: I give them to a man.
wait 1500
0: ...Is there a robe?
1: There's sometimes a hat.
0: I could do with a hat.
wait 1800

@bonesvalley 2 at=2657,607,608
prop skull 1 0
prop bones -1 2
go 0 0 -1.5 right
go 1 0 1.5 left
0: There was a great battle here, and there's a hundred ghosts. They're harmless, if you say the right words.
1: And what are the right words?
0: "Honored dead, we mean no harm."
1: That's easy enough. Honored bread, we mean no ham.
beast a 11560 -2 0 front
0: {1}. What did you say?
1: I said the words.
a: ...Did somebody say ham?
0: No! No ham! We MEANT no harm!
a: You've no ham, and you come up here and you MENTION it? Six hundred years, I've been dead!
1: I've got some bread.
a: ...What sort?
wait 2000

@infernal 2 at=602,599,2198
go 0 0 -1 away
go 1 0.5 2 left
0: I'm a little bit worried about that green star.
1: It's pretty.
0: It was smaller when I started the sentence.
1: They say that you can wish on them.
0: They also say they've got arms.
fx 1 flash
beast a 4676 -2.5 0 front
fx a boom
fling 0 2 -10 6
fling 1 2 11 6
wait 2200
a! : GRAAAAAAH!
pose 0 dead
1: ...I wished for company.
run 1 3 30
wait 600
pose 0 stand
run 0 3 -30
run a 2 20
0! : NEXT TIME WISH FOR A SANDWICH!
wait 4500

@vulture 1
beast a 4692 -1 2.5 left
prop bones 0 3
go 0 0 0
look 0 a
0: I'll tell you why there's so many vultures in Desolace. They're the only ones that like the food.
0: I came out here to find myself. I walked for nine days. And there I was, in the Valley of Bones, under a rock.
0: I'd got sunburn. I said to myself, "what are you doing here?" And I said, "I thought that YOU knew."
a: Krrk.
0: So we had a good long talk, me and me. He's a bit of a moaner.
0: We agreed to go separate ways. He went left. I've not seen him since.
wait 1500
0 you: He's about my height. If you meet him, tell him I've got the good hat.
go 0 -4 22
wait 4000

@shadowprey 2 h at=2408,598
go 0 0 0 away
go 1 0 2 away
keep 0 fish
prop barrel -0.5 -1.5
1: You got anything, mon?
0: I be havin' a bite all mornin'. It be a big one. It be pullin' very slow.
1: How slow?
0: I been walkin' backwards since breakfast.
wait 1000
1: {0}. Dat line be goin' round da back of da hut.
0: And?
1: And ya got it hooked on ya own trousers.
wait 1500
keep 0 none
0: ...So I be da fish.
1: Ya be da fish, mon.
0: What do I be weighin'?
1 laugh: Ya be da biggest one we had all year!
0 cheer: I be puttin' dat on da WALL!
wait 1800

@demonhunter 2 at=608,603,2404,2405
go 0 0 -1.5 right
go 1 0.5 2 left
0: I've burned out my own eyes, so that I can see the demons among us. I see only the truth, now.
1: How does it work?
0: I see the fel in a man. It's like green fire. And you, friend, have none.
1: That's good to know. I'm over here, though.
0: ...I knew that.
1: That's a cactus.
0: There's fel in that cactus.
1: And what do you do about the stairs?
0: I'd sooner not talk about the stairs.
1: {0}, have you ever thought of a dog?
0: It was a dog that I was talking to, before you came.
1: That was a basilisk.
wait 1200
0: He was very quiet, for a dog.
wait 1800
)ZONE" },

    };
    return texts;
}
}
