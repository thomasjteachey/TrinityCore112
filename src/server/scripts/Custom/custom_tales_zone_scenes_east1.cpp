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

// Ten scenes for each zone: Elwynn, Westfall, Redridge, Duskwood, Stranglethorn.
// The language is in tools/tales/ZONES.md; check with tools/tales/zones.py.

#include "custom_tales.h"

namespace Tales
{
std::vector<ZoneText> const& ZoneTextsEast1()
{
    static std::vector<ZoneText> const texts =
    {

{ 12, "elwynn", R"ZONE(
@hogger 3
0: Right. Hogger is one gnoll. There are three of us. What could go wrong?
1: He killed the last five.
0: They had no PLAN. You hold him, you heal, and I hit him from behind.
beast a 448 -3 22 left 1.2
go a -4 2 front
2 point: Is he a big gnoll? With a big club?
0: Yes, yes, we've all seen the poster.
1: He's behind you, {0}.
look 0 a
a! roar: GRRR! MORE BONES TO GNAW ON!
hit a 0
fling 0 3 -14 5
wait 1800
run 1 4 26
run 2 5 -28
1! : NEW PLAN! THE PLAN IS STORMWIND!
wait 5000

@candle 1 a
beast a 40 0 2.5 left
prop candle 0 0
go 0 0 -2.5 right
look 0 a
0: I'll say it slowly. I found this candle. It was on the ground.
a: You no take candle!
0: Nobody is TAKING it. I'm asking what you want for it.
a: You no take candle.
0: Two silver. Two silver, for a candle.
a cheer: You take candle!
0 you: Did you see that? Ten years of war with the kobolds, and nobody had ever made an offer.
a: ...You no take silver!
0: No. No, we shook on it. Come back here with my silver!
run a -5 30
wait 600
run 0 -5 27
wait 5000

@twofarms 2 a at=63,64,87,56
0: The Stonefields say your pig ate our turnips.
1: The Maclures say your turnips were in the way of our pig.
beast a 113 -2 0
0 point: That's her! That's Princess! There's turnip on her chin!
1: That is a beauty spot.
a: Snort.
0: I'll have that pig in a pie by Sunday.
1! : You lay one finger on her and you'll marry nobody from this family!
0: ...Who said anything about marrying?
1 shy: Everybody, {0}. Everybody in both houses. For two years.
0: Oh.
1: Bring the turnips on Sunday. She likes them boiled.
wait 1500

@murlocbook 1
beast a 285 0 3 left
go 0 0 -2 right
prop book 0 0
look 0 a
0: It says here, "Speaking Murloc in Seven Days". I'm on day two.
0 wave: Mrglgl. That's "good morning".
a: Mrrgl?
0: See? It works! Mrgl mrgl... aaagh. "I have come to trade fish."
a! roar: AAAAUGHIBBRGUBUGBUGRGUGUG!
0: Hold on. Page nine. "I have come for your wife."
hit a 0
wait 700
0! : DAY THREE! I ONLY NEEDED TO GET TO DAY THREE!
run 0 2 -28
run a 1 -24
wait 5000

@recruits 4 a
as 1 1642
as 2 1642
as 3 1642
go 0 -3 0 front
go 1 1 -3 away
go 2 1 0 away
go 3 1 3 away
look 0 you
0: Recruits! When I say salute, the Army of Stormwind salutes! Salute!
do 1 salute
do 2 wave
do 3 dodge
wait 1800
0: Two, that was a wave. Three, nobody is throwing anything at you.
3: Somebody always is, sir.
0: Again! Salute!
do 1 kneel
do 2 salute
do 3 chicken
wait 2200
0: And these are the ones who PASSED.
1: Sir, when do we get boots, sir?
0: When there's a king who counts the boots, lad. About turn! Back to the abbey!
wait 1500

@sheep 2
0: Hold still. Every apprentice in the Tower of Azora learns this one first.
1: I thought you needed a sheep for it.
0: I do. Ready?
do 0 cast
wait 700
fx 1 change
as 1 1933
wait 800
0 cheer: HA! First try!
1: Baa.
0: Now to turn you back. That is the... second lesson.
1: Baa?
0: Which is on Thursday.
1! : BAAA!
0: There's plenty of grass, {1}. It's the best grass in Elwynn. I'd try the bit by the well.
wait 1500

@garrick 1 a at=9,59
prop skull 1.2 0
0: Garrick Padfoot, wanted dead. And there's his head. I am a professional.
0: I only need the deputy to say "yes, that's Garrick", and I'm paid.
0 you: You've been up at the vineyard, haven't you? Nod if that's Garrick's head.
ask 16
yes
0 cheer: There! A witness! Now it's legal!
0: Here's your share of it. Between you and me, he was just lying there. I think he tripped.
coins 60
no
0: No? It's not Garrick?
0: ...Then who have I been carrying about since breakfast?
then
wait 1500

@timber 2 at=88,60
beast a 11260 -6 -5 right
prop tree 0 0
go 0 -0.5 -3 right
go 1 2 9 left
look 0 1
keep 0 chop
0: The trick of it, {1}, is that a tree always falls away from the axe.
1: So I'm safe where I'm standing?
0: Nobody in Eastvale has stood anywhere safer.
wait 1500
keep 0 none
0! : TIMBERRR!
wait 600
fling 1 2 20 7
wait 1900
pose 1 dead
0: ...Or towards it. Away from it, or towards it. One of the two.
1: I can see my house from here.
0: That's the sky, {1}.
wait 1500

@lostwolf 1
beast a 299 1 2.5 left
look 0 a
0: The marshal said to bring him ten wolves. He didn't say what they'd look like up close.
pose 0 kneel
0: This is number ten. He's got one ear that goes the wrong way.
a: Yip.
0: I can't do it. I'll tell the marshal I can't count past nine.
pose 0 stand
0 you: You didn't see a wolf. If the marshal asks, say it was a dog. Say his name's Biscuit.
go 0 -3 24
go a -2 21
0: Come on, Biscuit.
wait 6000

@elope 2 a
fx 0 smoke
0: Did you drink yours? This is the invisible liquor. Our fathers will walk straight past us to Stormwind.
1: I drank all of it. Am I gone?
0: I can't see you at all.
1: That's because you've got your eyes shut, {0}.
0: ...I can see you PERFECTLY.
1: So for the last mile, past my father, and past yours, and past the whole of the inn...
0: Holding hands. Yes.
1: And nobody said a word.
0: Well. I think that means they don't mind.
1 laugh: I think it means they're very good at it. Come on. We can still make the priest.
wait 1000
)ZONE" },

{ 40, "westfall", R"ZONE(
@scarecrow 1
beast a 114 0 18 left
keep 0 point
0: I'm the new scarecrow. Two copper a day, and all I have to do is stand in this field and not move.
0: The birds have been no trouble at all.
go a 0 3
wait 4500
0: That's a harvest golem. It cuts down whatever is standing in the field.
0: ...I am standing in the field.
keep 0 none
hit a 0
wait 500
0! : NOT CORN! I'M NOT CORN!
run 0 1 -28
run a 0 -25
wait 6000

@stew 1
prop cauldron 1 0
keep 0 use
0: Mrs. Saldean's own recipe. Westfall Stew. Okra, goretusk snout, murloc eye and a bit of fleshripper.
0: She says you can't taste the eye.
0 you: It wants somebody who hasn't watched me make it. Nod, and there's a bowl for you, free.
ask 16
yes
keep 0 none
0: There you are. Don't look down while you eat.
give 733 Westfall Stew
0: ...You got the eye, didn't you. That's good luck. I just made that up, but it ought to be.
no
0: Nobody ever does. I've fed this pot to the same goretusk three times. He's IN it now, mind.
then
keep 0 none
wait 1500

@redmask 2 a
as 0 589
0: I'm telling you, I am one of the Brotherhood. I've got the mask and everything.
1: What's the password, then?
0: It's... red?
1: What does the Brotherhood want?
0: To be PAID. For the walls. They built the whole of Stormwind, and then the nobles said thank you.
1: Everybody knows that one.
0: And our hideout is under Moonbrook, behind the... oh, you ARE good.
1: I'm with the People's Militia, {0}. So was your mask, last week. It's Gryan's spare.
off 0
0: I wanted to see if Sentinel Hill would stop me.
1: We didn't. That's the part I'm not putting in the report.
wait 1500

@goldcoast 2
beast a 117 0 -5 right
beast b 117 0 5 left
go 0 -2 -1
go 1 -2 1
look 0 a
look 1 b
draw *
a: This our field!
b: No! THIS our field!
0: They've been fighting over it since noon. There's nothing growing in it.
1: There's been nothing growing in it for six years.
hit a b
wait 900
hit b a
wait 900
a! roar: OUR DIRT!
brawl a b 4
kill b
wait 1000
a cheer: Dirt is MINE!
a: ...Is dry.
1: There he goes. Same as every other farmer in Westfall.
run a -6 28
wait 3000

@murkeye 2 at=2,919
beast a 458 -3 0
0: That's Old Murk-Eye, that is! The king of the whole Longshore! Twenty years they've been after him!
1: He's very small.
0: He'll be further away than he looks.
1: {0}, he's standing next to you.
a: Mrgl.
0: Ask him if he's Old Murk-Eye.
1: Are you Old Murk-Eye?
a: Mrgl mrgl. Mrrrgl. Mrgl.
0: What did he say?
1: I think he said he's his nephew, and everybody asks him that.
a! roar: MRGL!
1: And that he's had ENOUGH of it.
wait 1500

@overcoat 1 at=20,111,921
0: Don't walk so loud! There's a ship under this town.
0: Not in the sea. UNDER it. In a cave. A whole ship, with cannons, and a tauren who's first mate.
0: I came down a mine for copper, and I went through a door, and another door, and there was a SHIP.
0 you: You don't believe me. Nobody does. They said, {0}, lie down, you've had too much sun.
0: Well, how do they think they're getting it out again? That's what keeps me awake. There's no river!
wait 800
0: It's not even the cannons. It's that somebody carried that down there one plank at a time, and NOBODY SAW.
wait 1500

@vultros 2
beast a 1109 -1 0
pose 1 dead
go 0 1 -6 left
look 0 1
0: Is it working?
1: Shh. I'm dead. Vultures come to dead things. Then you hit it.
0: There's one right beside you.
1: How big is it?
0: Well, it's... it's more that it's sitting ON you, {1}.
a: Kraaa!
1: It's going through my pockets.
0: That's not how vultures work.
1! : IT'S GOT MY PURSE!
pose 1 stand
run a -4 30
wait 500
run 1 -4 26
run 0 -4 22
0! : This is the worst farm we've EVER robbed a bird on!
wait 5500

@pumpkins 1 at=109,916,107,918
prop pumpkin 1 -2
prop pumpkin 1.5 0
prop pumpkin 1 2
0: Furlbrow left these when he ran. Him and the wife and a cart with one wheel.
0: I've been watering them ever since. They aren't mine, and they aren't his any more. Somebody should.
0 you: You could take one. They won't be here next week, the gnolls are quick. Nod, and it's yours.
ask 15
yes
0: Good. That's one they won't get.
give 4656 Small Pumpkin
0: If you see the Furlbrows, tell them the patch came up. Don't tell them about the house.
no
0: No. It does feel like stealing, doesn't it. Even now.
then
wait 1500

@foereaper 2
beast a 573 -4 16 left 0.8
0: We've got to be quiet. There's a Foe Reaper out here. It's four thousand of something.
1: Four thousand what?
0: It doesn't say. It's just on the plate. FOE REAPER 4000.
1: Were there three thousand nine hundred and ninety nine others?
go a -3 4
wait 3500
0: {1}. Don't turn round.
1: Is it behind me?
a: FOE. DETECTED.
1: Tell it we're farmers.
0! : WE'RE FARMERS!
a: CROP. DETECTED.
run 0 3 -27
run 1 4 27
1! : THAT'S WORSE! THAT'S SO MUCH WORSE!
wait 5500

@lighthouse 2 at=2,920,922
ghost 0
0: Is the light still lit? I left it lit. There's ships, you see.
1: The lighthouse? It's lit every night, friend. The family sees to it.
0: I'm the family.
1: ...Then you'll want to get home.
0: I went out to trim the wick, and there were things coming up out of the surf. I told the boy to keep it lit.
1: He did. I came in by it myself, two winters back. We'd have been on the rocks.
0: He kept it lit.
1: Every night.
0: Well. Then I can sit down.
pose 0 sit
fx 0 smoke
hide 0
wait 2500
1 you: You saw somebody sitting there too, didn't you? Good. Good.
wait 1500
)ZONE" },

{ 44, "redridge", R"ZONE(
@bridge 2 a at=69,68
go 0 0 -3
go 1 0 3 right
prop crate -1 0
0: The bridge at Lakeshire will be finished in spring.
1: You said that in spring.
0: Spring comes round again. That's the beauty of it. Foreman Oslow wants eight posts and a hammer.
1: And what have we got?
0: We've got the hole.
1: How long have you been on it, {0}?
0: My father started this hole. When there's an orc on one side and a lake full of murlocs on the other, you don't rush.
1: So what do I do?
0: You lean on that. If anybody comes, look at the hole and breathe in through your teeth.
do 1 no
wait 1500

@keeshan 2 a
as 0 349
0: They drew first blood, sir. I was guarding a BRIDGE.
1: Corporal Keeshan, the war is over. The mission is over.
0: Nothing is over! Nothing! They left me in a cell at Stonewatch, and the quartermaster billed me for the SHIRT!
1: We'll get you a shirt.
0: I don't want a shirt. I don't wear a shirt.
1: I can see that, Corporal.
0: I could hear Blackrock drums for forty days. Do you know what I ate?
1: No.
0 cry: Redridge GOULASH!
1: All right. All right, soldier. Come on. We'll get you something with no condor in it.
wait 1500

@goulash 1
prop cauldron 1 0
keep 0 use
0: Redridge Goulash! Condor, spider and boar! Chef Breanna says it's an old mountain recipe.
0: She's from Stormwind. She's never BEEN up a mountain. I had to go and get the condor.
0 you: I've made enough for a garrison and there's four men in it. Nod if you want a bowl.
ask 16
yes
keep 0 none
0 cheer: A customer! Blow on it first. If it blows back, that's the spider.
give 1082 Redridge Goulash
no
0: I understand. I'd want to know about the spider as well.
then
keep 0 none
wait 1500

@gnollpatrol 2
beast a 712 -3 20 left
beast b 423 -3 23 left
go 0 0 -2
go 1 0 1
0: Get down. Gnolls. They'll be going for the farms.
pose 0 kneel
pose 1 kneel
go a -3 -4
go b -3 -1
wait 2000
a: Who carry the chicken?
b: YOU carry chicken.
a: No. I carry map. YOU carry chicken.
b: There is no chicken.
a: ...We go all way up hill. For one chicken.
b! roar: YOU HAD THE BAG!
1: Should we do something?
0: I think it's being done.
hit b a
wait 900
go a -6 -30
go b -6 -27
0: And that's why Lakeshire's still standing. Put it in the book as a victory.
wait 2500

@whelp 2
beast a 441 0 4 left 0.7
0: We can't keep it, {1}. It's a black dragon.
1: It's a LITTLE black dragon. It was all alone by the road.
0: They're never alone. They have mothers. The mothers have wings like barn roofs.
1: He likes me.
a: Hssss.
1: He's set fire to my hat, but in a friendly way.
0: {1}. What's that shadow?
sky dim 9
1: It's a cloud.
0: It's flapping.
1: Put him down. Put him down gently. Nice dragon. We never touched you.
run 0 5 -28
run 1 5 -24
a cheer: Rawr!
wait 5000

@fishing 2 at=68,69
go 0 0 -2 left
go 1 0 1.5 left
keep 0 fish
keep 1 fish
0: They say there's a fish in Lake Everstill older than Lakeshire. Took a murloc clean off the jetty.
1: I've had a bite, I think.
0: You haven't.
1: It's pulling.
0: That's the current.
1: {0}, I'm MOVING.
fling 1 -4 13 4
wait 1700
pose 1 dead
0: Ah. So there IS a fish in Lake Everstill.
keep 0 none
1: It's got my rod.
0: That's how you can tell the big ones. They fish back.
pose 1 stand
wait 1500

@gathilzogg 3
as 1 436
as 2 435
draw 1
draw 2
go 0 1 0 away
go 1 -2 -2
go 2 -2 2
1: Human! Gath'Ilzogg sends us! We have come for your village!
0: Which one?
2: The one with the bridge.
0: The bridge is closed.
1: Closed?
0: They're mending it. You'd have to go round by the road, and then there's a toll, and it's market day.
2: How long will they be mending it?
0 no: They say spring.
1: ...We could wait.
2: We have waited four years ALREADY, {1}.
1: Then we will come back. And there had better be a bridge.
go 1 -12 -10
go 2 -12 -6
0 you: They come every Tuesday. That bridge is the best wall we ever built.
wait 2500

@ilgalar 1 at=96,95,70
prop book 1 0
pose 0 kneel
0: This is what they threw out of the Tower of Ilgalar. Look at it. Somebody's cut all the pages but one.
0: "Beware of Morganth." He wrote that himself. In his OWN book. About himself.
0: What sort of a wizard warns people about himself, and then does it all anyway?
pose 0 stand
0: I'll tell you. One who knew for years, and nobody came up to talk to him.
0 you: So I'm going up to talk to him.
0: ...I'll take the big sword as well. I'm only saying I'll START with the talking.
go 0 -8 26
wait 5500

@tarantula 2
beast a 442 -2 0 front 0.15
0: Don't scream.
1: I'm not screaming. Why would I scream?
0: There was a tarantula on your back. It's all right, I got it off. It's just there. It's tiny.
look 1 a
1: Oh. He's only little.
0: They say they don't get any bigger than you let them, up here. I don't know what it means.
size a 0.5
wait 1200
1: He's not that little.
size a 1.1
wait 1200
0: Stop looking at it. I think it's the LOOKING.
size a 1.9
1! : I'M SCREAMING NOW, {0}! IS THAT ALL RIGHT?
run * 4 -30
run a 3 -24
wait 5500

@lonedog 1
prop grave 1.5 0
beast a 525 1 2.2 left
pose 0 kneel
0: He was the best watchdog in the Everstill farms. He used to bark at the gnolls before you could smell them.
0: He barked for the orcs as well. That's the only reason any of us were up when they came.
a: Whine.
0: This is his pup. He sits here. He won't come in.
0: He's never barked at anything. I think he's waiting to be told he's allowed.
0 you: You've got the look of somebody who's made some noise. Show him how it's done. Bark for him.
ask 20 bark
yes
a! : WOOF!
0 cheer: HA! Did you hear that? Did you HEAR it? That's his father's bark!
pose 0 stand
coins 80
0: Take that, go on. That's the first sound sleep we'll have had in Redridge in three years.
no
0: No, I know. I've tried as well. It feels silly until you hear the drums.
then
wait 1800
)ZONE" },

{ 10, "duskwood", R"ZONE(
@stitches 3
beast a 412 -7 32 left
0: The old hermit says he only wants a few things. Some thread. An ounce of zombie juice. Nothing strange.
1: Who wants them?
0: Abercrombie. Up at the shack by Raven Hill. He says he's making something for the town.
2: What sort of something?
run a -6 -34
a! roar: STITCHES WANT TO PLAY!
look 0 a
look 1 a
look 2 a
wait 3500
1: ...Does it have a lot of stitching on it, this something?
0: I brought him the thread, {1}.
2: I brought him the ARMS.
0: We don't tell Darkshire.
1: We do not tell Darkshire.
wait 1500

@morladim 2 at=492,94
beast a 522 -5 26 left
0: Everybody in Raven Hill Cemetery keeps quiet, and do you know why?
1: Respect?
0: Mor'Ladim. He walks. He killed his own children, and nobody told him till after, and he walks.
go a -5 0
wait 3000
1: Has anybody thought of saying sorry to him?
0: What for?
1: I don't know. Just so that someone has.
look 1 a
1 bow: We're sorry, sir. About the little ones.
look a 1
wait 2500
a: ...Morgan.
go a -6 -30
wait 2500
0: I have been coming here for eleven years. He has never stopped for ANYBODY.
wait 1500

@worgenmask 2
as 0 898
0! roar: RRRAAAGH!
1: Hello, {0}.
0: ...How did you know it was me?
1: You're wearing {0}'s boots.
0: I've been bitten! I'm a beast of the night! There's nothing left of the one you knew!
1: You still owe me four silver.
0: The beast does not pay debts!
1: Then the beast can sleep in the shed.
0: It's RAINING.
off 0
0: Fine. It's a costume. The worgen leave you alone if they think you're one.
1: Do they?
0: So far I've been asked to two weddings.
wait 1500

@lamps 1 at=42,241,93
prop lantern 0.8 0
keep 0 use
0: One for each that the Night Watch didn't find. I put them out at dusk. It's always dusk. So I never stop.
0: That one's the baker's boy. He'll be back. He's only slow.
0: This last one won't light. My hands shake, this time of year.
0 you: You have steady hands. Nod, and light this one for me, would you?
ask 18
yes
keep 0 none
fx 0 flash
0: There. Oh, that's bright. That one they'll see from Raven Hill.
0: Here, this was in his pocket when he was small. He always gave it to whoever helped him.
coins 90
no
0: No. You'd only have one of your own to add. Most do.
then
keep 0 none
wait 1500

@lycanthropy 3
go 0 0 -3
go 1 0 3
go 2 -2 0
0: One of us was bitten by the worgen. We've agreed nobody leaves until we know which.
1: It wasn't me.
0: That's what a worgen would say.
2: It wasn't me either.
0: You see? That's two of them already.
1: What about you, {0}?
0: I'm the one ASKING.
look 1 2
1: That's VERY worgen of him.
2: Look, the moon's been up for an hour. If it was going to happen it would have happened.
1: There's always a moon in Duskwood. That's no help.
0: ...Has anybody else got a dreadful urge to chase that turkey?
1: No.
2: No.
0: Good! Nor me! Meeting over!
run 0 -3 30
wait 5000

@embalmer 1 at=492,121,94
beast a 48 2 3 left
beast b 785 2 -3 right
0: Now then. You two, back in the ground. It's not even midnight.
a: Rattle.
0: I don't care what Morbent Fel said. Who digs these holes? Is it Morbent Fel?
b: Clack.
0: No. It is ME. I've dug yours four times, Gerald.
0: There's people who'd give anything for a nice dry plot with a view of the trees.
0! : Bed! The pair of you!
go a -8 9
go b -8 -9
0 you: You have to be firm. If you hit them they only come back in pieces, and then I'm up all night with a list.
wait 2500

@ogremound 2
beast a 889 -3 0 front
0: Ask it. Ogres always tell the truth. They haven't got room for anything else.
1: Ogre! Are there gold and jewels in the Vul'Gol mound?
a: Yes.
0: There you are!
1: And is it guarded?
a: No.
0: Ha! What did I tell you?
1: And... what do you do with people who go in there?
a laugh: Dinner.
0: You see, that's the bit most folk would forget to ask.
1: I'll forget I asked it as well, if you like. Jewels, you said?
a: Come. Come see. Bring salt.
run * 5 -28
wait 4500

@widow 2
0: There's a light in the old Yorgen house. I said I'd go and look, if you came with me.
1: I'm here, aren't I?
0: You're very pale, {1}.
ghost 1
1: It's only the evening.
0: And your feet don't make any noise.
1: These are good boots.
0: ...When did we bury you, {1}?
1: In the autumn. It was a lovely service. You were crying so hard I thought, no, I can't leave that one on their own.
0 cry: I didn't want to come out here alone.
1: I know. So you didn't. Go home, {0}. I'll look in on the light.
fx 1 smoke
hide 1
wait 2500
0: ...Good boots.
wait 1500

@spiders 2
beast a 217 -4 6 left 0.6
beast b 569 -4 8 left 0.6
beast c 930 -4 10 left
0: I've found a way to keep the spiders off. You sing to them.
1: You sing to them.
0: They can't stand it. Listen. "Oh, the lass from Lakeshire had a..."
go a -2 2
go b -2 4
go c -1 3
wait 2500
1: They're coming closer.
0: They're... they're sitting down.
1: {0}. I think that's an audience.
0: Well, I can't stop NOW.
do 0 bow
wait 1000
0: "...had a goat with a wooden leg, and..." They want the second verse. I don't KNOW a second verse!
1! : THEN WRITE ONE! WRITE ONE WHILE WE WALK BACKWARDS!
go * 7 -16
wait 5000

@grove 1 at=856,241
beast a 12476 -4 0 front 0.5
sky dusk 25
pose 0 kneel
0: There's a portal in the Twilight Grove. The trees are so big you'd think the night would be worse under them.
0: It's the only place in Duskwood you can see what colour anything is.
a: Mortal. You come here every day.
0: My daughter painted Brightwood for me when she was six. Before. All green.
0: I'd told everybody she used the wrong green. Then I came in here.
a: She did not use the wrong green.
0: No. She did not.
pose 0 stand
0 you: Have a look before you go. It doesn't cost anything. That's what it was ALL like.
wait 1800
)ZONE" },

{ 33, "strangle", R"ZONE(
@pages 2
0: I've got page fourteen and page twenty of The Green Hills of Stranglethorn. What have you got?
1: Fourteen, fourteen, fourteen, and something that's been eaten.
0: Everybody in this jungle's got fourteen! What did Nesingwary do, throw the whole book off a cliff?
1: I heard he threw it at a tiger.
0: What happens in the end? Does he get the beast?
1: I don't know! Nobody knows! Nobody's ever had page twenty-seven!
beast a 772 -3 20 left
go a -3 3
wait 3000
0: {1}. That tiger. What's it chewing?
1: ...It's a page.
0: Is there a number on it?
1! : GET THE CAT! GET THAT CAT!
run a -4 -34
wait 400
run * -4 -28
wait 5000

@gorilla 2
beast a 1557 -3 1 front
0: He's a mountain gorilla. You beat your chest and he respects you. I read it.
1: After you, then.
do 0 flex
wait 1500
a! roar: HOO! HOO! HOO!
0 cheer: See? He's answering! We're having a CONVERSATION!
1: What did you say to him?
0: I think I said I could take him.
a: Hoo.
1: And what did he say?
hit a 0
fling 0 2 -16 6
wait 2200
pose 0 dead
1: Ah. I got that one.
0: Tell him it's a lovely jungle.
wait 1500

@naga 1 at=301,1578,1577,311
go 0 0 0 left
keep 0 fish
0: Bloodsail on one side of me, Booty Bay on the other, and both of them want me to take an oath.
0: The Bloodsail give you a hat. Baron Revilgaz gives you a job and then he bills you for the hat you didn't get.
0 you: Here's what I do. Every ship that passes, I wave. They both think I'm theirs. Go on, there's a sail. Give it a wave!
ask 18 wave
yes
0 cheer: HA! They dipped the flag! You've no idea what you just joined, and neither have I!
give 4600 Cherry Grog
0: That's from both of them. Don't let either one see it.
no
0: Well, now they think I'm with YOU, and that neither of us is friendly. I'd start walking.
then
keep 0 none
wait 1500

@bloodscalp 3
as 1 588
as 2 667
go 0 -2 0
go 1 0.5 -3
go 2 0.5 3
look 1 2
look 2 1
1: Bloodscalp be the strongest in the jungle, mon!
2: Skullsplitter be the strongest!
0: I'm writing a book about you both. May I ask what the war is about?
1: They stole our name!
2: We did NOT. Who want a name like Bloodscalp? We be SKULLsplitter. It go deeper.
1: That be the trouble! Every time! It always gotta go DEEPER with you!
0: So it's... about whose name is worse.
2: Write down that ours be worse.
1! roar: OURS BE WORSE!
do 1 punch
do 2 punch
0 you: This is chapter one. There are nine more chapters, and they're all this.
wait 2000

@kurzen 2
as 1 937
1: I have been up this river for a long time. You'll be the one they sent for the Colonel.
0: I'm the one they sent for the laundry.
1: They told you Colonel Kurzen's gone mad. Did they tell you his methods were... unsound?
0: They told me eleven shirts.
1: The horror, {0}.
0: I know. I've seen the shirts.
1: He breathed in that cave. There's something in the stone. He talks to it and it says he's a GOD.
0: Does a god want starch, or no starch?
1: ...No starch.
0: There we are. Everybody's so strange about that man. You only have to ASK him things.
wait 1500

@oxen 2
beast a 687 -5 12 left
go 0 0 -1
go 1 1 2
0: The thing with a jungle stalker is, it only hunts what runs.
1: So we don't run.
0: We don't run. We walk, like people who live here.
go a -3 4
wait 2500
1: There's only the one of them.
0: There's never only the one of them. It's a thing they do.
beast b 687 -2 -15 right
beast c 687 7 1 away
go b -1 -6
wait 1500
look 1 c
1: {0}? What do we do when it's THREE of them?
0: ...I only read as far as the first one.
1! : CLEVER GIRL! I'LL GIVE HER THAT!
run 0 -5 -30
run 1 -7 30
run a -5 26
run b -5 -24
wait 5500

@shredder 1 at=1740,43,1760,105,104
beast a 4260 -2 4 left
0: This is a shredder. It was the Venture Company's. I won it at cards.
0: It cuts down trees. I've nothing against trees. But look at it. LOOK at it. It's got ARMS.
0: I only want it to wave. Shredder! Wave!
do a attack
wait 1500
0: That's not a wave. That's what it does to trees. Shredder! WAVE! Like this!
do 0 wave
wait 1500
do a attack
hit a 0
fling 0 3 -12 5
wait 2000
0: ...It's trying. I saw it in the elbow.
wait 2000

@arena 3 at=1741,35,1737
go 0 -2 0
go 1 0 -4 right
go 2 0 4 left
draw 1
draw 2
0! : LADIES! GENTLEMEN! LIVE FROM THE ROAD TO THE GURUBASHI ARENA!
0! : IN THE LEFT CORNER, FROM A SMALL VILLAGE NOBODY COULD FIND, {1}!
do 1 flex
wait 1200
0! : AND ON THE RIGHT, WHO ONCE ATE A WHOLE CROCOLISK FOR A BET... {2}!
do 2 roar
wait 1200
0! : THE PRIZE TODAY IS ONE CHEST, CONTENTS UNKNOWN! FIGHT!
brawl 1 2 7
pose 2 dead
0! cheer: IT'S OVER! IT'S ALL OVER! {1} IS YOUR CHAMPION!
1: What's in the chest?
0: There's no chest. It comes every three hours. We're only practising.
2: I LET him win for a CHEST?
wait 1500

@pearl 2
as 1 871
0: Tell your murlocs there's been a mistake. I BOUGHT this pearl. In a shop. In Booty Bay.
1: Mrrgl glrl. Mglrmglmglmgl.
0: He says it's his grandmother's.
0: Did his grandmother sell it to a goblin?
1! roar: MGLRMGL!
0: She did. I see. And did she get a good price?
1 cry: ...Mrgl.
0: Three copper! For THIS? Right. That's it. That's the last time I shop with that goblin.
0: Come on. We're both going back there. You do the noise, and I'll do the sums.
1! roar: AAAUGHIBBRGUBUGBUGRGUGUG!
0 cheer: Just like that!
go 0 -4 28
go 1 -4 26
wait 5500

@panther 1
beast a 736 1 3 left
look 0 a
0: I was supposed to bring Nesingwary ten of you. He's got a list. Ten panthers, then ten more, then the big one.
0: I've done tigers. I've done raptors. I'm so tired.
a: Purrr.
0: I came to see the jungle. I'd read about it. Nobody told me it would all be TENS.
pose 0 sit
pose a sit
0: We could just sit here. You don't count me, and I don't count you.
a: Purrr.
wait 2500
0: ...There's a parrot up there. Look. That's ONE parrot. That's a good number of parrots.
wait 3000
)ZONE" },

    };
    return texts;
}

std::vector<ZoneText> ZoneTexts()
{
    std::vector<ZoneText> all;
    for (std::vector<ZoneText> const* part : { &ZoneTextsEast1() })
        all.insert(all.end(), part->begin(), part->end());
    return all;
}
}
