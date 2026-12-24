# Account collections: data for a realm

The server code is `src/server/game/Miscellaneous/AccountCollections.*` and
`src/server/scripts/Custom/custom_account_collections.cpp`; the client contract is
`D:\mados-forever\protocol\collections.md`. This folder holds the generator of the data both sides
need and that nobody should write by hand.

`build_collections_data.py` reads a copy of the realm server's DBC folder and tab-separated dumps
of a few world tables. It never connects to anything.

## What it writes

| output | for | what |
| --- | --- | --- |
| `collections_data.lua`, `.json` | the client | every mount, companion and toy of the realm with name, icon, model, source line, Forever's id where Forever has the same one |
| `02_world_collection_toys.sql` | the realm's world database | table `collection_toys` and its rows |
| `03_world_collection_sets.sql` | the realm's world database | tables `collection_sets`, `collection_set_items` and their rows: the stock item sets (id below 900) with at least three pieces that have a look and no piece above level 60 |

The account tables (`01_characters_account_collections.sql`) are written by hand and live with
the applied scripts.

## Recipe

1. Copy these from the realm's `data/dbc`: Spell, SkillLineAbility, SpellIcon, ItemSet,
   ItemDisplayInfo, WorldMapArea, AreaTable, Map, Faction, SkillLine.
2. `build_collections_data.py queries --dbc <dbc> --dump <dump>` writes `q_learn_items.sql`.
   Run it against the world database into `<dump>/learn_items.tsv` (tab-separated with a header
   line, `mysql -B`).
3. Run the same command again: it writes the other `q_*.sql`. Run each into `<dump>/<name>.tsv`
   (`q_vendor.sql` into `vendor.tsv`, and so on).
4. `build_collections_data.py build --dbc <dbc> --dump <dump> --out <client data> --sql <sql> --realm <name>`.
   It needs Forever's tables through `centurion/eternity/tools/fdb.py` (`--fdb-tools` if that
   folder is elsewhere).

Run it again whenever the realm's items, vendors, loot, quests or Spell.dbc change. The toy list
is the `TOYS` constant at the top of the script.

## Rules worth knowing

- A mount or companion is whatever SkillLineAbility puts in skill line 777 or 778.
- Two kinds of item hand one out: an item that teaches the spell, and the older kind that casts
  it when used (most classic pets). The server turns the first use of the older kind into
  learning it, so both are sources here.
- An entry is `hidden` when nothing on the realm hands it out, or only above the level cap
  (`LEVEL_CAP`, `RIDING_CAP`).

## Self-test

`qa/collections_driver.lua` drives every `COLL` request from a real client. It is a scenario for
`centurion/eternity/tools/run_eternity_qa.ps1` and takes about 45 seconds a pass. Put one line in front
of the file to choose the pass, and run the three in order:

1. `CollectionsQAPass = "A1"`, first character: collects a mount, a companion, two toys and two looks,
   and sends every request, refusals included.
2. `CollectionsQAPass = "B"`, another character of the same account: must know the mount and the companion.
3. `CollectionsQAPass = "A2"`, the first character again: everything must have survived the relog. It
   then puts the character back.

The verdicts are the `COLQA|PASS|` and `COLQA|FAIL|` lines of the run's `MadosSelfTestLog.lua`. The
account needs GM rights on the realm. The rules themselves are covered by `tests/game/AccountCollections.cpp`.

`Eternity.Collections.LogWire = 1` logs every request and reply under the `misc` logger at info level, which
the realm does not show by default: add `Logger.misc=3,Server` as well.
