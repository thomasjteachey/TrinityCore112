# Wyvern's Leap — the Survival double jump

Survival hunter alternate capstone (shares Wyvern Sting's tier-6 cell and
prerequisite): jump once more while in the air. The second jump takes the direction
you are moving and your current movement speed.

Pieces:

| where | what |
|---|---|
| `clientedits/src/doublejump.cpp` (+ `djsurface.h`, hook in `playercollide.cpp`) | client: performs the air jump natively, replays others' air jumps, terrain guard |
| `clientedits/docs/DOUBLE_JUMP_RE.md` | Wow.exe addresses |
| `src/server/game/Movement/DoubleJump.{h,cpp}` | server enforcement |
| `src/server/game/Movement/DoubleJumpSurface.h` | the shared legit-ground rule + file format (byte-identical copy in the DLL as `djsurface.h`) |
| `contrib/doublejump/djsurf_gen.py` + `djsurf_overrides.json` | builds `<map>.djs` from the navmesh |
| `contrib/doublejump/stage/` | talent/spell staging + guarded go-live (server copy in `~/doublejump-20261204/`) |

## Investigation: what decides "legit terrain"

**Charge / PathGenerator.** Charge asks `PathGenerator::CalculatePath` for a route of
at most 1.5x its range and refuses `PATHFIND_SHORT`, `NOPATH` and `INCOMPLETE`;
`IsInvalidDestinationZ` only rejects a target more than 5 yd *above* the path's
actual end. Unusable for the double jump as is: it answers "is there a short walk
there", which is exactly what a shortcut does not have (a balcony 3 yd up whose
stairs are 60 yd round would be refused), its 5 yd z tolerance accepts a roof
whose path ends on the ground below, and `NOT_USING_PATH` / direct-path fallbacks
appear wherever nav data is missing. Running it per step mid-air is also far too
expensive.

**MMAP connectivity is the right signal, used differently.** A surface a player can
reach on foot is navmesh connected to where players start, possibly via an ordinary
jump up or a drop. Roofs, wall tops and out-of-bounds terrain carry navmesh too, but
in islands nothing ordinary reaches. So the hypothesis holds, with the reach rule
precomputed offline instead of path queries at runtime.

**VMAPs / client collision** answer "what ground is under me". Both sides already
have them (the client's `CWorld::Intersect`, the server's `Map::GetHeight`), so the
runtime check is: ground under the player (from collision) → is it legit (from the
precomputed set)?

**Movement/anticheat.** The server trusts client positions today (no speed, fly or
teleport checks in `MovementHandler.cpp`), so the server side here bounds only what
the double jump adds; it is not a general anticheat.

## Design

1. **Data** (`djsurf_gen.py`, per map, offline): rasterise every navmesh polygon (its
   detail triangles) into a 1 yd grid with heights; union polygons by Detour
   neighbour links into islands; flood-fill from seed points (flag rooms, graveyards)
   adding any island one ordinary move away: a jump up of at most 1.75 yd within
   2 yd, or a drop of any height within a running jump's reach at 1.3x run speed
   (capped 16 yd); repeat to a fixed point; apply manual override boxes. (A 4 yd
   jump-up reach chained small islands up the steep, navmesh-less strips around
   WSG and climbed out of bounds; the runtime rule still allows a 1.75 yd step-up
   next to legit ground, so 2 yd loses nothing ordinary.) Known limit: the
   reach rules ignore walls in between, so terrain just outside a perimeter wall
   can come out legit; harmless while the wall top itself is not legit, because
   the guard stops anyone crossing above it. Output: for
   every cell, the heights of the legit surfaces (stacked surfaces keep separate
   heights). Debug PNG: green legit, red prohibited navmesh, black no navmesh
   (= unclassified, never legit).
2. **Rule** (`DoubleJumpSurface.h`, shared): ground at (x, y, z) is legit if a legit
   surface lies within 1.5 yd sideways and between 1.0 yd above and 1.75 yd below
   it. In words: the navmesh itself, or anything an ordinary jump from it already
   reaches. No height caps, no area lists.
3. **Client** (predicts, no round trip): the air jump is the stock jump re-run from
   mid-air, so it feels native and steers with the keys. While airborne after it,
   a step into the airspace over non-legit ground is refused. At a roof edge or a
   wall top that feels like brushing a rail: you slide down its side and normal
   collision takes over. Ordinary airspace is untouched, and so is anyone not
   air-jumping.
4. **Server** (independent): one air jump per airborne phase, with the talent, not
   mounted / swimming / flying / rooted / on a transport / charmed, not after a
   server launch (knockback, Disengage) until landing. The launch must be an
   ordinary jump (vertical speed 7.956) at no more than the current run speed.
   Until landing: no higher than one jump apex above the launch, no farther than
   the launch speed allows, and the landing must pass the same rule. No casts or
   object use while over non-legit ground. A refusal sends the player back to where
   they last stood. A ledge walk-off followed by a jump before any falling packet
   is still counted as the air jump.
5. **Battleground state** is left to the existing code. The WSG gates are real
   collision (the client guard does not touch them), and the preparation phase
   already returns players who leave the start area (`Battleground::_CheckSafePositions`).

## Maps

No `.djs` file = no air jump on that map (client and server agree). New map:
add seeds to `djsurf_overrides.json` (or generate them with `djsurf_seeds.py`), run
`python3 djsurf_gen.py --mmaps <data>/mmaps --map <id> --out out --png [--seeds seeds.json]`,
look at the PNGs and `<id>_prohibited.json`, add override boxes, and ship the file
to `<DataDir>/doublejump/` (server) and the client's `doublejump\` folder.
Regenerate after any mmaps rebuild.

Two formats, one rule (`DoubleJumpSurface.h`):

- **DJS1** (flat grid, loaded whole): battlegrounds and arenas, written by the
  Python path, shipped inside `client-tweaks.zip`.
- **DJS2** (tiled): the continents 0, 1, 530 and 571. `djsurf_gen.py` hands these
  to `djsurf_tiled.cpp` (built with g++ on first use; EK takes about 2 minutes and
  0.5 GB). Tiles are the 64x64 ADT grid (533 cells of 1.0006 yd); each tile block
  is compressed on its own (RLE counts, planar-predicted z in a small bit code,
  no zlib) behind a tile index. The server and DLL read blocks on demand: the DLL
  keeps the 3x3 around the player (`Focus` on every ground jump), the server an
  LRU of 36 tiles per map behind a per-map lock. Shipped as the mandatory
  launcher pack `doublejump-data` (`doublejump/<map>.djs`, extract path `.`).

  Differences from the flat path, both deliberate: islands are joined across
  tile borders (Detour external edges matched like `connectExtLinks`), and an
  ordinary move starts only at the EDGE of a reached island (you walk off a floor
  at its edge, not through it), which keeps a sealed cave under a legit floor
  prohibited and makes a continent's flood take about a minute.

  PNGs show the top surface: green legit, amber a prohibited roof over legit
  ground, red nothing legit, black no navmesh. `<map>_overview.png` is 1 px per
  4 cells; the crops listed under `crops` in the overrides are full resolution.
  North (+x) is up, west (+y) left.

## WSG (map 489) verification, 2026-12-04

What could be checked without a game client:

- **Data:** 12 tiles, 25,720 polygons, 860 islands. The two flag rooms are separate
  islands (113,037 and 29,359 samples). Flood fill: 4 rounds, 247 islands legit,
  613 prohibited. `489.djs` = 634x510 cells, 182,012 heights, 687 KB.
  `489_wsg_classes.png` (north up; green legit, red prohibited, amber = both
  layers in one cell, black no navmesh): the valley and both bases' floors and ramps
  are legit. The hills around the valley, roof strips over the bases, tree canopies
  and rocks in the field are prohibited.
- **First attempts, kept for the record:** seeding the largest island made the
  out-of-bounds terrain the start (9 MB, everything legit). A 4 yd jump-up reach
  climbed the hills (see Design 1).
- **Shared rule end to end:** the C++ header loaded the Python-written file and
  agreed on 7 points: both flags and a raised legit spot = legit; a roof 3.3 yd up,
  a prohibited island 1.3 yd up, an island off the west edge, and a point in the
  sky = not legit.
- **`489_report.json`:** 35 prohibited islands are within double-jump reach of
  legit ground (`must_refuse`: the guard and server must stop these). 48 legit
  islands have spots only a double jump reaches straight from below (`shortcuts`:
  these must work without corrections). Each entry has a coordinate.
- **Not verified:** nothing has run in a client or on a worldserver yet. The
  server code has not been compiled (no local toolchain); the DLL compiled clean
  to objects but was not linked or loaded.

### In-client tests (owner)

Use a test character with the talent on CenturionDev, in WSG, with
`[DoubleJump] Debug=1` in `AnimSpeedFix.ini` (the log is `AnimSpeedFix.log`) and the
worldserver log at INFO for `entities.player`.

1. Feel: jump, then press space at the apex, while standing, running forward,
   strafing, backpedalling, and turning around mid-air. The second jump should take
   the new direction at your current speed. Repeat with Aspect of the Cheetah and
   with a slow on you. The server must log no "DoubleJump: refused" lines.
2. Only one: a third press does nothing. Walk off a ledge, then jump in the air:
   it works once.
3. Shortcuts (`shortcuts` in the report, e.g. 1495.5, 1484.5, 370.4 and
   988.5, 1467.5, 370.1 near the bases): double jump up from directly below. You
   should land with no correction.
4. Refusals (`must_refuse`, e.g. the roof at 1472.5, 1452.5, 378.0; 1431.5,
   1542.5, 346.5; 1019.5, 1346.5, 340.0): try to land on them from every side,
   early and late in the second jump, standing and running, and repeatedly. Above
   the edge you should be stopped as if by a rail and slide down beside it, never
   teleported. Watch for an edge where the rail grabs you while you are only
   brushing a legit ledge: that cell needs a `legit` override.
5. Forced movement: knocked back (Thunderstorm, Typhoon, a Shaman's totem) or
   Disengage, then press jump in the air. Nothing should happen until you land.
6. Not allowed: mounted, swimming, rooted, and dead/ghost.
7. Other players with the talent: their second jump should look right on your
   screen (direction change included) with no snapping at landing.
8. While above a prohibited roof edge, try to cast and to click the flag. Both
   must be refused ("You can't do that here" / nothing).
9. Prep phase: the gates are real collision. Try to double jump over them. You
   must not get out, and the existing start-area check still applies.
