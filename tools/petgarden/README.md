# Pet Garden and the Random Pet box

Poppy Thistlewick, beside GamBot in front of the Gurubashi Arena, takes a player to the Pet Garden: map 1700, a private place for a player
or a party where the companion pets they have learned roam. Pets can be petted, fed with the fruit that grows under five trees (each fruit
raises one of Run, Swim, Fly, Power, Stamina; every kind of pet is gifted in two) and entered in a race against five others. The first win
of a day gives a Random Pet. GamBot sells the same box for 1 gold: 198 companions, 33 of them WoW: Forever's.

| file | what |
|---|---|
| `garden.py` | the ground: `World/Maps/PetGarden` (terrain, water, trees, rocks) and a preview picture |
| `build_pets.py` | Forever's companions, the repaired old ones, the box, all tables, `world.sql` |
| `texts.json` | what the keeper and the pets' menus say |
| `src/server/scripts/Custom/pet_garden.cpp` | the garden itself; settings `Centurion.PetGarden.*` |
| `qa_run.ps1`, `qa_realm.sh` | the test in a client on the private realm (`clientedits/mados/qa/scenarios/pet_garden.lua`) |

The companions of 2004 to 2006 (cats, parrots, whelplings: 89 spells) had an effect nothing reads any more, so their items did nothing.
`build_pets.py` makes them ordinary companions in both Spell.dbc and turns their items into ones that teach the pet.

## Putting it on a realm

1. Dump the tables players and the realm have **now** (other work changes them too) and run `garden.py <out>/client` and `build_pets.py`.
2. `tools/mapdata/regen_map_data.ps1 -Maps 1700` against a copy of the client that holds the new files; copy `maps`, `vmaps`, `mmaps`.
3. Realm: `server-dbc/*.dbc` into `data/dbc`, `world.sql`, a worldserver with `pet_garden.cpp`, and in `worldserver.conf`
   `Centurion.PetGarden.Enable = 1`, `925700` in `Centurion.Tournament.AllowedCreatures`, `1700` in `Centurion.Tournament.OpenDungeons`.
4. Client: `client-W` and `client/World` into patch-W, `client-A` into patch-enUS-A. The packs go out **before** the realm restarts: a
   client without them cannot load the map.
