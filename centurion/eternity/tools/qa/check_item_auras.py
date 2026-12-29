"""Read-only check of Eternity item script bindings, area bonuses and proc rules.

Export each table with mysql --xml --raw -e "SELECT * FROM table" to table.xml.
For creature_template only entry 221104 is needed. See eternity_item_auras_checks.md.
"""
import argparse
from collections import Counter
from pathlib import Path
import re
import xml.etree.ElementTree as ET


def check(directory):
    def rows(table):
        for row in ET.parse(directory / (table + ".xml")).getroot():
            yield {field.get("name"): field.text for field in row}

    sql = (Path(__file__).resolve().parents[2] / "server/eternity_item_auras.sql").read_text(encoding="utf-8")
    errors = []

    def expect(ok, message):
        if not ok:
            errors.append(message)

    expected = set(re.findall(r"\((\d+), '(spell_ety_item_\w+)'\)", sql))
    actual = {(r["spell_id"], r["ScriptName"]) for r in rows("spell_script_names")}
    expect(len(expected) == 54, "expected 54 item bindings including the seed's death handler")
    for spell, script in sorted(expected - actual):
        errors.append(f"missing {spell} {script}")

    regional = set(re.findall(r"\((\d+), 1, 0, (\d), (-?\d+), 3, (\d+)\)", sql))
    spells = {sid for sid, _, _, _ in regional}
    bases = {"1287561", "1308351", "1308516", "1308769", "1318326", "1318328", "1320330"}
    expect(len(regional) == 48 and len(spells) == 40, "unexpected regional rules")
    for sid in bases:
        expect((sid, "spell_ety_item_aura_while") not in actual, f"{sid} still multiplies the base bonus")
    rules = Counter((r["aura_spell"], r["effect"], r["amount"], r["arg"], r["buff"])
                    for r in rows("eternity_aura_while") if r["aura_spell"] in bases | spells
                    and r["mode"] == "1" and r["condition"] == "3")
    wanted = Counter((*row, "0") for row in regional)
    for row in (wanted - rules) + (rules - wanted):
        errors.append(f"area rule {row} expected {wanted[row]}, found {rules[row]}")
    areas = {(r["area_group"], r["area"]) for r in rows("eternity_area_group")}
    for group in {row[3] for row in regional}:
        expect(any(g == group for g, _ in areas), f"empty area group {group}")
    for group, area in re.findall(r"\((\d+), (\d+)\)", sql.split("INSERT INTO eternity_display_kind")[0]):
        expect((group, area) in areas, f"missing area {area} from {group}")

    kinds = {r["display"]: int(r["kinds"]) for r in rows("eternity_display_kind")}
    for display, mask in re.findall(r"\((\d+), (2097152|4194304)\)", sql):
        expect(kinds.get(display, 0) & int(mask), f"missing creature kind {mask} on display {display}")
    expect(any(r["spell"] == "443278" and r["type_mask"] == "67" for r in rows("eternity_spell_versus")),
           "Seed of Renewal target filter")
    expect(any(r["entry"] == "221104" and r["modelid1"] == "24890" and r["unit_flags"] == "33555200"
               for r in rows("creature_template")), "Healing Blossom template")

    procs = {int(r["SpellId"]): r for r in rows("spell_proc")}

    def proc(sid, **fields):
        for key, value in fields.items():
            expect(procs.get(sid, {}).get(key) == str(value), f"{sid} expected {key}={value}")

    for sid in (1294064, 1297370, 1308911):
        proc(sid, SpellTypeMask=2, SpellPhaseMask=2)
    for sid in (1291908, 1298231):
        proc(sid, SchoolMask=1, ProcFlags=1048576, Charges=1)
    proc(1292594, HitMask=8, SpellPhaseMask=2)
    proc(449980, SpellFamilyName=10, SpellFamilyMask0=2097152, ProcFlags=87040, SpellPhaseMask=1)
    proc(449982, SpellFamilyName=10, SpellFamilyMask2=1024, ProcFlags=16384, SpellPhaseMask=1,
         AttributesMask=8, Charges=1)
    if errors:
        raise SystemExit("\n".join(errors))
    print("54 bindings, 48 regional effects, area and creature filters, Healing Blossom and 8 proc rows passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    check(parser.parse_args().directory)
