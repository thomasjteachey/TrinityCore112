"""Replay the shared Forever PvP builds against an Eternity server data/dbc directory."""

import argparse
from collections import Counter
from pathlib import Path
import re
import struct


SERVER = Path(__file__).resolve().parents[2] / "src/server"
SOURCE = SERVER / "scripts/Playerbot/Pvp/PlayerbotForever.cpp"
BUILDS = SERVER / "game/Eternity/EternityPvpBuilds.h"
CLASSES = {
    "WARRIOR": 1, "PALADIN": 2, "HUNTER": 3, "ROGUE": 4, "PRIEST": 5,
    "SHAMAN": 7, "MAGE": 8, "WARLOCK": 9, "DRUID": 11,
}


def records(path, fields):
    with path.open("rb") as stream:
        magic, count, width, size, _ = struct.unpack("<4s4I", stream.read(20))
        if (magic, width, size) != (b"WDBC", fields, fields * 4):
            raise ValueError(f"Unexpected layout in {path}")
        for _ in range(count):
            yield struct.unpack(f"<{fields}I", stream.read(size))


def rotation_spells(source):
    """Static coverage only. Reachability and priority still need combat tests."""
    selectors = SOURCE.with_name("PlayerbotForeverSelectors.inl").read_text(encoding="utf-8")
    result = {}
    for cls in CLASSES:
        body = selectors.split(f"SpellDecision Select{cls.title()}SpellForever(", 1)[1].split(
            "    SpellDecision Select", 1)[0]
        calls = re.findall(r"(?:pick\.(?:Enemy|Pet|Self|Ally)|curse)\((.*?)\);", body, re.S)
        # The spell ID follows the reason string. Checking the argument avoids
        # counting a talent mentioned only in a cooldown or aura condition.
        ids = {int(spell) for call in calls for spell in re.findall(r'",\s*(\d+)\b', call)}
        for variable, spell in (("seal", 20375), ("shield", 408510)):
            if any(call.endswith(", " + variable) for call in calls) and re.search(
                    rf"\b{variable} = [^;]*\b{spell}\b", body):
                ids.add(spell)
        # Demonic Sacrifice is part of pet upkeep outside the selector.
        if cls == "WARLOCK" and "SPELL_DEMONIC_SACRIFICE = 18788" in source and (
                "CastSpell(bot, SPELL_DEMONIC_SACRIFICE," in source):
            ids.add(18788)
        result[cls] = ids
    return result


def check_builds(dbc):
    # Field numbers follow DBCStructure.h, including columns skipped on load.
    tabs = {row[0]: row for row in records(dbc / "TalentTab.dbc", 24)}
    rows = list(records(dbc / "Talent.dbc", 23))
    talents = {row[4]: row for row in rows}
    # GetTalentSpellPos indexes every rank by spell ID in talent ID order.
    positions = {spell: (row[0], rank) for row in sorted(rows)
                 for rank, spell in enumerate(row[4:9]) if spell}
    spells = {row[0]: row[4] for row in records(dbc / "Spell.dbc", 234)}
    source = SOURCE.read_text(encoding="utf-8")
    rotations = rotation_spells(source)
    active = set()
    presets = BUILDS.read_text(encoding="utf-8")
    builds = re.findall(r"\{\s*CLASS_(\w+),\s*(\d),\s*\{(.*?)\}\s*\}", presets, re.S)
    signatures = {
        cls: list(map(int, ids.split(",")))
        for cls, ids in re.findall(r"case CLASS_(\w+):\s*return [^;]+?\{\s*\{([\d, ]+)\}", source)
    }
    expected = {(cls, tree) for cls in CLASSES for tree in range(3)}
    for cls, index, body in builds:
        tree = int(index)
        expected.remove((cls, tree))
        ranks, points = Counter(), Counter()
        for spell, target in re.findall(r"\{\s*(\d+),\s*(\d+)\s*\}", body):
            spell, target = int(spell), int(target)
            talent = talents[spell]
            tid, tab, tier = talent[:3]
            branch = tabs[tab][22]
            where = f"{cls} tree {tree}, spell {spell}, point {sum(points.values()) + 1}"
            if tabs[tab][21] or not tabs[tab][20] & (1 << (CLASSES[cls] - 1)) or branch > 2:
                raise ValueError(f"{where} belongs to another class or tree")
            if not spells[spell] & 0x40:  # SPELL_ATTR0_PASSIVE
                if spell not in rotations[cls]:
                    raise ValueError(f"{where} has no cast in its class rotation or upkeep")
                active.add((cls, tree, spell))
            if not ranks[tid] < target <= 5:
                raise ValueError(f"{where} has invalid target rank {target}")
            for rank in range(ranks[tid], target):
                if talent[4 + rank] not in spells or not talent[4 + rank]:
                    raise ValueError(f"{where} has no spell at rank {rank + 1}")
                if positions[talent[4 + rank]] != (tid, rank):
                    raise ValueError(f"{where} maps to another talent at rank {rank + 1}")
                if points[branch] < 5 * tier or (talent[13] and ranks[talent[13]] <= talent[16]):
                    raise ValueError(f"{where} fails tier or prerequisite requirements")
                point = sum(points.values()) + 1
                if (point <= 31) != (branch == tree):
                    raise ValueError(f"{where} breaks the 31-point primary tree rule")
                if point == 31 and spell != signatures[cls][tree]:
                    raise ValueError(f"{where} misses the level 40 signature talent")
                ranks[tid] += 1
                points[branch] += 1
        if sum(points.values()) != 51:
            raise ValueError(f"{cls} tree {tree} spends {sum(points.values())} points")
        if cls == "WARLOCK" and tree != 2 and ranks[talents[17810][0]] != 5:
            raise ValueError(f"Warlock tree {tree} lacks full Improved Corruption")
    if expected:
        raise ValueError(f"Missing builds {sorted(expected)}")
    print(f"Passed {len(builds)} builds, {51 * len(builds)} talent points, "
          f"{len(active)} active talent references in rotations or upkeep")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dbc", type=Path)
    check_builds(parser.parse_args().dbc)
