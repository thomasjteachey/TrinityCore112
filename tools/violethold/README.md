# Violet Hold: Firewall

A mage's class spell for one run (94478, its hit 94479), in Combustion's old place. Code: `spell_vhr_firewall` in
`violet_hold_class_boons.cpp`, the table in `VioletHoldBoons.cpp`. A realm without the two spells never offers it.

**Data.** `tools/dbc/violet_hold_firewall.py <dir with the live tables> <out>` adds the rows to Spell.dbc and SkillLineAbility.dbc:
the realm's own copies, and the client's. On Mados **patch-W** has the Spell.dbc that counts, patch-enUS-A the SkillLineAbility.dbc.
The world database needs `sql/custom/world/2026_12_16_00_world_violet_hold_firewall.sql`, the mirrors the one in `sql/custom/dbc`.

**Tests**, on a private copy of a realm with those rows (its database must be called `rtstest_...`):

- `firewall_test.sh <tools/petgarden/visit.py>` on the game box: a scripted mage without a client learns it at the broker, casts it
  and counts hits, slows and flames. About 80 s.
- `clientedits/mados/qa/scenarios/vh_firewall.lua` films tooltip and wall in a client.

`.vhr run <player>` (console too) starts a run for one player; `.vhr broker` in it offers every boon and class spell that player can take.

**Release.** `release.sh stage`, then `realm`, `packs`, and only then a server build with this code: `release_server.sh` says why.
