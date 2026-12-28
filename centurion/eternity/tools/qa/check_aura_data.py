"""Compare the Eternity aura import to Forever and to extracted Mados tables.

Run with the local Eternity conversion tools on PYTHONPATH. Arguments are
the server DBC directory and the directory extracted from the realm MPQ.
The conversion tools supply the baseline, manifests and hotfixed Forever DB2s.
This checks data before SpellMgr corrections. See the gameplay checks for
predicates, removal causes and other behavior that isn't encoded in Spell.dbc.
"""
import argparse
import json
import re
from pathlib import Path

import build_data as B
import fdb


def manifest(path):
    return json.loads(path.read_text(encoding="utf-8"))


def aura_ids(spells):
    base = B.Dbc(Path(B.BASE) / "Spell.dbc").rows
    classes = manifest(Path(B.OUT) / "manifest.json")
    items = manifest(Path(B.OUT + "-fc/out/item-spells/item_spells.json"))
    imported = set(map(int, classes["spells"])) | set(map(int, items["spells"])) | set(items["stock"])
    for sid, row in spells.items():
        if not any(row[B.F_AURA:B.F_AURA + 3]):
            continue
        old = base.get(sid)
        if (sid in imported or sid >= 100000 or not old or
                row[32:41] != old[32:41] or row[71:119] != old[71:119]):
            yield sid


def check(server, client):
    spells = B.Dbc(server / "Spell.dbc").rows
    durations = B.Dbc(server / "SpellDuration.dbc").rows
    displayed = B.Dbc(client / "Spell.dbc").rows
    client_durations = B.Dbc(client / "SpellDuration.dbc").rows
    ids = set(aura_ids(spells))
    effects = B.by_spell(fdb.load("SpellEffect"), single=False)
    misc = B.by_spell(fdb.load("SpellMisc"))
    options = B.by_spell(fdb.load("SpellAuraOptions"))
    times = fdb.load("SpellDuration")
    areas = B.by_spell(fdb.load("SpellCastingRequirements"), difficulty=False)
    errors = []

    def expect(ok, message):
        if not ok:
            errors.append(message)

    for sid in sorted(ids):
        row = spells[sid]
        shown = displayed.get(sid)
        expect(shown and all(shown[k] == row[k] for k in (32, 40, 49, *range(95, 101))),
               f"{sid} client interruption, duration, stacks, aura types or periods differ")
        index = row[B.F_DURATION]
        if index and index not in durations:
            errors.append(f"{sid} missing duration {index}")
            continue
        if index:
            expect(durations[index] == client_durations.get(index), f"{sid} client timer differs")
        ms = B.s32(durations[index][1]) if index else 0
        for k in range(3):
            trigger = row[B.F_TRIGGER + k]
            expect(not trigger or trigger in spells, f"{sid} effect {k} missing trigger {trigger}")
            expect(not 0 < ms < row[B.F_PERIOD + k], f"{sid} expires before tick {k}")

        if sid not in effects:
            continue  # synthesized helpers and other realm-only spells
        opts = options.get(sid, {})
        expect(row[B.F_STACK] == opts.get("CumulativeAura", 0), f"{sid} stack limit differs")
        # Hanging Thread spends its marker at impact. Devilsaur Glare has
        # one explicit charged proc in place of Forever's scripted marker.
        charges = {17330: 0, 24352: 1}.get(sid, opts.get("ProcCharges", 0))
        expect(row[B.F_PROCCHARGES] == charges, f"{sid} proc charges differ")
        source_index = misc.get(sid, {}).get("DurationIndex", 0)
        original = times[source_index]["Duration"] if source_index else 0
        # Equip passives often use explicit infinity here. Scorned by the
        # Light has a one-tick helper for the Zephras encounter.
        if (original, ms) != (0, -1) and sid != 1240329:
            expect(ms == original, f"{sid} duration {ms}, expected {original}")
        for effect in effects[sid]:
            if effect["EffectAura"] in (3, 8, 23, 24, 53, 89):
                slots = [k for k in range(3) if row[B.F_AURA + k] == effect["EffectAura"]]
                expect(not slots or any(row[B.F_PERIOD + k] == effect["EffectAuraPeriod"] for k in slots),
                       f"{sid} tick interval differs")

    for sid, duration in ((17330, 10000), (1309283, 12000)):
        expect(sid in ids and durations[spells[sid][B.F_DURATION]][1] == duration, f"{sid} timer")
    expect(spells[17330][B.F_MISC] == 98 and spells[17330][B.F_AURA] == 37, "thread immunity slot")
    expect(spells[1309283][B.F_AURA + 1] == 31, "stopwatch speed slot")
    expect(any(e["EffectAura"] == 527 and e["EffectBasePointsF"] == 200 for e in effects[1309283]),
           "Forever backward speed changed")

    sql = (Path(__file__).resolve().parents[2] / "server/eternity_item_auras.sql").read_text()
    rows = re.findall(r"\((\d+), 1, 0, (\d), (-?\d+), 3, (\d+)\)", sql)
    expect(len(rows) == len(set((a, k) for a, k, _, _ in rows)) == 48, "conditional effect count")
    for record in rows:
        sid, k, amount, group = map(int, record)
        row = spells[sid]
        expect(areas[sid]["RequiredAreasID"] == group, f"{sid} wrong area")
        expect(row[B.F_AURA + k] and B.s32(row[B.F_BASEPOINTS + k]) + row[B.F_DIE + k] == amount,
               f"{sid} effect {k} wrong regional amount")
        expect(f"({sid}, 'spell_ety_item_aura_while')" in sql, f"{sid} missing watcher")

    print(f"{len(ids)} server/client auras, {len(ids & effects.keys())} with Forever effects, "
          f"{len(rows)} regional amounts, {len(errors)} errors")
    if errors:
        raise SystemExit("\n".join(errors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("client", type=Path)
    args = parser.parse_args()
    check(args.server, args.client)
