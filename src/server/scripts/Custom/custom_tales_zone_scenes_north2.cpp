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

// Ten scenes for each zone: Eastern Plaguelands, Badlands, Searing Gorge, Burning
// Steppes.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsNorth2()
{
    static std::vector<ZoneText> const texts =
    {

{ 139, "eastplague", R"ZONE(
@pamela 1 at=2262,2264,2260
beast a 10926 -0.5 3 left
pose 0 kneel
look 0 a
0: I found it, Pamela. I found your dolly. Well, I've found the left side.
a: That's her left side! Is she all right?
0: She's had a hard time. I'm going to keep looking. She'll have her head by the winter.
a: Is Papa coming?
0: He's... he's on his way. It's a long road, and there's a lot of people on it.
a: Do you want to see my dance? I've been practicing. There's nobody to clap, though. Everybody in Darrowshire sleeps all the time.
0 you: She'd love somebody to clap. I've done it so often that she says I don't count.
ask 20 clap
yes
keep a dance
wait 4000
keep a none
a: Did you SEE? They clapped! It was a REAL person!
0: I saw, sweetheart. I saw.
coins 130
no
a: They're shy. I was shy, too. You get over it.
then
pose 0 stand
wait 1800

@hymn 2
as 0 9449
go 0 0 -3 right
go 1 0 3 left
0: O Light, that burneth all the wicked clean...
1: It's "that turneth". "That TURNETH all the wicked clean."
0: I am of the Scarlet Crusade, and it is BURNETH.
1: I'm of the Argent Dawn, and it's in the book!
0: We burned the book.
1: Of course you did. What about the second verse?
0: O Light, that warmeth weary feet...
1: And giveth all the poor to eat.
0: ...We do have that one the same.
1: My mother used to sing it over the washing.
0: Mine did it when she was making bread.
wait 1500
0: Well. I have to go and burn something.
1: Mind how you go. ...You were a bit flat!
0: I was NOT!
go 0 -4 24
wait 3000

@tower 3 at=2263,2271,2275,2276
go 0 0 0
go 1 -2 -2
go 2 -2 2
0: Right. We've got to capture this tower. Everybody stand still.
1: Do we fight somebody?
0: No.
2: Do we go up?
0: No. We stand NEAR it. It knows.
wait 2000
1: How long for?
0: Until it's ours. Look at the flag. It's going down. You see? It's very slowly changing its mind.
2: What if somebody else comes, and stands here?
0: Then it gets confused.
wait 1500
1: Is it me it doesn't like?
0: Think about owning it, {1}. Think "MY tower".
2: My tower.
1: My tower.
0! cheer: THAT'S IT! WE'VE GOT IT! On to the next one!
1: And who's going to stay and keep it?
0: ...Nobody has ever asked that before. Run!
run * -4 28
wait 4000

@postman 1 at=2279,2277,2264
ghost 0
prop crate 0.5 1.2
0: Letter for Goodwife Harker, of Stratholme, the King's Square. "Not at home".
0: Letter for the Redpaths. "Not at home". Letter for the baker. "On fire".
0: I've never lost a letter. It's the oath. They burned the whole city, and I've still got the second delivery to do.
0 you: There's one that never had a name on. It says "to whoever is still out there". I've carried it for years. That's you, isn't it? Nod, and I can take it off the list.
ask 20
yes
0: Sign here. No, you don't need to. I can see that it's you.
0: I know what it says. I'm not supposed to look. It says, "I hope it's a nice day."
coins 130
no
0: No? It'll keep. It's kept this long. Good day to you.
then
go 0 -6 22
0: Letter for the cathedral...
wait 4000

@statue 2
beast a 8534 -3 -12 right
pose a sit
go 0 0 -1.5
go 1 0 1.5
0: I don't like that statue.
1: What's wrong with it?
0: It was further away.
look 0 1
look 1 0
go a -2.5 -7
wait 2200
pose a sit
look 0 a
look 1 a
1: ...Yes. I see what you mean.
0: It only does it if you're not looking. So we both look at it, and we walk backwards.
go 0 0.5 2
go 1 0.5 5
1: {0}? I've got something in my eye.
0: Don't blink, {1}. Do NOT...
wait 800
look * away
go a -0.5 0
wait 1200
a! : SKREEEEE!
run * 3 30
wait 500
run a 2 26
wait 4500

@mushroom 2 at=2258,2266,2623,2622
prop mushrooms 1 -1
prop mushrooms -1 1.5
go 0 0 0
go 1 0.5 3 left
0: The trick with the Fungal Vale is to know which ones you can eat. This one's fine.
do 0 eat
wait 1200
1: And how do you know?
0: I've had it before. It makes you big.
size 0 1.5
1: ...{0}?
0! : IT ONLY LASTS A MINUTE.
1: What does the other one do?
do 1 eat
wait 1200
size 1 0.5
1: Oh. I see. It's the other way about.
0! : WHERE HAVE YOU GONE?
1: DON'T MOVE YOUR FEET!
sky strange 14
wait 2000
0! : THE SKY'S GONE A FUNNY COLOR.
1: That'll be the soup.
size 0 1
size 1 1
wait 2000

@sorry 1
as 0 29202
go 0 0 0
keep 0 none
0: Hold your sword, if it makes you easier. Most people do. I am a knight of the Ebon Blade.
0: I came up this road before, when I was his. There was a mill. There was a man at the door with a pitchfork. I have the list of what I did, he makes you remember all of it.
0: So now I come back to say sorry to them. One at a time. It is a long list. And nobody is ever in.
0 you: I have never said it to somebody who could hear. Would you let me? You do not have to forgive anything. Only nod if you heard it.
ask 20
yes
pose 0 kneel
wait 800
0: I am sorry.
wait 2200
pose 0 stand
0: It is heavier, out loud. That is right, I think. It ought to be. Take this. He would have spent it on the mill.
coins 140
no
0: No. I would not stop for me, either. Travel safely.
then
go 0 -5 22
wait 4000

@grub 2
beast a 8603 0 1 front 0.8
go 0 0.5 -2 right
go 1 0.5 4 left
0: I've been looking after this grub since the spring. Any day now he'll spin a cocoon, and he'll be a BUTTERFLY.
1: That's a carrion grub.
0: The biggest butterfly in the Plaguelands!
1: They don't turn into butterflies. That's all there is. It's just grub, all the way.
a: Squelch.
0: He's shaking! {1}, he's shaking! It's TIME!
fx a smoke
size a 1.6
wait 1500
1: He's... a bigger grub.
0 cry: He's BEAUTIFUL.
1: He's got a bit of somebody's boot in his mouth.
0: And he can eat SOLIDS! Fly, my darling! FLY!
go a -6 18
1: It's more of a wobble.
0: He's so GRACEFUL.
wait 3500

@catapult 2
prop wagon -1 0
go 0 0 -2 right
go 1 0 1 left
0: This is a Scourge meat wagon. It throws corpses over walls. I've fixed it up to throw SUPPLIES.
1: What kind of supplies?
0: Bread. Bandages. Anything, really. You put it in the spoon, and pull the rope.
1: This spoon here? I'm standing in it.
0: And then you aim at Light's Hope Chapel, and you say a prayer, and...
1: This rope?
fx 1 boom
fling 1 -14 16 15
wait 1500
0: ...and THEN you pull the rope.
wait 1500
0! : {1}! DID YOU GET TO THE CHAPEL?
1! : NO!
0: A bit more salt pork in the back, I think.
wait 1800

@count 2
as 0 8523
as 1 8527
go 0 0 -1.5 front
go 1 0 1.5 front
0: What did you do, before the Scourge?
1: I was a clerk. You?
0: I was a dancing master, in Northdale.
1: You never said.
0: Nobody asks a skeleton. They say "march". They say "kill". Six years.
1: Can you still do it?
0: I've got no calves, {1}.
1: There's nobody looking.
0: ...There's that one over there.
1: They won't tell.
wait 800
keep * dance
wait 6000
0: And... TURN. And... you've got it! Your mother should have sent you for lessons!
1: She did! I was ILL!
wait 2500
keep * none
0: Somebody's coming. March.
1: March, march, march.
go * -4 24
wait 4000
)ZONE" },

{ 3, "badlands", R"ZONE(
@punch 3
go 0 0 0
go 1 0 -3 right
go 2 0 3 left
0: So there I was, in the Badlands, nose to nose with a black dragon. And I PUNCHED it.
1: You never.
0: Right on the nose. It went "ooh".
2: That's nothing. I was up on top of a tower, and I jumped off, and I landed on a dragon.
1: And what did it do?
2: It apologized.
0: Mine was on FIRE.
2: Mine was playing the lute!
1: Mine was quite small, and we had a chat. His name was Nigel.
wait 1800
0: ...Did you hit him?
1: No. He'd lost his mum.
0: That's the worst dragon story I have ever heard.
2: What happened to Nigel?
1: He writes.
wait 1500

@shyrock 1
beast a 2735 0 2.2 left 0.5
gone a
prop rock 0 2.2
go 0 0 0
0: I sit next to this rock every day to have my lunch. He's very good company. He's a listener.
0: I told him about my divorce. He didn't say a word. That's rare.
0 you: Go on, give him a pat. He's warm on top, from the sun. He's just a rock, he won't mind.
ask 18 pat
yes
size a 0.9
fx a smoke
a: ...Left a bit.
0! : HE TALKS!
a: She was wrong to leave you, {0}. I wanted to say. It was never the right moment.
0: You HEARD all that?
a: I heard about the boat as well. Here, small warm one. It has been in me since the mountains. I do not need it.
coins 75
no
0: No? Well, he's shy, too. You'd have got on.
then
wait 2500

@kargath 3 h at=340,1879,339
go 0 0 0
go 1 -1.5 -2.5
go 2 -1.5 2.5
0! : LOOKING FOR ONE MORE FOR THE MOUNTAIN! WE HAVE THIRTY-NINE!
1: I'll come!
0: Are you a tank?
1: I'm a fisherman.
0: NEED TANK! WE HAVE THIRTY-NINE!
2: {0}, you've been standing in Kargath shouting that since the dry season.
0: We nearly went, on the third day. Then someone had to go and eat.
1: And how many are really here?
0: ...There's me.
2: And there's me. I came to look for the toilet.
0: But the OTHER thirty-seven said that they were on their way!
1: I can hold a shield.
wait 1500
0! cheer: WE HAVE A TANK! NEED THIRTY-SEVEN!
wait 1800

@tablet 2 at=1897,346,1898
prop sign -0.5 0
go 0 0.5 -1.5
go 1 1 2 left
0: This is it. Uldaman. The titans made the first dwarves here, and they wrote it all down, and I can READ it.
1: What does it say?
0: "Congratulations... on your... new earthen."
1: Go on.
0: "Keep away from water for the first thousand years. Do not feed it after the age of bronze."
1: Ah.
0: "If your earthen becomes soft, hairy, or begins to drink, this is a fault, and NOT covered."
1: ...Is there anybody we can write to?
0: It says, "bring it back to the place where you got it".
1: I'm not going back in there. I've got a mortgage.
wait 1800

@coyote 1
beast a 2727 -1 4 left
prop crate 0.5 1.5
beast b 32820 -6 -18 right
0: Delivery! One crate, from the goblins, in Ratchet. Sign here, please. It's "Coyote", is it? Just the Coyote?
a: Yip.
0: That's the fourth this week. I don't ask questions. Rockets, was it? "One pair, large."
b: Gobble gobble!
run b -2 20
wait 800
0: There's that turkey again. He goes like the wind, doesn't he? You'll never catch... oh, I SEE. I see what they're for.
do a eat
wait 1200
0: You're supposed to light the OTHER end, sir.
fx a boom
fling a -2 -14 12
wait 2800
0 wave: SAME TIME ON THURSDAY, THEN?
a: ...Yip.
wait 1800

@campnames 2 at=344,342,343,341,347
as 0 2701
go 0 0 -2 right
go 1 0 2.5 left
1: I'm making a map. What do you call this place?
0: Am Camp Cagg.
1: And what about the one over there?
0: Am Camp Boff.
1: And the others?
0: Camp Kosh. Camp Wurg.
1: How did you choose the names? Is it old ogre kings?
0: No. Chief go to new place. Chief hit ogre on head with big stick. Noise ogre make, that am name.
1: So "Cagg" was...
0: Cagg am me. "Cagg" am noise me make.
1: And where's your chief going next?
0: Him want name for map man.
beast a 2719 -3 9 left
go a -1 3.5
wait 2000
a: HOLD STILL, MAP MAN.
hit a 1
wait 800
pose 1 dead
1: ...Flurp.
0: Camp Flurp. Am pretty.
wait 1800

@mirage 2 at=1879,1878,339,340
go 0 0 -2 front
go 1 0 3 left
0: Water! WATER! A whole lake of it! With palm trees! And an inn!
1: That's the Mirage Flats, {0}. It's sand.
0: Last one in is a murloc!
keep 0 swim
go 0 2 1
wait 2000
0: It's BEAUTIFUL! Come in! It's ever so warm!
1: You're lying on your belly in the dirt.
0: There's a FISH!
1: That's a scorpid. Don't pick it... he's picked it up.
keep 0 none
0! : The fish has BITTEN me!
1: Come on. Up. I've got half a flask of real water, and it's yours.
do 1 eat
0: ...It doesn't taste as nice as the lake.
1: No. It never does.
wait 1800

@cat 2
beast a 2850 -6 -22 right
go 0 0 -1.5 right
go 1 0 1.5 left
0: I was here first. I've been sitting on this spot for three days. Broken Tooth is MINE.
1: I've been here for four days. I went for a walk.
0: You don't get to go for a walk!
go a -4 0
1: There's rules! You say "camping". Did you say it?
0: I've got a TENT! What do you think I'm doing?
1: He's the fastest cat in the whole world, and he's wasted on you! You'd call him Fluffy!
wait 1200
look a you
wait 1200
0: I'd call him Mister Tooth!
1: THAT'S WORSE!
go a -5 24
0: Well, we'll just see who spots him first. I'm not taking my eyes off this rock.
1: Neither am I.
wait 1500
0: ...Did you hear something?
1: Nice try.
wait 2500

@tunnel 2
as 0 2739
as 1 2743
prop earth 1 0
go 0 0 0 front
go 1 -1.5 1.5
0! : WE'VE BROKEN THROUGH! Six years of digging, lads, and here we are! STORMWIND!
1: It's very dry.
0: It's the back garden. Draw your weapons! You there! Citizen of Stormwind! Surrender your king!
1: {0}, I can see Uldaman.
0: That's the cathedral.
1: We STARTED at Uldaman. I can see my lunch. I can see where I left it.
0: ...Did we go left at the big root?
1: You said "right", and then you said "no, trust me".
0: Nobody tells the Emperor.
1: And what do I say, if he asks?
0: We found a garden.
wait 1800

@highnoon 2
go 0 0 -1 left
go 1 0 1 right
0: This valley's not big enough for both of us, {1}.
1: It's twenty miles across.
0: Ten paces. Then we turn, and we draw. Back to back.
look 0 away
look 1 you
0: One. Two. Three.
go 0 -5 -5
go 1 4 5
wait 2000
0: Seven. Eight.
go 0 -8 -10
go 1 2 20
wait 2000
0! : TEN! DRAW!
draw 0
look 0 1
0: ...{1}? That's more than ten! {1}! Come back here!
1! : I CAN COUNT TO A HUNDRED!
run 1 3 34
0: He's very quick, though. You've got to give him that.
wait 3000
)ZONE" },

{ 51, "searing", R"ZONE(
@floorlava 2
prop rock 0 -2
prop rock 0 2
go 0 0 -2 right
go 1 0 2 left
0: The floor is lava! You can't step off the rock!
1: The floor IS lava, {0}. This is the Searing Gorge.
0: I know! That's what makes it a good one!
1: We used to play this with cushions.
0: My mum said, "one day you'll take somebody's eye out". She never said anything about a whole MOUNTAIN.
1: Your boot's smoking.
0: Ha! You're only saying that so I'll... ow. Ow, ow, OW!
fx 0 smoke
run 0 2 -22
1 cheer: I WIN! You touched the floor!
1: ...Now, how do I get down?
wait 3500

@outhouse 2 at=247,246,1442
as 1 5840
go 0 0 -0.5 away
go 1 0.8 1.5 away
0: Are you waiting for the outhouse?
1: There's somebody in it. He's been in there since the morning. There's a KEY.
0: Who's got the key?
1: He has. He's gone in and locked it. He says it's the only place in the Cauldron with a door on.
0: I see his point.
1: We're supposed to be at war, you and me.
0: I know. But I've come all the way from Thorium Point, and I've had a lot of tea.
1: ...After you, then.
0: No, no. You were first.
1: Well, that's the first decent thing anybody has said to me since I joined the Dark Irons.
wait 1500
0: OI! IN THERE! THERE'S TWO ARMIES OUT HERE!
wait 2000

@freeslave 1
as 0 5843
prop anvil 1 0
go 0 0 0 front
keep 0 work
0: Nine hundred and one. Nine hundred and two.
0: They've gone, you know. The slavers. They all ran off in the night. I'm a free man.
0: Nine hundred and three. I keep meaning to stop. My hands don't know it yet.
0 you: I need somebody to say it. Somebody big, like they were. Would you wave me off? Like you'd wave to a man who was going home.
ask 20 wave
yes
keep 0 none
wait 1500
0: That's it? I can just... put it down?
0 laugh: Ha! It's so LIGHT without it! I could go up like a balloon! Here, this was for buying myself out. Nobody's selling!
coins 90
go 0 -6 24
0! : I'M GOING HOME!
no
0: Nine hundred and four. That's all right. Maybe the next one.
then
wait 3500

@thorium 2 at=1446,1442,1957
go 0 0 -2 right
go 1 0 2.5 left
0: I'd like a hammer, please. I can see it. It's just there.
1: I don't know you.
0: I've brought you forty lumps of ore.
1: I know you a BIT.
0: I've brought you a sack of coal, and the heart of the mountain, and my grandmother's ring.
1: I'd nod to you in the street.
0: What do I have to do?
1: I like you. You're a nice lad. But the good hammer's for people I'd have round for dinner.
0: How do I get asked to dinner?
1: Six hundred more lumps of ore.
0: ...Have you got any FRIENDS, {1}?
1: I've got a very good hammer.
wait 1800

@golem 2
beast a 8279 -0.5 0 front
go 0 0.5 -2.5 right
go 1 0.5 2.5 left
0: He's an old war golem. He does just what you say. Golem! Put out your arm!
a: ARM. OUT.
1: That's brilliant! Golem! Shake hands!
a: SHAKING. HANDS.
hit a 1
wait 900
1: OW! It's very... KEEN!
0: Golem, give him a hand!
a: WHOSE?
1: No! No! Golem, freeze!
a: TOO HOT.
0: Golem, go jump in a lake!
a: NO LAKE. LAVA?
0: I didn't mean...
go a -6 20
a: GOODBYE. MASTER.
0: Golem, STOP! Golem, heel! ...He's so POLITE.
wait 4000

@cookout 2
prop rock 0 0
beast a 9700 -1 4 left
go 0 0 -1.5 right
go 1 0.5 2 left
0: You don't need a fire in the Searing Gorge. You crack your egg on this rock, and it's done before the shell lands.
do 0 throw
wait 900
1: That's amazing. What else have you cooked?
0: Bread. Bacon. My left glove. I put a fish on that one, and it was ready YESTERDAY.
go a -0.3 0.3
wait 1200
do a eat
1: Something's eating your egg.
0: That's a lava crab. He's the waiter.
1: He's brought you nothing.
0: He's not a very GOOD waiter.
a: Clack.
0: He says it wanted pepper.
wait 1800

@twilight 3 at=246,1444,1959,1442
as 0 8419
as 1 5862
go 0 0 0 away
go 1 -0.5 -2.5
go 2 2 2 left
0: The world ends in ten seconds! Make your peace! Nine! Eight!
2: Is this the same one as last week?
1: That was a rehearsal.
0: Three! Two! ONE!
sky doom 5
wait 3000
0: ...
2: It's still here.
1: It's a tiny bit redder?
0: The stars were wrong. It will be TOMORROW! At four!
1: I can't do four. I've got the dentist.
0: ...Half past five?
2: I'll bring a cake. If it does end, we've had cake. If it doesn't, we've had cake.
0: {2}, have you ever thought of joining? You'd go a LONG way.
wait 1800

@incendosaur 2
beast a 9318 -0.5 2.5 left
go 0 0 0
go 1 1.5 -3 right
0: He's an incendosaur. People say that they're vicious. He's only ever set fire to people he LIKES.
1: Has he set fire to you?
0: Every day! Look at his little face.
a: Rrrr.
1: He's looking at me.
0: He's making up his mind. Hold out your hand. Let him have a sniff.
a: RRRR!
fx 1 boom
wait 400
hide 1
fx 1 smoke
show 1
size 1 0.9
1: ...I'm on fire.
0! cheer: HE LIKES YOU!
1: I'm actually quite touched.
0: You're quite singed, as well.
wait 2000

@lookout 1 at=1446,1442,1445
go 0 0 0 away
0: There goes another one. Gryphon, heading north. That's the four thousandth this year.
0: I've been on the lookout at Thorium Point for three years. Everybody in the world flies over the Searing Gorge. Nobody LANDS.
0: I wave. They're always asleep. One of them dropped a sandwich on me once. That was a good day.
look 0 you
0: And here's you. On the GROUND. With feet. Would you... would you wave? I've never had one back.
ask 20 wave
yes
0! wave: HELLO! HELLO! OH, THAT'S WONDERFUL! HELLO DOWN THERE!
0 laugh: I know I'm not up. I've always wanted to shout it. Here, have the sandwich. I kept it.
give 4457 Barbecued Buzzard Wing
no
0: No. You've got places to be. They've all got places to be. There's a wyvern. Hello, wyvern!
then
look 0 away
wait 2000

@spiderglass 2
beast a 5856 -1 3.5 left
prop table 0.5 0
go 0 0 -2 right
go 1 1.5 -4 right
0: The glassweb spider spins real glass. This one's been doing me a set of six wine glasses.
1: She's VERY good. Is that a stem?
0: It's a bit of leg. She gets carried away.
a: Tik tik.
1: What do you pay her?
0: Visitors.
1: ...Sorry?
0: She likes to see the work being used. She likes an audience. What did you think that I meant?
1: I thought you meant she EATS them.
0 laugh: Ha! No, no!
a: Tik.
0: Well, there was the one. But he put his glass down without a mat.
wait 2000
)ZONE" },

{ 46, "steppes", R"ZONE(
@whelps 4
go 0 0 0
go 1 -2 -2.5
go 2 -2 0
go 3 -2 2.5
0: So we go in, and the big dragon goes up in the air. Nobody, and I mean NOBODY, goes near the eggs. What do we not go near?
1: The eggs!
2: What eggs?
3: These eggs?
fx 3 flash
beast a 7047 -3 8 left 0.7
beast b 7049 -4 7 left 0.7
beast c 7047 -5 9 left 0.7
beast d 7049 -3 10 left 0.7
0! : WHELPS!
1! : MANY WHELPS! LEFT SIDE!
2! : HANDLE IT!
run a 0 2
run b -1 1
run c -2 2
run d -1 3
0! roar: THAT'S IT! THAT'S FIFTY OFF! THAT'S FIFTY OFF ALL OF YOU!
run * 3 -28
wait 800
run a 2 -25
run b 1 -25
run c 1 -26
run d 2 -24
3: I SAID "these eggs?"! It was a QUESTION!
wait 4500

@franklin 2
as 0 14529
go 0 0 -2 right
go 1 0 3 left
0: Hi! I'm Franklin. I'm friendly.
1: Hello, Franklin. It's nice to meet somebody friendly in the Burning Steppes.
0: Isn't it a lovely day? I like the smoke. I like your neck.
1: My what?
0: Your hat! I like your hat.
1: I'm not wearing a hat.
0: I have lots of friends. They come one at a time. It works best if they come one at a time.
1: Where are they now, your friends?
0: Inside.
1: Inside where?
0 laugh: Would you like to hear a secret, {1}? Come closer. On your own.
wait 1200
1: ...I've just remembered. I've left the bread in.
run 1 2 28
0: They all leave bread in. So much BREAD. Hi! I'm Franklin.
wait 2500

@omelet 2
prop campfire 1 0
go 0 0 -1.5 right
go 1 0 2 left
0: Two onions, a bit of cheese, and ONE dragon egg. It'll feed us for a week.
1: Where did you get that?
0: There's a whole field of them, down the Terror Wing Path. Nobody was even looking.
sky dim 12
wait 1500
1: It's got dark.
0: It's a cloud.
1: Has the cloud got a tail?
0: ...Put the egg down, {1}.
1: YOU'VE got the egg!
0: I'm going to put it very gently in your bag.
1: You are NOT!
run 1 1 26
0! : TAKE THE EGG! IT'S A PRESENT!
run 0 1 23
wait 4500

@rendhorn 3 at=252,253,249,255
as 0 7025
as 1 7029
go 0 0 -2
go 1 0 0
go 2 2.5 2 left
1: Make way for the Warchief! The TRUE Warchief! Rend Blackhand! Sound the great horn!
0: Lost the horn.
1: You LOST it?
0: Dragon sat on it.
1: The Warchief cannot arrive with NOTHING! What have you got?
0: Got comb and paper.
1: ...Sound the comb.
0 cheer: Bzzzz bzz bzz BZZZZZZZ!
2: That's actually quite stirring.
1: Again! With more DREAD!
0! roar: BZZZZZZ BZZ BZZ BZZZZZZZZ!
2: And where's the Warchief?
1: He's not coming out. He says he heard bees.
wait 2000

@thaurissan 1 at=250,2420,251
as 0 7036
ghost 0
0: Mind your step. This was the high street. That was the brewery. It was the finest city the Dark Irons ever built.
0: We were losing the war. So the Emperor said he'd call something up, to help. We all stood out here, and we held hands. All of us. He said it'd be quick.
0: We thought that we were getting a bonfire. And the mountain opened like an egg.
0 you: I was holding my neighbor's hand. I never liked him. Would you bow to them? We don't get that. We get "serves them right".
ask 20 bow
yes
do 0 bow
wait 1500
0: He had a very warm hand, you know. He said, "it'll be all right, {0}". He didn't know a thing about it. It was kind of him, though.
coins 110
no
0: No. Well. It does serve us right. But there were the children.
then
fx 0 smoke
hide 0
wait 2000

@snow 2
go 0 0 0
go 1 0 3 left
pose 0 kneel
0: Snow! Look! It's SNOWING! In the Burning Steppes!
1: That's ash, {0}.
0: I'm making a snowman!
1: You're making an ashman.
0: I'm doing a snow angel! Look!
pose 0 dead
wait 2000
1: Your back's on fire.
pose 0 stand
0: I've never seen snow. I grew up in Tanaris. My grandfather told me that it was soft, and it fell down slowly, and it was quiet.
wait 1800
1: ...Well, it's soft.
0: And it's falling down slowly.
1: Hm. Budge up. He needs a nose.
prop rock 1 1
wait 1000
0: He's the best snowman in the world.
1: He's the best one for a hundred miles, I'll give you that.
wait 2000

@flamekin 1
beast a 9777 -2 5 left
0: There's a little fire thing that follows me about. I don't think that he wants to hurt me. I think he's cold.
a: Fssss?
0: I KNOW. I know, it doesn't make sense. But look, he's shivering.
go a -0.5 1.8
wait 1500
0: I hugged him on Monday. I've got no eyebrows, and I don't regret it.
0 you: He does like company. You'd have to be quick about it. Would you dance with him? It keeps him going.
ask 20 dance
yes
keep a dance
keep 0 dance
wait 5000
keep a none
keep 0 none
a! : FWOOOOSH!
size a 1.3
0 laugh: Look at him GO! He's a proper blaze! You've made his year! He's dropped this, it's a bit melted.
coins 85
no
a: Fsss.
0: It's all right, little one. People are busy. I'll put you by the stove.
then
go a -3 20
go 0 -3 17
wait 4000

@drake 3
go 0 0 0
go 1 -1 -3
go 2 -1 3
0: Dragon drill! When I shout DRAKE, you lie down and you play dead! They don't eat what's dead already!
0! : DRAKE!
pose * dead
wait 1800
pose * stand
0: Very good. {2}, you were talking.
2: I was doing my last words.
0: Keep them short. DRAKE!
pose * dead
sky dim 8
wait 2200
pose 0 stand
pose 2 stand
0: Better! {1}, you can get up now.
wait 1500
0: {1}?
2: He's really good at it.
1: ...Is it gone?
0: There wasn't one! It's a DRILL!
1: Then what was the big thing that stood on me?
wait 2000
0: ...Everybody back to camp. Nobody look up.
go * 2 -26
wait 4000

@vigil 2 a at=2418,254,2417
go 0 0 0 left
go 1 -4 -18 right
0: I keep the gate at Morgan's Vigil. They come by in the morning, forty of them, on their horses. They're singing, mostly.
go 1 -0.5 -2.5 right
0: And then in the evening they come back, and I count them.
wait 1500
1: Evening. Just the one today.
0: One? Out of FORTY?
1: The rest have gone home by stone.
0: Oh, thank the Light. I never know. You all look so TIRED. Did you get him?
1: No. He got us, eleven times.
0: And you'll be back tomorrow.
1: Well, we nearly had him, on the sixth.
0: My old mother used to say, there's brave and there's stupid, and it's the same road.
1: What did she say about people who count them back in?
0: ...She said put the kettle on.
go * -4 24
wait 4000

@ragged 2
go 0 1 -1
go 1 -3 15 left
0: I asked him one question. ONE. I said, "what happened here?" That was this morning.
1: So we were climbing, and the twins said to me, "{1}"...
0: He lives in a hut in the rocks. He's been saving it up.
go 1 0 2 left
1: ...and there was a boar. Did I say about the boar? It was a BIG boar.
0: You said about the boar.
1: And then Franclorn Forgewright, he built the whole place, he's dead now, he's very nice, he was walking ON the lava...
0 you: You could go. You've still got time. He hasn't seen you.
1: Is that somebody NEW?
0! : RUN! SAVE YOURSELF!
run 1 8 6
wait 1000
1: Hello! It all started with my cousin. No, it started before that. It started with a HAT.
wait 2500
)ZONE" },

    };
    return texts;
}
}
