# Pet Garden and the Random Pet box

Poppy Thistlewick, beside GamBot in front of the Gurubashi Arena, takes a player to the Pet Garden: map 1700, where the companion pets they
have learned roam. Everybody has a garden of their own, a party shares its leader's, and the host can invite anybody by name (up to ten
players). Pets can be petted, fed with the fruit that grows under five trees (each fruit raises one of Run, Swim, Fly,
Power, Stamina; every kind of pet is gifted in two), trained (a drill for each skill teaches more than a fruit, costs a little of
another skill and tires the pet; it rests with the hours), entered in races on five courses and sent into the ring against each other, one's own
or a friend's. Both have cups of rank E to S; the first cup of a day gives a Random Pet. GamBot sells the same box for 1 gold: 198
companions, 33 of them WoW: Forever's.

| file | what |
|---|---|
| `garden.py` | the ground: `World/Maps/PetGarden` (terrain, water, trees, rocks) and a preview picture |
| `build_pets.py` | Forever's companions, the repaired old ones, the box, all tables, `world.sql` |
| `map_art.py` | its world map and minimap |
| `pack.sh` | all client files in one archive, for tests only |
| `texts.json` | what the keeper and the pets' menus say |
| `src/server/scripts/Custom/pet_garden.cpp` | the garden itself; settings `Centurion.PetGarden.*` |
| `src/server/game/Maps/SharedInstances.*` | instances whose script says who enters which copy: no binds, saves or hourly limit |
| `clientedits/petgarden/CENTURION_PetGarden.lua` | battle window and invitation; in the client it is `WoW/Source/Ui/Centurion/Gameplay/Realm/Modules` of centurion-mados |
| `qa_run.ps1`, `qa_realm.sh` | the tests on the private realm: parts 1 to 6 in a client (`clientedits/mados/qa/scenarios/pet_garden.lua`), `visit` with two scripted players |
| `visit.py`, `visit.sh` | those two: invited, arriving, a battle and a race against each other, sent home; then all five drills, and that they are remembered |
| `release_packs.sh` | the client packs for a release, made from the live ones and compared with them |
| `release_realm.sh` | the live realm's part: tried on copies, installed with a backup, undone |

The companions of 2004 to 2006 (cats, parrots, whelplings: 89 spells) had an effect nothing reads any more, so their items did nothing.
`build_pets.py` makes them ordinary companions in both Spell.dbc and turns their items into ones that teach the pet.

## Putting it on a realm

Part one went to Centurion on 2026-12-31 with the two `release_` scripts, which do steps 3 and 5. `world.sql` creates a table and commits: it
cannot be tried in a transaction on a live database. What came later needs only its own rows (the drills: npc_text 925702 and 925709).

1. Dump the tables players and the realm have **now** (other work changes them too) and run `garden.py <out>/client`, `build_pets.py` and
   `map_art.py <out>/client-art <base>`.
2. `tools/mapdata/regen_map_data.ps1 -Maps 1700` against a copy of the client that holds the new files; copy `maps`, `vmaps`, `mmaps`.
3. Client packs, **before** the realm restarts (a client without them cannot load the map):

   | pack | gets |
   |---|---|
   | patch-W | `client-W`, `client/World`, `client-art` |
   | patch-enUS-A | `client-A` |
   | ModelProfiles `all`, `players`, `stock` | `client-all`, `client-players`, `client-stock`: their own two creature tables |

   The profiles are mounted above patch-W and carry their own CreatureDisplayInfo and CreatureModelData, so a creature look that is only in
   patch-W is a missing model for everybody who uses one, and a table of patch-W's above a profile puts the original heads under the HD faces.
   `python clientedits/mados/qa/check_looks.py <client folder>` checks both; `run_qa.ps1` runs it before every client test.
4. The client itself, with the module.
5. Realm: `server-dbc/*.dbc` into `data/dbc` (replace the files, do not write into them: some are hard links), `world.sql`, a worldserver
   with this branch, and in `worldserver.conf` `Centurion.PetGarden.Enable = 1`, `925700` in `Centurion.Tournament.AllowedCreatures`,
   `1700` in `Centurion.Tournament.OpenDungeons`. The character tables `pet_garden` and `pet_garden_pet` make themselves.
