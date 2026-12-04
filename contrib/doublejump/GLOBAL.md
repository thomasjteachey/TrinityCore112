# Making Wyvern's Leap work on every map

Status 2026-12-04 (evening): steps 2 and 3 implemented, not yet live. DJS2 in
`DoubleJumpSurface.h` (server + DLL, uncommitted/unbuilt), `djsurf_tiled.cpp`
generates the continents on the server in `~/doublejump-tiled/`, seeds from
`djsurf_seeds.py --maps 0,1,530,571`. Launcher `FileMap` has `doublejump-data`
(needs a launcher release). See README "Maps" for how it works and the
measured sizes below.

## What has to change, and what does not

The rule stays as it is: legit ground is the navmesh a player reaches on foot
from places players are put, plus whatever an ordinary jump or drop reaches
from there. It already works anywhere there is navmesh. Every one of the 121
maps on Centurion has mmaps. Three things are WSG-specific today:

1. **Seeds.** WSG's start points are the two flag rooms, typed in by hand.
2. **Size.** One flat 1 yd grid per map, loaded whole. Fine for 12 tiles.
3. **Shipping.** `489.djs` rides inside client-tweaks.zip.

## Measured

| | navmesh tiles | mmtile bytes |
|---|---|---|
| WSG 489 | 12 | 4.8 MB |
| Eastern Kingdoms 0 | 474 | 313 MB |
| Kalimdor 1 | 703 | 427 MB |
| Outland 530 | 448 | 290 MB |
| Northrend 571 | 429 | 311 MB |
| all 121 maps | | 2.5 GB |

WSG's data is 172,182 legit cells: 687 KB raw, 149 KB gzipped (about 0.9
bytes per legit square yard). Scaled by navmesh size, the four continents come
to about 190 MB raw or **about 40 MB compressed**, and less with row-delta z
coding. That is fine as a one-time download. It is too much to hold whole in
a 32-bit client, and too much to re-download with every DLL update.

## Design

**1. Seeds from the world database, not by hand.** Flood from where the game
puts players and where it expects them to walk:

- graveyards (`WorldSafeLocs` + `graveyard_zone`) and `playercreateinfo`;
- `areatrigger_teleport` and instance entrances;
- flight masters, innkeepers, vendors, trainers, quest givers and mailboxes;
- battleground and arena start positions.

Only ground spawns count: no flying creatures, nothing whose spawn is far from
the navmesh. A creature placed somewhere unreachable would make its island
legit, which is why combat mobs are not seeds. `djsurf_overrides.json` keeps
per-map `legit` / `prohibit` boxes for the exceptions, such as the GM island
(map 1, around 16200, 16250).

**2. Tiled format, `DJS2`.** Same rule, same heights, cut into 533.33 yd ADT
tiles. Each tile is compressed on its own, behind a tile index in the header.
The client and server inflate only the 3x3 tiles around the player and drop
far ones. `DoubleJumpSurface.h` stays the shared, byte-identical header. It
gains the tile index and a small zlib-free inflater (the DLL builds /MT with
no dependencies), or the data uses a simple RLE plus row-delta coding instead
of zlib.

**3. Generator, tile by tile.** Python currently holds the whole map in one
grid. The continents need:

- islands joined across tiles through Detour's external links;
- the jump-up and drop reach rules checked inside a 16 yd margin around each
  tile, instead of across the whole map.

Expect hours per continent in Python. Porting the flood to C++ beside
`mmaps_generator` is the fallback. Run it once per mmaps rebuild.

**4. Shipping: a separate launcher pack.** For example `doublejump-data`, a
mandatory pack in `FileMap` with `extractPath: '.'`. The data then updates only
when it changes, and client-tweaks stays small. This needs a launcher release
(1.1.8+ self-updates). Until then the zip can carry the small maps (all BGs and
arenas together are a few MB).

**5. Server.** Load per tile the same way. The server needs no change to
OnMovement or the hooks, only `GetSurface()` becoming tile-aware.

## Order of work

1. Seeds from the database plus tile-wise flooding, run on all battlegrounds
   and arenas first. These are small maps, so it is a quick win, and they ship
   in the client-tweaks zip like WSG.
2. DJS2 tiled format in the shared header, the server and the DLL.
3. Continents: generate, spot-check the PNGs (towns, capital roofs, the Ironforge
   airport, Hyjal and the GM island), then build the launcher pack.

## Alternative considered: the server sends local patches

The server could keep the data and send each talented player the 48x48 yd
around them whenever they move far enough, so there would be no client
download at all. It was rejected for now because:

- it needs a new server-to-DLL packet path (an opcode handler hook in Wow.exe);
- it costs bandwidth for every talented player;
- a late packet leaves the client guessing.

Worth revisiting if the download size becomes a problem.
