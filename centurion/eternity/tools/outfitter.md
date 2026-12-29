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

Bram offers two equipment choices for every level 60 spec. Gear alone uses the
first highest tab in the active spec after at least one point has been spent.
Each of the three talent presets also offers both choices.

### Raids included

The December 29, 2026 snapshot uses the **PvP BiS** checklists on the Alliance
and Horde tabs of [Wowcalc's Forever PvP guides](https://wowcalc.net/en/forever/guides/pvp-gear).
These are the PvP picks across all sources, including raids. They can split
Premier sets and have different raw hit ratings between factions. The old
optimizer's 50 and 40 rating targets no longer determine the picks.

- [Warrior](https://wowcalc.net/en/forever/guides/pvp-gear/warrior),
  [Paladin](https://wowcalc.net/en/forever/guides/pvp-gear/paladin),
  [Hunter](https://wowcalc.net/en/forever/guides/pvp-gear/hunter),
  [Rogue](https://wowcalc.net/en/forever/guides/pvp-gear/rogue),
  [Priest](https://wowcalc.net/en/forever/guides/pvp-gear/priest),
  [Shaman](https://wowcalc.net/en/forever/guides/pvp-gear/shaman),
  [Mage](https://wowcalc.net/en/forever/guides/pvp-gear/mage),
  [Warlock](https://wowcalc.net/en/forever/guides/pvp-gear/warlock) and
  [Druid](https://wowcalc.net/en/forever/guides/pvp-gear/druid) cover 23 ranked specs.
- For the unranked Retribution and Feral trees, use the guide's eight epic PvP
  pieces with Behemoth Bones and retain the other Eternity accessories and weapons.
  The two shield sets follow the gearing priorities for
  [Protection Warrior](https://wowcalc.net/en/forever/guides/classes/warrior/protection)
  and [Protection Paladin](https://wowcalc.net/en/forever/guides/classes/paladin/protection).
  These four are local choices.
- Keep the prior relics where the sheets omit them. Use the stocked equivalent
  of unavailable Legionnaire belts and bracers with the same stats. Horde
  Discipline uses the Frostwolf Advisor's Pendant in place of Gemshard Heart.
  Assassination takes Secare'alas off-hand for Mutilate, and Arms takes a
  Rank 14 two-hander for Two-Handed Weapon Specialization.

### Honor and battlegrounds only

Grant six epic Premier pieces, matching rank belt and wrists, the faction
insignia, an Arathi Basin talisman, and rank or battleground accessories and
weapons. Eligible sources include Alterac Valley, Warsong Gulch, Arathi Basin
and Darkspear Islands. The Wand of Biting Cold comes from the Alterac Valley
victory quest. Leave the relic slot untouched for Paladins, Shamans and Druids.
The restriction applies to the items Bram supplies. Both choices still include
the usual enchants and cost nothing.

Both options respect current training. Weapon fallbacks also use only PvP
rewards. Warriors and Rogues without bow, gun or crossbow training keep
their ranged slot. Zero off-hand still clears the slot for a two-hander.
Bram never grants weapon skills. The change requires only a server update.

At level 60 Bram also offers three free presets per class, even with no points
spent. The menu shows the point split and the signature talent. Each preset
replaces only the active talent group and equips the corresponding enchanted
PvP set. Players should put gear they want to keep in their bags before
confirming. Switching back does not recover destroyed gear.

The presets share the Forever PvP builds in `src/server/game/Eternity/EternityPvpBuilds.h`.
These are defaults based on battleground builds, adapted for the realm. The
first 31 points go into the advertised tree and the last 20 into other trees.
Run `python3 tools/playerbot/check_forever_talents.py ~/wow/servers/tc-eternity/data/dbc`
to replay all 51 points in each build against the realm data.

## Enchanted sets and Landers

Bram fills empty permanent slots on new and reused gear, including sets issued
before enchants were added. He preserves existing permanent enchants and
temporary weapon imbues. The presets cover head and legs, neck, shoulders,
chest, feet, wrists, hands, cloak, melee weapons, shields, held off-hands and
hunter scopes. The active tree selects physical stats, healing or a spell school.
Bram checks enchant targets before moving items. Choosing another spec leaves
any previous enchants on shared gear intact.

Both Landers vendors offer 86 level 60 scrolls from the 180 permanent Enchanting
recipes in Forever 1.60.1.71619 with hotfixes (SkillLineAbility 333 and SpellEffect 53).
Each equipment slot keeps its strongest ranks, including separate one-handed
and two-handed options, distinct procs, resistance schools and profession bonuses.
The full set of recipes and existing player items remain available. The native
scrolls cover 179. Spell 1248668 (+25 Strength for two-handers) uses the empty
scroll record 100547 in the server and Mados Item.dbc. Spell 13419 needs the
Eternity-only armor class correction to target cloaks. Landers retains repairs
and the original supplies. Scrolls use the same costs as those supplies
(ExtendedCost 4 in tournament and 3004 in world).

## Verification and installation

Run python3 centurion/eternity/tools/qa/check_outfitter.py from the integrated checkout
on the realm host. It reads the current server DBCs and queries eternityworld.
The default check requires the Landers menus and stock in both modes. Use
`--before-landers` only to check prerequisites before installing the scrolls.
Rehearse the SQL against disposable copies of npc_vendor, conditions, creature_template
and creature. The reviewed change removes 7,386 offers and leaves all purchase conditions untouched.
A second vendor pass removes zero. Check that entry and GUID 920215 are free.

For the initial installation, back up the four tables and item_template. With the matching worldserver
revision, use the mysql batch client on eternityworld without --force to apply
server/eternity_forever_vendors.sql, server/eternity_premier_weapons.sql,
server/eternity_outfitter.sql, server/eternity_landers.sql and
server/eternity_landers_60.sql before startup.
Paths are relative to centurion/eternity. The spawn uses both permanent phase bits
and an entry inside the tournament interaction allowlist. No client patch is needed.

When adding scrolls for the first time, back up item_template, npc_vendor and
creature_template. Apply server/eternity_landers.sql once and then
server/eternity_landers_60.sql before starting the matching worldserver.
For an existing 180-scroll installation, back up npc_vendor, apply only
server/eternity_landers_60.sql and run `.reload npc_vendor` on Eternity.
Check the three Landers menus in both modes. Expect 49 armor and necklace
scrolls, 37 weapon, shield and off-hand scrolls and the original 19 tournament
or 16 world supplies. Buy a scroll from the end of each list and check that
applying it consumes just the scroll. Test +5 Agility on a cloak and
Strength on a two-hander.

In both modes, check that Rika Steelhand beside Bram offers all 44 Premier items
at no cost. Her two permanent phase spawns are independent of Bram. Tournament
characters get the linked Grand Marshal copies and the shared High Warlord items.
Then talk to Bram Ironfit beside Chromie. Verify both pools for each of the
three presets, both gear-only choices after spending a point, and "Keep my current gear".
Try both options on an Assassination Rogue. Check two daggers and Behemoth
Bones with raids included, then two PvP daggers and the Arathi Basin talisman
with honor gear. Confirm that the honor choice leaves an equipped relic alone.
Try a character without fist weapon training and one without dual wield.
Cancel each warning and check that talents, gear, bags and enchants are unchanged.
On a disposable character, try a preset from an empty spec. Check all 51 points,
its signature ability, and the matching gear after relog. Switch to a different
preset with the same armor, then one with different armor. Check the inactive
talent groups and try gear alone with a custom build. Confirm that a blocked
gear swap leaves the active talents intact.
Test a full backpack and switching from a shield to a two-hander. Replaced
gear, including the shield, must be gone after relog. Verify shirts, tabards and unchanged pieces stay equipped. Swap ring
slots and check that Bram reuses the worn rings with their enchants even with a
spare in the bags. Repeat the visit and check for duplicates. A required unique
item in the bank or a failed equip check must leave the original gear intact.
To retire just Bram, use server/eternity_outfitter_remove.sql before a restart.
It leaves issued gear and the vendor filter untouched.
