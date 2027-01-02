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

// Ten scenes for each zone: Durotar, Mulgore, Barrens, Thousand Needles,
// Dustwallow Marsh, Feralas.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsKalimdor2()
{
    static std::vector<ZoneText> const texts =
    {

{ 14, "durotar", R"ZONE(
@lazypeon 2 h at=363,362,366
as 0 10556
pose 0 sleep
go 1 0.5 -2 right
1: Wake up, peon! The Warchief's wood will not chop itself!
0: Zzz.
1: I've got a stick here, with your name on it!
hit 1 0
wait 800
pose 0 stand
0: Ow! Me was dreaming. Me was Warchief.
1: Were you, now? And what did you do, as Warchief?
0: Me make everybody have a nap.
1: And who did the work?
0: Nobody! Was very quiet. Alliance come. Me say, "you look tired". Alliance have nap too.
wait 1800
1: ...So there was no war.
0: There was blanket.
1: Move over.
pose 1 sit
pose 0 sleep
wait 1000
pose 1 sleep
wait 3000

@hotred 2
go 0 0 -1.5
go 1 0 1.5
0: What color would you say that rock is?
1: Red.
0: And that one?
1: Red. It's Durotar. It's ALL red.
0: I've been sent to paint it. For the Warchief. He wants a picture for the throne room.
1: What have you done so far?
0: I've painted the whole thing red. It took me four minutes.
1: It's very like.
0: They gave me a month. And a tent.
1: ...You could put a boar in it.
0: The boars are red, {1}.
1: Then you could have put in LOTS, and nobody would ever know.
wait 1800

@makrura 2 at=393,1296,373,375,367
beast a 3103 -1 2.5 left
go 0 0 -2 right
go 1 1.5 2.5 left
0: We will fight you for this beach, makrura! Name your weapon!
a: Clack.
1: He's picked claws.
0: Very well. And I pick the AXE! Name your second!
a: Clack clack.
1: He says his second's his cousin. And his third, and his fourth. It's a big family.
0: And what are the terms?
a: Clack. Clack clack. Clack.
1: Winner gets the beach. Loser gets butter.
wait 1200
0: ...Butter?
1: He's very sure of himself.
0: I don't know whether I'm frightened or I'm hungry.
1: That's exactly what he said about you.
wait 1800

@razormane 3
as 1 3114
as 2 3111
go 0 1.5 0 left
go 1 -0.5 -2
go 2 -0.5 2
0: Is this the road to Orgrimmar?
1: We no tell. We are RAZORMANE.
2: We hate Horde. We spit on Orgrimmar.
1: We spit on it every day. You go up road, and it on the left.
2: {1}! You TELL him!
1: I tell him where we SPIT.
0: And is it far?
2: Is not far! Is half a day! And we hate every STEP!
0: Thank you, you've been ever so helpful.
1: We have NOT!
2: There is nice stream half way! You will DROWN in it! It has good shade!
wait 1800

@swimscorp 1 at=363,370,369,410
beast a 3124 0.5 2.5 left 0.5
pose 0 sit
0: I was sent to this valley to become a warrior. They said, "bring back ten scorpid tails". That was this morning.
0: I caught the first one. And he looked up at me. And he put his tail down, flat. Like a dog when you shout.
0: So I've let him go. And I've got to go back with no tails, and everybody in the Den's going to laugh.
a: Tik.
0: He's following me. He doesn't know that I'm not any good.
0 you: You've got the look of somebody who's finished. Somebody who's a real hero. Would you salute me? I'd like to see what it's like. For when I have to tell them.
ask 20 salute
yes
do 0 salute
wait 1500
0: ...That's what it's like. That's MUCH better than a tail.
0 roar: I'm going to tell them NO! Come on, Tik! Here, hero, my mother packed too many.
give 4544 Mulgore Spice Bread
no
0: No. It's all right. I haven't earned one yet. Come on, Tik.
then
go 0 -4 22
go a -4 20
wait 4000

@voljin 2 h at=368,367,393
as 0 40256
go 0 0 0 away
go 1 1 2 left
0: See dem islands out dere? Dat be da Echo Isles. Dat be HOME.
1: It's so close. Why don't you just go back?
0: Dere was a witch doctor. Zalazane. He take our people's heads, and he make dem dance. Our own cousins.
1: So you just have to look at it, every day?
0: When da wind come from da east, I can smell my mama's garden. She been dead twelve years. Da garden don't know it.
1: ...One day we'll get it back for you.
0: Ya sure?
1: It's what we DO. We're the Horde. We're a lot of people with nowhere to go, and a big axe.
0 laugh: Ha! Dat should be on da banner, mon.
wait 1800

@zeplate 1 h at=362,366,817,369
go 0 -6 -12 right
0! : HOLD THE ZEPPELIN! HOLD IT! I'M COMING!
run 0 0 0
wait 2200
0: Is this... is this the tower? Has it gone?
look 0 away
wait 1000
0: There it goes. There goes my zeppelin. It was going to Grom'gol. It was going to be a new LIFE.
0: My trunk's on it. My good hat's on it. My WIFE'S on it.
wait 1500
0: My wife's on it.
look 0 you
0 you: ...Do you know, they say there's another one in four minutes. But I don't think I heard it. I don't think that I heard that. Did you?
keep 0 dance
0: I'm FREE! I've got four minutes!
wait 5000
keep 0 none

@kultiras 2 at=372,393,374
as 0 3128
go 0 0 -2 right
go 1 0 2.5 left
0: Tiragarde Keep will never fall! For Admiral Proudmoore!
1: Admiral Proudmoore died. It was three years ago.
0: ...He's WHAT?
1: His daughter let it happen. Nobody told you?
0: We did think that the letters were getting short.
1: You can go home, you know. It's over.
0: We've got a whole keep! We've got a flag! I'm on the ROTA till harvest!
1: Who did the rota?
0: The Lieutenant. He's dead, as well. He's still on for Thursdays.
1: {0}. Go home.
0: ...Who'll feed the parrot?
1: I'll feed the parrot.
0: He likes you to call him "sir".
wait 2000

@raptorstand 2
beast a 3122 -1 0 left
go 0 1 -2.5 right
go 1 1 2.5 left
0: Never run from a raptor. You look him in the eye. You make yourself TALL.
size 0 1.2
a: Hsss?
1: He's making himself tall as well.
size a 1.3
0: Then you make yourself WIDE!
do 0 flex
size 0 1.4
a! : HSSSS!
size a 1.6
1: I don't think that either of you can go on like this.
0: Nobody has ever got this far!
1: What's the next step?
0: There isn't one! They always RUN!
wait 1000
size 0 0.7
0: ...I've gone.
run 0 3 -26
run a 2 -23
wait 4500

@skull 1 at=817,410,370,369,362
prop skullcandle 1 -1.5
prop skullcandle 1 1.5
as 0 3198
0! cast: COME FORTH, O BEAST OF THE NETHER! BY THE BURNING BLADE, I SUMMON THEE!
fx 0 smoke
beast a 10685 -0.5 2 left
a: Oink.
0: ...That's a pig.
a: Oink.
0: O BEAST of the NETHER! Show me your TRUE form!
a: Oink.
0: I've sold my soul for a pig. My brother got a felhunter. My brother got a HORSE that was on FIRE.
wait 1200
0 you: Do me a favor. If you'd only cower a bit, when you see him, I could tell them that he's a dread pig. Cower!
ask 20 cower
yes
0 laugh: YES! Look at them SHAKE! You see that, pig? That's RESPECT!
a cheer: OINK!
0: Here, here. That was worth it. That was worth a good half of the soul.
coins 45
no
a: Oink.
0: No. I know. Come on, then. You must be hungry.
then
go 0 -4 22
go a -4 20
wait 4000
)ZONE" },

{ 215, "mulgore", R"ZONE(
@tip 2 h
as 1 7975
as 0 2975
go 0 0 -2 right
go 1 0 2 left
0: I've heard about you lot. I've heard, if you come up on a tauren when he's asleep and give him a push, he goes right over.
1: Who told you that?
0: Everybody at the Venture Company! There's a pool on it.
1: I'm awake, little goblin-friend.
0: I can wait.
wait 2000
1: I sleep lying down.
0: ...You what?
1: In a bed. With a pillow.
0: Well, that's the whole weekend RUINED.
1 laugh: I've also heard a thing. If you pick up a little man by the boots and you shake him, coins come out.
0: Who told you THAT?
1: Nobody. I've only just thought of it.
run 0 2 28
wait 300
go 1 1 22
wait 4500

@greathunt 1 h
as 0 10721
beast a 2960 -2 -3 right
beast b 3035 -2 3 left
0: My father did the Great Hunt with a spear. And his father did it with his hands.
0: So I've got to do better, haven't I? So I've come out without my hands. I'm going to do it with WORDS.
0: Wolf! You are THIN, and your mother was a PRAIRIE DOG!
a: Grr?
0: Cat! You've got a silly WALK!
b: Hsss.
0: You see? They're getting closer. It's working. They're so ashamed that they're coming over to apologize.
go a 0 -1
go b 0 1
wait 1500
0: ...I've made a mistake with the words.
run 0 3 26
run a 2 23
run b 2 24
wait 4500

@eagle 2 h at=819,220,222,225
as 0 7975
go 0 0 -1 away
go 1 0.5 1 away
0: My son asked me how high the sky goes.
1: What did you tell him?
0: I said, as high as the eagle can fly. So he said, "what's above the eagle?" I said, the Earthmother's left eye. So he said, "what's above that?"
1: And what IS above that?
0: I said, "bedtime".
1: That's a good answer.
0: He's four. He lay there, and I thought he was asleep. And then he said, "I think it's another Mulgore, and there's a boy, and he's asking what's underneath."
wait 2200
1: ...He's not going to be a hunter, {0}.
0: No. We've told the seers. They're sending someone.
wait 2000

@kodocalf 1 h
as 0 10721
beast a 2972 0 2.5 left 0.6
beast b 2974 -6 20 left
0: Shoo! Go back! I'm not your mother. I only stopped to tie up my hoof.
a: Mrrr!
0: That's your mother. That one. The one the size of a house. Do you see? Does she look like me?
go b -2 5
wait 3000
b: HRMMMM.
0: I've not done anything, madam. He's made up his own mind.
wait 1000
0 you: He's shy about going back, with everybody looking. I think that if we all say "moo" together, he'll know which way to go. Would you moo? I can't do it alone. I'd feel silly.
ask 20 moo
yes
b: HRMMMMM!
a cheer: MRRR!
go a -3 7
0 laugh: That's the best moo I've ever heard from anybody! My own grandmother couldn't have done that!
give 4536 Shiny Red Apple
no
0: Hmm. Well, here goes. ...Moo.
a: Mrrr?
go a -3 7
0: There. And we'll never speak of it.
then
go b -5 24
go a -4 22
wait 3500

@wellpoison 2 h at=397,396,398,223
prop bucket 0 0
go 0 0 -1.5 right
go 1 0 1.5 left
0: I cleansed the Thunderhorn well. I put down the totem, and I drove off the goblins. It's pure again.
1: Did you taste it?
0: I don't need to taste it. The spirits have told me.
1: Taste it.
do 0 eat
wait 1200
0: ...It's fizzy.
1: It's fizzy?
0: And it's orange.
1: {0}, what did you put in it?
0: I used the cleansing totem! And then there was a goblin with a barrel, and he said, "this'll perk it up".
1: So you didn't cleanse it. You FLAVORED it.
0: The children have been down there all day.
1: And what are they doing?
0: ...Running. They've been running since noon. We can't catch them.
wait 1800

@palemane 2
as 0 2949
go 0 0 -2 right
go 1 0 2.5 left
0: Yip! This Palemane land! You want go by, you answer RIDDLE!
1: I like riddles.
0: What... has four legs in morning... and two legs at night?
1: A man. He crawls, and then he walks.
0: NO. Is DEER. We eat two.
1: ...Give me another one.
0: What has teeth, but not can eat?
1: A comb!
0: NO. Is GRANDMOTHER.
1: I don't think you've quite got the idea.
0: You ask, then!
1: What gets wetter, the more that it dries?
wait 2000
0: ...Is grandmother.
1: I'll give you that one.
0 cheer: YIP! Gnoll WIN!
wait 1800

@baeldun 2 at=404,221,360
as 1 7975
as 0 2990
prop earth 0 0
go 0 0 -2 right
go 1 0 2.5 left
0: We've found a very important pot! It's at least a hundred years old!
1: That's my grandmother's.
0: It's got a spiral on it. We think that it's for the harvest ceremony.
1: She dropped it. She said a bad word, and she kicked it into that hole.
0: "Ritual... burial... with chanting."
1: It wasn't chanting. It was one word. She said it four times.
0: "The number four is SACRED to them."
1: She's over there. You could go and ask her.
0: Oh, no, no. We never talk to people. It ruins the archaeology.
wait 1500
1: ...Would you like to hear the word?
0: Let me get a new pencil.
wait 1800

@swoop 2
beast a 2970 -3 3 left
go 0 0 -1
go 1 1 2 left
0: I'm wearing this hat to keep off the sun.
a! : SKREE!
run a 0 -0.5
wait 900
hit a 0
run a -5 -24
1: She's got your hat.
0: That's the third one! She must have a whole shelf of them!
1: Maybe it's for her chicks.
0: What would a chick do with a hat?
1: It's round, and it's warm. It's a nest, {0}. You've been walking about with a NEST on your head.
wait 1500
0: ...So there's a family of birds, somewhere, and they live in my hats.
1: You're sort of a landlord.
0: I'll buy a bigger one tomorrow. There's a new baby on the way.
wait 2000

@braveghost 1 h at=220,225,818,820
as 0 7975
ghost 0
prop campfire 0.8 0.8
pose 0 sit
0: Sit, sit. There is room at the fire. I have been dead since before Thunder Bluff. We walked, in those days.
0: We followed the kodo, and the centaurs followed us. You slept with your boots on. You never had the same hill for two nights.
0: And I used to think, one day there'll be a place, and nobody will have to get up.
0 you: I can't see it well from here. Is it true? Are there still tents, up on the bluffs, and nobody's packing them? Only nod.
ask 20
yes
wait 1000
0: ...Nobody's packing them.
wait 1800
0: I think, then, that I will lie down. I think I can take off my boots. This was for the road, and I've finished with the road.
coins 50
pose 0 sleep
fx 0 arrive
hide 0
no
0: Ah. Then I'll keep the fire in. Somebody should be sitting up.
then
wait 3000

@totemrelay 3 h
go 0 0 -12 right
go 1 0 0 right
go 2 0 12 left
prop rock -0.6 12
0! : THE SACRED LOG RUN OF THE BLOODHOOF! ON YOUR MARKS!
run 0 0 -1.5
wait 1800
0: Log!
1: Got it! ...It's HEAVY!
run 1 0 10
wait 2000
1: LOG!
2: I can't! I've got a bad back!
1: You've got ONE job! You're the one who stands at the end!
2: I thought I was JUDGING!
1: TAKE THE LOG!
do 1 throw
wait 600
pose 2 dead
0! : DID WE WIN?
1: There's nobody else running!
2: ...Then I give it second place.
wait 2000
)ZONE" },

{ 17, "barrens", R"ZONE(
@chat 3
go 0 0 0
go 1 -1.5 -3
go 2 -1.5 3
0! : DOES ANYBODY KNOW WHERE MANKRIK'S WIFE IS?
1: West of the road, south of the Crossroads. By the tent.
0: WHERE'S THE CROSSROADS?
2: You're standing next to it.
0: IS THIS THE BARRENS?
1: Yes, {0}.
0: WHO WOULD WIN, A BEAR OR A SHARK?
2: ...On land?
1: Don't. Don't ANSWER him.
2: I'm only saying that it matters whether it's on land.
0: IN THE OASIS.
1: How DEEP is the oasis?
2: And you told ME not to answer.
1: It's a GOOD QUESTION, {2}!
wait 2000

@mankrik 1 h at=1156,380,378,387,458
prop grave -0.8 1
pose 0 kneel
prop flower 0.3 1
0: Somebody put flowers here. It's not me. There's always new ones.
0: She came out from Camp Taurajo with a broken axe. She'd got four of them before she fell. They don't say that, when they say "Mankrik's wife".
0: Nobody ever knows her name. They say, "did you find her?" and then it's off to the next thing. She's just a place on a map.
wait 1000
0 you: It was Olgra. Her name was Olgra. I tell it to everybody that I meet out here. Would you kneel, for a moment? For Olgra.
ask 20 kneel
yes
wait 2500
pose 0 stand
0: There. That's one more that knows it. He'd want you to have this. He's never spent a copper of the reward.
coins 65
no
0: It's all right. You've heard it, now. That's the most of it.
then
wait 2000

@zhevra 2
beast a 3242 -1 2.5 left
go 0 0 -2 right
go 1 1.5 -4 right
0: I need four zhevra hooves. And I've had eleven zhevras, and do you know how many hooves I've got?
1: Forty-four.
0: ONE.
1: They've got four each.
0: You'd THINK so, wouldn't you? I've looked. I've turned them UPSIDE down.
1: What are they walking on?
0: I don't know! Spite!
a: Neigh.
1: He's got four. I can see them from here. One, two, three, four.
0: You can see them NOW. That's how they get you.
wait 1200
1: ...Lift up your foot, lad. Let me see. Oh, that's very odd.
0: I TOLD YOU!
wait 1800

@plainstrider 1
beast a 3246 -1 2.5 left
go 0 0 0
0: I've been sent for a plainstrider's beak. I said to the man, "don't they need it?" He said, "not where they're going".
a: Squawk.
0: So I asked this one. I said, "what do you use it for?" And he did THIS.
do a attack
hit a 0
wait 900
0: And I thought, well, that's fair.
0 you: Then I had an idea. They'll swap. He saw a chicken do a dance once, and he's never got over it. If you'd do the chicken, I think he'd give us anything.
ask 20 chicken
yes
keep a dance
a! : SQUAWK! SQUAWK SQUAWK!
wait 2500
keep a none
0 laugh: He's crying! He's actually crying! He says that it's better than the real one! He's giving you his whole collection!
coins 60
no
a: Squawk...
0: He had his hopes up. I'll do it for him later. I've got the knees.
then
wait 2000

@giraffe 2
beast a 3248 -3 2 front 1.2
go 0 0 -2.5 away
go 1 0.5 2.5 left
0: What's he like, up there?
1: Who?
0: The giraffe. He's been looking at something over that hill all morning. What is it?
1: Ask him.
0: EXCUSE ME! WHAT CAN YOU SEE?
wait 1500
a: ...
0: He's ignoring me.
1: It takes a while to get there. His ears are at the top.
wait 2000
a: ...Hm?
0! : I SAID, WHAT CAN YOU SEE?
wait 3000
a: ...Trees.
0 cheer: TREES! There's TREES over there!
1: There's a tree right behind you, {0}.
0: But he can see it from the OTHER side.
wait 1800

@quilboar 2
as 0 3258
prop haystack -1.2 0
go 0 0 -1.5 right
go 1 0.5 2.5 left
1: Do you never get stuck on your own thorns?
0: Bristleback is BORN of the thorn. Thorn is our mother. Thorn is our house. Thorn is our BED.
1: How do you sleep?
0: Carefully.
1: And what about your clothes?
0: We have one shirt. We take turns.
1: How do you hug?
wait 2000
0: ...What is "hug"?
1: You put your arms round somebody, and... no. No, I see the trouble.
0: We do have wave.
1: That'll do. Shall we wave?
do 0 wave
do 1 wave
0: Hrm. Is nice. Is like hug with no blood.
wait 1800

@lostkodo 3 h at=378,380,1156,458,383
go 0 0 0
go 1 -1.5 -3
go 2 -1.5 3
0: Right, we're going to Wailing Caverns. Who knows the way in?
1: I've been. It's in the eye.
2: The eye of what?
1: It's a hill, and it looks like a skull. You go in the eye, and then you go left. No, right.
0: How long does it take?
1: It took me five hours. I've never been so happy to see a murloc.
2: There's MURLOCS?
1: There's one. He's at the end. He's enormous. Nobody knows who he is.
0: And what's it all about?
1: A druid had a nap.
0: ...That's IT?
1: It was a very bad nap. Everybody else went green, and grew scales.
2: I'll get my mother. She's good at waking people up.
wait 1800

@ratchet 2 at=392,391,720,388
as 0 20102
prop table 0.8 -0.5
go 0 0 -0.5 front
go 1 2 1 left
0: Welcome to Ratchet! You look like a fellow who needs a boat!
1: I've got a boat.
0: You look like a fellow who needs ANOTHER boat! What if the first one gets lonely?
1: How much is it?
0: Five gold. It's twenty for one with a bottom.
1: And what's the five gold one got?
0: SIDES! It's the latest thing. You're IN the sea. You're one with it. You can feel the fish.
1: ...What happens when it sinks?
0: It doesn't sink! It's ALREADY down there! That's what you're paying for!
1: That's actually hard to argue with.
0: I've got a gryphon with no wings, if you don't like heights.
wait 1800

@lion 2
beast a 3425 -2 2 left
go 0 0 -2 right
go 1 1 3.5 left
0: I've got a thorn. I've come all the way out here with a thorn.
1: For what?
0: There's an old story. A man finds a lion with a thorn in its paw. He pulls it out, and the lion's his friend for life.
1: And has this one got a thorn in his paw?
0: No. That's why I brought one.
1: ...You're going to put a THORN in that lion.
0: And then I'll take it out! It'll only be for a second!
a: Grrrrr.
1: I don't think that's how the story goes, {0}.
0: Here, kitty. It's only a little one.
do 0 loot
wait 800
a! : ROOOOAR!
run 0 2 -30
run a 1 -26
0! : IT'S THE WRONG WAY ROUND! I'VE DONE IT THE WRONG WAY ROUND!
wait 4500

@crossroads 4 h at=380,458,386,1702
go 0 0 0
go 1 -2 -3
go 2 -2 3
go 3 -3 0
0! : THE CROSSROADS IS UNDER ATTACK!
run 1 -1 -2
draw 1
1: How many?
0: One!
2: Is he big?
0: His name's in RED! He's got a SKULL where his number ought to be!
3: What's he doing?
0: He's killed the man who sells the wyverns. He's killed the innkeeper. He's sitting on the roof, and he's DANCING.
1: We should get somebody from Orgrimmar.
2: I shouted there. They said, "LOL".
1: What does that mean?
0: It's an old orc word. It means "may your death have honor".
wait 1500
3: ...So do we go?
0: I've been killed twice today. I've got to do my bread.
1: We'll go tomorrow. He'll be there tomorrow.
sheathe *
wait 1800
)ZONE" },

{ 400, "needles", R"ZONE(
@raceway 2 at=2240,439
go 0 0 -2 right
go 1 0 2.5 left
as 0 4430
as 1 4429
0: Our rocket car does four hundred miles an hour!
1: OURS does four hundred AND ONE!
0: Ours has got a steering wheel!
1: That's just showing off. What happened to your driver?
0: He won! He's still winning. We can't find him. He went over the edge of the Shimmering Flats about a week ago, and he was WAVING.
1: Ours exploded at the start.
0: Before the line?
1: He was ON the line. In places.
0: So who won?
1: We say that the biggest bit of ours crossed it first.
0: That's fair. That's sportsmanship.
wait 1800

@elevator 3 at=484,483,481,2097
go 0 0 0 away
go 1 0.5 -2 away
go 2 0.5 2 away
0: Is this the lift for Freewind Post?
1: You have to wait for it. It's on its way up.
2: I've just missed it. I ran, and I stopped right on the edge.
0: What happens if you don't stop?
1: You get a very good look at Thousand Needles. All of it. Quite quickly.
0: Here it comes. Now, do we step on when it's...
2: NOW!
1: NOT YET!
fling 2 -3 9 1
wait 1800
2! : THERE'S NO LIFT HERE!
wait 800
1: It's a hundred and ten feet, {0}, and he's still talking. That's a shaman. They always think that they'll remember the spell.
wait 1000
0: ...Is there a stair?
1: No one's ever lived to ask.
wait 1800

@saltflat 1 at=439,2240
beast a 4142 -2 -5 right 1.3
go 0 0 0
go a -1.5 -3
0: Nothing. It's just flat, and it's white, and there's nothing on it for thirty miles. I came here on purpose.
0: I've got six children. I've got a mother-in-law who plays the horn.
0: I come out here one day in the year, and I stand in the middle. And I listen.
wait 2500
0: ...Did you hear that?
wait 1500
0 you: EXACTLY.
wait 1500
0: And then the tortoise came. I don't mind him. He's only said one thing since noon.
a: ...Warm.
0: It IS warm. But you see what I mean. It spoils you for company.
wait 2200

@wyvernegg 2 at=482,480,2303,484
beast a 4109 -5 20 left
go 0 0 0
go 1 1 3 left
0: I've got a wyvern egg, from Highperch. I climbed for it. I've fallen off three times. I'm going to make the biggest omelet in Kalimdor.
1: It's hatching.
0: It's not hatching. That's the heat.
1: It's got a foot out, {0}.
beast b 4107 0.5 -1.5 right 0.35
fx b smoke
b: Mip?
0: ...Oh.
1: It's looking at you.
b: Mip!
0: Don't. Don't look at me like that. I've got a PAN.
b: Mip mip!
0: ...It thinks I'm its mum.
go a -3 5
wait 2000
1: And THAT'S its mum. And she's seen the pan.
run 0 2 -28
run a 1 -24
run b 1 -22
wait 4500

@galak 2
as 0 4094
go 0 0 -2 right
go 1 0 2.5 left
0: The Galak fear NOTHING! We hunt the tauren! We hunt the wind itself!
1: Do you ever sit down?
0: ...What?
1: I've always wondered. With the legs. Can you sit in a chair?
0: Centaurs do not SIT! We are children of the PLAIN!
1: So you've been standing up, your whole life.
0: I have stood since the day I was BORN!
1: That's why you're so angry.
wait 2000
0: ...I did lean on a tree once.
1: And how was it?
0 cry: It was WONDERFUL.
1: There's a good rock just round there. It's about your height.
0: Show me this rock.
go * -4 24
wait 4000

@vultures 1 at=439,2240,479
beast a 4158 -1.5 -2.5 right
beast b 4158 -1.5 2.5 left
pose 0 sit
0: I came out with four barrels of water, and a mule. I said to the mule, "don't drink it all at once".
0: And he's gone off, and he's taken the barrels, and he's having a lovely time.
a: Krrk.
b: Krrk.
0: These two have been very good. They did a bit of shade, when the sun came round. I think they were only getting comfortable. But it's the thought.
0 you: I've got this far on spit and temper. You couldn't wave your arms about a bit, could you? Like you would at the mule? He can't be far. He always comes to see what the noise is.
ask 20 wave
yes
beast c 4166 -3 22 left
go c -1 2
wait 3200
0! cheer: THERE he is! You great wet THIEF! Have you left me any?
c: Hrmph.
0: He's left me half. He's a better fellow than I am. Here, this was for whoever found me.
coins 80
no
0: No? He's probably in Gadgetzan by now. He'll have got a room.
then
wait 2500

@cloudserpent 2
beast a 4117 -1 0 front
go 0 0.5 -2.5 right
go 1 0.5 2.5 left
0: That's a cloud serpent. They're made out of weather.
1: Can I touch it?
0: You can touch it ONCE.
do 1 loot
fx a lightning
wait 300
size 1 1.2
1! : WAAAGH!
wait 1000
1: ...My teeth are humming.
0: What tune?
1: It's that one that goes "dum dum dum".
0: I KNOW that one! Touch it again, I can't remember how it ends!
1: No!
0: It's only the chorus!
1: YOU touch it!
do 0 loot
fx a lightning
wait 500
0! : DUM DUM DUMMMMM!
1! clap: THAT'S IT! THAT'S how it goes!
wait 1800

@sunset 2 at=2097,484,481,3039,483
as 1 10758
go 0 0 -2 right
go 1 0 2.5 left
draw 1
1: You have come up on the wrong mesa, traveler. There is no way down but the quick way.
0: I know. I came up to see the sun set.
1: This is a ROBBERY.
0: You can rob me after. It's only going to be a minute. Look.
sky dusk 20
look 1 you
look 0 you
wait 3500
1: ...It has gone pink.
0: It does that. And then, just at the end, all the needles catch fire at the top. One at a time. There. And there.
wait 3000
1: I have robbed people on this mesa for six years. I always had them facing the OTHER way.
sheathe 1
0: Same time tomorrow?
1: ...I'll bring the chairs.
wait 2200

@gravelsnout 2 at=483,479,481
as 0 4111
prop candle 0.5 -1
go 0 0 -2 right
go 1 0 2 left
0: Shhh. Is birthday. You come to birthday?
1: Whose birthday is it?
0: Is candle birthday. Candle is one year old.
1: It's lasted a YEAR?
0: We never light it. Is too good to light. We all just look.
1: You've got to light it on its birthday. And then you make a wish, and then you blow it out.
wait 1500
0: ...You BLOW it OUT?
1: It's only for a second!
0: You LIGHT candle, and then you KILL candle, and you call it BIRTHDAY?
1: There's cake as well.
0: What is WRONG with you people?
wait 2200

@flood 1 at=439,2240,479,484
go 0 0 0
prop barrel 0.5 1.5
prop rock -0.5 -1.5
0: You'll laugh. Everybody does. I'm building a boat.
0: I KNOW that it's a desert. I know. The goblins sell tickets to come and look at me.
0: This was all sea, once. You find the shells. And what I say is, if a sea can go out, then it can come back in. It's just a very long tide.
0 you: I've had nobody to launch her. There isn't any boat yet, it's just the barrel. But you're supposed to have someone cheer. Would you? It's bad luck, without.
ask 20 cheer
yes
0! cheer: I NAME THIS SHIP... THE TOLD YOU SO! MAY THE LIGHT BLESS HER, AND ALL WHO SAIL IN HER!
wait 1500
0 laugh: I'll save you a place. I mean it. You'll get a letter. It'll be a bit damp. Here, have the champagne. We can't break it on a barrel.
give 2723 Bottle of Pinot Noir
no
0: No, no. You go ahead and have a laugh. I've got a list, you know. Of who laughed.
then
wait 2000
)ZONE" },

{ 15, "dustwallow", R"ZONE(
@shadyrest 2 at=502,2302,2318,508,497,498
prop bones 0 0
go 0 0 -2 right
go 1 0 2.5 left
0: Somebody burned down the Shady Rest Inn. And I'm going to work out who did it.
1: Everybody has been trying to do that for years.
0: I've got a hoofprint, a badge, and a shield. So it's a tauren, a soldier, and a blacksmith.
1: They could all have been in for a drink.
0: I've lined up everybody in the Marsh, and I've asked them where they were. And they all said the same thing.
1: And what was that?
0: "In the Shady Rest."
1: So they're ALL witnesses!
0: They all say that it was very hot, and then it wasn't there.
wait 1500
1: {0}, what did YOU do, that night?
0: Me? I had the soup. I sent it back. I told them it was COLD.
wait 2000

@jaina 2 a at=513,504,503,516
go 0 0 -1.5
go 1 0 1.5
0: She walks on the wall, you know. Lady Proudmoore. She does it every night, by herself.
1: What does she look at?
0: She looks at the sea. It's where her father came from.
1: The one that...
0: The one that she let the Horde kill. For the peace. Yes.
wait 1800
1: Do you think that she was right?
0: I've got a little girl. She's five. She's never seen a war. She thinks an orc's a sort of a neighbor.
wait 1500
1: That's not an answer.
0: No. I say good evening to the Lady. That's all I do. I say, "good evening, my lady", and I make sure that I mean it.
wait 2200

@civil 2 at=496,508,2302
as 0 10036
go 0 0 -2 right
go 1 0 2 left
0: Brackenwall ogre not like other ogre. Brackenwall ogre CIVILIZED.
1: I can see that. Is that a napkin?
0: Am HAT. Napkin am on other head.
1: You've only got one head.
0: Cousin have other head. Us share. Him come Tuesday.
1: What do civilized ogres do?
0: Us have law. Law number one: no smash before breakfast.
1: And law number two?
0: Breakfast am very small.
wait 1500
1: Could I hear law number three?
0: Number three am "WHAT COME AFTER TWO?" It am more of question.
wait 1800

@onyxia 3 at=511,506,2302,510
go 0 0 0
go 1 -1 -3
go 2 -1 3
0: It's just up there. Onyxia's Lair. The broodmother of the black dragonflight!
1: I've heard that she breathes deep.
0: She does breathe more deeply, yes. And when she takes a DEEP breath...
2: What?
0: ...then you want to be standing somewhere else.
1: Where?
0: Nobody knows. That's the strategy. Everyone's got a friend who's got a theory.
2: I heard, if you stand in a corner and you don't move, she can't see you.
1: I heard that it's if you've got no points in fishing.
0: I heard it was if you hit her FASTER.
wait 800
sky doom 7
fx 0 boom
wait 1000
2: What was that?
0: That was somebody's theory.
run * 3 28
wait 4500

@mudfight 2
go 0 0 -2.5 right
go 1 0 2.5 left
0: {1}! You've got mud on your boots! I've just SWEPT!
1: It's a MARSH, {0}! You've swept a marsh!
0: It was nice! There was a bit in the middle that was nearly dry!
1: You want to see mud? THAT'S mud!
do 1 throw
hit 1 0
wait 900
0: ...You did not just do that.
do 0 throw
hit 0 1
wait 900
1: That's my GOOD shirt!
do 1 throw
hit 1 0
do 0 throw
hit 0 1
wait 900
beast a 4344 -2 0 front
a: ...
0: {1}. That last handful. Was it a bit heavy?
1: And it had a tail.
a! : SNAP!
run * 3 30
wait 300
run a 2 26
wait 4500

@nat 1 at=513,2079,516,517,518
keep 0 fish
go 0 0 0 away
prop barrel 0 1.5
pose 0 sit
0: There's a fish in this bay called Old Ironjaw. I've been after him for thirty years. I've had him on the line twice.
0: The first time, he looked at me. The second time, he looked at me and I think he was disappointed.
0: I've got a wife who doesn't ask. I've got a pension. If I was ever to catch him, I don't know what I'd get up for.
look 0 you
0 you: So I don't use a hook. That's between me and you. I've never told anybody that. Nod, and swear that you'll not tell the other fishermen.
ask 20
yes
0 laugh: Good. Good. They think I'm the unluckiest man in Theramore! They buy me BEER!
give 2686 Thunder Ale
0: That's what it's really for, you see. The quiet. And then the beer.
no
0: Well, they'd not believe you. They'd say, "what, thirty years?" And you'd sound mad.
then
look 0 away
wait 2200

@deserter 2
as 0 5057
go 0 0 -2 right
go 1 0 2.5 left
0: You've come to take me back, haven't you. To Theramore.
1: I've got the paper here. "Wanted, for desertion."
0: I only went out for a loaf.
1: That was in the spring.
0: There was a long queue.
1: ...It says here, "armed and dangerous".
0: I've got a spoon.
1: Is it a dangerous spoon?
0: It was fine until I tried to eat what's in that swamp.
wait 1500
1: I never found you. You'd gone by the time that I got here.
0: Really?
1: There was a loaf on the ground. It was still warm. I ate it. It was very sad.
do 1 bow
0: ...Thank you. Which way's Ratchet?
1: I can't see you. But if I COULD, I'd point that way.
do 1 point
go 0 -4 22
wait 3500

@spiders 2 at=499,497,498,496,502
beast a 4415 -4 18 left 1.3
go 0 0 -1 right
go 1 0 1 left
0: I hate it out here. It's the webs. I've just walked through another one. It's all in my face.
1: That's the biggest web that I ever saw. It goes right across the road.
0: What sort of a spider would make a thing like that?
go a -3 3
1: A very hopeful one.
wait 1800
0: Well, it's stuck to everything. I can't get my arm out.
1: I can't, either.
a: ...
0: {1}? Are you plucking that string?
1: No. I thought that was you.
wait 1000
0: Is it a bit... rhythmic?
1: It feels like footsteps.
0: One of us is going to have to turn round.
wait 1500
1: ...I vote that we just stay like this.
a: Tik. Tik tik.
wait 2500

@witchhill 1 at=502,504,2302,2318,497
ghost 0
as 0 23554
0: Don't go up to Witch Hill. They'll say that I'm a demon. I'm Helen. I sold eggs.
0: There was a sickness, and someone said "witch". It was only for something to say. And then somebody had a rope, and nobody liked to be the first to stop.
0: I'd sold every one of them their breakfast.
0 you: They're ghosts too, now. We can't look at each other. Somebody living has to say that it's finished. Nod, and that's the end of it. I want to forgive them. I'm so tired.
ask 20
yes
sky dusk 10
wait 1800
0: ...Martha Hayes. I forgive you. Tom Hayes, I forgive you. And the boy who held the lamp. He was only twelve.
fx 0 arrive
hide 0
coins 95
wait 1200
no
0: No. I see that it's a hard thing to ask of a stranger. I'll be here.
then
wait 2500

@wreck 2 at=501,502,2302,4010,510
prop crates 0 0
go 0 0.5 -2 right
go 1 0.5 2.5 left
0: This was the finest zeppelin in the whole Steamwheedle fleet! Beezil's pride!
1: What happened to it?
0: It was a design fault. It had a great big bag of gas on the top, and a great big FURNACE on the bottom.
1: And nobody thought that might be a problem?
0: We had a man whose job was to think about it. He sat in the middle.
1: Where is he now?
0: He's in the middle.
wait 1000
1: What did you do about the next one?
0: We learned our lesson! We moved the furnace!
1: Where to?
0: The top.
wait 2200
)ZONE" },

{ 357, "feralas", R"ZONE(
@giant 2
beast a 5357 -6 0 front
size a 0.5
go 0 0 -2 away
go 1 0 2 away
0: EXCUSE ME! MISTER GIANT! WHAT'S THE WEATHER LIKE UP THERE?
wait 2000
a: WHO SAID THAT?
1: DOWN HERE!
a: IS IT THE KNEE? HAS MY KNEE STARTED TALKING?
0: NO! WE'RE PEOPLE!
a: THE KNEE SAYS IT IS PEOPLE. OH, DEAR. MOTHER SAID THAT THIS WOULD HAPPEN.
1: {0}, I think that we're upsetting him.
0: IT'S A VERY GOOD KNEE!
wait 1500
a: ...THANK YOU, KNEE. NOBODY EVER SAYS.
go a -14 14
1: You've made his whole day.
0: He's going to talk to it ALL the time now.
wait 3500

@direfour 3 at=2577,1103,1137,2522
go 0 0 0
go 1 -1 -2.5
go 2 -1 2.5
0: So we go in, and we don't kill ANY of them. Not one ogre. That's how you get the good treasure.
1: How do we get past?
0: There's one that we dress up. There's one that we lock in with a trap. And one of them's drunk.
2: And the king?
0: The king, we do kill. And then, here's the clever part. They make ONE OF US the king.
1: Which one?
0: Whoever's standing nearest. They're ogres. They don't check.
2: And what does the king get?
0: Presents! They come up and they say, "here am present, boss".
wait 1500
1: I want to be king.
2: I want to be king.
0: This is why it ALWAYS goes wrong.
draw *
brawl 1 2 3
wait 1500

@chimaerok 2 at=1121,1120,1108
beast a 12800 -6 -18 right 0.8
go 0 0 0
go 1 0.5 3 left
0: I've come for the chops. There's a recipe, for a chimaerok chop, and it makes you so strong that you could lift a horse.
1: How did you get the recipe?
0: I had to find a book, and a man, and a mirror, and a submarine, and a telescope.
1: For a CHOP?
0: It's very tender.
go a -3 -3
wait 2500
1: {0}, it's just there. It's looking at you. It's licking both of its lips. On both heads.
0: What's it saying?
a: HE LOOKS. VERY TENDER.
1: I think it's got a recipe, too.
run * 3 28
wait 300
run a 2 24
wait 4500

@yeti 1 at=1105,1115,1103,2519,1117
beast a 5292 -1 3 left
prop campfire 0.8 1
pose 0 sit
pose a sit
0: He comes down to the fire in the evenings. We've never really been introduced. I call him Bernard.
a: Hrmm.
0: He's the last of the Feral Scar ones that'll sit near people. They had a bad time with hunters. It's the fur. It's the HORN, as well. Some mage wants it.
0: I only had the two sausages tonight. He gave me one back.
0 you: I've been teaching him "how do you do". He's practiced it all week, and there's been nobody to try it on. Would you bow to him? He'll do the rest.
ask 20 bow
yes
pose a stand
do a talk
a: HRR... HROW. DOO. YOO. DOO.
wait 1500
0! clap: BERNARD! That was PERFECT! That was the whole thing!
a cheer: HROW DOO YOO DOO!
0: He'll be saying that to the bears all night. Here, here, from both of us.
give 3771 Wild Hog Shank
no
a: ...Hrmm.
0: It's all right, Bernard. They were just passing. You'd have been marvelous.
then
wait 2000

@hippogryph 2 at=1116,489,1119,1106,1108
beast a 5304 -1 0 front
go 0 0.5 -2.5 right
go 1 0.5 2.5 left
0: One ticket to Feathermoon, please.
1: That's him there. Mind the antlers.
0: Does he know where he's going?
1: He's got three places that he goes. You get on, and you find out which.
0: I asked for Feathermoon.
1: He heard you. He's thinking about it.
a: Hroo.
0: What did he say?
1: He says Silithus is lovely at this time of year.
0: I don't WANT to go to Silithus!
1: Nobody does. That's why he feels sorry for it.
go 0 -0.5 0 front
wait 800
fling 0 -4 16 14
run a -5 20
0! : FEATHERMOOOOOON!
1 wave: He'll be back by Thursday!
wait 3500

@spritedarter 1 at=1113,1111,1137,1112,1100,1136
beast a 5278 -0.5 2 left
pose 0 kneel
0: Shh! Don't frighten her. It's a sprite darter. There's not many left. The Grimtotem put them in cages, and they sell them for the wings.
0: I opened a cage this morning. And then I opened another one. And then someone shouted, and I've been in this bush ever since.
a: Tinkle tinkle.
0: She won't go. I've told her, "you're free". She went up, and she came down again. I think that she's forgotten which way the trees are.
0 you: She likes a tune. I can't, they'd hear me. But nobody's after you. Would you whistle? Something that goes up at the end.
ask 20 whistle
yes
a! cheer: TINKLE! TINKLE TINKLE!
go a -6 20
wait 1800
0 cry: There she goes! Right up into the green! Look at her, she's not even looking back!
0: That's just what you want. You never want them to look back. Here. It's from the Grimtotem's own purse.
coins 105
no
0: It's all right. I'll wait for the dark, and I'll carry her up myself.
then
wait 3000

@box 2 at=1103,2522,1137,1099
as 0 5229
as 1 5236
go 0 0 -2 right
go 1 0 2.5 left
prop earth 0 0
0: Me dig. Me find BOX.
1: What in box?
0: Me not know. Box am shut.
1: Hit box.
do 0 punch
wait 900
0: Box still shut.
1: Hit box with HEAD.
do 0 wound
wait 900
keep 0 stun
keep 0 none
0: ...Box am two box now.
1: Look, am little hole. Am for finger.
do 1 loot
wait 1200
1: ...Finger am stuck.
0: Finger am IN box.
1: Me am in box. A BIT.
0! cheer: NOW WE KNOW WHAT AM IN BOX!
wait 2000

@seaspray 2 at=1108,1120,1116,1121
beast a 5461 -1.5 0 front
go 0 1 -2 right
go 1 1 2 left
0: I ordered a bath. I said, "hot water, please, for one".
1: And what did the mage send up?
0: That.
a: GLUB.
1: It's a sea elemental.
0: It's got FISH in it.
1: Well, you can't say that it isn't water. Is it hot?
0: It's furious. I don't know if that counts.
a: GLUB. GLUB.
1: It's waiting for you to get in.
0: I've changed my mind. I'll just have a wash.
fling 0 2 -11 5
fx a smoke
wait 2000
0: ...It's COLD!
1: You missed a bit behind your ears.
a: GLUB!
fling 0 2 -4 3
wait 2500

@harpysong 2 at=1114,1105,1136,1119
beast a 5366 -3 4 left
go 0 0 -2 right
go 1 0.5 0.5 left
0: Put this wax in your ears. The harpies up here sing, and any man who hears it walks straight off the edge.
1: WHAT?
0: I said, the harpies SING!
1: I CAN'T HEAR YOU! I'VE GOT WAX IN!
0: GOOD!
a: La la la laaaa...
wait 1800
0: ...Oh. Oh, that's lovely.
1: WHERE ARE YOU GOING?
go 0 -2 3.5
0: It's about a little boat. Coming home. Oh, it's so SAD.
1! : YOU GAVE ME ALL THE WAX!
run 1 -1.5 2
wait 1000
hit 1 0
wait 800
0: OW! ...Thank you. How did it end?
1: WHAT?
wait 2000

@dreambough 2 at=1111,1113,1119,1112
sky strange 30
beast a 5317 -3 0 front
pose 1 sleep
go 0 0.5 -2 right
0: {1}? Wake up. We're under the Dream Bough. Nobody is supposed to sleep here.
a: LET HIM SLEEP.
0: Is he all right?
a: HE IS DREAMING OF A HOUSE. THERE IS A GREEN DOOR. THERE IS A CHILD AT THE TABLE, AND SHE IS DRAWING A HORSE.
wait 1800
0: ...That's Elsie. She's been dead for six winters.
a: SHE HAS DONE THE LEGS WRONG. HE IS SHOWING HER.
wait 2500
0: He told me that he never dreams.
a: HE DOES NOT REMEMBER. I KEEP THEM FOR HIM.
wait 1500
0: We've got to be in Mojache by dark.
pose 0 sit
0: ...We'll be in Mojache tomorrow.
wait 3500
)ZONE" },

    };
    return texts;
}
}
