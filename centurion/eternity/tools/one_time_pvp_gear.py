"""One-time Eternity PvP outfit. Run on the realm host with python3.

The default rehearses the transaction on disposable MySQL tables. Only use
--apply during an approved offline window. Worldserver caches the next item
GUID. Keep it stopped until the transaction finishes. No login or level hook.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
import struct
import subprocess
import xml.etree.ElementTree as ET

REALM = Path.home() / "wow/servers/tc-eternity"
MYSQL = ["mysql", f"--defaults-file={Path.home()}/itemforge/my.cnf",
         "--xml", "--raw", "eternitycharacters"]
ELIGIBLE = "c.account > 0 AND c.deleteDate IS NULL AND c.level BETWEEN 55 AND 60"
# ItemSet.dbc: Alliance rare, Horde rare, Alliance epic, Horde epic.
# Class with a single set, or (class, talent tab) for hybrid classes.
SETS = {
    1: (282, 281, 384, 383),                 # Battlegear
    (2, 0): (401, 2082, 402, 2083),          # Aegis
    (2, 1): (2086, 2084, 2087, 2085),        # Vindication
    (2, 2): (2086, 2084, 2087, 2085),
    3: (362, 361, 395, 396),                 # Pursuit
    4: (348, 522, 394, 393),                 # Vestments
    (5, 0): (2075, 2072, 2074, 2073),        # Investiture
    (5, 1): (2075, 2072, 2074, 2073),
    (5, 2): (344, 549, 389, 390),            # Raiment
    (7, 0): (2096, 2094, 2097, 2095),        # Thunderfist
    (7, 1): (2088, 301, 2089, 386),          # Earthshaker
    (7, 2): (2092, 2090, 2093, 2091),        # Wartide
    8: (343, 546, 388, 387),                 # Regalia
    9: (346, 345, 392, 391),                 # Threads
    (11, 0): (2081, 2080, 2078, 2079),       # Wildhide
    (11, 1): (381, 382, 397, 398),           # Sanctuary
    (11, 2): (551, 539, 2077, 2076),         # Refuge
}
SET_SLOTS = {1: 0, 3: 2, 5: 4, 20: 4, 7: 6, 8: 7, 10: 9}
OFF_TYPES = {1: 2, 5: 6, 10: 11, 11: 11, 14: 16}
# Each gives 10 universal hit rating. Leave weapons and trinkets alone.
SPELL = {1: 201944, 10: 201924, 11: 200765, 5: 200362}
PHYSICAL = {1: 201870, 10: 200737, 11: 200852, 14: 201523, 5: 201416}
PLATE = {**PHYSICAL, 5: 200247}
WORLD_SPELL = {1: 22403, 10: 22339, 11: 18314, 5: 11662}
WORLD_PHYSICAL = {1: 22150, 10: 17713, 11: 18500, 14: 21187, 5: 20216}
WORLD_PLATE = {**WORLD_PHYSICAL, 5: 13142}
HIT = "+".join(f"IF(i.StatsCount>={k} AND i.stat_type{k}=31,i.stat_value{k},0)"
               for k in range(1, 11))


def require(ok, message):
    if not ok:
        raise ValueError(message)


def query(sql):
    xml = subprocess.check_output(MYSQL, input=sql.encode())
    return [[f.text or "" for f in row] for row in ET.fromstring(xml).iter("row")]


def dbc(name, fmt):
    data = (REALM / "data/dbc" / (name + ".dbc")).read_bytes()
    magic, n, _, width, strings = struct.unpack_from("<4s4I", data)
    row = struct.Struct("<" + fmt)
    end = 20 + n * width
    require(magic == b"WDBC" and width == row.size and end + strings == len(data), name)
    return row.iter_unpack(data[20:end])


def hard_bots():
    conf = (REALM / "etc/playerbots.conf").read_text()
    ranges, = re.findall(r'^Playerbot\.BgFill\.Tier\.Hard\.Characters\s*=\s*"([^"]+)"', conf, re.M)
    hard = set()
    for part in ranges.split(","):
        bounds = list(map(int, part.split("-")))
        hard.update(range(bounds[0], bounds[-1] + 1))
    require(len(hard) == 27, "Review changed hard roster")
    return hard


def active_specs():
    # Match Forever::TalentTree, including its lower-tab tie break.
    tabs = {t[0]: (t[20], t[22]) for t in dbc("TalentTab", "24I") if t[20]}
    ranks = {spell: (*tabs[t[1]], rank) for t in dbc("Talent", "23I") if t[1] in tabs
             for rank, spell in enumerate(t[4:9], 1) if spell}
    points = defaultdict(lambda: [0, 0, 0])
    for row in query(f"""SELECT c.guid,c.class,t.spell FROM characters c
        JOIN character_talent t ON t.guid=c.guid AND t.talentGroup=c.activeTalentGroup
        WHERE {ELIGIBLE}"""):
        guid, cls, spell = map(int, row)
        mask, tree, rank = ranks[spell]
        require(mask & (1 << (cls - 1)), f"Wrong talent {spell} on {guid}")
        points[guid][tree] += rank
    return {guid: p.index(max(p)) for guid, p in points.items()}


def catalog():
    sets = {r[0]: [v for v in r[18:35] if v] for r in dbc("ItemSet", "53I")}
    entries = {entry for ids in SETS.values() for sid in ids for entry in sets[sid]}
    for choices in (SPELL, PHYSICAL, PLATE, WORLD_SPELL, WORLD_PHYSICAL, WORLD_PLATE):
        entries.update(choices.values())
    tournament = {int(e) for e, in query("SELECT tournament_entry FROM eternityworld.item_tournament_link")}
    require(entries & tournament == set(SPELL.values()) | set(PHYSICAL.values()) | set(PLATE.values()),
            "Review tournament-only items before the login sweep")
    item_types = {r[0]: r[6] for r in dbc("Item", "8I")}
    items = {}
    for row in query(f"""SELECT i.entry,i.InventoryType,i.itemset,i.Quality,i.RequiredLevel,
        i.AllowableClass,i.AllowableRace,i.FlagsExtra,i.MaxDurability,{HIT}
        FROM eternityworld.item_template i WHERE i.entry IN ({','.join(map(str, entries))})
        AND i.class=4 AND i.RequiredSkill=0 AND i.RequiredSpell=0 AND i.RequiredReputationFaction=0
        AND i.HolidayId=0 AND i.bonding=1 AND i.maxcount=0 AND i.duration=0"""):
        entry, kind, sid, quality, level, classes, races, flags, durability, hit = map(int, row)
        require(item_types[entry] == kind and not flags & 3, f"Check item {entry}")
        items[entry] = (kind, sid, quality, level, classes, races, durability, hit)
    require(items.keys() == entries, f"Check items {entries - items.keys()}")
    return sets, items


def outfit(cls, tree, race, level, epic, worn, hits, sets, items, tournament):
    require(tree in range(3) and race in range(1, 9), "Unknown tree or race")
    horde = race in (2, 5, 6, 8)
    variants = SETS[cls if cls in SETS else (cls, tree)]
    sid = variants[2 * epic + horde]
    caster = cls in (5, 8, 9) or (cls, tree) in ((2, 0), (7, 0), (7, 2), (11, 0), (11, 2))
    # MagicSpellHitResult uses 96% at 60 vs 60, 97% below 60.
    # MeleeSpellMissChance uses 5% for specials and ranged (not dual-wield swings).
    cap = (40 if level == 60 else 30) if caster else 50
    if tournament:
        choices = SPELL if caster else PLATE if cls in (1, 2) else PHYSICAL
    else:
        choices = WORLD_SPELL if caster else WORLD_PLATE if cls in (1, 2) and level >= 58 else WORLD_PHYSICAL
    gear = {SET_SLOTS[items[e][0]]: e for e in sets[sid]}
    require(len(gear) == len(sets[sid]) == 6, f"Incomplete set {sid}")
    # Keep faction appearances after the hub migration pairs both bonus IDs.
    if horde and all(items[e][1] == variants[2 * epic] for e in gear.values()):
        sid = variants[2 * epic]
    rating = sum(hit for slot, hit in hits.items() if slot not in gear)
    rating += sum(items[e][-1] for e in gear.values())
    # Only replace as many non-set slots as necessary. Prefer the biggest gain.
    for slot in sorted(choices, key=lambda s: hits.get(s, 0)):
        if rating >= cap:
            break
        entry = choices[slot]
        if slot in (10, 11) and worn.get(21 - slot) == entry:
            entry = choices[21 - slot]
        if items[entry][3] > level:
            continue
        gain = items[entry][-1] - hits.get(slot, 0)
        if gain > 0:
            gear[slot] = entry
            rating += gain
    for slot, entry in gear.items():
        kind, group, quality, minimum, classes, races, _, _ = items[entry]
        require(minimum <= level and classes & (1 << (cls - 1)) and races & (1 << (race - 1)),
                f"Unusable item {entry} for class {cls}, race {race}, level {level}")
        if slot in OFF_TYPES:
            require(kind == OFF_TYPES[slot] and not group and quality == 3, f"Off-piece {entry}")
        else:
            require(group == sid and quality == 3 + epic, f"Set {sid} item {entry}")
    require(rating >= cap, f"Short of hit for class {cls}, tree {tree}")
    return sid, cap, gear


def plan():
    hard = hard_bots()
    specs = active_specs()
    sets, items = catalog()
    # Player::GetRatingMultiplier uses class scalar / level rating.
    ratings = [r[0] for r in dbc("gtCombatRatings", "f")]
    scalars = dict(dbc("gtOCTClassCombatRatingScalar", "If"))
    # A character logged out mid-match wears issued substitutes. Plan from
    # the permanent gear that RestoreBattlegroundLoadout would put back.
    stashed = defaultdict(dict)
    for row in query(f"""SELECT c.guid,l.position,l.id,j.owner_guid,j.itemEntry,
        i.class,i.subclass,i.ContainerSlots,IF(i.MaxDurability AND NOT j.durability,0,{HIT})
        FROM characters c JOIN character_tournament_loadout l ON l.guid=c.guid AND l.kind=0
        LEFT JOIN item_instance j ON j.guid=l.id
        LEFT JOIN eternityworld.item_template i ON i.entry=j.itemEntry
        WHERE {ELIGIBLE}"""):
        guid, pos, iid, owner, entry, kind, sub, size, hit = map(int, row)
        require(owner == guid and 0xff00 <= pos < 0xff13, f"Check stashed item {iid}")
        stashed[guid][0, pos & 255] = (iid, entry, kind, sub, size, hit)
    inventory = defaultdict(dict)
    for row in query(f"""SELECT c.guid,v.bag,v.slot,v.item,j.owner_guid,j.itemEntry,
        i.class,i.subclass,i.ContainerSlots,IF(i.MaxDurability AND NOT j.durability,0,{HIT})
        FROM characters c JOIN character_inventory v ON c.guid=v.guid
        LEFT JOIN item_instance j ON j.guid=v.item
        LEFT JOIN eternityworld.item_template i ON i.entry=j.itemEntry
        WHERE {ELIGIBLE} AND (v.bag<>0 OR v.slot<39)"""):
        guid, bag, slot, iid, owner, entry, kind, sub, size, hit = map(int, row)
        require(owner == guid, f"Wrong owner on {iid}")
        inventory[guid][bag, slot] = (iid, entry, kind, sub, size, hit)

    goals, swaps = [], []
    summary = Counter()
    for row in query(f"""SELECT c.guid,c.account,c.class,c.race,c.level,c.extra_flags & 4096,
        COALESCE(s.tree,-1),c.equipmentCache FROM characters c
        LEFT JOIN playerbot_forever_spec s ON s.guid=c.guid WHERE {ELIGIBLE} ORDER BY c.guid"""):
        guid, account, cls, race, level, tournament, saved = map(int, row[:-1])
        tree = specs.get(guid, saved)
        epic = guid in hard
        require(not epic or (account == 79 and level == 60), f"Hard roster changed at {guid}")
        for cr in (5, 6, 7):
            require(ratings[cr * 100 + level - 1] == 10 and scalars[(cls - 1) * 32 + cr + 1] == 1,
                    "Review changed hit conversion")
        inv = inventory[guid]
        if guid in stashed:
            inv.update(stashed[guid])
        worn = {s: v[1] for (b, s), v in inv.items() if not b and s < 19}
        hits = {s: inv[0, s][-1] for s in worn}
        sid, cap, gear = outfit(cls, tree, race, level, epic, worn, hits, sets, items, tournament)
        summary["epic" if epic else "blue", cap] += 1

        # Carry the original instances, including their enchants and durability,
        # in backpack slots, then ordinary bags. Never put armor into a quiver.
        spaces = [(0, s) for s in range(23, 39)]
        for s in range(19, 23):
            if (0, s) in inv:
                iid, _, kind, sub, size, _ = inv[0, s]
                if kind == 1 and sub == 0:
                    spaces.extend((iid, i) for i in range(size))
        free = iter(p for p in spaces if p not in inv)
        cache = list(map(int, row[-1].split()))
        require(len(cache) == 46, f"Unexpected equipment cache on {guid}")
        for _, slot in stashed.get(guid, {}):
            cache[2 * slot:2 * slot + 2] = [worn[slot], 0]
        for slot, entry in gear.items():
            if worn.get(slot) == entry:
                continue
            old = inv[0, slot][0] if slot in worn else 0
            dest = next(free, None) if old else (0, 0)
            require(dest is not None, f"No room for original gear on {guid}")
            swaps.append((guid, slot, old, *dest, entry, items[entry][-2]))
            cache[2 * slot:2 * slot + 2] = [entry, 0]
        goals.append((guid, account, level, sid, cap, " ".join(map(str, cache)) + " "))
    require(hard <= {g[0] for g in goals}, "Missing hard bots")
    print(f"{len(goals)} characters, {len(specs)} active talent builds, {len(swaps)} swaps")
    print("Counts by quality and required rating:", sorted(summary.items()))
    return goals, swaps, sum(map(len, stashed.values()))


def values(rows):
    return ",\n".join(map(str, rows))


def transaction(goals, swaps, stashed_count, apply):
    # Rehearse the same SQL with session-local copies. No live item IDs are
    # allocated during preview. On failure mysql in batch mode disconnects
    # before COMMIT and InnoDB rolls back all changes.
    prefix = "" if apply else "trial_"
    tables = ("characters", "character_inventory", "item_instance", "character_tournament_loadout")
    chars, inv, inst, loans = [prefix + t for t in tables]
    sql = ""
    if not apply:
        for name in tables:
            sql += f"""CREATE TEMPORARY TABLE trial_{name} LIKE {name};
                INSERT INTO trial_{name} SELECT * FROM {name};\n"""
    return sql + f"""
    CREATE TEMPORARY TABLE goal (owner INT PRIMARY KEY, acct INT, lvl INT, sid INT,
        cap INT, cache TEXT);
    INSERT INTO goal VALUES {values(goals)};
    CREATE TEMPORARY TABLE swap_gear (seq INT AUTO_INCREMENT PRIMARY KEY, owner INT, pos INT,
        old_id INT UNSIGNED, dest INT UNSIGNED, cell INT, entry INT, durability INT,
        UNIQUE(owner,pos));
    INSERT INTO swap_gear(owner,pos,old_id,dest,cell,entry,durability) VALUES {values(swaps)};
    CREATE TEMPORARY TABLE verify_gear (ok INT NOT NULL CHECK (ok=1));
    START TRANSACTION;
    INSERT INTO verify_gear SELECT COUNT(*)={len(goals)} FROM goal g
        JOIN {chars} c ON c.guid=g.owner AND c.account=g.acct AND c.level=g.lvl
        WHERE {ELIGIBLE} AND c.online=0;
    CREATE TEMPORARY TABLE stash_owner AS
        SELECT DISTINCT guid AS owner FROM {loans} WHERE kind=0;
    INSERT INTO verify_gear SELECT COUNT(*)=0 FROM {loans} l
        JOIN goal g ON g.owner=l.guid
        WHERE l.kind=1 AND l.id>(SELECT MAX(guid) FROM {inst});
    -- Restore personal equipment before swapping it. Only detach marked
    -- temporary substitutes. Keep their kind=1 records and instances for
    -- the core's ordinary loan cleanup. Never touch lower-level stashes.
    DELETE v FROM {inv} v JOIN {loans} l ON l.guid=v.guid AND l.id=v.item
        JOIN goal g ON g.owner=v.guid
        WHERE l.kind=1 AND v.bag=0 AND v.slot<19
        AND EXISTS (SELECT 1 FROM stash_owner o WHERE o.owner=v.guid);
    INSERT INTO {inv} (guid,bag,slot,item)
        SELECT l.guid,0,l.position & 255,l.id FROM {loans} l
        JOIN goal g ON g.owner=l.guid WHERE l.kind=0;
    INSERT INTO verify_gear SELECT ROW_COUNT()={stashed_count};
    DELETE l FROM {loans} l JOIN goal g ON g.owner=l.guid WHERE l.kind=0;
    INSERT INTO verify_gear SELECT ROW_COUNT()={stashed_count};
    SET @first= (SELECT MAX(guid) FROM {inst});
    UPDATE {inv} v JOIN swap_gear s ON v.item=s.old_id AND v.guid=s.owner
        AND v.bag=0 AND v.slot=s.pos SET v.bag=s.dest,v.slot=s.cell;
    INSERT INTO verify_gear SELECT ROW_COUNT()={sum(bool(s[2]) for s in swaps)};
    INSERT INTO {inst} (guid,itemEntry,owner_guid,charges,flags,enchantments,durability,text)
        SELECT @first+seq,entry,owner,'0 0 0 0 0 ',1,REPEAT('0 ',36),durability,''
        FROM swap_gear;
    INSERT INTO {inv} (guid,bag,slot,item)
        SELECT owner,0,pos,@first+seq FROM swap_gear;
    UPDATE {chars} c JOIN goal g ON g.owner=c.guid SET c.equipmentCache=g.cache;
    INSERT INTO verify_gear SELECT COUNT(*)={len(swaps)} FROM swap_gear s
        JOIN {inv} v ON v.guid=s.owner AND v.bag=0 AND v.slot=s.pos
        JOIN {inst} j ON j.guid=v.item AND j.owner_guid=s.owner AND j.itemEntry=s.entry
        AND j.durability=s.durability;
    INSERT INTO verify_gear SELECT COUNT(*)={sum(bool(s[2]) for s in swaps)} FROM swap_gear s
        JOIN {inv} v ON v.item=s.old_id AND v.guid=s.owner AND v.bag=s.dest AND v.slot=s.cell;
    INSERT INTO verify_gear SELECT COUNT(*)={len(goals)} FROM (
        SELECT g.owner FROM goal g
        JOIN {chars} c ON c.guid=g.owner AND c.equipmentCache=g.cache
        JOIN {inv} v ON v.guid=g.owner AND v.bag=0 AND v.slot<19
        JOIN {inst} j ON j.guid=v.item AND j.owner_guid=g.owner
        JOIN eternityworld.item_template i ON i.entry=j.itemEntry
        LEFT JOIN eternityworld.item_tournament_link t ON t.tournament_entry=i.entry
        GROUP BY g.owner,g.sid,g.cap
        HAVING SUM(v.slot IN (0,2,4,6,7,9) AND i.itemset=g.sid)=6
        AND SUM((c.extra_flags & 4096)=0 AND t.tournament_entry IS NOT NULL)=0
        AND SUM(IF(i.MaxDurability AND NOT j.durability,0,{HIT}))>=g.cap
    ) passed;
    SELECT @first+1 AS first_new_id,@first+{len(swaps)} AS last_new_id,
        COUNT(*) AS checks FROM verify_gear;
    COMMIT;
    """


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply", action="store_true", help="write the offline realm once")
    args = parser.parse_args()
    if args.apply:
        state = subprocess.check_output(["systemctl", "show", "-p", "ActiveState",
                                         "--value", "eternityworld.service"], text=True)
        require(state.strip() == "inactive", "Eternity must be stopped for live item GUID allocation")
    goals, swaps, stashed_count = plan()
    require(len(goals) == 735, "Review changed roster before this one-time swap")
    if not swaps:
        print("All sets and hit targets already satisfied.")
        return
    sql = transaction(goals, swaps, stashed_count, args.apply)
    if args.apply:
        # Also keep the original-to-bag slot mapping for this one-time change.
        with (Path.home() / "eternity-pvp-gear-once.sql").open("x") as audit:
            audit.write(sql)
    result, = query(sql)
    print("Applied" if args.apply else "Temporary rehearsal only", result)


if __name__ == "__main__":
    main()
