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

// Every word the realm's tales say. custom_tales.cpp decides who says them.
//
// A line break is a pause: each part is a speech bubble of its own, so none may
// pass 255 characters once the names are in. Nobody's gender is known here, the
// listener's or the speaker's, so no line may assume it.
//
//   {name} {race} {class}   the person
//   {bot}                   the speaker
//   {other}                 whoever else the tale is about
//   {weapon}                what the person is holding
//   {how}                   how they last killed this bot: "with Fireball"
//   {youkilled} {itkilled}  how often: "once", "twice", "5 times"
//   {score} {tally}         the bare numbers, its kills and theirs
//   {zone} {foe} {place} {deed}   where they stand, and what is said of it
//   {price}                 the sellsword's

#include "custom_tales.h"

#include "Random.h"

#include <array>
#include <iterator>
#include <vector>

namespace
{
    using Tales::Moment;
    using Tales::Tale;

    char const* const kKeys[] =
    {
        "any", "rhymer", "scorekeeper", "coward", "herald", "preacher", "collector", "mimic", "twins",
        "deathless", "duelist", "drunk", "seer", "cultist", "sellsword", "whisperer", "beastmaster",
        "berserker", "friend", "duel", "laststand", "captive", "deserter", "blooddebt", "debtrepaid",
        "lastwords", "camp", "grave", "tavern", "stranger", "traveller",
        "grudge", "marked", "homeward", "rival", "hunters"
    };
    static_assert(std::size(kKeys) == size_t(Tale::Max));

    struct Line
    {
        Tale Who;
        Moment When;
        char const* Text;
    };

    Line const kLines[] =
    {
        // ------------------------------------------------------------ the errands
        // A grudge and its rival tell the same story, A to D. {other} is the other one of them.
        { Tale::Grudge, Moment::A, "{name}. You look like somebody who finishes things.\n{other} and I held a ford together once. When it got bad I looked round, and {other} was on the far bank already, cutting the rope.\nThere were eleven of us still on it. And now {other} is here, in {zone}. Eating. Sleeping.\nGive me twenty minutes of your road, and help me finish it. Nod, and I'll show you where." },
        { Tale::Rival, Moment::A, "So {other} found somebody. {other} always finds somebody.\nDid you get the one with the rope, {name}? I did cut it. {foe} were ALREADY on it, forty of them, and there was a village behind me.\nI've got eleven names on this arm. Look. {other} can't tell you a single one of them.\nGo on, threaten {other} instead. See what's under all that grief. Or don't, and let's get on with it." },
        { Tale::Grudge, Moment::B, "There was a tin under my floorboards. My daughter's wedding money, nine years of it.\n{other} ate at my table on the Sunday. On the Monday there was a hole in the floor.\nShe got married in her work dress, {name}. She says it doesn't matter. It matters to ME.\n{other} is here in {zone}. Twenty minutes, that's all I'm asking. Nod, and we'll go and settle it." },
        { Tale::Rival, Moment::B, "The tin. Did {other} tell you about the TIN?\n{other} drank it. Every coin. I watched it go across the bar, a wedding at a time. I'd even put some IN there, so the girl would have something.\nBut somebody had to have stolen it, didn't they? So it was me.\nTry threatening {other}, {name}, and see who goes for a weapon first. Or do what you came for." },
        { Tale::Grudge, Moment::C, "I had a brother. He was slow, and he was kind, and {other} told him there was gold down the old shaft.\nIt was a joke. He went down there. It was meant to be a JOKE.\nI've been up and down {zone} looking for somebody who'd come with me and not ask me if I'm sure.\nTwenty minutes. Nod, {name}. And don't ask." },
        { Tale::Rival, Moment::C, "A joke? Is that what {other} says it was?\nThere WAS gold, {name}. There was a share each, and a rope each, and only one of those two brothers ever came up.\nI was holding the lamp. I saw who let go of what.\nThreaten {other}. Ask what paid for that coat. Or go ahead, and then there's nobody left who saw it." },
        { Tale::Grudge, Moment::D, "{other} sings a song about me in every inn between here and {place}.\nIt has nine verses. I fall in the trough in four of them.\nI don't want anybody HURT, exactly. No. No, I do. I've thought about it a great deal, and I do.\nNod, {name}, and let's be quick about it, before there's a tenth." },
        { Tale::Rival, Moment::D, "Is that {other}? Did {other} bring a FRIEND? Oh, this is going in the song.\nIt was only five verses until last month, {name}. Then {other} set fire to my mother's stall. She sold RIBBONS.\nSo now it's nine, and I've told her it'll be twelve.\nYou can put a stop to it. Or you can threaten {other}, and I'll put you in it. You'd come out of it very well." },
        { Tale::Grudge, Moment::E, "{other} was {where}, last I heard. I'd know that walk anywhere." },
        { Tale::Grudge, Moment::E, "{where}. That's where {other} will be. I've been told it by three people, and I paid two of them." },
        { Tale::Grudge, Moment::F, "Keep on. {other} is {where}." },
        { Tale::Grudge, Moment::F, "{where}, {name}. I can feel it in my teeth." },
        { Tale::Grudge, Moment::G, "Don't you LISTEN to that, {name}! That's how it's done! That is how {other} always does it!" },
        { Tale::Grudge, Moment::G, "You see? You SEE? So reasonable! Everybody always thinks {other} is so REASONABLE!" },
        { Tale::Grudge, Moment::H, "...That's it, then.\nI thought it would feel like something. I've been putting this by for whoever stood next to me when it happened. Here. It's a good one.\nI'm going home, {name}. I'm going to sit by a fire, and find out what I'm like when I'm not angry." },
        { Tale::Grudge, Moment::Accept, "Thank you. I'd nearly stopped asking people.\nTwenty minutes, {name}. After that {other} will have moved on again, and so will I." },
        { Tale::Grudge, Moment::Refuse, "No. It isn't your quarrel. The last one said that, too." },
        { Tale::Grudge, Moment::Leave, "No... no, forget it. The trail's cold. I can tell. It's cold again." },
        { Tale::Grudge, Moment::Farewell, "That's the time gone, {name}, and the trail's gone with it. It's all right.\nThere's always another twenty minutes." },
        { Tale::Grudge, Moment::Turned, "You as well? {other} got to you AS WELL?" },
        { Tale::Grudge, Moment::Slain, "I would have... remembered them... if anybody had asked me..." },
        { Tale::Grudge, Moment::Slain, "Tell {other}... no... don't tell {other} anything..." },
        { Tale::Grudge, Moment::Fallen, "Don't stop... don't stop now... finish it..." },
        { Tale::Grudge, Moment::Letter, "What I owed you\nIf this has reached you then I did not see the end of it, and you did.\n\nI wrote it out beforehand, as I know what I am like in a fight.\n\nWhat is in here was for whoever stood next to me. I hope it was quick. I hope I was a help.\n\nPlease do not write back to say whether {other} said anything about me." },
        { Tale::Rival, Moment::Struck, "So that's the story you liked better." },
        { Tale::Rival, Moment::Attack, "Fine. FINE. I'm tired of telling it anyway." },
        { Tale::Rival, Moment::Mid, "What did {other} promise you? I'd have paid DOUBLE!" },
        { Tale::Rival, Moment::Low, "There's two sides to it, {name}! There's always TWO SIDES!" },
        { Tale::Rival, Moment::Slain, "It didn't... happen... the way {other} told it..." },
        { Tale::Rival, Moment::Accept, "It was you, wasn't it? {other} is dead, and I can stop looking behind me.\nNobody ever hears the second half, {name}. I'd got used to it.\nI had nothing planned but watching the road for the rest of my life. I'll walk with you a while. No charge." },
        { Tale::Rival, Moment::Refuse, "You didn't have to do that.\n...Thank you. I'm going to go and stand somewhere else for a bit. With my back to things." },
        // Marked and the hunters: one paper, three stories. {other} is who they are after.
        { Tale::Marked, Moment::A, "Don't turn round. Keep looking at me, and nod now and then, as if I'd said something funny.\nThere are people coming after me, {name}. They've got a paper with my face on it. It's a GOOD drawing.\nThey'll be here inside of twenty minutes. But they'd think twice, if I was with somebody like you.\nNod. Please. I'll make it worth it." },
        { Tale::Hunters, Moment::A, "Afternoon, {name}. It's the one you've got with you we want. {other}. We've a paper.\nIt's a good likeness, isn't it? It says {price}, and half of that's yours if you go and look at a tree for a minute.\nNod, and we'll be quick about it. Shake your head, and we'll have to be quick about the both of you." },
        { Tale::Marked, Moment::B, "I kept the books for some people, {name}. Six years. Then I read them out, in a room full of guards at {place}.\nThey've sent somebody to have a word with me. Two somebodies. I saw them at the last well, asking.\nI can add up. I can see how it comes out if I'm by myself.\nWalk with me, just until they've been. Nod, and I'll see you right. I'm very good at seeing people right." },
        { Tale::Hunters, Moment::B, "That's our bookkeeper you've got there, {name}. Hello, {other}. You're looking thin.\nEleven of us went to the mines on {other}'s arithmetic. We'd like to go over the figures again.\nThere's {price} on it, and we can do halves. We can do halves, can't we, {other}?\nNod, and off you go. Shake your head, and that's two graves, and I've only brought the one shovel." },
        { Tale::Marked, Moment::C, "I won a race I'd been paid to lose, {name}. The horse didn't KNOW. How do you tell a horse?\nThere are some very disappointed people coming up that road.\nNod, and I'm your cousin. I'm your cousin, and I've been with you all day, and I don't even like horses." },
        { Tale::Hunters, Moment::C, "Lovely day, {name}. Is this the cousin? We heard there was a cousin.\nThat horse cost us a boat, {other}. We'd had a NAME painted on it.\nThere's {price} for whoever hands you over, and we'd settle for half, and no hard feelings.\nNod, {name}, and we'll take it from here. Shake your head, and we'll take it from both of you." },
        { Tale::Marked, Moment::E, "{name}? Don't nod. Whatever you do. Don't NOD." },
        { Tale::Marked, Moment::E, "Cousin? Friend? It'd be a very good moment to shake your head." },
        { Tale::Marked, Moment::F, "You nodded. I SAW you nod, {name}!" },
        { Tale::Marked, Moment::H, "Is that... is that all of them? That's all of them.\nNobody ever shook their head before, {name}. I've had four people nod.\nHere. I'd kept it back to buy my way out with. I think I'm out.\nI'm going home. I'm going to give my real name at the inn, and have the soup." },
        { Tale::Marked, Moment::Accept, "Bless you. Right. Walk normally. How do people walk?" },
        { Tale::Marked, Moment::Refuse, "No. I wouldn't, either." },
        { Tale::Marked, Moment::Leave, "Oh, no. No, they've seen us. Forget my face. Everybody else has got a drawing of it." },
        { Tale::Marked, Moment::Farewell, "They've gone right past us, haven't they? They've gone right past.\nI'll chance it on my own from here. If anybody asks, {name}, I was taller." },
        { Tale::Marked, Moment::Turned, "You're one of THEM? The whole TIME?" },
        { Tale::Marked, Moment::Slain, "I was... very nearly... your cousin..." },
        { Tale::Marked, Moment::Fallen, "Don't let them... have the drawing..." },
        { Tale::Marked, Moment::Letter, "From your cousin\nI left this at the inn with instructions, in case I did not come in for my supper.\n\nIf you are the one who shook your head, it is yours. I would have liked to have seen their faces. I would have liked to have seen anybody's face, doing that.\n\nI know you were not paid. I kept books for a living, and I can tell you it has been entered." },
        { Tale::Hunters, Moment::Accept, "Very sensible. Mind the road, {name}. Come along, {other}. Don't run. You know it only makes us run." },
        { Tale::Hunters, Moment::G, "Oh. Well. That's that done, then.\nNo, no, it was very neat. You'll be wanting your half, {name}. We'll have it sent on." },
        { Tale::Hunters, Moment::Attack, "Oh, now, that's a shame. I LIKED you." },
        { Tale::Hunters, Moment::Leave, "We'll wait, then. We're good at it. You'll have to sleep sometime, {other}." },
        { Tale::Hunters, Moment::Mid, "This was NOT on the paper!" },
        { Tale::Hunters, Moment::Slain, "Half... you could have had... half..." },
        { Tale::Hunters, Moment::Slain, "It was... such a good... drawing..." },
        { Tale::Hunters, Moment::Letter, "For work done\nWe found {other} where you had left off, {name}. It was neater than we would have managed.\n\nThe paper says the money goes to whoever did it, and we are honest people, in our way. Half is enclosed. The other half was for the artist.\n\nIf you should ever want regular work, go and stand by a road somewhere. We will know you. We have had you drawn." },
        // Homeward. {other} is the town.
        { Tale::Homeward, Moment::A, "Is that the way to {other}? I've been gone nine years, {name}, and they've moved the road.\nNo. They haven't moved the road. I've asked four people already. I get as far as the last hill, and then I find a reason to turn round.\nWould you walk me in? Just nod. And don't let me stop on the hill." },
        { Tale::Homeward, Moment::B, "I've got a letter here for a woman in {other}. I told him I'd bring it. He was... he'd been very brave.\nI've had it a year, {name}. I keep finding that I'm going the other way.\nCome with me? Nod, and I'll give it to her. I will, this time, if there's somebody watching." },
        { Tale::Homeward, Moment::C, "I left the gate open, {name}. In {other}. The night {foe} came. Nobody knows that it was me.\nI'm going to tell them. Tonight. I'd like to get there first, that's all, and I'm not to be trusted on my own.\nNod, and walk with me. Only as far as the first door." },
        { Tale::Homeward, Moment::E, "It's {where}. I could find it in the dark. I've been careful not to." },
        { Tale::Homeward, Moment::D, "{other}'s {where}. I'm only saying. We could go round." },
        { Tale::Homeward, Moment::D, "It's {where}. Is it me, or is it getting closer?" },
        { Tale::Homeward, Moment::F, "That's our chimney. That's our... somebody's painted the door.\nShe's at the window. She's seen me. She's... {name}, she's LAUGHING.\nTake this. It was my fare, for leaving again. I'm not going to need it." },
        { Tale::Homeward, Moment::G, "That's her. She's hanging out the washing. It's still a good day, over there. She doesn't know yet.\nI'm going to let her finish the sheets. Then I'll go across.\nHere, {name}. He gave me this for my trouble. I think it was you that took the trouble." },
        { Tale::Homeward, Moment::H, "They've put a bell on the gate. That's... good. That's sensible.\nThey're lighting the lamps. I know all of their names. I know who isn't there, as well.\nTake my purse, {name}. Whatever they decide, I'd sooner not have money on me. Thank you for not letting me stop." },
        { Tale::Homeward, Moment::Accept, "Right. Good. Now, before I think about it." },
        { Tale::Homeward, Moment::Refuse, "No, you're right. It's late. Tomorrow would be better. Tomorrow's always better." },
        { Tale::Homeward, Moment::Leave, "Do you know, I think it's going to rain. I'll go tomorrow." },
        { Tale::Homeward, Moment::Farewell, "That's far enough, {name}. It was a good try. It's the closest I've been.\nI only have to manage it the once." },
        { Tale::Homeward, Moment::Turned, "Here? I was nearly THERE. {name}, I was nearly there!" },
        { Tale::Homeward, Moment::Slain, "Don't tell them... I was... on my way..." },
        { Tale::Homeward, Moment::Fallen, "You go on... you tell them... tell them I was... coming..." },

        // ------------------------------------------------------------ the secrets
        // What somebody hears who took one of them at its word, and how it greets them afterwards.
        { Tale::Rhymer, Moment::Secret, "...Say that again. That RHYMED.\nMy sister used to do that. I'd give her a line, and she'd throw back the end of it, all the way to market and all the way home.\nThe plague year took her. I've not had an answer since. I thought if I made enough people angry, somebody would finish one just to shut me up.\nHere. It's the prize purse from the inn at {place}. It was always meant for the better poet." },
        { Tale::Rhymer, Moment::YouFound, "There once was a {class} called {name},\nWho answered. I've not been the same.\nI would challenge you, quite,\nBut it's such a nice night,\nSo I'll bow, and go back how I came." },
        { Tale::Coward, Moment::Secret, "...Duke?\nThat was you. That was YOU. Don't do that to a man.\nI had two dogs, {name}. Duke and Biscuit. The night {foe} came to the farm, they stood in the doorway, and I went out of the window.\nI've been running ever since. It isn't the fighting I'm running from. It's that window.\nTake this. It was for a stone for them, only I never could think what to put on it." },
        { Tale::Coward, Moment::YouFound, "Don't bark. Please.\n...All right. Once.\nI went back, {name}. I put up a stone. It says GOOD. I couldn't afford the rest of it, and then I thought, no. That's all of it." },
        { Tale::Herald, Moment::Secret, "Is that... APPLAUSE? {other}! {other}, listen! Somebody is CLAPPING!\nThere's no tournament, {name}. There hasn't been one in nine years. {other} took a blow to the head in the last round, and hasn't said a word since.\nBut I saw a hand move once, when I shouted the name. So I shout the name.\nLOOK! That's a bow! That is a BOW! Take the purse! It's the champion's purse, it was always going to go to somebody! AND THE CROWD GOES WILD!" },
        { Tale::Herald, Moment::YouFound, "IT IS {NAME}! IT IS THE ONE WHO CLAPPED!\nThe champion SPOKE, {name}! On Tuesday! One word! It was \"louder\"!\nTHE CHAMPION WISHES YOU WELL! I'm fairly sure! I'm nearly certain!" },
        { Tale::Preacher, Moment::Secret, "Warm... oh... it is only warm..." },
        { Tale::Preacher, Moment::Letter, "To whoever was kind\nI had a farm in Lordaeron. When the plague came I buried my mother, and in the morning she was standing in the yard.\n\nI could not do it. I ran, and somebody else had to, and there were others before they did.\n\nSo I joined the ones with the torches. I said it was for the Light. It was so that there would be somebody near me with a torch when it was my turn.\n\nI have carried this in my coat for whoever that is. It was put by for a headstone, but if you did it properly I will not be needing one.\n\nThank you for not letting me stand in anybody's yard." },
        { Tale::Preacher, Moment::YouFound, "You burned me, {name}. I begged for it, and you did it.\nAnd I still got up. Three days in the grass, grey as ash, looking at my own two hands.\nThere wasn't any yard. Nobody screamed. I walked to {place}, and a woman there gave me some bread.\nI'm not afraid of it any more. I thought you ought to be told." },
        { Tale::Collector, Moment::Secret, "Where is it? It was in your hand. It was RIGHT THERE.\n...You put it away. Nobody puts it away. They hold on until I pry.\nMy father was a smith at {place}. He sold every good thing he ever made so that we'd eat, and at night he said them over by name, like children.\nI've been buying them back. Then I ran out of money, and I went on getting them back. He's been dead eleven years.\nHere. That's what I'd set aside for yours. Keep hold of it, {name}. Somebody was proud of that." },
        { Tale::Collector, Moment::YouFound, "Don't show me. No, don't. I'll only want it.\nI hung them all on a fence by the road, {name}, and in the morning they'd gone to people.\nI kept the one. It's a horseshoe. He was terribly proud of that horseshoe." },
        { Tale::Mimic, Moment::Secret, "You said it. You said it after ME.\nNobody's ever done that. I do it. That's how it goes, I do it and then people hit me.\nThere was a mirror in the house where I was born, and there wasn't anybody else. I learned a face from it. Then I came out on the road, and everybody had one already.\nSo I thought, that's how it's done. You find one, and you take it.\nHere. People give each other things. I've seen them do it." },
        { Tale::Mimic, Moment::YouFound, "Hello, {name}. I'm {bot}.\nI made that up myself. How I said it, I mean. I've been practising.\nI won't keep you. That's what people say, isn't it? I'll think of one of my own for next time." },
        { Tale::Deathless, Moment::Secret, "New one... on me... well done..." },
        { Tale::Deathless, Moment::Letter, "One fewer\nI keep a list, {name}. Drowned, twice. Burned, three times. A boar. A chandelier. You, before now, and now you again, and it was not the same as the last time.\n\nMy wife went in the one way I have never managed. Quietly, in her own bed, with the window open. I have been to every other door there is since then, in case she is standing behind one of them.\n\nShe was not behind yours. But it was a new one, and there cannot be many left.\n\nThis is what I had put by for whoever found me the next." },
        { Tale::Deathless, Moment::YouFound, "There you are. I crossed yours off, {name}, and I looked at what was left.\nThere's only the one. The bed, and the window.\nI thought I might stop dying for a bit, and go home, and see if I can get to it the ordinary way. It could take me thirty years. She'd like that. She always said I rushed." },
        { Tale::Duelist, Moment::Secret, "You bow? To me? Down here?\nMy teacher had a rule, {name}. The loser bows, and the winner walks away and doesn't look back. I beat him when I was nineteen. He bowed, and I walked away.\nI didn't look back. That was the rule. He'd been bleeding under his coat the whole time.\nI've been trying to lose properly ever since. I never once thought that the winner could just... bow.\nThis was his. It isn't much. He'd have liked you. He'd never have said so." },
        { Tale::Duelist, Moment::YouFound, "{name}. No, leave it in the sheath. I only came to bow, and you'll kindly let me go first.\nThere.\nI went to see his daughter. I told her about the coat. She'd always known. She had me stay for supper." },
        { Tale::Drunk, Moment::Secret, "There. That's it. That's all I was after.\nI used to drive the beer cart out of {place}, {name}. My brother sat where you're sitting. I told him I was fine to drive. I TOLD him.\nEverybody that's come over a hill since, I've thought, that's him, he's walked home, and he is going to be FURIOUS.\nAnd you just sat down. He'd have just sat down.\nTake the cart money. I'm not getting another cart." },
        { Tale::Drunk, Moment::YouFound, "It's water. Smell it. Go on. It's WATER.\nEleven days, {name}. It's horrible. Everything's got edges.\nI went and told his wife. She knew. She'd known the whole time, and she'd kept me a chair." },
        { Tale::Seer, Moment::Secret, "...Oh.\nThe hand there. The grass. The face, just like that. It's you. It was always you, and you're only lying down.\nI've had that dream since I was six. I told my mother somebody would lie at my feet and it would be my doing, and she sent me to the temple that same week.\nI never saw any blood, {name}. I just never said so. I didn't think it MATTERED.\nTake this. And do get up. I've got to write to my mother." },
        { Tale::Seer, Moment::YouFound, "I knew you'd be here!\nNo, I didn't. It's stopped. I haven't the faintest idea what happens next, {name}, I slept until NOON.\nShe wrote back. It was one line. It said the door had never been locked." },
        { Tale::Cultist, Moment::Secret, "MASTERS! You answered! I KNEW you would, I knew if I only...\n...That came from over there. That was you.\nFour years, {name}, and they've never said one word to me. The others all hear them. I said I did too. I'd had the robe made.\nI only went in because it was raining, and somebody held the door.\nHere's the tithe. I was going to leave it for the dark. I don't think the dark was ever going to say thank you." },
        { Tale::Cultist, Moment::YouFound, "I've joined a choir, {name}. An ordinary one. We're dreadful.\nThey asked me could I hear the others all right.\nAnd I COULD." },
        { Tale::Whisperer, Moment::Secret, "Stop it. Stop. Please. It's so LOUD.\nI was under the floor when {foe} came through, {name}. Nine hours. My mother had her hand over my mouth. She said, if you have to, whisper. Only ever whisper.\nThey found her first. So nobody ever came back and told me I could stop.\n...Did you hear that? Just then? That was my voice. That was my real one.\nTake it, take all of it. I'm going to go and shout at a tree." },
        { Tale::Whisperer, Moment::YouFound, "GOOD EVENING, {NAME}!\nIs that too much? I can't tell yet. A man at {place} asked me to keep it down, and I burst into tears, and then I bought him a drink.\nANYWAY! GOODBYE!" },
        { Tale::Beastmaster, Moment::Secret, "She let you do that.\nShe bit the last one. She bit the PRIEST. She isn't mine, {name}. She was Elsa's, and she's never cared for me.\nThe day after we buried Elsa she got up and walked out of the door, and I went after her, because what else was there? Four years. I tell people it's a hunt.\nI think she's been looking for somebody with the right sort of hands.\nHere. It's her meat money. She says you're to have it. I'm not making that one up." },
        { Tale::Beastmaster, Moment::YouFound, "She heard you coming a mile off, {name}. Look at that tail.\nShe sleeps on the bed now. On Elsa's side.\nWe've neither of us said anything about it." },
        { Tale::Berserker, Moment::Secret, "...{bot}?\n...{bot}. That is... me. That was me.\nThere was a list on the wall, at {place}. Who was to hold the gate. I could not read. So I learned one name. The one at the top. The captain's.\nIt was {name}. I have been looking... to say to the captain... that we held.\nYou are not the captain. This is his pay. Nobody came for it. You came." },
        { Tale::Berserker, Moment::YouFound, "{bot}.\nGood... evening... {name}.\nI have nineteen words now. A woman at {place} is teaching me. Tomorrow... is... \"cabbage.\"" },
        { Tale::Friend, Moment::Secret, "What are you doing? What are you... oh.\nI robbed the last four, {name}. They were all lovely. We'd walk along, and I'd think, not this one. This time I won't. And then we'd get to the quiet bit of the road.\nSomebody did it to me first. I'd thought he was my friend. I suppose I wanted to know what it looked like from his side.\nIt doesn't look any better from here.\nTake it. It's what I had off them. They'd have liked you as well." },
        { Tale::Friend, Moment::YouFound, "{name}! Look, nothing up the sleeves. Nothing in the boots. I walk along with people now and nothing HAPPENS. It's marvellous!\nGoing my way? Nod, and I'm with you. And this time I mean WITH you." },
        { Tale::Grave, Moment::Secret, "{other} would have had that out of my hand by now. No, go on. Drink.\nWe were going to open an inn, the two of us. {other} had the name picked and everything. The Third Stool.\nOne for {other}, one for me, and one for whoever walked in.\nEvery year I pour the one, and I drink the one, and there's always one left over.\n...Well. There you are, then. Take the bottle." },
        { Tale::LastWords, Moment::B, "Would you... stay a minute... just until..." },
        { Tale::LastWords, Moment::C, "Is it getting dark? It's early... for it to be getting dark..." },
        { Tale::LastWords, Moment::Secret, "There... that... that is better..." },
        { Tale::LastWords, Moment::Letter, "Found in a coat, for the one who stayed\nThey tell you to write one of these before you go anywhere, so this is my ninth.\n\nThe first eight were to my mother, and they were all about how brave I was being. This one is to you. I don't know who you are.\n\nI was never much afraid of the thing itself. I was afraid it would be somebody in a hurry.\n\nIf you stopped, even for a minute, then it wasn't. That's all. I wanted to thank you beforehand, as I didn't expect to be able to do it after.\n\nThe money was for drink. Have one, and sit down while you have it." },
        { Tale::LastWords, Moment::D, "Found in a coat, for the one with the light\nMy mother kept a lamp in the window whenever my father was out on the boats.\n\nThe night he didn't come in she left it burning until morning, and then all that winter, and after that it was just a thing our house did. The whole village could see it. I used to be ashamed.\n\nI carry the price of a jar of lamp oil wherever I go. I never could have told you why.\n\nIf anybody lit something for me, at the end, I would like them to know that I saw it. I was only a little way off." },

        // ------------------------------------------------------------ the Rhymer
        { Tale::Rhymer, Moment::First, "There once was a {class} called {name},\nWho wandered {zone} seeking fame.\nI sharpened my knife,\nAnd I followed that life,\nAnd tonight I shall finish the same." },
        { Tale::Rhymer, Moment::First, "Good evening! I'm told you can fight.\nI have walked since the middle of night\nTo learn if it's true,\nAnd to make one of you\nInto verse. Do hold still while I write." },
        { Tale::Rhymer, Moment::First, "A {race} came strolling, alone,\nThrough a part of the world I call home.\nI said, \"What a treat!\nHere is somebody sweet\nTo be carved on a small piece of stone.\"" },
        { Tale::Rhymer, Moment::ItWon, "There once was a {class} who died\nWith a look of such terrible pride.\nI have told it in inns\nTo a great many grins.\nShall we give them a sequel outside?" },
        { Tale::Rhymer, Moment::ItWon, "Oh, {name}! You've recovered, I see!\nLast time you went down on one knee,\nThen both, then your face.\nWhat an elegant grace!\nWould you kindly repeat it for me?" },
        { Tale::Rhymer, Moment::YouWon, "There once was a poet you slew,\n{how}, and quite messily too.\nI lay in the mud\nAnd I wrote, in my blood,\nForty verses. They're all about you." },
        { Tale::Rhymer, Moment::YouWon, "I was dead. It was dull. It was cold.\nThere was nobody there to be told\nHow I loathe you, {name}.\nSo I got up and came.\nNow you'll hear it, a hundredfold." },
        { Tale::Rhymer, Moment::YouSpared, "You spared me! How noble! How sweet!\nThey have laughed at me all down the street.\n\"There's the bard {name} let live!\"\nThat I cannot forgive.\nI had rather been dead at your feet." },
        { Tale::Rhymer, Moment::YouMocked, "You laughed. I remember the sound.\nI was there, on my knees, on the ground.\nI have found it a rhyme:\nIt is \"after,\" this time,\nAs in \"after, no body was found.\"" },
        { Tale::Rhymer, Moment::YouFled, "A {race} there was, fleet of heel,\nWho ran at the first glint of steel.\nRight through {zone} they tore,\nAnd I laughed till I swore\nI would ask you: how did it feel?" },
        { Tale::Rhymer, Moment::ItFled, "It's true that I ran, and ran fast.\nBut a poet must live to the last.\nI have mended my rhyme,\nAnd my nerve, in that time,\nAnd I'm here to discuss what is past." },
        { Tale::Rhymer, Moment::YouHelped, "We walked for a while, you and I.\nI composed. You made everyone die.\nIt was good. It is done.\nThere was only the one\nLittle grudge. And it never went by." },
        { Tale::Rhymer, Moment::Hates, "I have tried, {name}, to rhyme about spring,\nAbout rivers, and birds on the wing.\nBut each verse that I start\nHas your knife in its heart.\nI hate you. I hate you. I sing." },
        { Tale::Rhymer, Moment::Hates, "They ask why I never write more\nAbout love, or the sea, or the war.\nI say, \"Look at this list.\nIt's the times that I missed.\"\nThen I sharpen my pen on the floor." },
        { Tale::Rhymer, Moment::NoWar, "You won't raise a blade? What a bore!\nThere's no song in a {class} off of war.\nWhen you've found where your spine is,\nCome find where my line is.\nI'll be humming outside of your door." },
        { Tale::Rhymer, Moment::Attack, "Enough verse. Now the chorus!" },
        { Tale::Rhymer, Moment::Attack, "En garde! And do try to die on the beat!" },
        { Tale::Rhymer, Moment::Struck, "You struck me mid-stanza! You BRUTE!" },
        { Tale::Rhymer, Moment::Struck, "NOBODY interrupts before the fifth line!" },
        { Tale::Rhymer, Moment::Mid, "A feint, and a cut, and a groan! Keep going, this one writes itself!" },
        { Tale::Rhymer, Moment::Mid, "You are RUINING the metre!" },
        { Tale::Rhymer, Moment::Low, "Not the hands! I write with those!" },
        { Tale::Rhymer, Moment::Yield, "Stop! Stop! There's no rhyme for \"I yield\"!\nThere is \"field.\" There is \"shield.\" There is \"healed\"...\nLet me live, {name}, do,\nAnd I'll finish it true.\nOr go on, and my lips shall be sealed." },
        { Tale::Rhymer, Moment::Spared, "You'll regret this in five lines or less." },
        { Tale::Rhymer, Moment::Spared, "Mercy! Ugh. Do you know how HARD it is to rhyme \"mercy\"?" },
        { Tale::Rhymer, Moment::Mocked, "Laugh, then. I'll put it in the next one. I'll put ALL of it in the next one." },
        { Tale::Rhymer, Moment::Slain, "Oh no... it doesn't even... scan..." },
        { Tale::Rhymer, Moment::Slain, "What... rhymes... with..." },
        { Tale::Rhymer, Moment::Kills, "There once was a {class}. The end." },
        { Tale::Rhymer, Moment::Kills, "{name} came into {zone} feeling grand,\nWith a {weapon} held tight in one hand.\nNow the crows have the rest,\nAnd I must say, the best\nOf my verses are written on sand." },
        { Tale::Rhymer, Moment::Chase, "Come back! There's a FIFTH LINE!" },
        { Tale::Rhymer, Moment::Leave, "I'll be back when I've thought of a rhyme for your name. It won't be a kind one." },
        { Tale::Rhymer, Moment::Offer, "You could kill me. You didn't. How queer.\nI could walk with you, just while I'm here.\nI will fight, I will sing,\nI will rhyme everything.\nOnly nod, and I'll lend you my ear." },
        { Tale::Rhymer, Moment::Road, "We are walking. It's far. My feet ache.\nThere is nothing to kill but a snake.\nIf a {race} would stop\nFor a pint and a chop,\nWhat a wonderful song it would make." },
        { Tale::Rhymer, Moment::Road, "I am writing you down as we go.\nYou have terrible hair. Did you know?\nBut your footwork is neat\nFor a {class} with those feet,\nAnd I've only killed one other so." },
        { Tale::Rhymer, Moment::Farewell, "So here is the end of the lane.\nIt was pleasant. I shan't say it again.\nNext time that we meet,\nI'll be back on my beat,\nAnd you, {name}, will be back to being slain." },

        // -------------------------------------------------------- the Scorekeeper
        { Tale::Scorekeeper, Moment::First, "{name}. {race}. {class}. Just checking the spelling.\nNil and nil. Everybody starts at nil and nil." },
        { Tale::Scorekeeper, Moment::First, "New page. I do like a new page.\nYou're number four hundred and twelve, {name}. The first four hundred and eleven are settled." },
        { Tale::Scorekeeper, Moment::ItWon, "{score} to {tally}, {name}. In my favour. I have it written here if you would like to see." },
        { Tale::Scorekeeper, Moment::ItWon, "You are behind, {name}. {score} to {tally}. I thought you should know, in case you hoped nobody was counting." },
        { Tale::Scorekeeper, Moment::YouWon, "{tally} to {score}. To YOU. Do you know how that looks on the page?\nI had to use the red ink." },
        { Tale::Scorekeeper, Moment::YouWon, "I have been over it and over it. {tally} to {score}, and the last one was {how}.\nThere is no error in the sum. So the sum will have to change." },
        { Tale::Scorekeeper, Moment::YouSpared, "What do I write for mercy? There is no COLUMN for mercy!\nI've left it blank, {name}. I cannot sleep for that blank." },
        { Tale::Scorekeeper, Moment::YouMocked, "One entry, marked \"laughter.\" Yours. I have underlined it twice." },
        { Tale::Scorekeeper, Moment::YouFled, "\"Left the field.\" That's how I wrote you down. I was being polite. The page was not." },
        { Tale::Scorekeeper, Moment::ItFled, "Last time does not count. I left early. It is in the margin, see? \"Does not count.\"" },
        { Tale::Scorekeeper, Moment::Hates, "I have thrown the other pages away, {name}. It's just you now.\n{tally} to {score}. I say it before I sleep." },
        { Tale::Scorekeeper, Moment::NoWar, "Not at war? Then nothing counts today. I won't have an untidy page.\nI will keep your place, {name}." },
        { Tale::Scorekeeper, Moment::Attack, "Pen down. Sword up." },
        { Tale::Scorekeeper, Moment::Attack, "Next entry!" },
        { Tale::Scorekeeper, Moment::Struck, "\"Struck without warning.\" Noted!" },
        { Tale::Scorekeeper, Moment::Mid, "Half. I make that half. Of me, regrettably." },
        { Tale::Scorekeeper, Moment::Low, "The sum is wrong. The sum is WRONG!" },
        { Tale::Scorekeeper, Moment::Yield, "Wait. Stop. I concede the point.\nWrite it how you like, {name}. Only leave me alive to keep the book." },
        { Tale::Scorekeeper, Moment::Spared, "Then I owe you one. I have never owed anybody one. It's a horrible feeling." },
        { Tale::Scorekeeper, Moment::Slain, "Carry... the... one..." },
        { Tale::Scorekeeper, Moment::Kills, "{score} to {tally}. Thank you for your time." },
        { Tale::Scorekeeper, Moment::Chase, "I am putting that down as a RETREAT, {name}!" },
        { Tale::Scorekeeper, Moment::Road, "Wolves: nine. Bandits: four. Blisters: two. I'm keeping your book today as well as mine." },
        { Tale::Scorekeeper, Moment::Farewell, "Our account is square, {name}. I have closed the page.\nI shall open a fresh one tomorrow. You know how I am." },

        // ------------------------------------------------------------- the Coward
        { Tale::Coward, Moment::First, "HOLD! You face {bot}, scourge of {zone}! Slayer of... of a great many people! Larger than you!" },
        { Tale::Coward, Moment::First, "Yes! You! I've killed forty like you. Fifty. Before breakfast!\nIs that... is that {weapon} real?" },
        { Tale::Coward, Moment::ItWon, "HA! It's {name}! I killed you! Me! Nobody believed me! I've been telling EVERYONE!" },
        { Tale::Coward, Moment::YouWon, "Oh. Oh no. It's you. {name}. The one who did it {how}.\nI'm not shaking. It's the wind." },
        { Tale::Coward, Moment::YouSpared, "You let me go last time, {name}, and I want you to know I've been very brave since.\nVery brave! I have practised!" },
        { Tale::Coward, Moment::YouMocked, "They still do the laugh. YOUR laugh, {name}. In the barracks. When I walk in.\nWell, who's laughing today?" },
        { Tale::Coward, Moment::YouFled, "You RAN from me, {name}! From ME! Nobody has ever run from me!\nIt was the best day of my life. Do it again!" },
        { Tale::Coward, Moment::ItFled, "About last time. I had left something on the stove.\nThe stove is fine now. DEFEND YOURSELF!" },
        { Tale::Coward, Moment::Hates, "My mother asks about you, {name}. \"Is that the one who chases you?\" she says.\nI told her it would stop. I told her TODAY." },
        { Tale::Coward, Moment::NoWar, "Not fighting? You are not at war? Oh, thank the Light. I mean... COWARD! Yes! That's what you are!\nGood day!" },
        { Tale::Coward, Moment::Attack, "For glory! For me! Mostly for me!" },
        { Tale::Coward, Moment::Attack, "Right! Now! Any moment! NOW!" },
        { Tale::Coward, Moment::Struck, "OW! That HURT! We hadn't STARTED!" },
        { Tale::Coward, Moment::Mid, "You're supposed to be the one who's losing!" },
        { Tale::Coward, Moment::Low, "I'VE JUST REMEMBERED SOMETHING! ELSEWHERE!" },
        { Tale::Coward, Moment::Low, "This isn't running! This is... advancing! The other way!" },
        { Tale::Coward, Moment::Yield, "Please! Please, {name}. I've got a dog. I've got two dogs." },
        { Tale::Coward, Moment::Spared, "Thank you! Thank you! I'll tell everyone it was close!" },
        { Tale::Coward, Moment::Mocked, "Not you too..." },
        { Tale::Coward, Moment::Slain, "I should have... stayed... with the dog..." },
        { Tale::Coward, Moment::Kills, "I did it? I DID IT! DID ANYBODY SEE THAT? Did... is nobody... oh, COME ON!" },
        { Tale::Coward, Moment::Chase, "That's right! RUN! ...Please don't come back!" },
        { Tale::Coward, Moment::Offer, "You know, somebody like you ought to have somebody like me. To stand behind you. Well behind.\nJust nod. Please nod." },
        { Tale::Coward, Moment::Road, "What was that? Was that something? I'll check behind you. I'll check behind you for as long as it takes." },
        { Tale::Coward, Moment::Farewell, "I've been brave for half an hour, {name}. That's a record. I'm going to go and lie down." },

        // ------------------------------------------------- the Herald (A: champion)
        { Tale::Herald, Moment::First, "HEAR ME! Kneel, {race}, before the one they call {other}! Breaker of the Gate! The Quiet Death! The Last Thing {foe} Saw!\n{other} does not speak. {other} does not need to." },
        { Tale::Herald, Moment::First, "MAKE WAY! Make way for {other}! Who slew nine at {place}, and was home for supper!\nThe champion is looking at you, {class}. That is generally a bad sign." },
        { Tale::Herald, Moment::ItWon, "BEHOLD! It is {name}! Whom the great {other} has already killed!\nThe champion does not remember you. I had to point you out." },
        { Tale::Herald, Moment::YouWon, "HEAR ME! {name} approaches! Who struck down the great {other}! {how}! By TREACHERY!\nThe champion has not spoken of it. The champion does not speak. But I have seen the champion BROOD." },
        { Tale::Herald, Moment::YouSpared, "The great {other} permitted you to show mercy, {name}! It was a TEST! You FAILED it!" },
        { Tale::Herald, Moment::YouFled, "SEE! {name} the Swift! {name} the Suddenly Elsewhere! Will you RUN from {other} again?" },
        { Tale::Herald, Moment::ItFled, "The great {other} did not FLEE. The great {other} went to fetch a better sword. There. THAT one." },
        { Tale::Herald, Moment::Hates, "I've run out of titles, {name}! Every battle, you! I have had to start announcing YOU!\nThe champion is TIRED of you!" },
        { Tale::Herald, Moment::NoWar, "The champion does not fight the idle! Take up war, {name}, and be worthy of being killed!\nCome, great one. This one is not even in season." },
        { Tale::Herald, Moment::Attack, "The champion raises a hand! And so it BEGINS!" },
        { Tale::Herald, Moment::Struck, "You strike {other} UNANNOUNCED? I hadn't FINISHED!" },
        { Tale::Herald, Moment::Mid, "A scratch! Merely a scratch! The champion bleeds on purpose!" },
        { Tale::Herald, Moment::Low, "Great one? Great one, the left! THE LEFT!" },
        { Tale::Herald, Moment::Slain, "{other}...?\nNo. No, no. Get up. I've got a whole speech for when we win.\nI do not know what else to say. I only ever knew what to say about {other}." },
        { Tale::Herald, Moment::Kills, "And so fell {name}! Remember the place! {other} will not!" },
        { Tale::Herald, Moment::Chase, "FLEE, {name}! Flee, and tell them who you fled from! It's {other}! {other}! Shall I spell it?" },
        { Tale::Herald, Moment::Leave, "We are LEAVING! Do not follow! The champion dislikes being followed!" },

        // ----------------------------------------------------------- the Preacher
        { Tale::Preacher, Moment::First, "Come into the light, {race}. Closer. Yes... I thought so.\nThere's a grey look about the eyes. It begins there. It always begins there." },
        { Tale::Preacher, Moment::First, "The Crusade buried my whole village with its own hands, {class}. Clean work. Holy work.\nI've learned what the plague looks like before it knows itself. It looks like you." },
        { Tale::Preacher, Moment::ItWon, "I burned you once, {name}. I said the words. And here you stand, up and walking.\nWhat rises after it's been buried? Say it. Say what that makes you!" },
        { Tale::Preacher, Moment::YouWon, "You put me in the ground {how}, {name}, and the Light sent me back up.\nAsk yourself which of us it was that needed saving." },
        { Tale::Preacher, Moment::YouSpared, "You spared me. The unclean do not spare. I've prayed on it until my knees bled.\nIt was a trick. It has to have been a trick." },
        { Tale::Preacher, Moment::YouMocked, "Laugh again, {name}. The ones at {place} laughed. Then they coughed. Then they got up." },
        { Tale::Preacher, Moment::YouFled, "The righteous stand still for the flame, {name}. Only the sick run." },
        { Tale::Preacher, Moment::Hates, "I have a list, and there were a thousand names on it, and I've crossed out every one but yours.\nIt isn't the plague any more, {name}. I just want you to burn." },
        { Tale::Preacher, Moment::NoWar, "No. Not while you stand there with empty hands. The fire is a mercy, and it has to be chosen.\nI will pray for you, {name}. Loudly." },
        { Tale::Preacher, Moment::Attack, "Be cleansed!" },
        { Tale::Preacher, Moment::Attack, "The Light takes what the rot has touched!" },
        { Tale::Preacher, Moment::Struck, "There! THERE it is! The sickness shows itself!" },
        { Tale::Preacher, Moment::Mid, "I have been dead before! It is only a door!" },
        { Tale::Preacher, Moment::Low, "Light... why do you let it stand?" },
        { Tale::Preacher, Moment::Yield, "Hold. Hold, {name}. My hands are shaking. Look at them. They're grey.\nWhen did they go grey?" },
        { Tale::Preacher, Moment::Spared, "Mercy, from you. I'll have to start again. I'll have to start the whole list again." },
        { Tale::Preacher, Moment::Slain, "Burn me... please... don't let me get up..." },
        { Tale::Preacher, Moment::Kills, "Ash, and quiet, and no more suffering. You are welcome, {name}." },
        { Tale::Preacher, Moment::Chase, "Run, then! Carry it to your family!" },
        { Tale::Preacher, Moment::Road, "I look at you while you sleep, {name}. For the signs. You've none so far. I look anyway." },

        // ---------------------------------------------------------- the Collector
        { Tale::Collector, Moment::First, "Don't mind me. I'm only looking.\n{weapon}, is it? Lovely. There's a hook on my wall exactly that size." },
        { Tale::Collector, Moment::First, "I had a {race} last month. I've been wanting a {class} to go beside it.\nTurn round, would you? Slowly. Oh, that will do nicely." },
        { Tale::Collector, Moment::ItWon, "{name}! I have one of you already! The left glove. It's in the hall, under a little lamp.\nA pair would be nicer, wouldn't it?" },
        { Tale::Collector, Moment::YouWon, "You took something from me {how}, {name}. A whole life. I had only the one, at the time.\nI've left the space on the wall empty. It has your name under it." },
        { Tale::Collector, Moment::YouSpared, "I tried to hang up your mercy, {name}. It has no hook. It just lies there on the floor, and I walk round it." },
        { Tale::Collector, Moment::YouMocked, "I kept the laugh, {name}. In a jar. I'm going to put the rest of you in beside it." },
        { Tale::Collector, Moment::YouFled, "All I got last time was a footprint. I dug it up. It's a very good footprint.\nBut it isn't you." },
        { Tale::Collector, Moment::ItFled, "I left in a hurry. One should never rush a purchase. I have brought the good knife today." },
        { Tale::Collector, Moment::Hates, "I've sold the others, {name}. The orc's axe, the queen's comb, all of it. I needed the wall.\nIt's all for you now." },
        { Tale::Collector, Moment::NoWar, "No, no. Not in peacetime. They lose their colour.\nI'll wait until you are ripe." },
        { Tale::Collector, Moment::Attack, "Try not to scratch it!" },
        { Tale::Collector, Moment::Attack, "I'll take that {weapon}. And the hand." },
        { Tale::Collector, Moment::Struck, "Careful! You'll damage the PIECE!" },
        { Tale::Collector, Moment::Mid, "Oh, that edge! Oh, that is GOOD work!" },
        { Tale::Collector, Moment::Low, "I'm the one who does the collecting! ME!" },
        { Tale::Collector, Moment::Yield, "Take something! Take anything! There is a king's tooth in my left boot!\nOnly don't hang me on a wall, {name}. I know what it's like, on the wall." },
        { Tale::Collector, Moment::Spared, "You're letting a piece go? Out of the set? What sort of person ARE you?" },
        { Tale::Collector, Moment::Slain, "Who... will dust... them..." },
        { Tale::Collector, Moment::Kills, "Mint condition. Well. Very good condition." },
        { Tale::Collector, Moment::Chase, "Come back! You'll get MUD on it!" },
        { Tale::Collector, Moment::Road, "That one we just killed. You didn't want its teeth? No? I'll catch up." },

        // -------------------------------------------------------------- the Mimic
        { Tale::Mimic, Moment::First, "I'm {name}.\nNo. I'm {name}. Did I say it right? Say it for me again. Say anything." },
        { Tale::Mimic, Moment::First, "Look. I walk like you. I've been practising since {place}.\nThere can't be two of us. People would talk." },
        { Tale::Mimic, Moment::ItWon, "I was you for a whole week, {name}! I told them I'd died! They were so KIND!\nBut you came back. You always come back. Stop it." },
        { Tale::Mimic, Moment::YouWon, "I know this one! This is the bit where I say \"{name},\" and you kill me {how}.\nThis time I'll be {name}. You be me." },
        { Tale::Mimic, Moment::YouSpared, "You let me go, so I let somebody go. A tinker. That's what we do, isn't it? You and me?\nI didn't like it. It didn't fit." },
        { Tale::Mimic, Moment::YouMocked, "Ha. Ha. Ha.\nIs that how it goes? I've been trying to get your laugh right, {name}. Do it once more. While you can." },
        { Tale::Mimic, Moment::YouFled, "I can do the running too! Watch!\nNo. No, that's enough of that one. Let's do the dying." },
        { Tale::Mimic, Moment::Hates, "I can't find mine any more. My own voice. I had one. I only know yours.\nI need you to be quiet now, {name}. For good." },
        { Tale::Mimic, Moment::NoWar, "You aren't at war? Then I'm not at war.\nLook. I'm putting my sword away. I'm turning round. I'm you, walking off." },
        { Tale::Mimic, Moment::Attack, "Now I draw. Like you do!" },
        { Tale::Mimic, Moment::Struck, "Oh! We're doing THIS part!" },
        { Tale::Mimic, Moment::Mid, "Does it hurt you like that too?" },
        { Tale::Mimic, Moment::Low, "No! You're doing it WRONG! YOU'RE the one who falls!" },
        { Tale::Mimic, Moment::Yield, "I yield. You say \"I yield\" too. Go on.\nNo? Then... what would you do, {name}? What do we do now?" },
        { Tale::Mimic, Moment::Spared, "So we're merciful. I'll remember that. I'll try it on somebody." },
        { Tale::Mimic, Moment::Slain, "I'm... {name}... and I'm..." },
        { Tale::Mimic, Moment::Kills, "I'm {name}.\nI'm {name}.\nYes. That's got it." },
        { Tale::Mimic, Moment::Chase, "Wait! I haven't finished learning you!" },
        { Tale::Mimic, Moment::Leave, "Goodbye, me." },

        // ------------------------------------- the Twins (A,B: the other's half)
        { Tale::Twins, Moment::First, "We've been looking for..." },
        { Tale::Twins, Moment::A, "...a {class}. You'll do. My sibling wants..." },
        { Tale::Twins, Moment::B, "...the head. And you can have..." },
        { Tale::Twins, Moment::C, "...the boots. We share everything, you see." },
        { Tale::Twins, Moment::ItWon, "It's {name}! We killed that one..." },
        { Tale::Twins, Moment::YouWon, "That's the one. That is {name}. Who killed..." },
        { Tale::Twins, Moment::D, "...both of us, and got us mixed up on the grave. Do you know what that's LIKE?" },
        { Tale::Twins, Moment::E, "...already, didn't we? I had the arms. I want the arms again." },
        { Tale::Twins, Moment::Hates, "We don't talk about anything else now, {name}. Only you. We don't even..." },
        { Tale::Twins, Moment::F, "...finish each other's sentences. We just sit there. Hating." },
        { Tale::Twins, Moment::NoWar, "Not at war? Then it's no fun for one of us, and if it's no fun for one of us..." },
        { Tale::Twins, Moment::G, "...it's no fun for me either. Come on." },
        { Tale::Twins, Moment::Attack, "Left!" },
        { Tale::Twins, Moment::H, "Right!" },
        { Tale::Twins, Moment::Struck, "That was my SIBLING!" },
        { Tale::Twins, Moment::Mid, "Swap with me!" },
        { Tale::Twins, Moment::Low, "I can't feel the other one. Where's the other one?" },
        { Tale::Twins, Moment::Slain, "Finish it... for me..." },
        { Tale::Twins, Moment::Fallen, "No. No, no, no. Say the other half. SAY THE OTHER HALF!\nI'll kill you for that, {name}! I'll kill you TWICE!" },
        { Tale::Twins, Moment::Kills, "{name} down. That one was mine. The next one's yours." },
        { Tale::Twins, Moment::Chase, "It's running! You go left, I'll go... no, I'LL go left!" },

        // ---------------------------------------------------------- the Deathless
        { Tale::Deathless, Moment::First, "You can't kill me, {race}. It's been tried. A rope, a river, a dragon.\nI don't say it to boast. I say it so you won't take it personally." },
        { Tale::Deathless, Moment::First, "Do you know what's on the other side, {class}? A grey field, and a woman with wings who is so very tired of me.\nI'd like you to meet her." },
        { Tale::Deathless, Moment::YouWon, "{how}. Do you remember? I do. I was there for all of it, {name}.\nThat makes {youkilled} now. It still itches when it rains." },
        { Tale::Deathless, Moment::YouWon, "You left me in {zone} for the birds, {name}. I watched them come down.\nYou can't imagine how patient a person gets." },
        { Tale::Deathless, Moment::ItWon, "You came back too! Did you see the field, {name}? The grey one?\nDid she mention me?" },
        { Tale::Deathless, Moment::YouSpared, "Everybody kills me, {name}. It's practically a greeting. And you had me on my knees, and you... didn't.\nI have thought about very little else." },
        { Tale::Deathless, Moment::YouMocked, "I've been laughed at by things older than your bones, {name}. It was the way YOU did it." },
        { Tale::Deathless, Moment::YouFled, "I'm in no hurry, {name}. You will get tired. I will not." },
        { Tale::Deathless, Moment::Hates, "{youkilled}, {name}. The healer at the graveyard knows your name. She says it when I arrive. \"{name} again?\"\nYes. {name} again." },
        { Tale::Deathless, Moment::NoWar, "Not today, then. I can wait. Waiting's the only thing I have ever been better at than dying." },
        { Tale::Deathless, Moment::Attack, "Shall we find out what you've thought of this time?" },
        { Tale::Deathless, Moment::Struck, "Ah. Already. Good." },
        { Tale::Deathless, Moment::Mid, "I know this part. It gets cold next." },
        { Tale::Deathless, Moment::Low, "There's the field. I can see the grass. I'll be back, {name}." },
        { Tale::Deathless, Moment::Slain, "See you... soon..." },
        { Tale::Deathless, Moment::Kills, "It passes. Mind the woman with the wings. Tell her I'm sorry about the mess." },
        { Tale::Deathless, Moment::Chase, "Run as far as you like. I have the rest of time." },
        { Tale::Deathless, Moment::Road, "I died just over there once. And there. And under that. It's a nice walk, really." },

        // ------------------------------------------------------------ the Duelist
        { Tale::Duelist, Moment::First, "Forgive the intrusion. I am {bot}, and I am told you are {name}, and that you're good.\nI don't fight people who haven't agreed to it. Bow, if you will have me. Or wave me off, and I'll wish you a fine evening." },
        { Tale::Duelist, Moment::ItWon, "{name}. You fought beautifully, right up until the end. I've told people so.\nI would be honoured to do it again. Bow, if you're willing." },
        { Tale::Duelist, Moment::YouWon, "{name}. The better blade, last time. I went home and took mine apart to see what was wrong with it.\nNothing was. It was me. Bow, and let me show you what I have learned." },
        { Tale::Duelist, Moment::YouSpared, "You had me beaten, {name}, and you stepped back. I've thought of a hundred ways to thank you.\nThis is the only one I'm any good at. Bow, and give me another." },
        { Tale::Duelist, Moment::YouMocked, "I can lose, {name}. I have had practice. But one doesn't laugh.\nBow. And this time I shall not stop at the first blood." },
        { Tale::Duelist, Moment::YouFled, "We were not finished, {name}. I waited an hour. It rained.\nI bear no grudge. Bow, and we will call it an interruption." },
        { Tale::Duelist, Moment::Hates, "We are past courtesy, {name}. But I'll keep mine, because it's all I have left that you haven't cut.\nBow." },
        { Tale::Duelist, Moment::Accept, "Thank you. I mean that.\nOn your guard." },
        { Tale::Duelist, Moment::Refuse, "Of course. Another time. The road is long, and I'm told it goes in circles." },
        { Tale::Duelist, Moment::Leave, "I'll take silence for a no. Good evening, {name}." },
        { Tale::Duelist, Moment::Struck, "Without a bow? I had heard better of you, {name}." },
        { Tale::Duelist, Moment::Mid, "Good. Good! Who TAUGHT you that?" },
        { Tale::Duelist, Moment::Low, "One more pass. I can see it now. One more..." },
        { Tale::Duelist, Moment::Yield, "Yours, {name}. The fight's yours. There's no shame in it.\nThe rest is up to you. I shall not run." },
        { Tale::Duelist, Moment::Spared, "Then I have a teacher. Until next time, {name}. And there will be one." },
        { Tale::Duelist, Moment::Slain, "Well... struck..." },
        { Tale::Duelist, Moment::Kills, "A fine fight. Rest a moment. I'll keep the crows off." },
        { Tale::Duelist, Moment::Chase, "I would rather have lost to you than watched that, {name}." },
        { Tale::Duelist, Moment::Offer, "I would learn more walking with you than fighting you. If you'll have me for a while, nod. My blade is yours." },
        { Tale::Duelist, Moment::Road, "You drop your shoulder before you strike. I'm only mentioning it because I hope nobody else notices." },
        { Tale::Duelist, Moment::Farewell, "Here's where I turn off. I have learned a great deal, {name}.\nI'm looking forward to using it on you." },

        // -------------------------------------------------------------- the Drunk
        { Tale::Drunk, Moment::First, "You! You're the one who... the one... who are you?\nNo. No, I remember. You're the {race} who stole my cart. IT WAS A GOOD CART!" },
        { Tale::Drunk, Moment::First, "Hold on. Hold on. There are two of you. That's hardly fair.\nI'll fight the one on the left. The one on the left's got an ugly {weapon}." },
        { Tale::Drunk, Moment::ItWon, "{name}! My best friend {name}! Didn't I kill you? Somebody told me I killed you!\nOh, that's... that's awkward. Have a drink. No? Have a FIGHT, then!" },
        { Tale::Drunk, Moment::YouWon, "I woke up in a field, {name}. DEAD. Do you know what that does to a hangover?\nAnd it was you. I'm nearly sure it was you." },
        { Tale::Drunk, Moment::YouSpared, "You're all right, {name}. You're all right! You let me off, and I went straight to the inn and I drank to you, and then I...\nThen I got angry again. I don't know. It's a gift." },
        { Tale::Drunk, Moment::YouFled, "There goes {name}, I said! Look at 'em go! And then I fell in a well.\nI blame you for the well." },
        { Tale::Drunk, Moment::Hates, "I've given it up, {name}. The drink. Not a drop since {place}.\nIt turns out I was angry the whole time." },
        { Tale::Drunk, Moment::NoWar, "I was going to hit you. I was definitely going to hit you. What was it about?\nNever mind. I love you. Goodnight." },
        { Tale::Drunk, Moment::Attack, "Hold still! Both of you!" },
        { Tale::Drunk, Moment::Attack, "THIS IS FOR THE CART!" },
        { Tale::Drunk, Moment::Struck, "Oi! I felt that! Tomorrow I'm REALLY going to feel that!" },
        { Tale::Drunk, Moment::Mid, "Did you spill that? DID YOU SPILL THAT?" },
        { Tale::Drunk, Moment::Low, "I think I'm going to be... no. No, it's blood. That's all right, then." },
        { Tale::Drunk, Moment::Yield, "Wait, wait. Sit down a minute. Sit down, {name}.\nIt's good to sit down. You do whatever you were going to do." },
        { Tale::Drunk, Moment::Spared, "See? Best friend. I SAID that. I'm buying. Lend me some money." },
        { Tale::Drunk, Moment::Slain, "Last orders... already...?" },
        { Tale::Drunk, Moment::Kills, "Shh. {name}'s sleeping." },
        { Tale::Drunk, Moment::Chase, "Where are you going? It's YOUR round!" },
        { Tale::Drunk, Moment::Offer, "Let's go and hit somebody else. Together. Go on, {name}. Nod, so I can see which one of you's real." },
        { Tale::Drunk, Moment::Road, "I had a wife once. No. It was a donkey. We were very happy." },
        { Tale::Drunk, Moment::Farewell, "I need to go and see somebody about a barrel. You were the best I ever travelled with, {name}. What was your name?" },

        // --------------------------------------------------------------- the Seer
        { Tale::Seer, Moment::First, "I dreamed of you, {race}. I didn't know the face, but I knew the {weapon}.\nYou were lying down. There was grass. It was THIS grass." },
        { Tale::Seer, Moment::First, "Three crows, a cold hearth and a {class} with your name. I've seen it every night since the new moon.\nI do not want to do this. But if I don't, it does not come true, and then the other dream does." },
        { Tale::Seer, Moment::ItWon, "It came true, {name}. I told you. I wept, and it came true.\nBut I dreamed it again last night, and you were older in it." },
        { Tale::Seer, Moment::YouWon, "I saw myself lying in {zone}. {how}. I saw it a month before you did it, {name}.\nI came anyway. You can't imagine how tiresome it is, always knowing." },
        { Tale::Seer, Moment::YouSpared, "That wasn't in the dream. You, stepping back. It was not in ANY of them.\nI haven't been able to see a thing since. What did you DO to me?" },
        { Tale::Seer, Moment::YouFled, "You can't outrun it, {name}. In every one of the dreams you're running, and in every one of them you trip." },
        { Tale::Seer, Moment::Hates, "I've started dreaming only of you, {name}. A thousand ways. Fire. Water. Stairs.\nI could pick the kindest one. I used to want to." },
        { Tale::Seer, Moment::NoWar, "Not today. There's no war in you today, and in the dream there was war.\nBeware of water, {name}. And of anyone who calls you friend." },
        { Tale::Seer, Moment::Attack, "Lie down where I saw you!" },
        { Tale::Seer, Moment::Struck, "Yes. From that side. Just like that." },
        { Tale::Seer, Moment::Mid, "This is the part with the crows. Look up!" },
        { Tale::Seer, Moment::Low, "No. This is the wrong dream. This is MINE!" },
        { Tale::Seer, Moment::Yield, "Here. I've seen this place. I am on my knees, and you're standing just there.\nI always wake up before I find out what you do." },
        { Tale::Seer, Moment::Spared, "Oh. So that is what you do.\nThank you. I'll sleep tonight." },
        { Tale::Seer, Moment::Slain, "There... are... the crows..." },
        { Tale::Seer, Moment::Kills, "I'm sorry. I'm so sorry. I did tell you." },
        { Tale::Seer, Moment::Chase, "Mind the root!" },
        { Tale::Seer, Moment::Offer, "I can't see past today with you in it. I'd like to know what that's like. Nod, and I'll walk with you a while." },
        { Tale::Seer, Moment::Road, "Don't step there. No reason. Well. There's a reason." },
        { Tale::Seer, Moment::Farewell, "This is the crossroads where we part. I drew it when I was nine. Goodbye, {name}. The next bit is yours." },

        // ------------------------------------------------------------ the Cultist
        { Tale::Cultist, Moment::First, "The Hammer falls, {race}. Did you feel it? Under your feet, just now?\nThey're turning over down there. They've asked for you by name." },
        { Tale::Cultist, Moment::First, "I was a baker once. Then something in the well said my name, and I've never been lonely since.\nIt knows yours, too. Come and hear." },
        { Tale::Cultist, Moment::ItWon, "You came back from it, {name}! What did they say to you? In the dark, between? Tell me!\nTell me, or go back and listen better!" },
        { Tale::Cultist, Moment::YouWon, "You sent me down to them {how}, {name}, and I was so happy. And they sent me BACK.\nThey said: not without the {class}." },
        { Tale::Cultist, Moment::YouSpared, "You showed me mercy. I told them, and there was such a silence, {name}. Such a long, cold silence.\nDo you know what I had to do to make them speak to me again?" },
        { Tale::Cultist, Moment::YouFled, "They like the ones who run, {name}. They say it warms the blood." },
        { Tale::Cultist, Moment::Hates, "They stopped asking for you, {name}. A week ago. They want somebody else now.\nThis is only for me." },
        { Tale::Cultist, Moment::NoWar, "Asleep. You're asleep, {name}, like all the rest. No use to them like that.\nWe'll wake you. There is a sound we make." },
        { Tale::Cultist, Moment::Attack, "The hour of twilight is NOW!" },
        { Tale::Cultist, Moment::Struck, "They SAID you'd be eager!" },
        { Tale::Cultist, Moment::Mid, "More! They can almost taste it!" },
        { Tale::Cultist, Moment::Low, "Masters? Masters, answer me. MASTERS?" },
        { Tale::Cultist, Moment::Yield, "It's gone quiet. {name}, it has gone quiet. I can't hear them.\nI can hear birds. How long have there been birds?" },
        { Tale::Cultist, Moment::Spared, "I remember the bread, {name}. I remember how to make the bread. I'm going to go home." },
        { Tale::Cultist, Moment::Slain, "Yes... yes, I'm coming... I'm..." },
        { Tale::Cultist, Moment::Kills, "Go down to them, {name}. Say {bot} sent you. They'll know." },
        { Tale::Cultist, Moment::Chase, "There's nowhere that isn't above them, {name}!" },
        { Tale::Cultist, Moment::Road, "It's quieter near you. The voices. I don't think they like you. I'm beginning to." },

        // ---------------------------------------------------------- the Sellsword
        { Tale::Sellsword, Moment::First, "{name}, isn't it? Don't draw just yet. There's a price on you, and somebody's paid me half of it.\nI'm not sentimental. {price}, and you're the one who's hired me instead. Nod, and we have a bargain. Shake your head, and I'll earn the other half." },
        { Tale::Sellsword, Moment::ItWon, "You again. Same name on the paper, {name}, same money. Somebody out there really doesn't care for you.\n{price} says I tear it up. Nod or don't." },
        { Tale::Sellsword, Moment::YouWon, "You cost me my last contract, {name}. And a perfectly good coat, {how}.\nI've come to ask what you'd say to {price}, and me on your side of it. Nod, and it's done. I'd just as soon not do the other thing again." },
        { Tale::Sellsword, Moment::YouSpared, "You could've finished me. That is worth something, in my trade. It's worth a discount.\n{price}, {name}, and I'm yours till the hour's out. Nod." },
        { Tale::Sellsword, Moment::YouHelped, "{name}! Best employer I ever had. Paid up front, and only got me stabbed the once.\nSame again? {price}. You know how it goes. Nod." },
        { Tale::Sellsword, Moment::Hates, "I should charge you for the bandages, {name}. I still will.\n{price}. That's the angry price. Nod, or let's get on with it." },
        { Tale::Sellsword, Moment::A, "{name}, is it? No job on you, before you ask. I'm between contracts.\n{price}, and I walk where you walk and hit what you hit for the next half hour. Nod if you're buying." },
        { Tale::Sellsword, Moment::B, "That purse is lighter than it looks, {name}. Come back when it isn't." },
        { Tale::Sellsword, Moment::Accept, "Pleasure doing business. Point me at something." },
        { Tale::Sellsword, Moment::Refuse, "Shame. You seemed the sensible sort." },
        { Tale::Sellsword, Moment::Leave, "I've stood here long enough to be billing you. Good day." },
        { Tale::Sellsword, Moment::Attack, "Nothing personal. That's what the money's for." },
        { Tale::Sellsword, Moment::Struck, "I hadn't even named a PRICE!" },
        { Tale::Sellsword, Moment::Mid, "They did NOT pay me enough for this." },
        { Tale::Sellsword, Moment::Low, "Danger money. I want DANGER MONEY!" },
        { Tale::Sellsword, Moment::Yield, "All right! All right. Contract's void. I'm not dying for half." },
        { Tale::Sellsword, Moment::Spared, "Decent of you. I'll tell them I couldn't find you. That's what I tell everybody." },
        { Tale::Sellsword, Moment::Slain, "Should've... asked for... all of it... up front..." },
        { Tale::Sellsword, Moment::Kills, "And that's the other half." },
        { Tale::Sellsword, Moment::Chase, "I charge by the MILE, {name}!" },
        { Tale::Sellsword, Moment::Road, "I worked for {foe} once. Two weeks. The food was terrible, and they stab you if you mention it." },
        { Tale::Sellsword, Moment::Road, "I don't ask what they did. People think that's cold. It's manners." },
        { Tale::Sellsword, Moment::KillShared, "That one's included. The next one like it is extra." },
        { Tale::Sellsword, Moment::Farewell, "Time's up, {name}. It's been a pleasure, and a professional one.\nIf somebody pays me to come after you, I'll cough first." },
        { Tale::Sellsword, Moment::Turned, "Breach of contract! That's a BREACH!" },

        // ------------------------------------------ the Whisperer (whispered lines)
        { Tale::Whisperer, Moment::First, "You keep looking the wrong way, {name}." },
        { Tale::Whisperer, Moment::First, "Don't stop. You walk so nicely when you think you are alone." },
        { Tale::Whisperer, Moment::ItWon, "I've missed the sound you make, {name}." },
        { Tale::Whisperer, Moment::YouWon, "You closed my eyes {how}. I still see you with them shut." },
        { Tale::Whisperer, Moment::YouSpared, "You let me go. I've been behind you ever since. I thought you knew." },
        { Tale::Whisperer, Moment::YouMocked, "I can do your laugh, {name}. I do it at your window." },
        { Tale::Whisperer, Moment::YouFled, "You ran in a circle last time. Did you notice? I just stood there." },
        { Tale::Whisperer, Moment::Hates, "I know what you had for breakfast, {name}. I know which floorboard. I know all of it, and I hate every part." },
        { Tale::Whisperer, Moment::A, "Behind the tree. No. The other tree." },
        { Tale::Whisperer, Moment::B, "You smell of {zone}. And of being afraid. It's mostly {zone}." },
        { Tale::Whisperer, Moment::C, "Is that {weapon} heavy? You're holding it as though it's heavy." },
        { Tale::Whisperer, Moment::D, "I could count your steps for you. Two hundred and six since I found you." },
        { Tale::Whisperer, Moment::NoWar, "You're no fun with your hands empty. I'll follow somebody else today. Sleep well, {name}." },
        { Tale::Whisperer, Moment::Attack, "Now." },
        { Tale::Whisperer, Moment::Attack, "Turn around." },
        { Tale::Whisperer, Moment::Struck, "Oh, clever. You FOUND me." },
        { Tale::Whisperer, Moment::Mid, "Closer. I like it when you're close." },
        { Tale::Whisperer, Moment::Low, "It's so loud. Why are you being so LOUD?" },
        { Tale::Whisperer, Moment::Yield, "There. You've seen my face. Nobody's seen it in years.\nWell? Is it what you thought?" },
        { Tale::Whisperer, Moment::Spared, "I'll be right behind you." },
        { Tale::Whisperer, Moment::Slain, "I can... still... see you..." },
        { Tale::Whisperer, Moment::Kills, "Shh. Shh. There." },
        { Tale::Whisperer, Moment::Chase, "Left at the rocks, {name}. You always go left." },
        { Tale::Whisperer, Moment::Leave, "Don't wait up." },

        // -------------------------------------------------------- the Beastmaster
        { Tale::Beastmaster, Moment::First, "Easy. EASY. She's only looking at you.\nShe says you smell of {foe}. She's never forgiven them." },
        { Tale::Beastmaster, Moment::First, "We've come nine miles on your scent, {race}. I wanted to stop at six.\nShe didn't. I do as I'm told." },
        { Tale::Beastmaster, Moment::ItWon, "She remembers you, {name}. Look at her tail go! She got you by the leg!\nShe wants to know if it's the same leg." },
        { Tale::Beastmaster, Moment::YouWon, "You left her standing over me, {name}. She howled for two days. They heard it at {place}.\nI told her it's only business. She says it isn't." },
        { Tale::Beastmaster, Moment::YouSpared, "I told her you were decent about it last time. She thought it over.\nShe says decent tastes the same." },
        { Tale::Beastmaster, Moment::YouFled, "You shouldn't have run, {name}. That is a game to her. It's her favourite game." },
        { Tale::Beastmaster, Moment::Hates, "She won't eat, {name}. I bring her boar, I bring her stag. She sits by the door with your glove.\nSo here we are." },
        { Tale::Beastmaster, Moment::NoWar, "Leave it, girl. LEAVE it. That one's not at war.\nSorry. She says sorry. She doesn't, but I'm sure she would." },
        { Tale::Beastmaster, Moment::Attack, "Go on, then, girl. GO ON!" },
        { Tale::Beastmaster, Moment::Struck, "You'd hit me in front of HER?" },
        { Tale::Beastmaster, Moment::Mid, "She's enjoying this. I'm not, but SHE is!" },
        { Tale::Beastmaster, Moment::Low, "Get away, girl! Run home! Go on!" },
        { Tale::Beastmaster, Moment::Yield, "Stop! Please. Who'll feed her?\nDo as you like with me, {name}. Only who'll feed her?" },
        { Tale::Beastmaster, Moment::Spared, "She's licking your hand. She's never... well. I suppose that's settled." },
        { Tale::Beastmaster, Moment::Slain, "Good girl... go home... good girl..." },
        { Tale::Beastmaster, Moment::Kills, "Drop it. Drop it! That's {name}. You don't know where {name}'s BEEN." },
        { Tale::Beastmaster, Moment::Chase, "Oh, now you've done it. Now you are the BALL." },
        { Tale::Beastmaster, Moment::Offer, "She's sat down next to you. She does not do that.\nI go where she goes, {name}. Nod, and that's us with you for a bit." },
        { Tale::Beastmaster, Moment::Road, "She says there's something in those trees. She says that about all trees, mind." },
        { Tale::Beastmaster, Moment::Farewell, "She's turned for home. That's me told. You've been good to her, {name}. She'll remember you. In one way or the other." },

        // ---------------------------------------------------------- the Berserker
        { Tale::Berserker, Moment::First, "...{name}?" },
        { Tale::Berserker, Moment::ItWon, "{name}. Ha. {name}!" },
        { Tale::Berserker, Moment::YouWon, "{name}.\n{name}.\n{name}!" },
        { Tale::Berserker, Moment::YouSpared, "...{name}. {name}?\n{name}!" },
        { Tale::Berserker, Moment::YouFled, "{name}! {name}! {name}!" },
        { Tale::Berserker, Moment::Hates, "{name} {name} {name} {name} {name}" },
        { Tale::Berserker, Moment::NoWar, "{name}. Hrm. ...{name}." },
        { Tale::Berserker, Moment::Attack, "{name}!!!" },
        { Tale::Berserker, Moment::Struck, "{name}!!!" },
        { Tale::Berserker, Moment::Mid, "{name}! HA! {name}!" },
        { Tale::Berserker, Moment::Low, "{name}... {name}... {NAME}!" },
        { Tale::Berserker, Moment::Slain, "...{name}..." },
        { Tale::Berserker, Moment::Kills, "{name}. {name}?\n...{name}?" },
        { Tale::Berserker, Moment::Chase, "{NAME}!" },
        { Tale::Berserker, Moment::Leave, "...{name}." },

        // ------------------------------------------------------------- the Friend
        { Tale::Friend, Moment::First, "Oh, thank goodness. A friendly face! I'm {bot}. I've been jumping at my own shadow since {place}.\nYou wouldn't be going my way, would you? I can handle myself. It's only that it's so much nicer with two. Nod, and I'll fall in." },
        { Tale::Friend, Moment::First, "You look like somebody who knows where they're going! I'm {bot}.\n{foe} got the rest of my party. I can't face the road alone. Would you mind company? Just nod." },
        { Tale::Friend, Moment::ItWon, "{name}! You look well! No hard feelings about... all that. I had debts. They're paid now.\nLet me make it up to you. Nod, and I'll walk with you. Properly, this time." },
        { Tale::Friend, Moment::YouWon, "I deserved that, last time. I've thought about it a great deal, {name}. I have had the leisure.\nOne more chance? Nod, and I'll show you I mean it." },
        { Tale::Friend, Moment::YouHelped, "There you are! I was hoping I'd run into you, {name}. It hasn't been the same without you.\nShall we? Nod, and off we go." },
        { Tale::Friend, Moment::Hates, "Let's not pretend, {name}. We both know what I am.\nBut you're still a little lonely, aren't you? Nod. Go on. It'll be different." },
        { Tale::Friend, Moment::Accept, "Wonderful! You won't regret it. Lead on, friend." },
        { Tale::Friend, Moment::Refuse, "Oh. No, of course. I understand. I'll just... walk over here, then. By myself." },
        { Tale::Friend, Moment::Leave, "You're busy. I can see that. Safe roads, friend." },
        { Tale::Friend, Moment::Struck, "What are you DOING? I said FRIEND!" },
        { Tale::Friend, Moment::Road, "It's so nice to have somebody at your back, isn't it? You can stop looking over your shoulder." },
        { Tale::Friend, Moment::Road, "You're a very trusting sort, {name}. I mean that as a compliment." },
        { Tale::Friend, Moment::Road, "What would you say all that's worth? What you're wearing. Just roughly. I'm only making conversation." },
        { Tale::Friend, Moment::KillShared, "What a team! You do get tired quickly, though, don't you?" },
        { Tale::Friend, Moment::Betray, "You know, {name}, I've really enjoyed this. I want you to know that wasn't a lie.\nThe rest was. Hold still, friend." },
        { Tale::Friend, Moment::Betray, "Look at you. Out of breath. Bleeding. Miles from anybody.\nI did say you were a trusting sort." },
        { Tale::Friend, Moment::A, "I had a plan for you, {name}. There was going to be a knife in it.\nBut you've no war in you at all, and you shared your road. I can't. Look what you've done to me. Goodbye." },
        { Tale::Friend, Moment::Mid, "We can still be friends! In a WAY!" },
        { Tale::Friend, Moment::Low, "{name}! Friend! Let's TALK about this!" },
        { Tale::Friend, Moment::Yield, "You wouldn't. Not to me. Not after everything.\nRemember the road, {name}? Remember how nice it was?" },
        { Tale::Friend, Moment::Spared, "I knew it. I knew you were soft. ...Thank you." },
        { Tale::Friend, Moment::Slain, "It WAS... nice... though..." },
        { Tale::Friend, Moment::Kills, "Nothing personal, friend. You really were good company." },
        { Tale::Friend, Moment::Chase, "Friends don't RUN, {name}!" },
        { Tale::Friend, Moment::Farewell, "This is me, I'm afraid. It's been lovely. Truly.\nYou have no idea how close that was, {name}." },
        { Tale::Friend, Moment::Turned, "Well, well. And I thought I'D be the one to do it." },

        // -------------------------------------- the Duel (A,C: one; B,D: the other)
        { Tale::Duel, Moment::A, "Say it again, {other}. Say it here, in front of a witness." },
        { Tale::Duel, Moment::A, "You left my brother at {place}, {other}. You left him and you RAN. Say it." },
        { Tale::Duel, Moment::B, "I'll say it as often as you like. Your word's worth nothing, and it never has been." },
        { Tale::Duel, Moment::B, "He was dead already! {foe} had him! What was I supposed to do, die to keep him company?" },
        { Tale::Duel, Moment::C, "Then we'll do it the old way. You there, {class}! You'll see it's done fairly?" },
        { Tale::Duel, Moment::D, "To the first who yields. Swear it." },
        { Tale::Duel, Moment::E, "It's done. It's done! I yield. I yield, {other}, put it down." },
        { Tale::Duel, Moment::F, "Yield? After what you said? After ALL of it?" },
        { Tale::Duel, Moment::G, "...No. No. It won't bring anybody back. Get up. Get up, you fool, you're bleeding.\nYou saw it, {name}. It's finished. Tell them it was fair." },
        { Tale::Duel, Moment::H, "Then don't tell me about MERCY!\n...\nGods. What have I done. You saw. You saw, it was... I didn't mean to." },
        { Tale::Duel, Moment::Spared, "You stopped it. Somebody had to. Thank you, {name}. I'd have done it. I really would have." },
        { Tale::Duel, Moment::Struck, "This was between US!" },
        { Tale::Duel, Moment::Slain, "Not... your quarrel..." },

        // --------------------------- the Last Stand (A: the one; B,C: the pack)
        { Tale::LastStand, Moment::A, "Come on, then! ALL of you! I held {place} for six nights with less than this!" },
        { Tale::LastStand, Moment::A, "Three of you? THREE? I'm insulted! Go back and get some more!" },
        { Tale::LastStand, Moment::B, "Give us the satchel, {other}, and you can walk away on your own legs." },
        { Tale::LastStand, Moment::C, "You there! {class}! Keep out of this! It's none of yours!" },
        { Tale::LastStand, Moment::D, "Some help would be VERY welcome, {name}! I'm not PROUD!" },
        { Tale::LastStand, Moment::E, "Hah! HAH! Did you see their faces? You've got a fine arm, {name}.\nI'm for {place}. But I'll walk a stretch of your road first, if you'd like the company. I owe you that much. Just nod." },
        { Tale::LastStand, Moment::F, "Six... nights... tell them... it was six..." },
        { Tale::LastStand, Moment::G, "That's that. Get the satchel.\nAnd you, {name}. You just stood and watched, didn't you? Smart. Stay smart." },
        { Tale::LastStand, Moment::H, "You picked the wrong side, {name}!" },
        { Tale::LastStand, Moment::Struck, "You as well? Then that makes FOUR! Come ON!" },
        { Tale::LastStand, Moment::Accept, "Good! Lead on, and don't spare me the ugly ones." },
        { Tale::LastStand, Moment::Refuse, "Fair enough. I'll remember it all the same, {name}." },

        // ---------------------- the Captive (A,D: captors; B,E: the captive)
        { Tale::Captive, Moment::A, "Keep walking. It isn't far now. There's a good tree at the top." },
        { Tale::Captive, Moment::A, "On your knees. {foe} pay by the head, and nobody said it had to be attached." },
        { Tale::Captive, Moment::B, "You! {class}! Please! I haven't done anything! I only saw something I shouldn't have!" },
        { Tale::Captive, Moment::B, "They're going to kill me! Please, {race}! Don't just walk past!" },
        { Tale::Captive, Moment::C, "This one's ours, {name}, by law, or near enough. Move along. Or say you object, and see where it gets you." },
        { Tale::Captive, Moment::D, "Any last words? No? Good. I hate it when they've got words." },
        { Tale::Captive, Moment::E, "Why? You didn't even KNOW me...\nI've got nothing to pay you with, {name}. I've got these hands, and I know how to use them, and I've nowhere to be. Let me come with you a while. Nod, and I'm yours." },
        { Tale::Captive, Moment::F, "Tell my sister. In {place}. Tell her I wasn't scared." },
        { Tale::Captive, Moment::G, "Job done. Nothing to see, {name}. There never is." },
        { Tale::Captive, Moment::H, "Bad choice, {name}! There's room for two under that tree!" },
        { Tale::Captive, Moment::Accept, "I'll not let you down. I'll never let you down." },
        { Tale::Captive, Moment::Refuse, "No. I understand. I'll... I'll go home, I suppose. I'd forgotten I could." },
        { Tale::Captive, Moment::Struck, "Not you too! I thought you were..." },
        { Tale::Captive, Moment::Road, "I keep touching my wrists. The rope's gone. I keep having to check." },
        { Tale::Captive, Moment::Road, "Ask me what I saw, some day. When we're further from {place}." },
        { Tale::Captive, Moment::Farewell, "This is my road, {name}. I can see the smoke from the chimney.\nI was dead, and you stopped. I don't think you know what that is. Thank you." },
        { Tale::Captive, Moment::Turned, "I should have known. It was only a longer rope." },

        // ----------------- the Deserter (A,E: deserter; B,C: the ones after it)
        { Tale::Deserter, Moment::A, "Don't let them take me back! I won't go back to it! You didn't see it! You didn't SEE it!" },
        { Tale::Deserter, Moment::A, "Help me! I've done nothing but walk away! That's all! I just stopped!" },
        { Tale::Deserter, Moment::B, "There! Stop that one! That's a deserter, {name}, and the penalty's the rope!" },
        { Tale::Deserter, Moment::C, "Nobody walks away from {place}. Nobody. Forty of us stayed. Forty of us are still there." },
        { Tale::Deserter, Moment::D, "Stand aside, {class}, or be charged along with it!" },
        { Tale::Deserter, Moment::E, "They'd have hanged me for being tired, {name}.\nI'm not a coward. I'd fight for you. I just couldn't do it for them any more. Nod, and I'll come with you, as far as I can manage." },
        { Tale::Deserter, Moment::F, "It's all right... it's quiet... it's finally..." },
        { Tale::Deserter, Moment::G, "Let that be the end of it. You didn't enjoy that, {name}? No. Neither did we." },
        { Tale::Deserter, Moment::H, "Then you'll hang together!" },
        { Tale::Deserter, Moment::Accept, "All right. All right. Give me a moment. ...All right." },
        { Tale::Deserter, Moment::Refuse, "No. I'd not have me either. I'll keep going south. It's quieter, south." },
        { Tale::Deserter, Moment::Struck, "Please! I'm DONE with it! I'm DONE!" },
        { Tale::Deserter, Moment::Road, "It's better when you're the one who picks the fight. Isn't it? It's better when somebody ASKS you." },
        { Tale::Deserter, Moment::Farewell, "I can manage from here, {name}. I slept last night. Did you notice? I slept." },

        // --------------------------------- the Blood Debt (A lead; B,C others)
        { Tale::BloodDebt, Moment::A, "{name}. Don't run. We only want you to hear a name.\n{other}. You killed {other}, and you didn't even slow down." },
        { Tale::BloodDebt, Moment::A, "There's a stool at our table that nobody sits on, {name}. It was {other}'s.\nYou remember {other}? No. We didn't think so." },
        { Tale::BloodDebt, Moment::B, "{other} taught me to swim. That's all. I just wanted you to know that, first." },
        { Tale::BloodDebt, Moment::B, "{other} still owed me two silver. I'd give you every coin I own to be owed it again." },
        { Tale::BloodDebt, Moment::C, "Enough. Say it, and let's have it done." },
        { Tale::BloodDebt, Moment::Attack, "For {other}!" },
        { Tale::BloodDebt, Moment::NoWar, "Look at you. No war in you at all. You did that to {other}, and now you're out here picking flowers.\nWe'll not do it like this. {other} wouldn't have liked it. But we know your face, {name}." },
        { Tale::BloodDebt, Moment::Struck, "That's how {other} went too, wasn't it? Without a WORD!" },
        { Tale::BloodDebt, Moment::Yield, "Stop. Stop. That's enough of us in the ground. {other} would never forgive me for this.\nIt's yours to end, {name}. One way or the other." },
        { Tale::BloodDebt, Moment::Spared, "Then it stops here. We'll sit on the stool. Somebody ought to." },
        { Tale::BloodDebt, Moment::Mocked, "Go on and laugh. There are more of us than you think." },
        { Tale::BloodDebt, Moment::Slain, "{other}... I tried..." },
        { Tale::BloodDebt, Moment::Kills, "Rest now, {other}.\nCome on. Let's go home. Nobody feels better, do they? No." },
        { Tale::BloodDebt, Moment::Chase, "You'll carry it with you, {name}! Wherever you go!" },

        // ------------------------------------------------------ the Debt Repaid
        { Tale::DebtRepaid, Moment::A, "HOLD ON, {name}! I'm coming!" },
        { Tale::DebtRepaid, Moment::A, "Get your hands OFF that {class}!" },
        { Tale::DebtRepaid, Moment::B, "You let me live once, {name}. I've been following you all afternoon, trying to find a way to say it.\nThat was easier." },
        { Tale::DebtRepaid, Moment::C, "I'm not here to fight. Look. Empty hands.\nYou had me beaten, {name}, and you let me get up. Nobody's ever done that. I've got a while before I'm missed. Nod, and I'll spend it at your side." },
        { Tale::DebtRepaid, Moment::Accept, "Good. I sleep better when I'm not owing." },
        { Tale::DebtRepaid, Moment::Refuse, "Then I'll owe you. I don't like it, but I'll owe you." },
        { Tale::DebtRepaid, Moment::Struck, "So that's what mercy's worth. All right. ALL RIGHT!" },
        { Tale::DebtRepaid, Moment::Road, "I still have the scar. I'm not complaining. It's a good scar." },
        { Tale::DebtRepaid, Moment::Farewell, "That's us even, {name}. Don't ever let me catch you on your knees. I don't know what I'd do. I hope I'd do what you did." },
        { Tale::DebtRepaid, Moment::Turned, "You should have done it the FIRST time, {name}!" },

        // ------------------------------------------------------ the Last Words
        { Tale::LastWords, Moment::A, "There's a letter... in my boot... it's not finished..." },
        { Tale::LastWords, Moment::A, "Tell them at {place}... tell them I'd turned back... I was going HOME..." },
        { Tale::LastWords, Moment::A, "I only came out here... for the flowers... it's her birthday..." },
        { Tale::LastWords, Moment::A, "Not here... not in {zone}... I hate it here..." },
        { Tale::LastWords, Moment::A, "You've got my father's eyes... isn't that funny..." },
        { Tale::LastWords, Moment::A, "{name}... I'll remember that... I'll tell the others... {name}..." },
        { Tale::LastWords, Moment::A, "I lied... about {place}... we all did... there was nobody left to save..." },
        { Tale::LastWords, Moment::A, "It's all right... it's all right... somebody has to win..." },
        { Tale::LastWords, Moment::A, "Tomorrow... I was going to stop... tomorrow..." },
        { Tale::LastWords, Moment::A, "They'll come for you... they won't be angry... they'll be polite..." },

        // ---------------------------- the Camp (A,C,E: one; B,D,F: another)
        { Tale::Camp, Moment::A, "Here will do. Get the fire going, my feet are finished." },
        { Tale::Camp, Moment::B, "{deed}" },
        { Tale::Camp, Moment::C, "That's not how I heard it. I heard {foe} were already gone by then. I heard it was one of us." },
        { Tale::Camp, Moment::C, "My grandmother told that one. She always stopped before the end. She'd say, \"And then it was morning.\"" },
        { Tale::Camp, Moment::D, "{gossip}" },
        { Tale::Camp, Moment::E, "Do you ever think about just not going back?\n...\nNo. Nor me." },
        { Tale::Camp, Moment::E, "I dreamed about {place} again. It was whole. There were people in it." },
        { Tale::Camp, Moment::F, "You there, by the dark. {race}, is it? Sit, if you're sitting. There's room, and nobody's drawing steel over soup." },
        { Tale::Camp, Moment::G, "There. That's better. Nobody ought to eat alone in {zone}." },
        { Tale::Camp, Moment::H, "We'd best be off. Leave the fire. Somebody might want it." },
        { Tale::Camp, Moment::Struck, "We gave you a place at the FIRE!" },
        { Tale::Camp, Moment::Struck, "There was SOUP!" },
        { Tale::Camp, Moment::Slain, "It was... only... supper..." },
        { Tale::Camp, Moment::Kills, "We'll have to move the camp. ...I liked this one." },

        // ------------------------------------------------------------- the Grave
        { Tale::Grave, Moment::A, "I'm sorry I'm late, {other}. The road was bad.\nI brought you the good stuff. I'll just pour it here." },
        { Tale::Grave, Moment::A, "It's me again, {other}. Nothing's changed. The roof still leaks.\n{deed}\nYou'd have laughed." },
        { Tale::Grave, Moment::B, "Oh. I didn't hear you, {class}. This is {other}. {killer} did it, right here in {zone}.\nYou don't have to say anything. People always think they have to say something." },
        { Tale::Grave, Moment::C, "{name}.\nYou've got some nerve, standing there. That's {other} under that stone. You put {other} there.\nI know it was you. Everybody knows it was you." },
        { Tale::Grave, Moment::D, "You came to see your work? Then you can lie down NEXT to it!" },
        { Tale::Grave, Moment::E, "Go away. Please. Just let me have the rest of the hour." },
        { Tale::Grave, Moment::F, "Thank you. {other} would've liked you. {other} liked everybody. That was the trouble." },
        { Tale::Grave, Moment::G, "Same time next year, {other}. Keep the others in line." },
        { Tale::Grave, Moment::Struck, "HERE? You'd do it HERE?" },
        { Tale::Grave, Moment::Slain, "Move over... {other}... there's room..." },
        { Tale::Grave, Moment::Kills, "There, {other}. There. I did it.\n...It doesn't help, does it." },

        // ------------------------------------- the Tavern (A,C,E: one; B,D: two)
        { Tale::Tavern, Moment::A, "Two of whatever's in the barrel. And don't tell me what's in the barrel." },
        { Tale::Tavern, Moment::B, "You hear about it? {gossip}" },
        { Tale::Tavern, Moment::C, "I heard that too. Only in the one I heard, it was raining." },
        { Tale::Tavern, Moment::C, "Never. NEVER. Who told you that? Did you owe them money?" },
        { Tale::Tavern, Moment::D, "{gossip}" },
        { Tale::Tavern, Moment::E, "That's the trouble with {zone}. You sit still long enough, and you're in somebody's story." },
        { Tale::Tavern, Moment::F, "Keep your voice down. That's {name}. Over there. No, don't LOOK." },
        { Tale::Tavern, Moment::G, "To the ones who aren't here, then." },
        { Tale::Tavern, Moment::H, "Right. Up. If I have another, I'll start telling the truth." },

        // ----------------------------------------------------------- the Stranger
        { Tale::Stranger, Moment::First, "Don't get up.\nI go from place to place, {name}, and I ask everybody one thing. It isn't a trick.\nThe last one you killed. Did you look at their face? Nod, or shake your head. I'll know." },
        { Tale::Stranger, Moment::First, "That {weapon} you carry. I knew the one who made the first of those. It wasn't meant for this.\nI've a question for you, {name}. If you could put it down for good, tonight, and nobody would ever think less of you... would you? Nod, or shake your head." },
        { Tale::Stranger, Moment::ItWon, "We had a misunderstanding, {name}. It happens. I've forgotten it already.\nLet me ask you again. Would you do it differently? Nod, or shake your head." },
        { Tale::Stranger, Moment::YouWon, "You killed me, {name}. {how}. It's all right. I'd wondered what it would be like.\nMy question is this. Did it make anything quieter? Nod, or shake your head." },
        { Tale::Stranger, Moment::YouHelped, "You answered me once, {name}. I wrote it down. I've thought of it on some long roads.\nWould you still give the same answer? Nod, or shake your head." },
        { Tale::Stranger, Moment::Accept, "Yes. I thought so. That's rarer than you'd believe.\nThere's something coming, {name}, and it'll ask you the same thing, less kindly. Remember what you told me." },
        { Tale::Stranger, Moment::Refuse, "No. No, I didn't think so. Thank you for not lying to me.\nMost people lie, and then they can't sleep, and then they send for me." },
        { Tale::Stranger, Moment::Leave, "You don't have to answer. That's an answer too.\nGo well, {name}. Mind the water." },
        { Tale::Stranger, Moment::Struck, "Ah. That is also an answer." },
        { Tale::Stranger, Moment::Mid, "You're angry. That's good. It was the quiet ones I worried about." },
        { Tale::Stranger, Moment::Slain, "Write that... down... for me..." },
        { Tale::Stranger, Moment::Kills, "I didn't want to do that. I'll ask somebody else for you." },

        // ---------------------------------------------------------- the Traveller
        { Tale::Traveller, Moment::First, "Wait. Please. I'm not... I'm not a threat to anybody. Look at me.\n{foe} jumped us, two miles back. I'm the only one who... I can't stop the bleeding. Have you anything? A spell, a kind word? Or kneel here with me a minute. That'd do." },
        { Tale::Traveller, Moment::YouHelped, "{name}! It's you! Of all the people. I'd kill for your luck, I've got none of my own.\nIt's {foe} again. Same leg. Could you...? Heal it, or just kneel here with me until it passes." },
        { Tale::Traveller, Moment::YouWon, "Oh, no. Not you. {name}, please. You've already killed me once. Isn't that enough?\nI only need somebody to kneel down and hold this. Anybody. Even you." },
        { Tale::Traveller, Moment::ItWon, "Please, I... {name}? I'm sorry. About before. I was frightened.\nI'm frightened now. Could you heal it? Or only kneel with me a minute." },
        { Tale::Traveller, Moment::Accept, "Oh. Oh, that's... I can feel my foot. Thank you. THANK you.\nThey went north, {name}. I'd not go north. And if you ever need somebody who owes you, that's me." },
        { Tale::Traveller, Moment::Refuse, "No. I see. No, you've somewhere to be. Everybody's got somewhere to be." },
        { Tale::Traveller, Moment::Leave, "Never mind. I think it's slowing. I think I can... yes. If I don't put weight on it." },
        { Tale::Traveller, Moment::Spared, "You didn't have to do that, {name}. Nobody ever does. That's why I'll remember it." },
        { Tale::Traveller, Moment::Struck, "I'm already HURT! What's WRONG with you?" },
        { Tale::Traveller, Moment::Slain, "Two miles... I only... had two miles..." },
        { Tale::Traveller, Moment::Kills, "I didn't... you made me... oh, gods, I only wanted a BANDAGE!" },

        // ------------------------------------------------------ anybody's words
        { Tale::Any, Moment::First, "You. {class}. A word." },
        { Tale::Any, Moment::ItWon, "{name}. Still walking around. I must have been careless." },
        { Tale::Any, Moment::YouWon, "Remember me, {name}? You ought to. You killed me {how}." },
        { Tale::Any, Moment::YouSpared, "You let me live, {name}. I've never known what to do about it." },
        { Tale::Any, Moment::YouMocked, "Still laughing, {name}?" },
        { Tale::Any, Moment::YouFled, "You're a hard one to finish a conversation with, {name}. You kept running." },
        { Tale::Any, Moment::ItFled, "I ran, last time. I've been ashamed of it ever since. That ends here." },
        { Tale::Any, Moment::YouHelped, "We walked together once, {name}. That was a good day. This isn't one." },
        { Tale::Any, Moment::Hates, "{youkilled}, {name}. That's how often you've killed me. Did you think I'd stopped counting?" },
        { Tale::Any, Moment::NoWar, "You're not even at war. What would be the point?" },
        { Tale::Any, Moment::Attack, "Enough talk." },
        { Tale::Any, Moment::Struck, "So that's how it is!" },
        { Tale::Any, Moment::Mid, "Not bad, {class}. Not bad at all." },
        { Tale::Any, Moment::Low, "No... not like this..." },
        { Tale::Any, Moment::Yield, "Enough. I yield. I yield!" },
        { Tale::Any, Moment::Spared, "I'll not forget this, {name}. I don't know yet if I mean that kindly." },
        { Tale::Any, Moment::Mocked, "Laugh while you can, {name}. I'll remember it word for word." },
        { Tale::Any, Moment::Slain, "Not... again..." },
        { Tale::Any, Moment::Slain, "I'll be... back..." },
        { Tale::Any, Moment::Kills, "Stay down this time." },
        { Tale::Any, Moment::Chase, "Run, {name}! I know where you're going!" },
        { Tale::Any, Moment::Leave, "Another day, then." },
        { Tale::Any, Moment::Offer, "You could have killed me, {name}. I'd sooner owe you than hate you.\nNod, and I'm with you for a while. Then we're quits." },
        { Tale::Any, Moment::Accept, "Then lead on." },
        { Tale::Any, Moment::Refuse, "As you like. I offered." },
        { Tale::Any, Moment::Road, "{deed}" },
        { Tale::Any, Moment::Road, "You've got a good pace, {name}. My last lot walked like cattle." },
        { Tale::Any, Moment::Road, "Hear that? No. Nor do I. That's what bothers me about it." },
        { Tale::Any, Moment::Road, "I don't trust {zone}. It's too quiet, and then it isn't." },
        { Tale::Any, Moment::Road, "Did you ever do anything else? Before the {weapon}? I kept bees." },
        { Tale::Any, Moment::KillShared, "That's one more who won't be telling anybody about us." },
        { Tale::Any, Moment::KillShared, "Ha! They didn't expect TWO of us!" },
        { Tale::Any, Moment::KillShared, "You all right, {name}? You've some on you. It's not yours, is it?" },
        { Tale::Any, Moment::Farewell, "This is as far as I go, {name}. We're quits now. Watch your back. I might be behind it, next time." },
        { Tale::Any, Moment::Turned, "I walked BESIDE you!" },
        { Tale::Any, Moment::Betray, "I've been thinking about what I'm owed, {name}. I've decided it's you." },
        { Tale::Any, Moment::Fallen, "Go on... {name}... I'll hold them..." },
        { Tale::Any, Moment::Fallen, "It was... a good road..." },
    };

    // The first is for everywhere not written down.
    Tales::Zone const kZones[] =
    {
        { 0, "bandits", "the crossroads", "They say there was a town here once, and that it left in the night, and took the road with it." },

        { 40, "the Defias", "Sentinel Hill", "They built Stormwind's walls for a promise, and were paid with the watch. Now there's a red mask in every barn. You'd have put one on too." },
        { 44, "the Blackrock orcs", "Lakeshire", "They're still waiting on the bridge. The mason went up to Stonewatch for his tools, and Stonewatch kept him." },
        { 10, "the worgen", "Darkshire", "They used to call it Brightwood. Then one night the light went, and nobody in Darkshire will tell you which night." },
        { 33, "the Bloodsail", "Booty Bay", "There's a drowned city under those waves, and on a still night you can hear them ring for supper." },
        { 8, "the Lost Ones", "Stonard", "There's a temple in the middle of that water. It didn't sink. It was pushed." },
        { 4, "the Legion", "Nethergarde", "I've seen the Portal. Everybody says it hums. It doesn't hum. It breathes in." },
        { 47, "the Vilebranch", "Aerie Peak", "The gryphons won't fly over Jintha'Alor. You can beat them, you can starve them. They won't do it." },
        { 267, "the Syndicate", "Tarren Mill", "Tarren Mill and Southshore used to trade eggs. EGGS. Now look." },
        { 36, "the Syndicate", "Strahnbrad", "The king of Alterac sold his own allies to the orcs, and the other kings took his city apart with their hands. The nobles are still robbing people over it." },
        { 45, "the Syndicate", "Refuge Pointe", "The bridge at Thandol was the wonder of the world. Two dwarves sank half of it in an afternoon." },
        { 11, "the Dragonmaw", "Menethil Harbor", "They had the Red Queen chained up in Grim Batol. A dragon! And made her sit on her own eggs. I don't sleep near that mountain." },
        { 38, "the Dark Iron", "Thelsamar", "The dam held for three hundred years. It'll take one dwarf with a grudge and a barrel, you watch." },
        { 1, "the troggs", "Kharanos", "They opened every door in Gnomeregan to let the poison out. It didn't go out. It went up." },
        { 12, "the Defias", "Goldshire", "There's a kobold in the Fargodeep who thinks he owns that candle. Nobody's ever got it off him." },
        { 85, "the Scourge", "Brill", "The bells in Brill still ring for evening prayer. Nobody pulls the rope. Nobody's gone up to look." },
        { 130, "the Scourge", "the Sepulcher", "There's a wizard in that keep, and he only wanted some wolves. That's all. He only wanted some WOLVES." },
        { 28, "the Scourge", "Andorhal", "The grain came through Andorhal. That's all it was. Bread. My aunt baked with it." },
        { 139, "the Scourge", "Light's Hope", "There's a little ghost in Darrowshire who still asks if it's safe to come out. I told her yes. Light forgive me, I told her yes." },
        { 51, "the Dark Iron", "Thorium Point", "The Dark Irons called up something in that mountain that they couldn't put back down. It's king there now, and they bring it breakfast." },
        { 46, "the Blackrock orcs", "Morgan's Vigil", "Lothar died on that slope. Broke his sword and died, and his lieutenant picked up the pieces and won the war with half a blade." },
        { 3, "the Dark Iron", "Kargath", "There's a titan's front door in those hills, and dwarves have been knocking on it for ten years. One day something's going to answer." },
        { 41, "the restless dead", "the tower", "The Guardian's still in there. They cut his head off. He's still in there." },

        { 17, "the Kolkar", "the Crossroads", "It never used to be so dry. The night elves say a druid's asleep under those pools, and he's having a bad dream." },
        { 406, "the Venture Company", "Sun Rock", "The goblins cut down Windshear in a month. You can hear the mountain ticking now. Like a kettle." },
        { 331, "the Warsong", "Astranaar", "The orcs killed a demigod in those trees with an axe and a mouthful of demon blood. The trees remember. Have you noticed they lean?" },
        { 148, "the furbolgs", "Auberdine", "The furbolgs were gentle. They used to leave honey out for travellers. Something in the water changed its mind." },
        { 400, "the Grimtotem", "Freewind Post", "The Grimtotem push people off that lift. For sport. They're polite about it, too." },
        { 405, "the Burning Blade", "Ghost Walker Post", "That's where the centaur were born. Something wept there, and that's what grew." },
        { 15, "the deserters", "Theramore", "There was an inn by the fork, the Shady Rest. It burned with the door locked from the outside. Both sides swear it was the other." },
        { 357, "the Grimtotem", "Feathermoon", "The ogres had the biggest city in the world out there, and forgot they had it." },
        { 440, "the Wastewander", "Gadgetzan", "The trolls at Zul'Farrak buried something in that sand, and then stood on top of it for a thousand years, in case." },
        { 490, "the silithid", "Marshal's Refuge", "A whole expedition went in after a white gorilla. The gorilla's fine." },
        { 1377, "the Twilight's Hammer", "Cenarion Hold", "They closed that gate with four dragons on the wrong side of it. You can hear the scratching when the wind drops." },
        { 361, "the Shadow Council", "Emerald Sanctuary", "Illidan ate a skull in those woods and it's never washed out. Don't drink the green water. Don't drink ANY of the water." },
        { 16, "the naga", "Talrendis Point", "There's a dead titan's shore up north, and the naga sing to it at low tide. I knew some of the words. I don't know how." },
        { 618, "the Winterfall", "Everlook", "Frostsabers don't roar. That's what they tell you when you arrive. They don't tell you why until after." },
        { 141, "the furbolgs", "Dolanaar", "They grew the tree without asking the dragons. You're not supposed to do that. Something's asleep in the roots because of it." },
        { 14, "the Burning Blade", "Razor Hill", "Thrall picked the worst ground on the continent on purpose. Said we'd a debt to pay. I looked at it, and I thought: that's a lot of debt." },
        { 215, "the Venture Company", "Bloodhoof Village", "The Tauren walked for five hundred years to get to that grass. And then somebody dug a mine in it." },
        { 493, "the Nightmare", "Nighthaven", "The bears here will wait their turn at the bridge. I've stood in line behind one." },
        { 41000, "", "", "" },
    };

    // Indices into kLines by tale and moment, built once.
    struct Index
    {
        std::array<std::array<std::vector<uint16>, size_t(Moment::Max)>, size_t(Tale::Max)> Rows;

        Index()
        {
            for (uint16 i = 0; i < std::size(kLines); ++i)
                Rows[size_t(kLines[i].Who)][size_t(kLines[i].When)].push_back(i);
        }
    };
}

namespace Tales
{
    char const* KeyOf(Tale tale)
    {
        return tale < Tale::Max ? kKeys[size_t(tale)] : kKeys[0];
    }

    Tale FromKey(std::string const& key)
    {
        for (size_t i = 1; i < std::size(kKeys); ++i)
            if (key == kKeys[i])
                return Tale(i);
        return Tale::Any;
    }

    char const* PickLine(Tale tale, Moment moment)
    {
        static Index const index;
        if (tale >= Tale::Max || moment >= Moment::Max)
            return nullptr;

        std::vector<uint16> const* rows = &index.Rows[size_t(tale)][size_t(moment)];
        if (rows->empty())
            rows = &index.Rows[size_t(Tale::Any)][size_t(moment)];
        // On the road everybody has something of their own to say, and then the
        // same small talk as anybody else.
        else if ((moment == Moment::Road || moment == Moment::KillShared) && urand(0, 1))
            if (auto const& common = index.Rows[size_t(Tale::Any)][size_t(moment)]; !common.empty())
                rows = &common;

        if (rows->empty())
            return nullptr;
        return kLines[(*rows)[urand(0, uint32(rows->size()) - 1)]].Text;
    }

    Zone const& ZoneLore(uint32 zoneId)
    {
        for (Zone const& zone : kZones)
            if (zone.Id == zoneId && zoneId != 41000)
                return zone;
        return kZones[0];
    }
}
