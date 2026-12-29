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

Bram's level 60 picker offers one battleground preset per tree. Once the player
spends a point, a fourth choice keeps their talents and uses the first highest
tree in the active group. The second page has independent raid, honor (including
battlegrounds) and dungeon switches, plus damage or healing versus stamina.
Pick at least one source. The game shows gear hit rating after accounting for
talents, and requires confirmation before changing talents or gear. Displaced
equipment is destroyed. Put anything worth keeping in bags first. Repeated
visits reuse matching items, with each instance reserved for just one slot.

Mados renders gossip IDs 9202150 through 9202162 on NPC 920215 as the outfitter
window. Older clients get the same server choices in ordinary gossip with the
server's confirmation prompt. Picker actions 1-3 keep talents, 4-6 respec.
The next page carries 7 source masks (raid 1, honor 2, dungeon 4), then the same
7 with stamina priority, then Back and Switch Armor. Pages 1-6 use Alliance
armor, 7-12 use Horde armor. The first visit defaults to the character's
faction. With honor enabled, switching replaces only the six Rank 13 set slots
that actually won the gear comparison. Hit, set bonuses, weapons and insignias
stay the same. The Horde Warlock boots have one more Intellect and the Horde
Feral helm one more Strength in this stock. Unavailable options retain their index.
Only the active talent group changes. The server rechecks eligibility, training,
item templates, enchants and talent prerequisites before committing a swap.

### Player builds

See the [27-tree comparison](bram-pvp-sample.md) for the player records and
differences between K/D and win rate. These are leaderboard snapshots and
current talents. A character's prior matches can have used different talents.
For damage builds, take the highest K/D among valid builds with at least
100 battlegrounds, 20 WSG games and 60% overall wins. Require full Improved
Tactical Mastery for Arms, full Improved Berserker Rage for Fury and Shifting
Power for Feral. Mutilate is a custom 31/8/12 with 5/5 Opportunity and
3/3 Puncturing Wounds. Only its Assassination points follow the K/D leader.
Subtlety uses Hemorrhage with its dagger multiplier, Preparation and Death Mark.

For protection and healer presets, score 65% on win rates and 35% on similarity
to successful builds. Weight WSG 60% and overall 40%, adding 15 wins and
15 losses to each record to shrink small samples toward 50%. Similarity is the
point-weighted share of peers with the same ranks among characters scoring at
least 60% on that win measure. Bram's 51-point presets live in BramBuilds.inc.
The leveling order and builds used by bots remain separate.

### Gear scoring and regeneration

The guide arrays in custom_eternity_outfitter.cpp provide faction references
and candidate preferences from the [Forever PvP gear sheets](https://wowcalc.net/en/forever/guides/pvp-gear)
and Eternity's stocked substitutes. The selections are estimates. The optimizer
models stats, weapon damage, Premier thresholds at 2/3/6 pieces and guide picks.
It does not simulate every proc, opponent or swap. The role determines the
weights for attack power, Agility, Strength, critical strike, defense, spell
power, Intellect and mana recovery. Stamina weight increases from 1.25 to 3.
Honor enables the faction escape trinket. A missing relic leaves the slot alone.

Run `python centurion/eternity/tools/bram_gear.py items.xml db.json` at the
repository root. Use the WoWSims Forever snapshot above and MySQL --xml --raw
output from the following read-only query in eternityworld.

```sql
SELECT DISTINCT i.* FROM npc_vendor v JOIN item_template i ON i.entry=v.item
WHERE v.entry BETWEEN 921000 AND 921999 AND i.class IN (2,4) ORDER BY i.entry;
```

The generator restricts items to approved stock, phase-one dungeon or raid drops
and reviewed faction PvP gear. It pairs hands, rings and trinkets before keeping
the best partial set at each hit total and Premier count. It generates options
at 0 to 50 rating in steps of 10. Each point below the target costs 18 score
and each excess point costs 5. Healing has no hit requirement. Target 5% for
physical specials and 4% for offensive spells at equal level, subtracting
applicable unconditional talent hit. The estimate excludes off-hand-only hit,
white swings and situational effects. A training fallback can change final hit.

Eternity shamans receive both two-handed axe and mace skills on creation or
login. Enhancement always takes one of those weapon types. Spirit Weapons
enables parry while active. Mutilate uses two real Premier daggers when honor
is enabled. Bram applies Stealth to rogue and Feral cloaks and a Steel Weapon
Chain to off-hand weapons when the permanent enchant slot is empty.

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
and an entry inside the tournament interaction allowlist. The dedicated window ships in the Mados runtime.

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
Then talk to Bram Ironfit beside Chromie. Verify three presets and the
gear-only choice after spending a point. Toggle all seven source combinations
and both focuses. Check that disabling every source disables Equip. For
Mutilate check two Premier daggers with honor enabled and two PvE daggers
with it off. Test a shaman with no prior two-handed training. Check axes and
maces before visiting Bram, parry after taking Spirit Weapons, and loss of
talent parry on respec. Check the weapon proficiencies again after login.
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
