"""Stage Eternity's paired PvP sets. Rehearse SQL on temporary tables only."""
import argparse
from dataclasses import astuple, dataclass
from pathlib import Path
import struct
import subprocess
import xml.etree.ElementTree as ET

from one_time_pvp_gear import REALM, SETS, SET_SLOTS, require

MYSQL = ["mysql", f"--defaults-file={Path.home()}/itemforge/my.cnf",
         "--xml", "--raw", "eternityworld"]
HEADER = struct.Struct("<4s4I")
PAIRS = sorted({pair for group in SETS.values() for pair in (group[:2], group[2:])})


def query(sql):
    data = subprocess.check_output(MYSQL, input=sql.encode())
    return [[int(f.text) for f in row] for row in ET.fromstring(data).iter("row")]


class Table:
    def __init__(self, data, fields):
        self.row = struct.Struct(f"<{fields}I")
        magic, count, cols, size, strings = HEADER.unpack_from(data)
        end = HEADER.size + size * count
        require((magic, cols, size, end + strings) == (b"WDBC", fields, self.row.size, len(data)),
                "Unexpected DBC layout")
        self.rows = {r[0]: r for r in self.row.iter_unpack(data[HEADER.size:end])}
        require(len(self.rows) == count, "Duplicate DBC IDs")
        self.strings = data[end:]

    def encode(self):
        header = HEADER.pack(b"WDBC", len(self.rows), self.row.size // 4, self.row.size, len(self.strings))
        return header + b"".join(self.row.pack(*r) for r in self.rows.values()) + self.strings

    def title(self, sid):
        return self.strings[self.rows[sid][1]:].split(b"\0", 1)[0].decode()


def pair_sets(table):
    """Use one six-slot list per bonus. Mados matches variants by inventory type."""
    def bonuses(row):
        return sorted(zip(row[43:51], row[35:43]))

    members = {}
    for alliance, horde in PAIRS:
        a, h = table.rows[alliance], table.rows[horde]
        require(bonuses(a) == bonuses(h) and a[51:] == h[51:], f"Different bonuses for {alliance}/{horde}")
        for r in (a, h):
            pieces = [e for e in r[18:35] if e]
            require(len(set(pieces)) == len(pieces) == 6, f"Bad set {r[0]}")
            for entry in pieces:
                require(entry not in members, f"Repeated set item {entry}")
                members[entry] = (r[0], alliance)
        rank, family = table.title(alliance).rsplit(" ", 1)
        other, other_family = table.title(horde).rsplit(" ", 1)
        require(family == other_family, f"Different families for {alliance}/{horde}")
        if not rank.endswith(" / " + other):
            table.rows[alliance] = (alliance, len(table.strings), *a[2:])
            table.strings += f"{rank} / {other} {family}\0".encode()
    require(len(members) == 360, "Review the PvP catalog")
    return members


@dataclass(frozen=True)
class Piece:
    world: int
    twin: int
    original: int
    shared: int
    vendor: int
    quality: int
    armor: int
    kind: int
    mask: int
    display: int
    fresh: int


def catalog(members):
    # Derive the hub vendor from the existing piece in the same band, armor and slot.
    rows = query(f"""SELECT i.entry,i.itemset,i.Quality,i.subclass,i.InventoryType,
        i.AllowableClass,i.displayid,COALESCE(l.tournament_entry,0),COALESCE(v.entry,0)
        FROM item_template i LEFT JOIN item_tournament_link l ON l.world_entry=i.entry
        LEFT JOIN npc_vendor v ON v.item=i.entry AND v.entry BETWEEN 921000 AND 921999
        WHERE i.entry IN ({','.join(map(str, members))}) ORDER BY i.entry""")
    require(len(rows) == len(members) == len({r[0] for r in rows}), "Missing or duplicate vendor data")
    vendors = {}
    for _, _, quality, armor, kind, _, _, _, vendor in rows:
        if vendor:
            key = quality, armor, kind
            require(vendors.setdefault(key, vendor) == vendor, f"Conflicting vendors for {key}")
    result = []
    for index, (world, sid, quality, armor, kind, mask, display, twin, _) in enumerate(rows):
        original, shared = members[world]
        require(sid in (original, shared), f"Unexpected set on {world}")
        vendor = vendors[quality, armor, kind]
        # Reserve a stable slot for each world entry outside the existing hub range.
        result.append(Piece(world, twin or 998000 + index, original, shared, vendor,
                            quality, armor, kind, mask, display, int(not twin)))
    require(len({p.twin for p in result}) == len(result), "Duplicate tournament IDs")
    for key, group in SETS.items():
        cls = key if isinstance(key, int) else key[0]
        for band, sid in enumerate(group):
            pieces = [p for p in result if p.original == sid]
            require({SET_SLOTS[p.kind] for p in pieces} == set(SET_SLOTS.values()) and
                    all(p.quality == 3 + band // 2 and p.mask == 1 << (cls - 1) for p in pieces),
                    f"Wrong slots, class or quality in set {sid}")
    return result


def add_items(table, pieces):
    for p in pieces:
        src = table.rows[p.world]
        require((src[1], src[2], src[5], src[6]) == (4, p.armor, p.display, p.kind),
                f"Wrong item data for {p.world}")
        copy = (p.twin, *src[1:])
        if p.fresh:
            require(p.twin not in table.rows, f"Occupied DBC entry {p.twin}")
            table.rows[p.twin] = copy
        else:
            require(table.rows[p.twin] == copy, f"Review tournament appearance {p.twin}")


def migration(pieces, rehearsal):
    # Shadow only the relevant rows, including competing listings on these NPCs.
    ids = ",".join(str(i) for p in pieces for i in (p.world, p.twin))
    filters = {
        "item_template": f"entry IN ({ids})",
        "item_tournament_link": f"world_entry IN ({ids}) OR tournament_entry IN ({ids})",
        "npc_vendor": "entry BETWEEN 920000 AND 921999",
        "version": "1",
    }
    setup = ""
    if rehearsal:
        for table, condition in filters.items():
            setup += f"""CREATE TEMPORARY TABLE test_{table} LIKE {table};
INSERT INTO test_{table} SELECT * FROM {table} WHERE {condition};
"""
    items, links, stock, version = [("test_" if rehearsal else "") + t for t in filters]
    values = ",\n".join(str(astuple(p)) for p in pieces)
    return setup + f"""-- Eternity only. Run once with mysql in batch mode without --force.
CREATE TEMPORARY TABLE pieces (w INT PRIMARY KEY, t INT UNIQUE, original INT, shared INT,
    vendor INT, quality INT, armor INT, kind INT, mask INT, display INT, fresh INT);
INSERT INTO pieces VALUES {values};
CREATE TEMPORARY TABLE copies LIKE {items};
CREATE TEMPORARY TABLE checks (ok INT NOT NULL CHECK (ok=1));
START TRANSACTION;
INSERT INTO checks SELECT DATABASE()='eternityworld';
INSERT INTO checks SELECT COUNT(*)=360 FROM pieces p JOIN {items} i ON i.entry=p.w
    WHERE i.itemset IN (p.original,p.shared) AND i.class=4 AND i.Quality=p.quality
    AND i.subclass=p.armor AND i.InventoryType=p.kind AND i.AllowableClass=p.mask
    AND i.displayid=p.display AND i.RequiredLevel=IF(p.quality=3,55,60)
    AND i.AllowableRace=-1 AND (i.FlagsExtra & 3)=0 AND i.BuyPrice=0
    AND i.RequiredSkill=0 AND i.requiredspell=0 AND i.RequiredReputationFaction=0
    AND i.requiredhonorrank=0 AND i.RequiredCityRank=0;
INSERT INTO checks SELECT COUNT(*)=0 FROM pieces p JOIN eternitycharacters.item_instance j
    ON j.itemEntry=p.t WHERE p.fresh=1;
INSERT INTO copies SELECT i.* FROM {items} i JOIN pieces p ON p.w=i.entry WHERE p.fresh=1;
UPDATE copies i JOIN pieces p ON p.w=i.entry SET i.entry=p.t,i.RequiredLevel=0,
    i.SellPrice=1,i.DisenchantID=0,i.RequiredDisenchantSkill=-1;
INSERT INTO {items} SELECT * FROM copies;
INSERT INTO {links} (tournament_entry,world_entry,crunched,source,comment)
    SELECT t,w,0,'forever','Eternity paired PvP sets' FROM pieces WHERE fresh=1;
INSERT INTO checks SELECT COUNT(*)=360 FROM pieces p JOIN {links} l
    ON l.world_entry=p.w AND l.tournament_entry=p.t AND l.crunched=0;
CREATE TEMPORARY TABLE offers (npc INT, item INT PRIMARY KEY, cost INT, world_id INT);
INSERT INTO offers SELECT vendor,w,IF(quality=3,3005,3008),w FROM pieces;
INSERT INTO offers SELECT vendor-1000,t,IF(quality=3,0,3),w FROM pieces;
-- Keep both looks, all existing item GUIDs, stats and class restrictions.
UPDATE {items} i JOIN offers o ON i.entry=o.item JOIN pieces p ON p.w=o.world_id
    SET i.itemset=p.shared,i.FlagsExtra=i.FlagsExtra & ~4
    WHERE i.itemset IN (p.original,p.shared);
INSERT INTO checks SELECT COUNT(*)=720 FROM offers o JOIN pieces p ON p.w=o.world_id
    JOIN {items} i ON i.entry=o.item
    WHERE i.itemset=p.shared AND i.InventoryType=p.kind AND i.AllowableClass=p.mask
    AND i.displayid=p.display AND i.Quality=p.quality AND i.subclass=p.armor
    AND i.AllowableRace=-1 AND (i.FlagsExtra & 7)=0 AND i.BuyPrice=0
    AND (i.entry=p.w OR i.RequiredLevel=0);
INSERT INTO checks SELECT COUNT(DISTINCT c.entry)=96 FROM offers o
    JOIN creature_template c ON c.entry=o.npc JOIN creature s ON s.id=c.entry
    WHERE c.npcflag & 128;
CREATE TEMPORARY TABLE missing LIKE offers;
INSERT INTO missing
    SELECT o.* FROM offers o LEFT JOIN {stock} v
    ON v.entry=o.npc AND v.item=o.item WHERE v.item IS NULL;
INSERT INTO {stock} (entry,item,ExtendedCost) SELECT npc,item,cost FROM missing;
INSERT INTO checks SELECT COUNT(*)=720 AND SUM(v.ExtendedCost=o.cost AND v.maxcount=0)=720
    FROM offers o JOIN {stock} v ON v.entry=o.npc AND v.item=o.item;
INSERT INTO checks SELECT MAX(n)<=150 FROM (SELECT v.entry,COUNT(*) n FROM {stock} v
    JOIN (SELECT DISTINCT npc FROM offers) o ON o.npc=v.entry GROUP BY v.entry) counts;
UPDATE {version} SET cache_id=cache_id+1;
INSERT INTO checks SELECT ROW_COUNT()=1;
SELECT COUNT(*) AS checks_passed FROM checks;
COMMIT;
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", type=Path, help="Extracted DBFilesClient from published eternity.MPQ")
    parser.add_argument("output", type=Path, help="New staging directory")
    args = parser.parse_args()
    server = REALM / "data/dbc"
    staged = {}
    for folder, source in (("server", server), ("client/DBFilesClient", args.client)):
        items = Table((source / "Item.dbc").read_bytes(), 8)
        local_sets = Table((source / "ItemSet.dbc").read_bytes(), 53)
        if folder == "server":
            sets = local_sets
            members = pair_sets(sets)
            pieces = catalog(members)
        else:
            require(pair_sets(local_sets) == members, "Server/client set membership differs")
            for sid in {p.shared for p in pieces}:
                require(local_sets.rows[sid][18:] == sets.rows[sid][18:] and
                        local_sets.title(sid) == sets.title(sid), f"Client set {sid} differs")
        add_items(items, pieces)
        staged[folder] = items.encode(), local_sets.encode()
    checks, = query(migration(pieces, True))
    print("Temporary SQL checks passed:", checks[0])
    args.output.mkdir()
    for folder, (items, sets_data) in staged.items():
        path = args.output / folder
        path.mkdir(parents=True)
        (path / "Item.dbc").write_bytes(items)
        (path / "ItemSet.dbc").write_bytes(sets_data)
    (args.output / "eternity.sql").write_text(migration(pieces, False))
    print(len(PAIRS), "pairs,", len(pieces), "world items,", sum(p.fresh for p in pieces), "new twins")


if __name__ == "__main__":
    main()
