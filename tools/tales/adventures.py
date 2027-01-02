"""What the adventures need in a realm's world database: quests, the invisible creatures their objectives count, the things that
stand about in their scenes, and the odd gear that they and the other tales leave behind. As SQL.

    python adventures.py > adventures.sql
    python adventures.py --check        nothing written, only looked over

The ids are those of src/server/scripts/Custom/custom_tales_adventures.inl and custom_odd_gear.h. Running it again replaces them all.
Quests, creatures, objects and items are read when a realm starts.

The gear uses item ids that every client has always known (Item.dbc) and that no item of the game ever had, so it can be worn and
seen without a client patch: class, subclass, slot and display id have to stay what Item.dbc says they are. It scales with its owner
like an heirloom, whose own rows it starts from.
"""
import sys

QUESTS, CREDITS, PROPS = 306500, 306500, 306500
LEGENDARY = -284        # the quest log's heading: "Special"

# id: title, what to do, the story of it, and what is counted (text, how many); seconds: for the one that has a clock
THINGS_TO_DO = {
    306500: dict(title="It Takes the Last One", do="Get to the clearing with whoever is left. Stay close, don't look up, and when somebody shouts DOWN, lie down in the mud.",
                 story="There were eight of them this morning. Something in the trees has had five.$B$BThe captain knows a clearing, and has a plan, and has most of the things for the plan.",
                 count=[("Get to the clearing", 1)], xp=4),
    306501: dict(title="Rope, Powder, Log", do="Find the rope, the powder and the log that are lying about the clearing. Then get the thing out of its tree, and under the log.",
                 story="It walks underneath, and the log comes down. That is the whole plan.$B$BNobody has said yet who is going to be the bait.",
                 count=[("Pieces of the trap", 3), ("Beat the thing in the trees", 1)], xp=6),
    306502: dict(title="It Is Counting", do="Get away from it. Further than that.", story="That is not a laugh.", count=[("Don't be there when it stops", 1)], xp=3, seconds=20),
    306503: dict(title="A Boat and No Water", do="Somebody borrowed money from the Don to buy a boat. Collect it, or let them off. He will hear how it went.",
                 story="You can't miss it. There's no water there.", count=[("Settle the debt, one way or the other", 1)], xp=5),
    306504: dict(title="One Word", do="Find Solly, and say \"regards\" out loud. Then listen to what comes back.",
                 story="There is another family. There is always another family. It has been saying that the Don's cat is common.",
                 count=[("Say \"regards\" to Solly", 1)], xp=5),
    306505: dict(title="Not Even the Salt", do="Go to the sit-down, sit when you are told to sit, and don't ask for anything.",
                 story="Two families, one table, and five kittens with the wrong ears.", count=[("Get through dinner", 1)], xp=6),
    306506: dict(title="Somebody Has to Sit in It", do="Take the chair, or burn the book that goes with it.",
                 story="Everybody who owes the family anything is in that book. Whoever sits in the chair owns it.", count=[("Decide", 1)], xp=4),
    306507: dict(title="Do Not Shake Hands", do="Follow the stranger to the powder. Get what is walking after you to stand beside it, and light the fuse.",
                 story="It is made of metal, and it pours. It does not run, and it does not stop, and it is very polite.", count=[("Blow it up", 1)], xp=5),
    306508: dict(title="Good Afternoon", do="It will come back as somebody else: friendly, by a road, and a little bit wrong. Look at people properly, and take it apart. Twice.",
                 story="It cannot be stopped. It can be taken apart.$B$BNo need to go looking for it. It is walking.", count=[("Take it apart", 2)], xp=6),
    306509: dict(title="Into It, Not Beside It", do="Meet the stranger at the smith's fire. Get it INTO the fire, and knock it down there. It goes where you go.",
                 story="The fire has burned for sixty years, and nobody can say why. What goes in there does not get up.", count=[("Melt it", 1)], xp=6),
    306510: dict(title="Three Lanterns", do="Everybody says that the miller fell down the stairs. The mill has no stairs. Ask the three who were up that night where they were, and remember what they say.",
                 story="There were three lanterns on the road, and then there were two.$B$BTwo of those three were together. Nobody has ever been told what the miller was hit with.",
                 count=[("Ask the fisher", 1), ("Ask the gravedigger", 1), ("Ask the cook", 1)], xp=6),
    306511: dict(title="The One Rope", do="Go to the tree, and point at whoever killed the miller. Or say who it was: the fisher, the gravedigger, or the cook.",
                 story="They will all be there. They were told that there would be food.$B$BThere is only the one rope.", count=[("Name whoever did it", 1)], xp=6),
}

# id: name, type (10 can be clicked, 7 can be sat in, 5 is only there), display, size
STANDING_ABOUT = {
    306500: ("A Coil of Rope", 10, 7538, 1.3), 306501: ("A Keg of Powder", 10, 33, 1.0), 306502: ("A Very Large Log", 10, 6828, 1.0), 306503: ("The Fuse", 10, 112, 1.2),
    306510: ("A Boat", 5, 124, 1.0), 306511: ("Fish", 5, 6705, 1.0), 306512: ("A Barrel", 5, 32, 1.0), 306513: ("A Table", 5, 221, 1.0),
    306514: ("A Chair", 7, 92, 1.0), 306515: ("The Chair", 7, 2810, 0.7), 306516: ("A Cheese", 5, 8159, 1.5), 306517: ("A Hole", 5, 6480, 1.0),
    306518: ("What Was in the Hole", 5, 49, 0.8), 306519: ("The Tree", 5, 294, 1.0), 306520: ("A Forge", 5, 355, 1.0), 306521: ("The Fire", 5, 200, 1.6),
    306522: ("Powder", 5, 33, 1.2), 306523: ("The Log", 5, 6828, 1.0), 306524: ("A Fire", 5, 192, 1.0),
}

# What an heirloom of that kind is: the row it starts from, and the two numbers that say how it scales.
ALL = 371               # critical strikes, hits and stamina: of use to everybody
KINDS = {
    "head":    dict(like=42985, ScalingStatDistribution=ALL, ScalingStatValue=33, **{"class": 4}, subclass=0, InventoryType=1),
    "belt":    dict(like=42985, ScalingStatDistribution=ALL, ScalingStatValue=33, **{"class": 4}, subclass=1, InventoryType=6),
    "boots":   dict(like=42985, ScalingStatDistribution=ALL, ScalingStatValue=33, **{"class": 4}, subclass=1, InventoryType=8),
    "gloves":  dict(like=42985, ScalingStatDistribution=ALL, ScalingStatValue=33, **{"class": 4}, subclass=1, InventoryType=10),
    "cloak":   dict(like=42985, ScalingStatDistribution=ALL, ScalingStatValue=786432, **{"class": 4}, subclass=1, InventoryType=16),
    "ring":    dict(like=42992, ScalingStatDistribution=ALL, ScalingStatValue=262144, **{"class": 4}, subclass=0, InventoryType=11),
    "trinket": dict(like=42992, ScalingStatDistribution=ALL, ScalingStatValue=2, **{"class": 4}, subclass=0, InventoryType=12),
    "held":    dict(like=42992, ScalingStatDistribution=11, ScalingStatValue=262144, **{"class": 4}, subclass=0, InventoryType=23),
    "mace2":   dict(like=42943, ScalingStatDistribution=1, ScalingStatValue=1032, **{"class": 2}, subclass=5, InventoryType=17, delay=3600, sheath=1),
    "sword":   dict(like=42945, ScalingStatDistribution=351, ScalingStatValue=516, **{"class": 2}, subclass=7, InventoryType=21, delay=2600, sheath=3),
    "bow":     dict(like=42946, ScalingStatDistribution=4, ScalingStatValue=8208, **{"class": 2}, subclass=2, InventoryType=15, delay=2800),
}

# id: kind, name, the yellow line, display id, material; and whatever is different
GEAR = {
    43483: ("head", "Its Spare Face", "It only sees what is warm. Sit down in the mud, and there is nobody there.", 41731, -1, {}),
    24535: ("ring", "The Ring They Kiss", "People kneel. Nobody has ever found out how to make them stop.", 26537, 5, {}),
    26602: ("mace2", "The Other Oar", "Whoever is hit with it only goes in circles. It is a great help in the water.", 33299, 2, dict(ScalingStatDistribution=351, delay=3400, sheath=0)),
    25798: ("trinket", "The Other Oar, Folded", "Nobody knows how it was done. People still go in circles, and it still helps in the water.", 35442, 4, {}),
    25801: ("trinket", "Half of a Metal Hand", "It has come apart before, and it got up again. It would like to show you how.", 35445, 4, {}),
    29455: ("mace2", "The Miller's Cheese, on a Stick", "It has laid better people than you flat on their backs. You could have a bite, now and then.", 67223, 1, dict(delay=3800)),
    18438: ("trinket", "The Small End of the Miller's Cheese", "It weighs next to nothing. That is not what the miller found.", 23521, 1, {}),
    33799: ("head", "Very Dark Glasses", "You cannot see what goes on behind you. That is what they are for.", 45840, -1, {}),
    24566: ("gloves", "The Undefeated Glove", "The less there is left of you, the harder it hits. It has been down to one finger.", 29800, 7, {}),
    38693: ("sword", "The Sword That Wants To", "It says that it is sorry. It says so every time.", 29677, 1, {}),
    13472: ("cloak", "Somebody Else's Cloak", "Nobody knows whose. It depends on what hit you last.", 24174, 7, {}),
    38738: ("belt", "Belt of Not Moving", "Stand quite still, and wait. Something will land on you, and you will feel a great deal better.", 51312, 7, {}),
    35485: ("trinket", "Its Little Friend", "It says hello by itself. It says it to squirrels as well.", 40556, 8, dict(ScalingStatDistribution=251)),
    21759: ("trinket", "The Hen Came First", "Do not ask where she was before. You will see where she comes out.", 34374, -1, {}),
    33162: ("held", "Tankard That Helps Itself", "It only wants somebody to hold it. You will sway. That can be an advantage.", 46260, 2, dict(ScalingStatDistribution=223)),
    32191: ("held", "Last Words, Collected", "Everybody has some. Most of them are about bread.", 42092, 7, dict(sheath=7)),
    3896: ("boots", "Boots That Have Already Left", "They have never lost a fight. They have never stayed to the end of one.", 3749, 7, {}),
    21036: ("bow", "The Fiddler's Bow", "Somebody misread the order. Whoever it hits seems to know the tune.", 28827, 2, {}),
}


def credit(quest, objective):
    return CREDITS + (quest - QUESTS) * 4 + objective


def check():
    wrong = []
    for quest, q in THINGS_TO_DO.items():
        if not (QUESTS <= quest < QUESTS + 100) or not 1 <= len(q["count"]) <= 4:
            wrong.append(f"{quest}: its id, or what it counts")
        for text in (q["title"], q["do"], q["story"], *(t for t, _ in q["count"])):
            if not text.isascii() or len(text) > 500:
                wrong.append(f"{quest}: {text}")
        if len(q["title"]) > 40 or any(len(t) > 60 for t, _ in q["count"]):
            wrong.append(f"{quest}: too long for the quest log")
    for entry, (kind, name, text, display, material, more) in GEAR.items():
        if kind not in KINDS or not (name + text).isascii() or len(name) > 50 or len(text) > 130 or not display:
            wrong.append(f"{entry}: {name}")
    if len({g[1] for g in GEAR.values()}) != len(GEAR):
        wrong.append("two of the same name")
    if wrong:
        sys.exit("\n".join(wrong))


def quote(value):
    return "'" + value.replace("\\", "\\\\").replace("'", "''") + "'" if isinstance(value, str) else str(value)


def insert(table, row):
    return f"INSERT INTO {table} ({', '.join('`' + c + '`' for c in row)}) VALUES ({', '.join(quote(v) for v in row.values())});"


def main():
    check()
    if "--check" in sys.argv:
        return print(f"{len(THINGS_TO_DO)} quests, {len(STANDING_ABOUT)} objects, {len(GEAR)} things to wear")
    last = QUESTS + 99
    gear = ", ".join(str(entry) for entry in GEAR)
    out = ["-- Made by tools/tales/adventures.py", "START TRANSACTION;",
           f"DELETE FROM quest_template WHERE ID BETWEEN {QUESTS} AND {last};", f"DELETE FROM quest_template_addon WHERE ID BETWEEN {QUESTS} AND {last};",
           f"DELETE FROM creature_template WHERE entry BETWEEN {CREDITS} AND {CREDITS + 99};", f"DELETE FROM gameobject_template WHERE entry BETWEEN {PROPS} AND {PROPS + 99};",
           f"DELETE FROM item_template WHERE entry IN ({gear});",
           "CREATE TEMPORARY TABLE tales_credit AS SELECT * FROM creature_template WHERE entry = 22515;"]
    for quest, q in THINGS_TO_DO.items():
        row = dict(ID=quest, QuestType=2, QuestLevel=-1, MinLevel=1, QuestSortID=LEGENDARY, RewardXPDifficulty=q["xp"], Flags=0, TimeAllowed=q.get("seconds", 0),
                   LogTitle=q["title"], LogDescription=q["do"], QuestDescription=q["story"], AreaDescription="", QuestCompletionLog="", VerifiedBuild=12340)
        for at, (text, many) in enumerate(q["count"]):
            row |= {f"RequiredNpcOrGo{at + 1}": credit(quest, at), f"RequiredNpcOrGoCount{at + 1}": many, f"ObjectiveText{at + 1}": text}
            out.append(f"UPDATE tales_credit SET entry = {credit(quest, at)}, name = {quote(text)}; INSERT INTO creature_template SELECT * FROM tales_credit;")
        out.append(insert("quest_template", row))
        out.append(insert("quest_template_addon", dict(ID=quest, SpecialFlags=1)))
    out.append("DROP TEMPORARY TABLE tales_credit;")
    for entry, (name, kind, display, size) in STANDING_ABOUT.items():
        row = dict(entry=entry, type=kind, displayId=display, name=name, size=size, ScriptName="go_tale_prop" if kind == 10 else "")
        if kind == 7:
            row |= dict(Data0=1, Data1=1)
        out.append(insert("gameobject_template", row))
    for entry, (kind, name, text, display, material, more) in GEAR.items():
        row = dict(entry=entry) | {k: v for k, v in KINDS[kind].items() if k != "like"} | dict(
            name=name, displayid=display, Quality=3, Flags=0, FlagsExtra=0, bonding=1, maxcount=1, Material=material, description=text, spellid_1=0, spelltrigger_1=0,
            StatsCount=0, stat_type1=0, stat_value1=0, BuyPrice=0, SellPrice=0, MaxDurability=0) | more
        like = KINDS[kind]["like"]
        out.append(f"CREATE TEMPORARY TABLE odd_item AS SELECT * FROM item_template WHERE entry = {like}; "
                   f"UPDATE odd_item SET {', '.join(f'`{c}` = {quote(v)}' for c, v in row.items())}; INSERT INTO item_template SELECT * FROM odd_item; DROP TEMPORARY TABLE odd_item;")
    out += ["COMMIT;",
            f"SELECT (SELECT COUNT(*) FROM quest_template WHERE ID BETWEEN {QUESTS} AND {last}) AS quests, {len(THINGS_TO_DO)} AS wanted, "
            f"(SELECT COUNT(*) FROM gameobject_template WHERE entry BETWEEN {PROPS} AND {PROPS + 99}) AS objects, {len(STANDING_ABOUT)} AS wanted2, "
            f"(SELECT COUNT(*) FROM creature_template WHERE entry BETWEEN {CREDITS} AND {CREDITS + 99}) AS credits, {sum(len(q['count']) for q in THINGS_TO_DO.values())} AS wanted3, "
            f"(SELECT COUNT(*) FROM item_template WHERE entry IN ({gear})) AS gear, {len(GEAR)} AS wanted4;"]
    print("\n".join(out))


main()
