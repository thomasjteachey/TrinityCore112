"""What the tales give away: the items and what they do, as SQL for a realm's world database.

    python keepsakes.py > keepsakes.sql
    python keepsakes.py --check          nothing written, only looked over

One odd thing per tale, out of its own story, with the bot's name on it (custom_tales_gifts.inl hands it over). None of them makes
anybody stronger. Running the SQL again replaces them all; `.tales gift reload` makes a running realm read it.

Each has:
    name, text      text is the yellow line. It may hint that the thing can be used, never at how the tale's secret is found.
    icon            an item of the game that looks right
    use             a spell of the game the item casts itself: then the client shows that spell's own "Use:" line
    wait            seconds between two uses
    says            what using it has its owner say, one of these at random. A line break is a pause. A part that begins with
                    * is an emote ("Somebody waves."), ! is shouted, ~ only its owner reads.
                    {other} is whoever they have targeted, or "everybody". {name}, {NAME}, {zone} and {bot} (who gave it) work too.
    emote, kit, sound       an animation, a spell visual, a sound for those near
    spell, seconds          a spell of the game cast on its owner, and how long it lasts. late: only after the last word
    looks, seconds          what its owner looks like for that long, by display id
"""
import re
import sys

FIRST = 306000
NOTHING = 67429     # a spell of the game that does nothing and says nothing: what makes an item usable
BEG, BOW, CHEER, CRY, EAT, KNEEL, LAUGH, POINT, ROAR, SALUTE, SHOUT, WAVE = 20, 2, 4, 18, 7, 16, 11, 25, 15, 66, 22, 3
FLASH = 3394

THINGS = [
    # --- the characters ---------------------------------------------------------------------------------------------
    dict(tale="rhymer", name="The Unfinished Limerick", icon=3659, text="Every page rhymes but the last one. Try it on somebody.", says=[
        "{other} came to {zone} for a rest,\nIn a hat and a very good vest.\nI shan't tell you more,\nFor the vest's on the floor,\nAnd the hat has a crow for a guest.",
        "If {other} should ask, I'm not here.\nI've been dead for the most of a year.\nIt was sudden and sad,\nAnd I owe them a tad.\nYou can tell them it all went on beer.",
        "I looked for a rhyme for {zone},\nAnd I looked for it mostly alone.\nThen {other} came by,\nAnd I thought I might try,\nBut it doesn't. I'm going back home."]),
    dict(tale="scorekeeper", name="Page Four Hundred and Twelve", icon=16310, text="It is about you. There is still some room at the bottom.", says=[
        "*licks a pencil, looks at {other}, and writes something down.",
        "{other}. Nil and nil. Everybody starts at nil and nil.",
        "*adds it all up again. It comes to the same."]),
    dict(tale="coward", name="White Flag, Hardly Used", icon=38578, text="It has been out in all weathers. Wave it at anything.", emote=BEG, says=[
        "I yield! I yield to {other}! I'd have WON, mind!",
        "HOLD! You face {name}, scourge of {zone}!\n...Please don't hit me.",
        "Tell everybody that it was close, {other}."]),
    dict(tale="herald", name="Herald's Speaking Horn", icon=36777, text="For announcing yourself, now that there is nobody else to do it.", emote=SHOUT, says=[
        "!MAKE WAY! Make way for {name}! Who has been in {zone} all day, and will be home for supper!",
        "!HEAR ME! Kneel, {other}, before {name}! Breaker of the Gate!\nIt was only a small gate.",
        "!{name} does not speak! {name} does not NEED to speak!\n...I see the problem."]),
    dict(tale="preacher", name="Box of Scarlet Matches", icon=4479, text="There were a great many. There are still a few.", spell=818, wait=300, says=[
        "*strikes a match, and feels a little better."]),
    dict(tale="collector", name="Empty Hook", icon=43645, text="There is a label under it, and the label has your name on it.", says=[
        "*holds an empty hook up beside {other}, and squints.",
        "{other}, is it? Lovely. There's a hook on my wall exactly that size.",
        "Turn round, would you, {other}? Slowly. Oh, that will do nicely."]),
    dict(tale="mimic", name="Second-Hand Face", icon=31384, text="Nobody is sure who had it first.", quality=3, use=16739, wait=1800),
    dict(tale="twins", name="Half a Locket", icon=22139, text="Inside, it says: 'and the other one'.", says=[
        "*starts a sentence, and waits for {other} to finish it.",
        "We've been looking for...\n...no. You say it, {other}.",
        "I had the arms last time. I want the arms again."]),
    dict(tale="deathless", name="Return Ticket", icon=22888, text="Stamped nine times. It is the same boat both ways.", spell=22650, seconds=20, wait=120, says=[
        "I've been dead, {other}. It's mostly queueing.",
        "A rope. A river. A dragon. A chandelier.\nYou get used to it, {other}.",
        "*is dead for a little while, and comes back with sand in one boot."]),
    dict(tale="duelist", name="One White Glove", icon=34207, text="The other one was thrown at somebody.", emote=BOW, says=[
        "{other}. I am told that you're good.\nShall we?",
        "*drops a glove at {other}'s feet, and waits to be noticed.",
        "Forgive the intrusion, {other}."]),
    dict(tale="drunk", name="Mug with a Hole in It", icon=6781, text="That explains a good deal.", use=11009, wait=20, says=[
        "There are two of you, {other}. I like the one on the left.",
        "It was a GOOD CART, {other}!",
        "*drinks to {other}, and wears most of it."]),
    dict(tale="seer", name="Cracked Scrying Bowl", icon=12346, text="It sees tomorrow. It has not noticed the crack.", says=[
        "{other}, you will lose something small in {zone}.\nIt's in your other pocket.",
        "I see a journey, {other}. I see you getting there, and forgetting what you came for.",
        "Three crows, and a cold hearth, {other}.\nOr that could be the soup.",
        "I see {other}, lying down in the grass.\nNo. Hold on. That's just tired."]),
    dict(tale="cultist", name="Unanswered Bell", icon=29428, text="Ring it for the Masters. They will get back to you.", emote=KNEEL, says=[
        "*rings a small bell, and listens to the ground.\n~Somewhere under {zone}, something very old says: NOT NOW.",
        "*rings a small bell, and listens to the ground.\n~YOUR DEVOTION IS IMPORTANT TO US, says the ground.",
        "*rings a small bell, and listens to the ground.\n~Nothing. Perhaps it is raining, where they are.",
        "*rings a small bell, and listens to the ground.\n~It knows your name. It is asking how you spell it."]),
    dict(tale="sellsword", name="Invoice, Unpaid", icon=5717, text="For not killing you. Payable within thirty days.", says=[
        "That's two silver for standing there, {other}, and another for the look.",
        "I don't work for nothing, {other}. I've stood about for nothing. That's different.",
        "*adds {other} to the bill, under 'sundries'."]),
    dict(tale="whisperer", name="Whispering Shell", icon=10457, text="Hold it to your ear. It has been waiting.", says=[
        "*holds a shell to one ear, and slowly stops smiling.\n~You keep looking the wrong way, {name}.",
        "*holds a shell to one ear, and slowly stops smiling.\n~Behind the tree. No. The other tree.",
        "*holds a shell to one ear, and slowly stops smiling.\n~It's only the sea, {name}. It's MOSTLY only the sea."]),
    dict(tale="beastmaster", name="Well-Chewed Stick", icon=742, text="She brought it back. She never brings it back.", says=[
        "*throws a stick for {other}.",
        "Who's a good... oh. Sorry, {other}. Habit.",
        "*throws a stick, waits for a while, and goes to fetch it."]),
    dict(tale="berserker", name="Stone with One Word on It", icon=6488, text="It is a name. It must have taken a very long time.", emote=ROAR, says=[
        "!{NAME}!", "!{other}!"]),
    dict(tale="friend", name="Friendship Bracelet", icon=22259, text="There is a little pocket on the inside, about as long as a knife.", says=[
        "*gives {other} a long hug, and comes away with nothing. This time.",
        "I've really enjoyed this, {other}. I want you to know that wasn't a lie.",
        "It's so much nicer with two, {other}. You go in front."]),

    # --- the scenes -------------------------------------------------------------------------------------------------
    dict(tale="duel", name="The Last Word", icon=22932, text="They both wanted it. You have it now.", emote=POINT, says=[
        "And ANOTHER thing, {other}!\n...No. It's gone.",
        "Say it again, {other}. Say it here, in front of a witness.",
        "I'm not angry, {other}. I've never been less angry. LOOK at me."]),
    dict(tale="laststand", name="The Satchel", icon=22137, text="Three people wanted this very badly. It is sandwiches.", quality=3, use=40530, wait=180),
    dict(tale="captive", name="Short Length of Rope", icon=34134, text="Kept, because it turned out not to be needed.", says=[
        "*ties {other} a very good knot, and then cannot undo it.",
        "*practises getting out of a rope. It takes some time.",
        "I've got nothing to pay you with, {other}. I've got this rope. It's a good rope."]),
    dict(tale="deserter", name="Marching Orders, Folded Small", icon=33037, text="They say 'forward'. Somebody has crossed it out.", says=[
        "No, thank you.\n...That's all it takes, {other}. I'd no idea.",
        "*takes out some orders, reads them through, and goes the other way."]),
    dict(tale="blooddebt", name="The Empty Stool", icon=33223, text="It was somebody's. Somebody ought to sit on it.", quality=3, use=42766, wait=180),
    dict(tale="lastwords", name="Coat Button", icon=12723, text="It came off in your hand. It is still warm.", says=[
        "*holds a button for a moment, and puts it away again.",
        "Stay a minute, {other}. It's nicer with two."]),
    dict(tale="grave", name="The Third Cup", icon=21267, text="One for them, one for me, and one for whoever walks in.", emote=EAT, says=[
        "To absent friends.\nAnd to {other}, who is only late.",
        "One for them, one for me, and one for {other}.",
        "*pours one out, and looks at it for a bit."]),
    dict(tale="stranger", name="The Other Answer", icon=33114, text="You gave one. This is the other one. Ask it something.", says=[
        "~It says: 'No. But it was kind of you to ask.'",
        "~It says: 'Yes. You knew that.'",
        "~It says: 'Ask {other}.'",
        "~It says: 'Not in {zone}.'",
        "~It says: 'You had it right the first time.'",
        "~It says: 'Only if nobody is looking.'",
        "~It says: 'That was not really the question, was it?'"]),
    dict(tale="traveller", name="Bandage, Washed and Ironed", icon=1251, text="Returned, with thanks.", says=[
        "*wraps up {other}'s finger. There was nothing wrong with it.",
        "Hold still, {other}. It won't hurt. It won't do anything."]),

    # --- small strange things ---------------------------------------------------------------------------------------
    dict(tale="marked", name="Two Branches", icon=45197, text="Hold one in each hand, and do not say anything.", quality=3, looks=860, seconds=60, wait=300, says=["*is a tree."]),
    dict(tale="hunters", name="An Extremely Good Drawing", icon=54470, text="Whoever it is, they have caught the eyes.", says=[
        "*holds a drawing up beside {other}, and shakes a head.",
        "Seen this face before, {other}? Take your time. A nod'll do.",
        "It's the EARS, {other}. It's got your ears."]),
    dict(tale="homeward", name="The Way Home, from Memory", icon=23739, text="It is right about everything but the last hill.", says=[
        "It's that way.\n...It IS that way, {other}. I've asked four people.",
        "*looks for a while at the way home, and finds a reason to turn round."]),
    dict(tale="census", name="Certificate of Death", icon=7907, text="Made out to you, and stamped. They have even spelled it right.", says=[
        "I can't, {other}. I'm dead. I've got a certificate.",
        "*shows {other} a certificate of death, and looks quite well.",
        "I took it very well, {other}. It says so here."]),
    dict(tale="statue", name="Silver That Did Not Move", icon=43643, text="Nine hours' work, and half of it is yours.", says=[
        "*stands perfectly still. {other} isn't to mind.",
        "I've a silver on {other} moving before dark.",
        "Shh. Don't mind {other}. That's a statue, that is."]),
    dict(tale="house", name="Door Handle", icon=6893, text="House not included. It still turns.", says=[
        "*opens a door that isn't there, steps through, and shuts it again quietly.",
        "Mind your head, {other}. That's the stairs.",
        "You've come in through the WALL, {other}."]),
    dict(tale="double", name="Your Card", icon=22144, text="It has your name on it. It is not one of yours.", says=[
        "{name}. THE {name}. You may have met the other one.",
        "I hear that I was rude to you, {other}. That wasn't me. That was me."]),
    dict(tale="funeral", name="Order of Service, for a Fish", icon=10789, text="Two pages. There is a bit about the pond.", says=[
        "He was a good fish. He was about THIS long.",
        "We are gathered here in {zone}, {other} and I.\nHe'd have hated it. It's dry.",
        "He never said an unkind word.\nHe never said any."]),
    dict(tale="auction", name="Deed to a Hole", icon=1971, text="South-facing. One careful owner.", emote=POINT, says=[
        "Do I hear one copper for {other}? One careful owner! Never been fallen in!",
        "*scratches an ear, and has just bought {other}.",
        "It's got a bottom, {other}, and it's got sides. You'd pay double for that in town."]),
    dict(tale="countdown", name="The Watch from the Mine", icon=841, text="It only counts one way.", quality=3, spell=6668, late=1, wait=300, says=[
        "!TEN! NINE! Don't ask! EIGHT!\nSeven... six... I'm so sorry, {other}.\nFive. Four.\nThree.\nTwo.\n!ONE!"]),
    dict(tale="tomorrow", name="Receipt, Dated Next Spring", icon=15884, text="For some money that you have not lent yet. You have signed it.", emote=WAVE, says=[
        "Goodbye, {other}! I shall miss you!\n...Oh. No. We've not met yet, have we?",
        "You were very brave about the leg, {other}.\n...You'll see."]),
    dict(tale="unseen", name="Sheet with Two Holes", icon=14047, text="It is only a sheet. It did work, for a year.", quality=3, spell=22650, seconds=60, wait=300, says=[
        "*is very probably not here."]),
    dict(tale="apprentice", name="How to Stab People, Volume One", icon=43667, text="There is a recipe for buns in the back. That page has been used more.", says=[
        "'Step nine. Say that you are sorry.'\nOh. That's nice.",
        "'Step three. The other person will be asleep.'\nYou couldn't, could you, {other}?",
        "'Two cups of flour, and...'\nNo. That's the other end."]),
    dict(tale="blade", name="Sword That Has Stopped Talking", icon=11133, text="Not a word since. You could always ask it.", says=[
        "*holds a small sword up to one ear.\n~It says nothing. It says it in a way that you don't care for.",
        "It says you've got a nice neck, {other}.\nIt isn't ME. It's the SWORD.",
        "It's only a sword, {other}.\n...It wants to know what you meant by that."]),
    dict(tale="toll", name="One Copper, Refunded", icon=19702, text="With the compliments of the bridge. There was a bridge.", says=[
        "HALT! One copper, {other}, to cross the bridge!\n...There WAS a bridge.",
        "I'll let {other} off the copper. Just this once."]),
    dict(tale="verdict", name="The Deciding Vote", icon=22114, text="Is it a fish? There is one way to find out.", quality=3, use=42365, wait=1800),
    dict(tale="challenge", name="The Forty-Second Page", icon=2161, text="Forty-one wins, and then this one. They have written it very small.", says=[
        "Forty-one matches, {other}, and never lost ONE. Ask anybody.\nDon't ask that one.",
        "It was a draw, {other}. I've got it written down."]),

    # --- the pictures -----------------------------------------------------------------------------------------------
    dict(tale="crate", name="The Crate", icon=1349, text="You did not see a crate.", quality=3, looks=20366, seconds=120, wait=300, says=[
        "~Nobody has seen you. There is only a crate here."]),
    dict(tale="kingpin", name="Gold-Plated Bath Plug", icon=34519, text="Nobody could get at it before, for the money.", says=[
        "!SAY HELLO TO MY LITTLE FRIEND!\nWell, go on, {other}. Say it.",
        "First you get the turnips, {other}. Then you get the wagons. THEN you get {zone}."]),
    dict(tale="standoff", name="A Third of a Map", icon=1357, text="It is the third with the name on it.", says=[
        "Nobody move.\nThat's you as well, {other}. Nobody MOVE.",
        "There's two sorts of people in {zone}, {other}. There's them with the map, and them with the name on the grave."]),
    dict(tale="quickdraw", name="Tin Star", icon=46361, text="It is not big enough for the both of you. It has been measured.", emote=POINT, sound=6594, wait=120, says=[
        "{zone} isn't big enough for the both of us, {other}.\nI've measured.",
        "Draw, {other}.\n...Not with a PENCIL."]),
    dict(tale="wiseguys", name="The Punchline", icon=3518, text="The rest of the joke is not included.", emote=LAUGH, says=[
        "And I say, that's no cart, officer, that's my MOTHER!",
        "Funny how, {other}?\nNo. Go on. Funny HOW?"]),
    dict(tale="father", name="Heavy Breathing Mask", icon=31366, text="It is for the cold. It is only for the cold.", says=[
        "...Hhhhh.\n...Pffffh.\n{other}. I am your father.",
        "...Hhhhh. Search your feelings, {other}.\nHave a proper look. At the back."]),
    dict(tale="protector", name="Pocket from After", icon=1923, text="It will not be sewn for some time yet.", says=[
        "Come with me if you want to live, {other}.\nOr stay. It is your afternoon.",
        "I'll be back.\n...I've left my pocket."]),
    dict(tale="flesh", name="The Other Arm", icon=45323, text="It will be wanted back, when there is something to hold it with.", emote=WAVE, says=[
        "It's only a scratch, {other}!",
        "None shall pass!\n...Unless they go round.",
        "*waves to {other}. With the other arm."]),
    dict(tale="agents", name="The Little Light", icon=35224, text="Look just here, please.", kit=FLASH, says=[
        "You saw marsh gas, {other}.\nYou had a lovely evening. You went home.",
        "Would you look just here for me, {other}?\n~You remember nothing at all. You were holding this."]),
    dict(tale="trophy", name="Rope Ladder, Bottom Half", icon=16743, text="It was the half that they needed least.", says=[
        "*climbs half a ladder, and has a look about.",
        "Stay where I can SEE you, {other}.\nNobody split up."]),
    dict(tale="sisters", name="Two Skipping Ropes, Tied Together", icon=37460, text="There is nobody at the other end. It is still turning.", quality=3, spell=16595, seconds=120, wait=300, says=[
        "Hello, {other}.\nCome and play with us."]),
    dict(tale="wits", name="Both Cups", icon=21171, text="One of them is quite safe. You may as well have the pair.", quality=3, use=16589, wait=60),
    dict(tale="pills", name="The Green One", icon=1206, text="They only ever mention the other two.", quality=3, use=8213, wait=600),
    dict(tale="master", name="Stick of Nine Hundred Years", icon=5375, text="Shown a thing, others will be. Do it, they must.", quality=3, use=18400, wait=600, says=[
        "Do as I do, {other}, you must. Hmm!"]),
    dict(tale="race", name="First Place Ribbon", icon=20256, text="There were two of you, and the other one was mostly hat.", emote=CHEER, spell=11540, wait=120, says=[
        "I live my life one field at a time, {other}.",
        "*takes a lap of honour, on the spot."]),
    dict(tale="favour", name="One Favour, Folded", icon=7628, text="It says that you do not owe a thing. Underneath, it says 'yet'.", says=[
        "Some day, {other}, I may ask you for a small service. That day may never come.\nIt might be about a cat.",
        "You come to me, {other}, in {zone}, of all days. And you don't even call me your friend."]),
    dict(tale="gentleman", name="Two Coins for the Boat", icon=43670, text="The boatman does not give change.", says=[
        "No, don't trouble yourself, {other}. We haven't met.\nWe will.",
        "*looks {other} up and down, kindly, and writes down a number."]),
]


def check():
    """Anything a realm would choke on, or a player would see go wrong."""
    wrong, seen = [], set()
    for thing in THINGS:
        who = thing["tale"]
        known = {"tale", "name", "icon", "text", "quality", "use", "wait", "says", "emote", "kit", "sound", "spell", "seconds", "late", "looks"}
        if set(thing) - known:
            wrong.append(f"{who}: does not know {set(thing) - known}")
        for key in (who, thing["name"]):
            if key in seen:
                wrong.append(f"{who}: {key} twice")
            seen.add(key)
        if len(thing["text"]) > 255 or len(thing["name"]) > 60:
            wrong.append(f"{who}: too long")
        if not (thing.get("says") or thing.get("use") or thing.get("spell") or thing.get("looks")):
            wrong.append(f"{who}: does nothing")
        if thing.get("looks") and not thing.get("seconds"):
            wrong.append(f"{who}: a look without an end")
        for line in thing.get("says", []):
            if set(re.findall(r"\{(\w+)\}", line)) - {"other", "name", "NAME", "zone", "bot"}:
                wrong.append(f"{who}: a word nobody fills in: {line}")
            if not line.isascii() or any(len(part) > 200 for part in line.split("\n")) or len(line) > 600:
                wrong.append(f"{who}: {line}")
    if wrong:
        sys.exit("\n".join(wrong))


def quote(value):
    return "'" + value.replace("\\", "\\\\").replace("'", "''").replace("\n", "\\n") + "'" if isinstance(value, str) else str(value)


def main():
    check()
    if "--check" in sys.argv:
        return print(f"{len(THINGS)} keepsakes, {sum(len(t.get('says', [])) for t in THINGS)} lines")
    last = FIRST + 99
    out = ["-- Made by tools/tales/keepsakes.py",
           "CREATE TABLE IF NOT EXISTS tales_keepsake (tale VARCHAR(20) NOT NULL PRIMARY KEY, item INT UNSIGNED NOT NULL, emote INT UNSIGNED NOT NULL DEFAULT 0, "
           "kit INT UNSIGNED NOT NULL DEFAULT 0, sound INT UNSIGNED NOT NULL DEFAULT 0, spell INT UNSIGNED NOT NULL DEFAULT 0, late TINYINT UNSIGNED NOT NULL DEFAULT 0, "
           "looks INT UNSIGNED NOT NULL DEFAULT 0, seconds INT UNSIGNED NOT NULL DEFAULT 0, UNIQUE KEY (item)) ENGINE=InnoDB;",
           "CREATE TABLE IF NOT EXISTS tales_keepsake_line (item INT UNSIGNED NOT NULL, number TINYINT UNSIGNED NOT NULL, text VARCHAR(600) NOT NULL, PRIMARY KEY (item, number)) ENGINE=InnoDB;",
           "START TRANSACTION;", "DELETE FROM tales_keepsake;", "DELETE FROM tales_keepsake_line;",
           f"DELETE FROM item_template WHERE entry BETWEEN {FIRST} AND {last};"]
    for number, thing in enumerate(THINGS):
        entry = FIRST + number
        row = dict(entry=entry, subclass=4, name=thing["name"], Quality=thing.get("quality", 2), ItemLevel=1, maxcount=1, stackable=1, bonding=1, Material=4,
                   description=thing["text"], spellid_1=thing.get("use", NOTHING), spelltrigger_1=0, spellcharges_1=0,
                   spellcooldown_1=1000 * thing.get("wait", 30), ScriptName="item_tale_keepsake")
        row["class"] = 15
        out.append(f"INSERT INTO item_template (displayid, {', '.join('`' + c + '`' for c in row)}) "
                   f"SELECT displayid, {', '.join(quote(v) for v in row.values())} FROM item_template WHERE entry = {thing['icon']};")
        out.append("INSERT INTO tales_keepsake (tale, item, emote, kit, sound, spell, late, looks, seconds) VALUES "
                   f"({quote(thing['tale'])}, {entry}, {', '.join(str(thing.get(k, 0)) for k in ('emote', 'kit', 'sound', 'spell', 'late', 'looks', 'seconds'))});")
        for at, line in enumerate(thing.get("says", [])):
            out.append(f"INSERT INTO tales_keepsake_line VALUES ({entry}, {at}, {quote(line)});")
    out += ["COMMIT;", f"SELECT COUNT(*) AS items, {len(THINGS)} AS wanted FROM item_template WHERE entry BETWEEN {FIRST} AND {last} AND displayid > 0;"]
    print("\n".join(out))


main()
