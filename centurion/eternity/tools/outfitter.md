# Gurubashi PvP outfitter and Forever vendor stock

The Eternity snapshot targets the December 29, 2026 US reset. The vendor SQL uses a
reviewed list of **world item IDs**. It resolves tournament copies before filtering
weapons and armor on every vendor, including the ordinary vendors outside the hubs.
It leaves other stock, item templates, player inventories and loot tables alone.
The event vendor table contained no gear at review time.

## Release data

- [Blizzard's raid opening](https://worldofwarcraft.blizzard.com/en-us/news/24320506/)
  covers Barrow Deeps, Hyjal Summit and Onyxia.
- [PvP rewards](https://worldofwarcraft.blizzard.com/en-us/news/24303316) and the
  [weekly cap table](https://pvppath.com/guides/pvp-ranks) put the cutoff at Rank 13.
  The cap schedule is datamined. Eternity explicitly allows
  both Premier Rank 14 arsenals early. The original Classic Rank 14 items stay excluded.
- Start with the actual vendor rows, item_tournament_link and Forever 1.60.1.71619
  ItemSparse with client hotfixes. Require a matching Forever item. For equipment
  indexed by [WoWSims Forever](https://github.com/wowsims/forever/blob/46742a71b2bac3092d252ede0d7c838b494cc514/assets/database/db.json)
  require phase 1 and a source in the simulator or ForeverCore (December 25 snapshot)
  or a Forever crafting spell. Exclude unsupported items even if present in the client.
- The last SQL group covers sourced basic gear outside the simulator plus Spider Belt,
  Guild Tabard, Royal Seal of Alexis and engineering items 4397, 10645, 10716 and 10720.
  Recheck sources on the next release. The list is a snapshot of the current stock.
  Rerunning older hub generators can reintroduce later items.

## Loadouts

Each profile favors the full Premier epic set and a faction PvP escape trinket.
The other slots use Eternity item stats, equip spells, PvP stat weights and weapon
roles, targeting 50 hit rating for physical attackers and 40 for offensive casters.
Healers favor healing and mana. The presets are a tuning choice for level 60 PvP.
Weapon alternatives respect existing training. No talents or skills are granted.
A tie uses the first highest tab of the active spec. Unspent builds need a point first.

## Verification and installation

Run python3 centurion/eternity/tools/qa/check_outfitter.py from the integrated checkout
on the realm host. It reads the current server DBCs and queries eternityworld.
Rehearse the SQL against disposable copies of npc_vendor, conditions, creature_template
and creature. The reviewed change removes 7,386 offers and leaves all purchase conditions untouched.
A second vendor pass removes zero. Check that entry and GUID 920215 are free.

For an approved deployment, back up the four tables. With the matching worldserver
revision, use the mysql batch client on eternityworld without --force to apply
server/eternity_forever_vendors.sql, server/eternity_premier_weapons.sql and
server/eternity_outfitter.sql before startup.
Paths are relative to centurion/eternity. The spawn uses both permanent phase bits
and an entry inside the tournament interaction allowlist. No client patch is needed.

In both modes, check that Rika Steelhand beside Bram offers all 44 Premier items
at no cost. Her two permanent phase spawns are independent of Bram. Tournament
characters get the linked Grand Marshal copies and the shared High Warlord items.
Then find Bram Ironfit beside Chromie. Check a repeat click, a switch
between a two-hander and shield, a full backpack, a unique banked item, and relog.
Verify old gear and enchants remain, shirts and tabards stay equipped and a second
click gives no duplicates. To retire just Bram, use server/eternity_outfitter_remove.sql
before a restart. It leaves issued gear and the vendor filter untouched.
