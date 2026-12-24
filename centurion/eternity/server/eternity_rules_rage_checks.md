# Eternity rage rule: expected values to check in a client

For the audit session, once a worldserver build carries `src/server/game/Eternity/EternityRageRules.cpp` and tc-eternity's `worldserver.conf` has the lines of `eternity_rules_rage.conf`. Nothing here has been run on a server: the numbers are the formulas of `EternityRageRules.cpp` worked through in single precision with the starting constants.

Assumed: `Rate.Rage.Income = 1` in tc-eternity's conf, no Violet Hold boon, no aura of type 213 (more rage from damage dealt), no Berserker Rage unless the row says so.

Reading rage: the server keeps tenths and drops what is left below a tenth on every award ("given" below); the client shows whole points. So start from 0 rage (`.modify rage 0`), land several identical swings, read `UnitPower("player")` and divide.

## 1. Rage from an auto attack

`base = 3.46 x speed (x 0.5 off hand)`; `rage = base x 1.3 (two-hander or bear) + base on a critical strike`. The weapon's damage, the character's level and attack power must make no difference: repeat one row with a grey weapon and with an epic of the same speed.

| attacker | weapon speed | normal hit, exact | given | critical strike, exact | given |
|---|---|---|---|---|---|
| warrior, two-hander | 3.8 | 17.092 | 17.0 | 30.240 | 30.2 |
| warrior, two-hander | 3.5 | 15.743 | 15.7 | 27.853 | 27.8 |
| warrior, two-hander | 3.3 | 14.843 | 14.8 | 26.261 | 26.2 |
| warrior, one-hander, main hand | 2.6 | 8.996 | 8.9 | 17.992 | 17.9 |
| warrior, one-hander, main hand | 1.8 | 6.228 | 6.2 | 12.456 | 12.4 |
| warrior, off hand | 2.6 | 4.498 | 4.4 | 8.996 | 8.9 |
| warrior, off hand | 1.8 | 3.114 | 3.1 | 6.228 | 6.2 |
| warrior, no weapon (fists) | 2.0 | 6.920 | 6.9 | 13.840 | 13.8 |
| druid, Bear or Dire Bear Form | 2.5 | 11.245 | 11.2 | 19.895 | 19.8 |

Also check:

- A glancing blow gives the same as a normal hit. A miss, dodge or parry gives nothing. A swing the target blocks in full gives the attacker nothing (as in the stock core; not measured on Forever).
- Haste (Flurry, a haste potion) leaves the rage of one swing unchanged.
- A weapon with a second kind of damage (fire, nature) gives the rage once per swing, not twice.
- A yellow attack (Heroic Strike, Maul, Mortal Strike) gives no rage from this rule.
- Unbridled Wrath (+1 rage), Reckless Swings (+5 rage on the next 4 melee attacks) and Shield Specialization (+5 rage on a block) add their flat amounts on top.

## 2. Rage from damage taken

`rage = 2.5 x damage before armor x (1 - armor share) / c(attacker level)`, armor share and `c` from this table (the last column is rage per point of physical damage before armor):

| attacker level | c | armor share % | rage per point |
|---|---|---|---|
| 10 | 37.43 | 20.30 | 0.0532 |
| 30 | 109.23 | 20.30 | 0.0182 |
| 42 | 155.81 | 20.30 | 0.0128 |
| 44 | 163.83 | 29.90 | 0.0107 |
| 46 | 171.92 | 35.60 | 0.0094 |
| 48 | 180.09 | 36.75 | 0.0088 |
| 50 | 188.32 | 37.90 | 0.0082 |
| 60 | 230.60 | 37.90 | 0.0067 |
| 63 | 243.64 | 37.90 | 0.0064 |

"Damage before armor" is the hit as it would land on a target with no armor: with its critical or crushing multiplier, with the absorbed and the blocked part. From the combat log: `(damage taken + absorbed + blocked) / (1 - the victim's armor reduction against that attacker)`. Spell damage that armor does not reduce counts as it is (after resists, with the absorbed part) and has no armor share taken off.

| hit (damage before armor), victim of any level | exact | given |
|---|---|---|
| 500 physical, attacker level 60 | 3.366 | 3.3 |
| 1000 physical, attacker level 60 | 6.732 | 6.7 |
| 1000 physical, attacker level 60, Berserker Rage up | 13.465 | 13.4 |
| 2000 physical, attacker level 63 | 12.744 | 12.7 |
| 3000 physical (a crushing blow), attacker level 63 | 19.116 | 19.1 |
| 500 physical, attacker level 30 | 9.120 | 9.1 |
| 1000 fire, attacker level 60 | 10.841 | 10.8 |
| 1000 fire, attacker level 63 | 10.261 | 10.2 |

Also check:

- The same creature hitting the same character naked and in full plate gives the same rage per swing (the damage taken differs, the rage does not). In the stock core the 500 hit above gives 2.7 rage at 50% armor and 4.3 at 20%.
- A hit absorbed in full by Power Word: Shield gives the rage of the whole hit.
- A blocked hit gives the rage of the whole hit, whether the block takes part of it or all of it. With a block that takes part of a hit the rage arrives as two awards (the unblocked and the blocked part), so it can be 0.1 below the "given" column.
- More Stamina or health changes nothing.
- A warrior's or bear's own level changes nothing: only the attacker's level does.

## 3. With the switch off

Remove `Eternity.Rules.Rage.Enable` (or set 0), `.reload config`, wait 10 seconds: a 3.5 two-hander must again give rage that grows with the damage of the hit, `(damage / 230.6 x 7.5 + 12) / 2` at level 60 (hit factor 3.5 x 3.5 = 12.25, truncated to 12).
