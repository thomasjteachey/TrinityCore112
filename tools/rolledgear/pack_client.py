"""Puts the rows of make_ember.py into the client's packs.

    python pack_client.py out/ <folder>/patch-W.MPQ <folder>/patch-enUS-A.MPQ [more packs]

Give it the packs exactly as they are published at that moment (another session may have published since). It writes changed copies to
out/ and never touches the ones given. Every pack that has an Item.dbc or a Spell.dbc gets the rows there.

patch-W has to be among them: the client reads its Spell.dbc before patch-enUS-A's. On 12-31 the rows were only in patch-enUS-A, and for an
hour embers and orbs had no "Use" for players. Test the result with rts-qa.ps1 -Packs out/, never with -Pack: that archive stands above all
others and hides just this mistake. The scenario is clientedits/mados/qa/scenarios/wildforge_packs.lua.
"""
import shutil
import struct
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "violet_hold")]
import make_ember                                              # noqa: E402
from storm_mpq import MPQArchive                               # noqa: E402  (VHR_STORMLIB = path of StormLib.dll, if it is not found)

TABLES = {"Item.dbc": {thing.item for thing in make_ember.THINGS}, "Spell.dbc": {thing.spell for thing in make_ember.THINGS}}


def rows(data):
    _, count, _, width, strings = struct.unpack_from("<4s4I", data)
    assert len(data) == 20 + count * width + strings
    return {struct.unpack_from("<I", data, 20 + i * width)[0]: data[20 + i * width:20 + (i + 1) * width] for i in range(count)}


def main():
    out, packs = Path(sys.argv[1]).resolve(), [Path(p).resolve() for p in sys.argv[2:]]
    if "patch-w.mpq" not in [p.name.lower() for p in packs]:
        sys.exit("patch-W.MPQ is missing: the client reads its Spell.dbc first, the rows would do nothing")
    out.mkdir(parents=True, exist_ok=True)
    for pack in packs:
        assert pack.parent != out, "out/ has to be another folder"
        copy = out / pack.name
        shutil.copyfile(pack, copy)
        with tempfile.TemporaryDirectory() as work:
            old, new = Path(work, "old"), Path(work, "new")
            old.mkdir(), new.mkdir()
            archive = MPQArchive(copy, writable=True)
            have = {name.lower(): name for name in archive.names()}
            for table in TABLES:
                inside = have.get(f"dbfilesclient\\{table}".lower())
                if inside:
                    (old / table).write_bytes(archive.read(inside))
                    make_ember.add_rows(old / table, new)
                    archive.add(new / table, inside)
            archive.flush()
            archive.close()
            before, after = MPQArchive(pack), MPQArchive(copy)
            changed = set()
            for name in sorted(n for n in before.names() if not n.startswith("(")):
                a, b = before.read(name), after.read(name)
                if a == b:
                    continue
                table = name.split("\\")[-1]
                changed.add(table)
                a, b = rows(a), rows(b)
                assert set(b) - set(a) <= TABLES[table] and TABLES[table] <= set(b), f"{pack.name}: {name}"
                assert all(b[key] == value for key, value in a.items() if key not in TABLES[table]), f"{pack.name}: {name} lost something"
            assert {n for n in before.names() if not n.startswith("(")} == {n for n in after.names() if not n.startswith("(")}
            before.close(), after.close()
            print(f"{pack.name}: changed {', '.join(sorted(changed)) or 'nothing (it has the rows already)'}")


main()
