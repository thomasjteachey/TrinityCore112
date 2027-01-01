"""A custom map's sky and light in the client's own file. Mados reads forever_data/ar_world_light.txt, never Light*.dbc: a map that has its
Light row only in the packs gets the emergency light, a blank grey-white sky.

  python map_light.py gaps <client>                       maps of ours with a Light row in the packs and none in the file
  python map_light.py add <client> <out.txt> <map> ...    the client's file with these maps' lines added (rows, settings, skies)

<client> is an installed client (Data + forever_data). Needs mpyq. The result ships in runtime.zip as forever_data/ar_world_light.txt:
publish_light.sh. 2027-01-01: 1616 Eye of Eternity, 1403 The Twisting Nether, 1691 Balin's Tomb, 1700 Pet Garden.
A test client of your own: make its folder with a copy of forever_data in it first, clientedits/mados/qa/make_qa_profile.ps1 keeps that.
"""
import os, struct, sys

import mpyq

TABLES = ["Light", "LightParams", "LightIntBand", "LightFloatBand", "LightSkybox", "Map"]


def tables(client):
    """Each table from the pack the client takes it from: patch-W before the locale's B and A."""
    packs = [mpyq.MPQArchive(os.path.join(client, "Data", p), listfile=False) for p in ("patch-W.MPQ", "enUS/patch-enUS-B.MPQ", "enUS/patch-enUS-A.MPQ")]
    out = {}
    for name in TABLES:
        d = next(filter(None, (p.read_file(f"DBFilesClient\\{name}.dbc") for p in packs)))
        n, f, s, _ = struct.unpack_from("<4I", d, 4)
        out[name] = {r[0]: r for r in (struct.unpack_from(f"<{f}I", d, 20 + i * s) for i in range(n))}, d[20 + n * s:]
    return out


def text(strings, at): return strings[at:strings.index(b"\0", at)].decode("latin-1")


def light_line(r): return "R Light %d %d %s %s" % (r[0], r[1], " ".join("h%08X" % x for x in r[2:7]), " ".join(map(str, r[7:15])))


def setting_lines(t, p):
    r = t["LightParams"][0][p]
    out = ["P %d %d %d %d %s" % (p, r[1], r[2], r[3], " ".join("%08X" % x for x in r[4:9]))]
    for kind, name, bands in (("I", "LightIntBand", 18), ("F", "LightFloatBand", 6)):
        for band in range(bands):
            b = t[name][0][p * bands - bands + 1 + band]
            out.append(" ".join([kind, str(p), str(band), str(b[1])] + ["%d %08X" % (b[2 + i], b[18 + i]) for i in range(b[1])]))
    return out


def main(what, client, *rest):
    raw = open(os.path.join(client, "forever_data", "ar_world_light.txt"), "rb").read().decode("latin-1")
    nl = "\r\n" if "\r\n" in raw else "\n"; lines = raw.splitlines(); t = tables(client); rows, names = t["Light"][0], t["Map"]
    ids = lambda kind, at: {int(l.split()[at]) for l in lines if l.startswith(kind)}
    lights, settings, skies = ids("R Light ", 2), ids("P ", 1), ids("S ", 1)
    if what == "gaps":
        for m in sorted({r[1] for r in rows.values() if r[0] not in lights and r[1] in names[0]}): print(m, text(names[1], names[0][m][1]))
        return
    out, maps = rest[0], list(map(int, rest[1:]))
    # The file writes what it already has exactly like this, or the format is not understood.
    known = [r for r in rows.values() if r[0] in lights]; have = set(lines)
    assert sum(light_line(r) in have for r in known) > len(known) * 0.95, "the rows are written differently now"
    new = []
    for m in maps:
        mine = [r for r in rows.values() if r[1] == m]; assert mine, f"map {m} has no Light row in the packs"
        for r in mine:
            if r[0] in lights: print("already there:", light_line(r)); continue
            new.append(light_line(r)); lights.add(r[0])
            for p in filter(None, r[7:15]):
                if p in settings: continue
                new += setting_lines(t, p); settings.add(p); sky = t["LightParams"][0][p][2]
                if sky and sky not in skies:
                    s = t["LightSkybox"][0][sky]; new.append("S %d %d %s" % (sky, s[2], text(t["LightSkybox"][1], s[1]))); skies.add(sky)
    for kind in ("P ", "I ", "F ", "S ", "R Light "):       # each behind the last of its kind
        at = max(i for i, l in enumerate(lines) if l.startswith(kind)); lines[at + 1:at + 1] = [l for l in new if l.startswith(kind)]
    open(out, "wb").write((nl.join(lines) + nl).encode("latin-1")); print(len(new), "lines added for", *maps)


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in ("gaps", "add"): sys.exit(__doc__)
    main(*sys.argv[1:])
