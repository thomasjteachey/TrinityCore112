# Pet Garden and the Random Pet box

Poppy Thistlewick, beside GamBot in front of the Gurubashi Arena, takes a player to the Pet Garden: map 1700, where the companion pets they
have learned roam. Everybody has a garden of their own, a party shares its leader's, and the host can invite anybody by name (up to ten
players). Pets can be petted, fed with the fruit that grows under five trees (each fruit raises one of Run, Swim, Fly,
Power, Stamina; every kind of pet is gifted in two), trained (a drill for each skill teaches more than a fruit, costs a little of
another skill and tires the pet; it rests with the hours), entered in races on five courses and sent into the ring against each other, one's own
or a friend's. Both have cups of rank E to S; the first cup of a day gives a Random Pet. GamBot sells the same box for 1 gold: 198
companions, 33 of them WoW: Forever's.

The **Addon Shrine** wakes one addon a day for each character (`Centurion.PetGarden.WakesADay`). In each sleeps a pet that nothing else gives out: a small one of the great names of the world
(`legends.txt`: 222 of them; of a hundred addons 60 are rare, 30 epic, 10 legendary). Everybody with the addon has the same pet, and no two
addons share one: the first who wakes an addon settles for the realm which it is (`pet_garden_shrine`). When all are taken, further addons
get one again with another glow. New ones go to the end of `legends.txt`. The client sends the names of the player's own addons and offers the parts of the game's interface to
everybody. **Expeditions** take up to three pets away for 2, 4 or 8 real hours; they bring fruit, a few coins, now and then an ornament for the garden or a
Random Pet: nothing to wear or use, so nothing that counts in an arena or a battleground. The keeper has **six games**: hide and seek and three
barrels are played in the garden, Memory, Rock Paper Scissors, Bounce and Ball in a window. Each brings one to three fruit a day by the day's
best score; what a window reports has to be possible in the time it took.

**Money.** The garden stays well below quests and battlegrounds (one of those pays a gold). The field: about a gold a day. The first three cups an account wins a day:
5 silver for rank E up to 30 for S. Games: 3 silver with each fruit. Expeditions: 2 silver an hour, half or half as much again by the day. A **depleted Centurion Mark** comes from a
golden crop, a cup of rank A or S or (15 %) a great day on an expedition: one a day for an account, whichever is first (`GiveMark`).

**How many are out.** Up to 232 of a player (`Centurion.PetGarden.MaxPets`), and 500 in one garden with everybody's together (`MaxPetsTogether`; twelve of each
find room anyway). While the realm is slow by the bots' governor (ticks of 110 ms on average, 180 ms) it is 60 and 12: the others go home after six seconds of it
and come back, ten every two seconds, after a calm minute. `visit`'s part `busy` tries that. Measured 2027-01-01 on the private realm: 232 pets of one player cost under 1 ms a tick (peak 5), 464 of two cost 1 ms (peak 18, as the guest
arrives). In a client at 1600 x 900: 60 frames a second with a dozen, 42 with all. `visit`'s part `full` and part 11 measure it again.

**The field.** Everybody has twelve tiles of their own on the same ground and sees only those: till, plant,
water, harvest, a click for each. A plant grows only while the soil is wet, a watering lasts a day, and a dry one waits. Five crops take 6 hours to 7 days;
a full field tended well earns about a gold a day whatever grows on it, or the crops are fed to the pets. A golden crop (1 to 30 %) is worth a depleted Centurion Mark. Idle pets water thirsty tiles, trained ones more often. Seeds and harvest are at the keeper's. The objects are put up by the script for
one player each (`GameObjectAI::IsSeenBy`), so they need no spawn numbers. Prices and chances: `CROPS` in `pet_garden.cpp`, `Centurion.PetGarden.Farm*`.

Every pet can be given a **name** in its menu (2 to 16 letters, checked against the realm's list of bad words, `pet_garden_pet.nick`). It goes
by it in the garden, in races and battles, on expeditions and as a companion out in the world.

**Many of one kind.** The item of a companion its owner knows already brings one more of it to the garden (`Centurion.PetGarden.MaxOfKind`, 50). Each has its own
skills, cups, size and name: a row in `pet_garden_pet` whose key is the creature's entry + n x 2^20. Core items go through `KnownCompanions`, called where the
client would hear "You already know that". Of several, the one told "You are the one I want with me" answers to the spell outside.

**Growing.** A pet's skills together, and 10 for each of its first ten cups, make it big at 120, huge at 260 and giant at 400 (`STAGES`): x1.5, x2.3, x3.5, tiny ones more, nobody
wider than 6 yards. Its owner says when, in its menu. It is as big out in the world, battlegrounds included. Looks only: nothing in a race or a battle counts it.

**Mind control.** `/mindcontrol`, a pet's menu or Poppy open the window: pick pets in the list, by search, by clicking them in the garden (Shift: more), or a group of one's own
(twelve, `pet_garden_group`), and send them with a click on the ground, have them follow, stay or set them free. They go in ranks and arrive together. A race, a battle,
a drill or an expedition ends the order for the pet that goes there.

| file | what |
|---|---|
| `garden.py` | the ground: `World/Maps/PetGarden` (terrain, water, trees, rocks) and a preview picture |
| `build_pets.py`, `legends.txt` | Forever's companions, the repaired old ones, the box, the shrine's pets, all tables, `world.sql` |
| `map_art.py` | its world map and minimap |
| `game_art.py` | the pictures of the games in windows, for patch-W |
| `pack.sh` | all client files in one archive, for tests only |
| `texts.json` | what the keeper and the pets' menus say |
| `src/server/scripts/Custom/pet_garden.cpp` | the garden itself; settings `Centurion.PetGarden.*` |
| `src/server/game/Maps/SharedInstances.*` | instances whose script says who enters which copy: no binds, saves or hourly limit |
| `src/server/game/Miscellaneous/KnownCompanions.*` | the item of a companion that is known already, handed to the garden |
| `clientedits/petgarden/CENTURION_PetGarden.lua`, `CENTURION_PetGardenGames.lua`, `CENTURION_PetGardenControl.lua` | battle window, invitation, shrine and expedition cards; the four games; mind control. In the client they are in `WoW/Source/Ui/Centurion/Gameplay/Realm/Modules` of centurion-mados |
| `qa_run.ps1`, `qa_realm.sh` | the tests on the private realm: parts 1 to 10 in a client (10: the field) (`clientedits/mados/qa/scenarios/pet_garden.lua`), `visit` with two scripted players, `quick` the same without the battle, the race and the drills, `farm` the field, `many` copies, growing and mind control; part 12 is the same in a client, with `-Chars tools\petgarden\qa_grown.sql` |
| `visit.py`, `visit.sh` | those two: invited, arriving, a battle and a race against each other, sent home; the shrine, the games, expeditions, all five drills, and that all of it is remembered |
| `remake.sh` | tables, packs and test archive again on what is live now, in one go; with `unmix.py` (takes our rows out of the live tables) and `compare.py` (what would change) |
| `release_packs.sh` | the client packs for a release, made from the live ones and compared with them |
| `release_realm.sh` | the live realm's part: tried on copies, installed with a backup, undone; `update` for a realm that has the garden |

The companions of 2004 to 2006 (cats, parrots, whelplings: 89 spells) had an effect nothing reads any more, so their items did nothing.
`build_pets.py` makes them ordinary companions in both Spell.dbc and turns their items into ones that teach the pet.

## Putting it on a realm

Part one went to Centurion on 2026-12-31 with the two `release_` scripts, which do steps 3 and 5. `world.sql` creates a table and commits: it
cannot be tried in a transaction on a live database. What came later (drills, shrine and its pets, expeditions, games,
the slime's look) is `release_realm.sh stage`, `try-update`, `update`: one table and our own rows. Its character tables make themselves.

For a realm that has the garden: `remake.sh`, then `release_realm.sh stage <out> <map data> <work folder>/now/server`, `try-update`, `release_packs.sh build <out>`.
Both refuse when the live tables or packs are no longer those it was made from: then `remake.sh` again.

1. Dump the tables players and the realm have **now** (other work changes them too) and run `garden.py <out>/client`, `build_pets.py`,
   `map_art.py <out>/client-art <base>` and `game_art.py <out>/client-art`.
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
4. The client itself, with its three modules.
5. Realm: `server-dbc/*.dbc` into `data/dbc` (replace the files, do not write into them: some are hard links), `world.sql`, a worldserver
   with this branch, and in `worldserver.conf` `Centurion.PetGarden.Enable = 1`, `925700` in `Centurion.Tournament.AllowedCreatures`,
   `1700` in `Centurion.Tournament.OpenDungeons`. The character tables `pet_garden` and `pet_garden_pet` make themselves.

New rows in `gameobject` need spawn numbers at or below the `MAX(guid)` the **running** realm started with: a worldserver gives the numbers above it to outdoor PvP's
objects and deletes those rows when it stops (12-31: four of the fifteen fruits were gone after the restart). See `tools/arenas/aoa_pillars/README.md`. Count the rows after the restart.
