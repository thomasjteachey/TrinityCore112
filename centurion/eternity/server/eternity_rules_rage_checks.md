# Eternity rage rule: expected values to check in a client

For the audit session, once a worldserver build carries `src/server/game/Eternity/EternityRageRules.cpp` and tc-eternity's `worldserver.conf` has the lines of `eternity_rules_rage.conf`. Nothing here has been run on a server: the numbers are the formulas of `EternityRageRules.cpp` worked through in single precision with the conf file's constants.

Assumed: `Rate.Rage.Income = 1` in tc-eternity's conf, no Violet Hold boon, no aura of type 213 (more rage from damage dealt), no Berserker Rage unless the row says so.

Reading rage: the server keeps tenths and drops what is left below a tenth on every award ("given" below); the client shows whole points. So start from 0 rage (`.modify rage 0`), land several identical swings, read `UnitPower("player")` and divide.

## 1. Rage from an auto attack

`rage = 3.46 x speed (x 0.5 off hand) (x 1.3 two-hander or bear) (x 2 on a critical strike)`. The weapon's damage, the character's level and attack power must make no difference: repeat one row with a grey weapon and with an epic of the same speed.

| attacker | weapon speed | normal hit, exact | given | critical strike, exact | given |
|---|---|---|---|---|---|
| warrior, two-hander | 3.8 | 17.092 | 17.0 | 34.185 | 34.1 |
| warrior, two-hander | 3.5 | 15.743 | 15.7 | 31.486 | 31.4 |
| warrior, two-hander | 3.3 | 14.843 | 14.8 | 29.687 | 29.6 |
| warrior, one-hander, main hand | 2.6 | 8.996 | 8.9 | 17.992 | 17.9 |
| warrior, one-hander, main hand | 1.8 | 6.228 | 6.2 | 12.456 | 12.4 |
| warrior, off hand | 2.6 | 4.498 | 4.4 | 8.996 | 8.9 |
| warrior, off hand | 1.8 | 3.114 | 3.1 | 6.228 | 6.2 |
| warrior, off hand, Dual Wield Specialization 5/5 | 1.8 | 4.671 | 4.6 | 9.342 | 9.3 |
| warrior, no weapon (fists) | 2.0 | 6.920 | 6.9 | 13.840 | 13.8 |
| druid, Bear or Dire Bear Form | 2.5 | 11.245 | 11.2 | 22.490 | 22.4 |

Forever's own logs for comparison (wowsims/forever evidence notes): two-handers 14.8, 15.2 and 16.2 a swing with crits of 29.7, 30.2 and 32.4; a bear 11.2 to 11.3 with crits of 22.4 to 22.5.

Also check:

- A glancing blow gives the same as a normal hit. A miss, dodge or parry gives nothing. A swing the target blocks in full gives the attacker nothing (as in the stock core; not measured on Forever).
- Haste (Flurry, a haste potion) leaves the rage of one swing unchanged.
- A weapon with a second kind of damage (fire, nature) gives the rage once per swing, not twice.
- A yellow attack (Heroic Strike, Maul, Mortal Strike) gives no rage from this rule.
- Dual Wield Specialization needs its ranks (23584 to 23588) to carry the percent in their second effect in Eternity's data; with 0 points the off-hand rows without the talent apply.
- Unbridled Wrath (+1 rage), Reckless Swings (+5 rage on the next 4 melee attacks) and Shield Specialization (+5 rage on a block) add their flat amounts on top.

## 2. Rage from damage taken

`rage = 2.5 x (1 - armor share) x damage / c(attacker level) x multiplier`. Only the attacker's level matters:

| attacker level | c | armor share % | rage per point of damage (multiplier 1) |
|---|---|---|---|
| 10 | 37.43 | 21.80 | 0.05223 |
| 30 | 109.23 | 21.80 | 0.01790 |
| 38 | 139.99 | 21.80 | 0.01396 |
| 42 | 155.81 | 23.90 | 0.01221 |
| 44 | 163.83 | 31.00 | 0.01053 |
| 46 | 171.92 | 36.00 | 0.00931 |
| 50 | 188.32 | 38.00 | 0.00823 |
| 55 | 209.23 | 38.10 | 0.00740 |
| 59 | 226.29 | 38.00 | 0.00685 |
| 60 | 230.60 | 38.50 | 0.00667 |
| 61 | 234.93 | 39.00 | 0.00649 |
| 62 | 239.27 | 39.50 | 0.00632 |
| 63 | 243.64 | 40.00 | 0.00616 |

Rows 60 to 63 are assumed (no public log); the rest is measured on Forever. At 63 that is one rage per 162 damage before armor.

Which damage, and which multiplier:

| hit taken | damage read | multiplier |
|---|---|---|
| physical melee swing | before armor and block: `(damage taken + absorbed + blocked) / (1 - the victim's armor reduction against that attacker)` | 1 |
| damage of another school (a spell, an arcane or fire melee swing), and every periodic tick | after resists, with the absorbed part; a physical tick that armor reduced is read before armor | 2 |
| any other physical hit (special attack, ranged shot) | as it landed: after armor and block, with the absorbed part | 2 |
| attacker whose power bar is mana or energy | | a further 0.5 |

| hit | exact | given |
|---|---|---|
| melee swing, 500 before armor, level 60 attacker without mana | 3.334 | 3.3 |
| melee swing, 1000 before armor, level 60 attacker without mana | 6.667 | 6.6 |
| the same under Berserker Rage | 13.335 | 13.3 |
| the same from an attacker with a mana bar | 3.334 | 3.3 |
| melee swing, 2000 before armor, level 63 | 12.313 | 12.3 |
| melee swing (a crushing blow), 3000 before armor, level 63 | 18.470 | 18.4 |
| melee swing, 500 before armor, level 30 | 8.949 | 8.9 |
| spell or tick, 1000 fire, level 60 attacker with a mana bar | 6.667 | 6.6 |
| spell or tick, 1000 fire, level 63 attacker without mana | 12.313 | 12.3 |
| special attack, 600 landed, level 60 attacker without mana | 8.001 | 8.0 |
| ranged shot, 400 landed, level 60 hunter (mana) | 2.667 | 2.6 |

Also check:

- The same creature swinging at the same character naked and in full plate gives the same rage per swing (the damage taken differs, the rage does not).
- A swing absorbed in full by Power Word: Shield gives the rage of the whole hit.
- A swing blocked in part gives the rage of the whole hit, in two awards (the unblocked and the blocked part), so it can be 0.1 below the "given" column. A swing blocked in full gives none.
- More Stamina or health changes nothing. A warrior's or bear's own level changes nothing.

## 3. With the switch off

Remove `Eternity.Rules.Rage.Enable` (or set 0), `.reload config`, wait 10 seconds: a 3.5 two-hander must again give rage that grows with the damage of the hit, `(damage / 230.6 x 7.5 + 12) / 2` at level 60 (hit factor 3.5 x 3.5 = 12.25, truncated to 12).
