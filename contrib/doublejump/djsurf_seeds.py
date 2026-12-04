#!/usr/bin/env python3
"""djsurf_seeds.py - seed points for djsurf_gen.py from the game's own data.

Seeds are where the game puts players and where it expects them to walk. The
flood fill starts from the navmesh islands under them; anything a seed sits on
becomes legit, so only trusted positions count:

  * every WorldSafeLocs row on the map (battleground starts and graveyards),
    read from the server's own WorldSafeLocs.dbc binary;
  * creatures with an npcflag (spirit guides, battlemasters, vendors);
  * game objects a player has to reach: flag stands, capture points, flags,
    chests, goobers (type 24, 29, 26, 3, 10).

A seed that is not on the navmesh (a flying NPC, a banner on a wall) is
skipped by the generator with a warning, so over-collecting is safe. Wrong seeds
are the risk: an NPC on an unreachable roof would make that roof legit. Check the
PNG, and remove such an NPC's seed with a `prohibit` box in djsurf_overrides.json
(boxes win over seeds).

Usage:
  djsurf_seeds.py --dbc <DataDir>/dbc --world centurionworld [--maps 489,30,...]
                  [--mysql-defaults ~/itemforge/my.cnf] --out seeds.json
Without --maps: every map that a battleground_template start location points to.
"""
import argparse, json, os, struct, subprocess, sys


def read_safelocs(path):
    d = open(path, 'rb').read()
    magic, n, fields, size, ssize = struct.unpack_from('<4s4I', d)
    assert magic == b'WDBC', path
    rows = {}
    for i in range(n):
        o = 20 + i * size
        rid, mapid = struct.unpack_from('<2I', d, o)
        x, y, z = struct.unpack_from('<3f', d, o + 8)
        rows[rid] = (mapid, x, y, z)
    return rows


def sql(defaults, q):
    out = subprocess.run(['mysql', '--defaults-file=' + defaults, '-N', '-B', '-e', q],
                         check=True, capture_output=True, text=True).stdout
    return [line.split('\t') for line in out.splitlines() if line]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dbc', required=True)
    ap.add_argument('--world', required=True)
    ap.add_argument('--maps', default='')
    ap.add_argument('--mysql-defaults', default=os.path.expanduser('~/itemforge/my.cnf'))
    ap.add_argument('--out', required=True)
    a = ap.parse_args()

    locs = read_safelocs(os.path.join(a.dbc, 'WorldSafeLocs.dbc'))
    if a.maps:
        maps = sorted({int(m) for m in a.maps.split(',')})
    else:
        ids = set()
        for al, ho in sql(a.mysql_defaults, f'SELECT AllianceStartLoc, HordeStartLoc FROM {a.world}.battleground_template'):
            ids.update(int(v) for v in (al, ho) if int(v))
        maps = sorted({locs[i][0] for i in ids if i in locs})
    mlist = ','.join(str(m) for m in maps)

    seeds = {m: [] for m in maps}
    why = {m: {'safeloc': 0, 'npc': 0, 'object': 0} for m in maps}
    for rid, (mapid, x, y, z) in locs.items():
        if mapid in seeds:
            seeds[mapid].append([round(x, 2), round(y, 2), round(z, 2)])
            why[mapid]['safeloc'] += 1
    for m, x, y, z in sql(a.mysql_defaults,
            f'SELECT c.map, c.position_x, c.position_y, c.position_z FROM {a.world}.creature c '
            f'JOIN {a.world}.creature_template t ON t.entry = c.id '
            f'WHERE c.map IN ({mlist}) AND t.npcflag <> 0'):
        seeds[int(m)].append([round(float(x), 2), round(float(y), 2), round(float(z), 2)])
        why[int(m)]['npc'] += 1
    for m, x, y, z in sql(a.mysql_defaults,
            f'SELECT g.map, g.position_x, g.position_y, g.position_z FROM {a.world}.gameobject g '
            f'JOIN {a.world}.gameobject_template t ON t.entry = g.id '
            f'WHERE g.map IN ({mlist}) AND t.type IN (3, 10, 24, 26, 29)'):
        seeds[int(m)].append([round(float(x), 2), round(float(y), 2), round(float(z), 2)])
        why[int(m)]['object'] += 1

    for m in maps:
        # one seed per 4 yd is plenty
        seen, keep = set(), []
        for s in seeds[m]:
            k = (round(s[0] / 4), round(s[1] / 4), round(s[2] / 4))
            if k not in seen:
                seen.add(k)
                keep.append(s)
        seeds[m] = keep
        print(f'map {m}: {len(keep)} seeds {why[m]}')
    json.dump({str(m): v for m, v in seeds.items()}, open(a.out, 'w'), indent=0)


if __name__ == '__main__':
    sys.exit(main())
