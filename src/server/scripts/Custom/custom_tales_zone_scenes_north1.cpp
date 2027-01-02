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

// Ten scenes for each zone: Alterac, Hinterlands, Tirisfal, Silverpine, Western
// Plaguelands.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsNorth1()
{
    static std::vector<ZoneText> const texts =
    {

{ 36, "alterac", R"ZONE(
@customs 1 at=281,282,280
prop table 0.9 0
prop banner 0 2
0: Halt! This is the border of the Kingdom of Alterac. Papers, please.
0: Yes, I know it fell. I know there's an ogre in the throne room. Nobody has told me to stop.
0: The king sold us to the Horde for a promise. I sold nobody anything. I stamp things.
0 you: Anything to declare? Nod if you've got something, and we'll do it properly. It's been nineteen years.
ask 18
yes
do 0 talk
0: One traveler. One pair of boots. One honest face. That's all in order!
0: There's a refund due on the face. Welcome to Alterac, citizen.
coins 90
no
0: Nothing to declare. Good, good. That's what the king said, too.
then
do 0 salute
wait 1500

@lesson 3 at=3486,284
go 0 0 0
go 1 1 -2.5 left
go 2 1 2.5 right
0: Welcome to Ravenholdt. First lesson, stealth. You are a shadow. You are a whisper. Vanish!
fx 1 smoke
hide 1
wait 800
0: Excellent, {1}! Where is he? Nobody knows! {2}, now you!
2: I'm gone.
0: You've only shut your eyes, {2}.
2: I can't see anybody.
0: {1}, show {2} how it's done. {1}?
wait 1800
0: {1}, you can come out now.
2: He's very good, isn't he?
0: ...Where's my purse?
wait 1000
show 1
fx 1 smoke
1: You did say that it was the FIRST lesson.
wait 1500

@ogreking 3
as 0 2252
as 1 2253
as 2 2287
size 2 1.15
go 0 0 -2.5 right
go 1 0 2.5 left
go 2 -3 0 front
prop bucket 0 0
0: Me king of Alterac! Me has castle!
1: No, ME king! Me has CROWN!
0: That am bucket.
1: Bucket AM crown. It go on head.
2: King is who hit hardest.
hit 1 0
wait 700
hit 0 1
wait 700
2: King is who me hit LEAST.
hit 2 0
wait 600
hit 2 1
wait 900
pose 0 sleep
pose 1 sleep
2: ...Now me is king. Hm. Quiet. Who me boss about?
wait 1500
2: Get up. King is lonely.
wait 1800

@knitting 1
beast a 2250 -5 24 left
pose 0 sit
0: Knit one, purl one. This is pure yeti, this is. You just comb it off the trees up by the caves.
go a -1 3
wait 3200
0: It'll be a jumper. It's for my nephew. It'll keep out anything.
a: HRRRM.
0: ...You're missing a good bit off the back there, dear.
a: Hrm.
0: It's all off the one yeti, isn't it. I did think that it matched.
a: BRRRR.
pose 0 stand
0: Oh, you poor thing! Arms up. Come on, arms UP.
do 0 loot
wait 1500
0 clap: Look at you! It FITS! My nephew can have a hat.
keep a dance
wait 4000

@crater 1 at=279,281,278
go 0 0 0 away
0: There was a city here. Right HERE. Dalaran. Towers, fountains, a lovely cheese shop.
0: I ran a wine cellar under the cheese shop. I went down for a bottle of red, and the whole place shook, and I came back up the stairs.
0: And there weren't any more stairs. There was just SKY.
look 0 you
0: They took the city, and they left the cellar. I've still got the customer's change.
0 you: I've been too frightened to ask anybody. Which way did it go? Could you point?
ask 20 point
yes
0: UP? ...It went UP?
look 0 away
wait 1500
0 laugh: Well, of course I couldn't find it! I've been looking in Hillsbrad! Here. This was table six's.
give 2723 Bottle of Pinot Noir
no
0: No. Nobody likes to say. It's like when your cat's been sent to live on a farm.
then
wait 1800

@recruiters 3
as 0 14284
as 1 14285
go 0 0 -3 right
go 1 0 3 left
go 2 2.5 0 away
0: Fight for the Stormpike in Alterac Valley! Three hundred years of honor! You get a tabard!
1: Fight for the Frostwolf! That tabard ITCHES!
2: What's it about, this war?
0: They're on our mountain.
1: They're on OUR mountain.
2: What's up there?
0: Snow, mostly. There's a dwarf in a bunker.
1: We've got an orc in a hut. And a very big tree man who walks into your base.
2: And which side gives you a ride?
0: A RAM!
1: A WOLF!
2: Could I just have the ride?
0: ...That's why everybody's really there.
1: Nobody has looked at the map since the winter.
wait 1500

@avalanche 3
go 0 0 0 away
go 1 -2 -3 away
go 2 1 3 away
0: Shh! Keep your voices down. The whole side of that mountain's waiting for an excuse.
1: How loud is too loud?
0: A cough could do it. A SNEEZE could do it. My cousin laughed up here in the spring.
2: What was funny?
0: We never found out.
1: Is that {NAME} over there?
2! cheer: {NAME}! HEY! OVER HERE!
wait 1200
0: {2}.
wait 1200
fx 0 boom
fling 2 2 12 6
fling 1 2 -12 6
wait 2200
pose 1 dead
pose 2 dead
0: ...Well, that's what my cousin's wife said. "It was worth it, he's got such a lovely laugh."
wait 2000

@gallows 2 at=1357,281,283
ghost 0
go 0 0 -2 right
go 1 0 2.5 left
0: They hanged me at Gallows' Corner. For a ham.
1: That's hard. Did you take it?
0: I never touched it! I said so right up to the drop. "It wasn't me! Ask the brother-in-law!"
1: ...And what was the brother-in-law called?
0: Edric. Edric the cooper.
1: My grandfather was called Edric. He was a cooper. He used to cry every time we had ham.
wait 1500
0: Did he.
1: He'd never say why. He left it in his will, that somebody was to come up here and say sorry. We thought that he'd gone soft.
1 bow: I'm sorry. From Edric. And all of us.
0: Was it a good ham?
1: He said it tasted of nothing.
0 laugh: HA! ...Good. That'll do. That'll do nicely.
fx 0 arrive
hide 0
wait 2500

@turtle 2
beast a 2408 -1 -5 right
go 0 1 -2 right
go 1 1 3 left
go a -1 -4
0: Nobody move. He's crossing.
1: How long has he been crossing?
0: Since Tuesday.
1: We could pick him up and carry him.
0: I did that on Wednesday. He walked back, and started again.
go a -1 -2.5
1: Where's he going?
0: To the lake. The lake's over there.
1: {0}. The lake's the other way. It's behind him.
wait 1500
0: ...Has anyone told HIM?
1: You tell him. You've got to know him.
0: I can't. Look at his face. He thinks he's nearly there.
wait 2500

@dawnduel 2
go 0 0 -4 right
go 1 0 4 left
draw *
0: You insulted my family, sir!
1: And you insulted mine!
0: My father challenged your father on this spot!
1: And your grandfather shot my grandfather's HAT!
0: So now we finish it!
1: What was it about?
0: It was about... your great-grandmother said something about a pie.
1: She said it was nice. I've got the letter. "Thank her for the nice pie."
0: We were told she said "the MICE pie".
wait 1800
sheathe *
1: How many's that, over the years?
0: Eleven. And the hat.
1: ...Was it a nice pie?
0: I've got the recipe. Come on. We've an hour till breakfast.
go * -4 26
wait 4500
)ZONE" },

{ 47, "hinter", R"ZONE(
@owlbeast 1
beast a 2928 -1 3 left 0.5
beast b 2929 -6 24 left
0: I found an egg in the gryphon nest, and I've hatched it. He's going to be the finest gryphon in the Hinterlands.
a: Hoo.
0: He's got the feathers. He's got the beak. The wings are a bit slow in coming.
a: Hoo?
0: He's got hands. I thought that was unusual. I've written to Aerie Peak about the hands.
go b -3 3.5
wait 3000
b! : HOOOOOOO!
0: ...And that'd be Mum.
0: He's been eating very well, madam. He's had his greens. He knows four words.
a: Hoo! Hoo.
b: Hoo.
0: She says that I can come on Sundays.
go b -7 24
go a -6 22
0 wave: Wrap up warm!
wait 4500

@drunkflyer 2 a
beast a 2657 -1 0 front
go 0 1 -3 right
go 1 1 3 left
0: I'm FINE. I've had two. I've flown this bird home from every wedding in Aerie Peak.
1: You've just saluted a bush.
0: That was an officer! Right, lad. Down. I'm getting on.
a! : SKREEE!
0: He says I'm fine.
1: He's sitting on the saddle, {0}. He's sat on it so you can't have it.
0: He's my BIRD!
1: He's the one of you that's sober.
go 0 -0.5 -1.2 right
wait 800
hit a 0
wait 500
fling 0 2 -9 4
wait 2000
pose 0 sleep
1: Good lad. I'll get the blanket. Same as Tuesday.
wait 1800

@stairs 3 at=354,353,352,1886
go 0 0 0
go 1 -2 -2.5
go 2 -4 2
0: Is this... is this the top?
1: This is... the bottom. That up there... is Jintha'Alor.
0: How many... stairs?
1: They built it... on purpose. Trolls. You want to see the priest... you've got to MEAN it.
2: I've been up.
0: What's... there?
2: More trolls. And a cage with an axe-man on top of it. And a lovely view of the stairs.
1: And was it... worth it?
2: I got to the top, and I'd left the key in the boat.
pose 2 sit
pose 1 sit
pose 0 sit
0: We could shout.
1! roar: OI! TROLLS! COME DOWN HERE!
wait 2000
2: ...They say we've got to go up.
wait 1800

@lardlunch 2 h at=3317,307
go 1 0.8 2.5 left
0: Somebody has taken Lard's lunch. There will be no swimming, no dancing, and no war until it is found.
1: What was in it?
0: It was a whole one of everything.
1: And where did he see it last?
0: On the beach. He put it down to look at a bird. He says there was a turtle, looking innocent.
1: How does a turtle look innocent?
0: That's what I said. They don't. They look GUILTY. So if there was one looking innocent, it was up to something.
beast a 2505 -2 14 left
go a -2 3
wait 3000
1: {0}. That turtle's got a napkin on.
0! : GET THE TURTLE!
run a -4 26
wait 400
run * -4 23
wait 4500

@sleepers 3 at=356,355,351
go 0 0 -2.5 right
go 1 0 2.5 left
go 2 -2 0 front
0: They say that the Great Tree at Seradane is a door into the Emerald Dream. You only have to stand near it, and...
pose 0 sleep
1: {0}? ...He's gone. In the middle of a sentence. It's the dream, it leaks. What you have to do is keep talking, and never...
pose 1 sleep
2: Oh no. Oh no, no. I'm all right if I walk about. I'm all right. I'm just going to sit down and be all right.
pose 2 sit
2 you: Quick, {name}! Clap! Clap your hands! It's loud noises that do it, clap before I...
pose 2 sleep
ask 20 clap
yes
pose 0 stand
pose 1 stand
pose 2 stand
0: ...you could fall asleep.
1: ...stop.
2: You've just saved the lot of us. We've been here since harvest, by the look of my beard.
give 2459 Swiftness Potion
no
wait 1200
0: Moo.
then
wait 2000

@howl 2
beast a 2925 -5 -18 right
beast b 2925 -5 18 left
go 0 0 -1
go 1 -0.5 1.5
0: The silvermane wolves have a whole language. I've learned it. Listen. AWOOOO!
wait 1200
a: Awoooo.
1: What did you say?
0: I said "I am the moon's own child, and I run alone."
b: Awooo. Awoo.
1: And what did they say?
0: They say "who is that?" No, hold on. They say "WHERE is that?"
1: That's not the same thing.
0: AWOOO!
1: What was that?
0: I said, "by the big rock, near the lake, in the brown boots".
1: {0}.
go a -2 -4
go b -2 4
wait 2500
0: They say, "what size?"
run * 2 30
wait 300
run a 1 26
run b 0 28
wait 4500

@cliffdive 2 at=307,3317,350,348
go 0 0 0
go 1 0 3 left
0: I have sewn together eleven cloaks. I've made a harness. I'm going to fly down off the cliffs like a gryphon.
1: Has it been tested?
0: I threw a melon off in it.
1: And?
0: It was a very happy melon, until the end.
1: {0}, don't.
0: Stand back. One... two...
fling 0 2 9 14
wait 1000
0! : IT WORKS! IT WOOOORKS!
wait 1500
pose 0 dead
1: ...Was that the bit with the melon?
0: No. That was better than the melon. Nine cloaks would have been about right.
pose 0 stand
1: I'll go and get some more melons.
wait 1500

@picnic 2
beast a 2505 0 0 left 1.4
go 0 0 -2.2 right
go 1 0 2.2 left
pose 0 sit
pose 1 sit
0: What a lovely spot. And somebody's left a table.
1: It's a bit lumpy. Pass the bread.
0: The cheese has moved.
1: Cheese doesn't move.
go a -1.2 0
wait 1500
0: Then we've moved.
1: I'm sitting down, {0}. I haven't moved.
go a -3 0
wait 1500
0: {1}, the TABLE'S leaving.
1: Has it still got the pie on it?
go a -7 10
pose 0 stand
pose 1 stand
0: Excuse me! EXCUSE ME! Waiter!
go 0 -6 8
go 1 -6 12
wait 4500

@archer 2 at=350,356,349
as 0 2694
go 0 0 -6 right
go 1 0 5 left
prop tree 0 7.5
0: The apple is on your head. The wind's in the west. A ranger of Quel'Danil does not miss.
1: You said that yesterday about the cow.
0: The cow MOVED.
1: It was painted on a barn.
0: Hold still. Breathe out. Think of something calm.
1: I'm thinking about the cow.
do 0 throw
fx 0 shot
wait 900
pose 1 dead
wait 1500
0: {1}? {1}! Say something!
1: ...Did you hit the apple?
0: I hit the tree.
1: Then why am I lying down?
0: I don't know! You just went!
1: I wanted to see if you'd be sorry. ...You waited a whole second and a half, {0}.
wait 2000

@trollsaint 1
as 0 2640
prop skull 0.8 1
prop candle 0.8 -1
0: Hakkar, da Soulflayer, hear me! I be callin' ya from da blood and da bone! Come forth!
wait 2000
0: Nothin'. He be busy. Da last three times I be gettin' a voice dat say, "da god ya be tryin' to reach is not here".
0: I be doin' it right! I got da candle! I got da skull! Dat is my uncle's skull, he be wantin' it back!
0 you: Maybe it need two. Ya just kneel dere and ya be quiet. Ya don't got to mean it. Kneel!
ask 18 kneel
yes
sky doom 7
fx 0 lightning
wait 1800
0: ...Somebody be dere.
0: He say, he be lookin' for da OTHER troll. He say sorry for da lightnin'. He say give ya dis.
coins 110
0 cheer: A GOD be sorry to ME!
no
0: Ya be right. My mama say, don't be callin' a god if ya got nothin' to say to him.
then
wait 1500
)ZONE" },

{ 85, "tirisfal", R"ZONE(
@newrisen 2
as 0 1501
prop grave -1.5 -1.5
pose 0 sleep
go 1 0 2.5 left
1: Up you get. Mind your head. No, mind it. It's loose.
pose 0 stand
0: Where am I?
1: Tirisfal. You've been dead. It's a few years now.
0: I had a shop.
1: It's a hole. There's a very nice spider in it.
0: I had a wife. She'll be worried.
1: What was her name?
0: Agnes.
1: Agnes! Red hair? Talks a lot?
0: That's her!
1: She's been up since the spring. She's been sitting by that grave every day, saying "he always did sleep in".
0! : AGNES! AGNES! I'M UP!
run 0 -4 28
1: Left at the gallows! ...He left his foot.
wait 4000

@zealot 3
as 1 19178
as 2 19178
as 0 1537
go 0 -1 0 front
go 1 1.5 -2 away
go 2 1.5 2 away
0: Brothers! The undead are EVERYWHERE! They walk among us! They may be standing beside you NOW!
look 1 2
look 2 1
1: Is it you?
2: I don't think so. Is it you?
0: You will know them by the smell!
1: ...I work with fish.
2: That's what I was going to say.
0: You will know them by their cold, dead hands!
do 1 shy
2: It's a cold morning.
0: The Scarlet Crusade shall BURN them, every one! Who is with me?
1: I've got to go and see a man about a thing.
2: I'm with him. I'm holding his arm.
1: You ARE holding my arm.
2: It came off when you waved.
wait 1500

@procession 1 at=153,161,160
as 0 3617
ghost 0
prop flower 1 -1.5
prop flower 1 1.5
prop flower 2 -0.5
0: Is he here yet? I've been keeping this place since dawn, I wanted to be at the front.
0: The prince is coming home! Arthas! They say that he's beaten it, the plague, all of it. Listen to those bells!
0: I've got petals. Everybody has petals. You've never seen so many petals.
0 you: You'll cheer, won't you, when he comes past? He's had such a hard time of it. He'll want to know that we love him. Cheer!
ask 20 cheer
yes
0! cheer: WELCOME HOME, ARTHAS! WELCOME HOME!
wait 1800
0: He didn't look up. He had his hood on. He looked so cold.
0: ...I'm sure it's going to be all right. Here, I shan't be needing it. I'll be going to the feast.
coins 45
no
0: No, you're right, he's not here yet. It's only the crows. I'll keep the place.
then
wait 1500
hide 0
wait 1500

@pumpkins 2
as 0 19178
as 1 19178
go 0 0 -2.5 right
go 1 0 2.5 left
prop pumpkin 0 -1
prop pumpkin 0 1
0: Mine's the bigger pumpkin.
1: Mine has the better color.
0: Yours is GRAY.
1: It's Tirisfal! It's the soil. You should see my carrots, they scream.
0: We'll need a judge. Somebody with a mouth.
0 you: You there. You can still taste things. Come and choose one, and you can keep it. Nod and we'll cut you a piece.
ask 18
yes
1: They took it from the middle! They took a bit of BOTH!
0: That's diplomacy. We haven't had that here since the king.
give 4656 Small Pumpkin
no
0: They don't fancy it.
1: It's because yours hummed.
then
wait 1500

@partswap 2
as 1 19178
as 0 1525
go 0 0 -1.5 right
go 1 0 1.5 left
0: I'll swap you an arm for a knee.
1: What's wrong with the arm?
0: Nothing! One owner. She was a pianist.
1: This knee's from a guardsman. It's been to Stratholme.
0: And did it come BACK from Stratholme?
1: That's how I've got it.
0: Hm. Would you throw in an ear?
1: I've only got lefts.
0: I've got two rights! We could have a PAIR each!
1: {0}, I've known you for six years, and I've never seen anyone so happy about an ear.
0: I've been hearing everything from one side. I thought that the whole world was over THERE.
wait 1500

@graverob 2
as 1 19178
as 0 1941
prop earth 0 0
prop grave -1.5 0
go 0 0 -1 right
go 1 0 4 left
keep 0 mine
1: Good evening. Is that grave taken?
0: Grrr. Rot Hide dig. Rot Hide find SHINY.
1: And what does it say on the stone?
keep 0 none
0: Say... "{1}. Beloved. Asleep."
1: That's me.
0: ...You not asleep.
1: I went out for a walk.
0: You want ring back?
1: No, you keep it. I never liked it. It was his mother's. But there's a good pair of boots in there, somewhere down by the end.
0: These?
1: Oh, you ARE a clever boy. I've had wet feet since I died.
wait 1500

@family 3 at=157,165,168,159
as 0 1525
as 1 1526
as 2 1530
prop table 0 0
go 0 0 -2 right
go 1 0 2 left
go 2 -2 0 front
0: This is nice. All the family, sitting down together.
1: I'm not talking to her.
2: I'm not talking to HIM.
0: You've not talked since the plague.
1: She ate my leg!
2: I was HUNGRY! I was a mindless ghoul! I've said that I was sorry!
1: You had seconds!
0: Your mother and I didn't bring you both back from the grave so you could fight at the table.
2: ...It was a good leg, {1}.
1: Was it?
2: Everybody said so.
1: ...You could have SAID.
0: There. Who wants the last finger?
wait 1800

@zeppelin 2
go 0 0 -2 right
go 1 0 -16
0: There's the zeppelin from Durotar. It's very smooth nowadays. You go up the tower, you wait, and it takes you gently down to the...
fling 1 0 2 16
wait 2600
pose 1 dead
0: ...Good morning.
1: I thought that was my stop.
0: The stop's the one with the tower.
1: It slowed down.
0: It was turning.
pose 1 stand
1: There was a goblin who said "mind the gap". I said, "what gap?"
0: What was his answer?
1: He said "that one", and his voice got further away.
wait 1500

@fetch 1
as 0 19178
beast a 1548 1 3 left
go 0 0 0
0: Who's a good boy? Who's a good, rotten, horrible boy? Do you want the stick?
a: Grrrruff!
0: I haven't got a stick. There aren't any trees with their own sticks left. Hold on.
do 0 loot
wait 1200
0: There you go. That's my second-best hand. Fetch!
do 0 throw
run a 0 -14
wait 2500
run a 0 2
wait 2200
0: Good BOY! He's brought it ba... that's not mine.
a: Ruff!
0: That's got a ring on it. That's a BISHOP'S.
0: ...Where did you get a bishop, boy? Show me. Show Daddy where the bishop is.
run a -3 24
run 0 -3 21
wait 4500

@batlesson 2
beast a 1512 -1 2 left
beast b 1513 -1 3 left
go 0 0 0
go 1 1 -3 right
0: The duskbat finds its way by shouting. It shouts at a tree, and the shout comes back, and it knows that there's a tree.
1: Show me.
0: Shut my eyes, and off I go. HELLO!
go 0 2 0
wait 700
0: HELLO! I'm not hitting anything!
go 0 2 -2
wait 900
hit 0 1
wait 700
1: OW!
0: HELLO! There's something here. It's about your height. It's shouting back!
1: It's ME!
0: It works! I could do this all the way to Brill!
go 0 -3 16
0: HELLO! HELLO! ...Ow. Hello, tree.
wait 4500
)ZONE" },

{ 130, "silverpine", R"ZONE(
@pyrewood 2
as 0 1891
0: You're welcome in Pyrewood, stranger. We're ordinary people. We have our supper, and we go to bed before dark.
1: Why before dark?
0: No reason. What time is it?
sky dusk 30
1: It's getting late, now you ask.
0: Ah. Then I'll say sorry now. I won't be able to later. I'm told that I get a bit short with people.
1: Sorry for what?
0: The door. The sofa. Possibly your left leg. We do pay for the furniture.
fx 0 change
as 0 1892
0! roar: GRAAAAAWR!
run 1 2 28
wait 600
run 0 1 24
0: SORRYYYYYY!
wait 4500

@son 2
go 0 0 -1
go 1 0 1.5
beast a 2529 -12 -22 right
0: Everybody who grew up round here knows it. You're picking herbs. You're minding your own business. It's a lovely day.
go a -8 20
1: And what happens?
0: And then it goes quiet. And you look at the road, and there's something on it. It's tall. It's got a red skull over its head.
1: A red skull?
0: I can't explain it. You just SEE it. A Son of Arugal.
wait 3000
1: {0}? Is it anything like that?
look 0 away
wait 1500
0: Pick up your herbs, {1}. Slowly.
1: I was twelve the last time. I thought I'd imagined it.
0: We ALL thought that we'd imagined it. Walk.
go * 2 -26
wait 4500

@batride 2 h at=228,229,226
beast a 1554 0 2 left 1.2
go 0 0 -1.5 right
go 1 1.5 4 left
1: Just sit on the bat. It knows where the Undercity is.
0: It hasn't got a saddle.
1: No.
0: It hasn't got any eyes.
1: It doesn't need them. It does it with its ears. Just don't scream, it can't tell you from a wall.
go 0 0 1 right
0: What do I hold on to?
1: Hope. Hup, Gladys!
fling 0 -3 14 13
go a -3 16
wait 500
0! : AAAAAAAAAAAH!
wait 2200
pose 0 dead
1: He screamed. They always scream. Good girl, Gladys, you found the wall.
wait 2000

@wall 1 at=230,306,232
go 0 0 0 away
do 0 punch
wait 800
do 0 punch
0: Hello? Is there anybody in?
wait 1600
0: My brother went in the day they shut the Greymane Wall. He said it was only for a week or two.
0: So every year I come and I knock, and I tell him the news. I don't know if it goes through. It's a thick wall.
look 0 you
0: You've got better hands than me. Would you clap? Loud as you can. Twice. That was our knock, when we were boys.
ask 20 clap
yes
look 0 away
wait 2500
fx 0 shot
wait 1300
fx 0 shot
wait 1600
0! : THAT'S TWO! THAT'S TWO! THAT'S OUR KNOCK!
0 cry: He's in. He's IN there. Here, please, take it. It was for his birthday. I'll have to get him something taller.
coins 55
no
0: It doesn't matter. He was always late to the door.
then
wait 2000

@polymorph 3
as 0 1867
go 0 0 -4 right
go 1 0 3 left
go 2 -2 0 front
0: I've passed my second year at Ambermill, and I'll show you. Polymorph! It's very safe.
1: What will I turn into?
0: A sheep.
do 0 cast
wait 1200
fx 1 change
as 1 620
1: Cluck!
2: That's a chicken, {0}.
0: I'll just put him back.
do 0 cast
wait 1200
fx 1 change
as 1 1765
1: Grrrr.
2: And what's that?
0: That's... a worg. Good worg. {1}, it's me! Remember who your friends are!
1: I DO remember. You're the one who turned me into a chicken.
run 0 2 -28
wait 400
run 1 1 -25
2: He got the voice right, though!
wait 4500

@ferry 2 at=237,232,305,228
go 0 0 0 away
go 1 1.6 0 away
0: Is this the queue for the ferry?
1: You're behind me.
0: How long have you been waiting?
1: What year is it?
0: I don't think there's a ferry. There's some wood in the water.
1: That's it. That's the ferry. They're mending it.
0: There's a tree growing through it.
1: It's very old work. They don't rush.
0: ...I could walk round the lake.
1: You could. And then you'd lose your place.
wait 1500
0: How's the food?
1: A man comes by with a fish. Then he walks away, and it's the same fish.
0: I'll give it until Thursday.
wait 1800

@password 3
go 0 0 0
go 1 -3 -14 right
go 2 0 3 left
0: Psst. You. "The moon is red over the Sepulcher."
2: No it isn't.
0: You're supposed to say, "then the crows will dine at dawn".
2: Will they?
0: So you're NOT my contact. Forget that I spoke. Forget the plans. Forget the poison in the well at Ambermill.
2: There's poison in the well at Ambermill?
0: How do you KNOW about that?
go 1 0 -2.5 right
wait 2500
1: "The moon is red over the Sepulcher."
2: "Then the crows will dine at dawn."
1: Good. Here's the gold.
2: Thank you very much.
go 1 -3 -20
go 2 -3 20
0: ...I've been in the Deathstalkers for eight YEARS.
wait 4000

@hideseek 1
go 0 0 0
prop haybale 0 -2
prop tree -2 2.5
beast a 3617 -3 3.5 left 0.6
0: Ninety-eight. Ninety-nine. A hundred! Ready or not, here I come!
0: My sister always hid by the old tree. She'd giggle. I'd pretend that I couldn't hear it.
0: Is she behind the hay? No! Is she in the ditch? No!
0: That was the day the plague came up the road. They took me off in a cart before I'd found her.
0 you: Is she there? I can't look. I'm old now, and I never could look. If you can see her, wave to her. Just so she knows that it's over, and she's won.
ask 20 wave
yes
a cheer: I WON! I WON! You took AGES!
0 laugh: You did, Poppy. You won. You were the best there ever was.
fx a arrive
gone a
0: Thank you. That's hers, she'd want the winner's friend to have it.
coins 60
no
0: No? I'll count again. I don't mind. Ninety-eight...
then
wait 2000

@puppy 2
beast a 1765 -0.5 2.5 left 0.4
go 0 0 0
go 1 1 -2.5 right
0: I've got a puppy! He followed me all the way from the Sepulcher!
1: That's a worg.
0: He's tiny!
1: What have you been feeding him?
0: Just scraps. Just a bit of bear.
do 0 throw
wait 800
size a 0.8
a: Ruff.
1: He's bigger than he was.
0: He's growing into his paws. Who's a hungry boy? That's the rest of the bear.
do 0 throw
wait 800
size a 1.4
a: RUFF.
1: {0}. I think he wants to go for a walk.
0: Why do you say that?
1: He's got the lead in his mouth, and it's tied to YOU.
run a -3 26
run 0 -3 22
0! : HEEL! HEEEEEL!
wait 4500

@bush 2
beast a 1953 -5 0 front
go 0 0 -1.5 right
go 1 0 1.5 left
0: Don't look round. I think that bush is following us.
1: Bushes don't follow people.
go a -3.5 0
wait 1200
0: It was by the lake this morning. It was by the farm at noon.
1: It's a different bush.
0: It's got my HAT on, {1}. I lost that hat at the lake.
go a -2 0
wait 1000
1: Ask it what it wants.
0: YOU ask it.
1: Excuse me. Bush. What do you want?
a: ...Rustle.
0: It says, "rustle".
1: Maybe it's lonely.
a: ...Hat itches.
run * 2 -28
wait 1500
a: ...Hat itches.
wait 3500
)ZONE" },

{ 28, "westplague", R"ZONE(
@barov 2
as 0 11022
as 1 11023
go 0 0 -2.5 right
go 1 0 2.5 left
0: I am Alexi Barov, and Caer Darrow is MINE! And Brill! And Tarren Mill! And Southshore!
1: I am Weldon Barov, and I've got the deeds! It's MINE!
0: You were cut out of the will!
1: YOU were cut out of the FAMILY. You're DEAD!
0: So's Father, and he's still got the good bedroom!
1: I had a lovely letter from the ghost of our butler. He says you've been wearing my slippers.
0: They were in MY crypt!
draw *
hit 0 1
wait 700
hit 1 0
wait 900
0: There's nothing left but a school for necromancers and a hole with eggs in.
1: It's the PRINCIPLE, Alexi!
0: ...Did he really say slippers?
1: He said you shuffle.
wait 1800

@lumber 2
as 0 1884
prop tree -1.5 0
go 0 0 -1.8 away
go 1 0.5 2 left
keep 0 chop
0: Another one. In the name of the Light. This tree was UNDEAD.
1: It had leaves on.
0: That's how they hide it. Did you hear it creak? That was a confession.
1: How many have you done?
0: Four hundred. The High General says it's a forest, I say it's a CONSPIRACY.
keep 0 none
1: And what does the Scarlet Crusade do with the wood?
0: We make the barracks.
1: So you sleep inside them.
wait 2000
0: ...Nobody has ever put it to me like that.
1: I'd be off to bed. Sleep well.
go 1 -3 24
0: It's only creaking. It's only CREAKING.
wait 3500

@soup 2 at=199,200,201,202
prop cauldron 0 0
go 0 0 -1.8 right
go 1 0 2.5 left
0: Somebody has left a great big cauldron in the middle of a field. I call that neighborly.
1: It's green.
0: It's pea.
1: It's smoking, {0}. And there's a fence round it with skulls on.
0: So people won't help themselves without asking. Mm. It wants salt.
1: TELL me you didn't.
0: Only a spoon. It's a bit sharp. It's got a sort of a... hm.
wait 1000
sky strange 12
fx 0 change
as 0 1794
0: Braaaains.
1: I KNEW it. I said, "let's stop at Chillwind, they do a nice stew".
0: Braaains. ...And a pinch of salt.
run 1 2 28
go 0 0 24
wait 4500

@uther 1 at=197,3197,813
prop candle 1 -1
prop candle 1 1
pose 0 kneel
0: This is the hill. Uther the Lightbringer's. They built him a tomb, and the boy who killed him took the urn out of it.
0: He taught that boy everything. To read, and to ride, and when to put the sword away.
0: When I was a squire I dropped his hammer on his foot. He said, "well, that's the heaviest it will ever be".
0 you: I come and say the words, but they don't sound right in just the one voice. Would you kneel, and say them in your head?
ask 20 kneel
yes
wait 2500
pose 0 stand
fx 0 arrive
0: ...There. Did you feel it get warm? It was just for a moment. Like someone had opened a door in a kitchen.
0: This was his rule. "Never let a stranger kneel for nothing."
coins 120
no
0: It's all right. He never made anybody, either.
then
wait 1800

@chromie 2
as 1 10667
go 1 0 2.5 left
0: Pardon me, miss. Do you know the way out of Andorhal?
1: You asked me that yesterday. I said "left", and you went right.
0: I've never been here before.
1: No, that's what you said tomorrow. Honestly, {0}, we've done this eleven times. You say "how do you know my name?"
0: How do you know my name?
1: And I say "duck".
0: What duck?
fx 0 shot
wait 700
pose 0 dead
1: That was number three. It's all right. It doesn't stick.
fx 0 flash
pose 0 stand
0: Pardon me, miss. Do you know the way out of Andorhal?
1: LEFT. Oh, you went! You actually WENT left!
go 0 -3 24
1 cheer: TWELVE! It was twelve!
wait 4000

@sneeze 2
beast a 1816 -1 3 left
go 0 0 -2 right
go 1 2 1 left
0: He's not fierce, this grizzly. He's poorly. Look at his nose.
a: Snrrrk.
1: Is it catching?
0: The plague? Only if he sneezes on you.
a: Ah... ahh...
0: He's not going to. He's got lovely manners.
a: AHHH...
1: {0}, come away from the front of him.
a! : CHOOOO!
fx 0 smoke
fling 0 2 -11 5
wait 2200
0: ...Bless you.
1: Do you feel all right?
0: I want to go into a cave, and I want to eat some fish.
1: You ALWAYS want that.
0: Oh, good.
wait 1800

@flower 1
prop flower 0.8 0
pose 0 sit
beast a 1793 -6 20 left
0: Stop! Mind your feet. There. Do you see it?
0: That's a flower. A live one. I've planted nine hundred seeds in this soil, and that one came up this morning.
go a -0.4 1.8
wait 3000
0: No. No, no. Shoo. Go away. Please. It's the only...
a: Mmmm.
pose a kneel
wait 1800
a: ...Smells like... Sunday.
0: ...Yes. Yes, it does, doesn't it?
0 you: My mother used to say that you've got to sing to them. We can't, either of us. He's got no lungs, and I'll only cry. Would you sing to it?
ask 20 sing
yes
a: Mmm. Mmm-mmm.
0 laugh: He KNOWS it! Listen to him! Here, here, you take this. I was going to buy more seeds. But I think it's going to be all right.
coins 110
no
0: It's all right. We'll just look at it, then. Shove up, you.
then
go a -4 18
wait 2500

@class 2
as 0 1789
prop grave -2 1
prop skullcandle 0.5 -1.5
go 1 1.5 -3.5 right
0: I've got my first exam at Scholomance tonight. You've got to raise a skeleton, and make it obey. Watch.
0! cast: RISE! RISE FROM THE COLD EARTH, AND SERVE ME!
fx 0 smoke
beast a 1783 -0.5 1.5 left
a: What time is it?
0: It is the hour of your DOOM!
a: It's the middle of the night, is what it is.
1: I think you've to be a bit firmer, {0}.
0: I am your MASTER!
a: How old are you? Does your mother know you're up?
0: ...She thinks I'm at Alexia's house.
a: I'm going back to bed. And so are you, young man. Brush your teeth.
fx a smoke
gone a
0: Is that a pass?
1: It obeyed SOMEBODY.
go 0 -3 24
wait 4000

@union 3
as 0 1794
as 1 1791
as 2 1796
go 0 0 0
go 1 -1 -2.5
go 2 -1 2.5
0: This meeting of ghouls is called to order. First thing. The hours.
1: There's no hours. It's just always.
0: That's the complaint. Second. We were told that there'd be brains.
2: I've had one brain since the harvest. ONE. It was a goblin's. I was still hungry.
0: Third. The Lich King says "serve me in death". He said nothing about the WEEKENDS.
1: I want to talk about being exploded.
2: Oh, yes. Put that down. The corpse explosion.
0: They used Derek on Monday. Derek had been with us for SIX YEARS.
1: Who's going to tell the Lich King?
wait 2000
0: ...Any other business?
2: I like the new graveyard.
0: Meeting closed.
wait 1500

@door 2
prop sign 0 0
go 0 0 -1.3 front
go 1 0 1.3 front
0 you: Would you mind holding still, friend, while we put the door down?
1: It's from our house, in Lordaeron. We'd no time to take anything. So he took the door.
0: I had the key in my hand. I couldn't think what else it was for.
1: We've carried it for nine years. We stand it up at night, and we go in, and we shut it, and we say goodnight.
0: It doesn't matter that there's no walls.
1: He gets up and checks that it's locked.
0: Well, you never know.
1: And when it's all over, all we need is a house. We've got the hard part.
0: Ready? You take the end with the letterbox.
1: I always take the end with the letterbox.
wait 2000
)ZONE" },

    };
    return texts;
}
}
