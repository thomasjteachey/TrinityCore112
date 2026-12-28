# Eternity stat checks

Check the server values after an authorized build and restart. These are expected results from the formulas and realm tables. Client tooltips also require the matching Mados release.

First check after the restart: `Server.log` on Eternity has one line starting `Eternity stat rules:` listing every value (it appears at the first login or fight). Centurion's log must not have it.

Test character: level 60, no talents, no buffs. Use 300 Defense for the level 60 dodge checks. Changing weapon skill should only affect the roll against a target.

## B1 Health per Stamina (`Eternity.Rules.HealthPerStamina`, 10 -> 15)

Max health = base health + 20 + (Stamina - 20) * value, before percent health auras (so not a tauren).
After - before = (Stamina - 20) * 5.

| Stamina | health from Stamina before | after |
|---|---|---|
| 100 | 820 | 1220 |
| 200 | 1820 | 2720 |
| 300 | 2820 | 4220 |

Example: level 60 warrior (base health 1689 in Forever's table), 300 Stamina: 4509 before, 5909 after.

Not changed by this key, listed so nobody is surprised:
- Pets: `Guardian::UpdateMaxHealth` (StatSystem.cpp) gives a pet 10 health per point of its own Stamina above its base (imp 8.4, voidwalker and felguard 11, succubus 9.1, felhunter 9.5).
- Summoner's Rift champions: `RiftProgression.cpp:1415` and `:1589` convert League health with 10 a point. Not reachable on a realm without that battleground, left alone.
- Playerbots and AutoBalance: no code that assumes 10 (searched `src/server` for Stamina next to 10 or 15).

## B2 Class stats and critical strikes

Use ForeverCore 719197e8 for class bases and Eternity's two Forever PlayerExpectedStat tables for the per-level Agility and Intellect contributions. The client attribute tooltip shows only the attribute contribution. The combat panel includes the class base, talents, auras and ratings.

| Class | Melee crit, ranged crit and dodge base | Spell crit base |
|---|---:|---:|
| Warrior, Rogue | 0% | 0% |
| Hunter | 0% | 3.6% |
| Paladin | 0.7% | 3.5% |
| Priest | 3.0% | 0.8% |
| Shaman | 1.7% | 2.3% |
| Mage | 3.2% | 0.2% |
| Warlock | 2.0% | 1.7% |
| Druid | 0.9% | 1.8% |

- At level 60 a Mage with 100 Agility and 200 Intellect has 8.34% physical crit and 3.56% spell crit before other modifiers.
- A level 60 Rogue gets 14.42% dodge from 209 Agility. Verify that swapping weapons leaves the skill penalty off the pane. The target roll still compares weapon skill and defense.
- A level 40 Hunter with 221 Agility has 502 ranged attack power before other bonuses. The Agility tooltip accounts for 422 and level accounts for 80.

## B3 Regeneration

Check mana per five seconds without a recent cast, gear or auras. Multiply the two-second amount by 2.5. The pane truncates the total to whole mana.

| Class | Two-second amount | At 100 Spirit per five seconds |
|---|---|---:|
| Priest, Mage | 12.5 + Spirit / 4 | 93.75 |
| Shaman | 17 + Spirit / 5 | 92.5 |
| Druid, Paladin, Hunter, Warlock | 15 + Spirit / 5 | 87.5 |

On build 12343 the class rule defaults on. With the original config missing the new key, the old Shaman and Warlock pair (15 and 8) automatically becomes 17 and 15 in memory. Explicitly setting Eternity.Rules.ForeverClassStats honors the configured bases. Build 12342 keeps the previous class rules.

Check standing health recovery out of combat. A Mage at 100 Spirit regenerates 12 HP per two seconds. A Warrior with 18 Spirit and a same-level Dwarf baseline of 19 gets 1.34 HP per tick, totaling 4 HP after three ticks from an empty fraction. Reaching full health clears the remainder. Neither health nor mana gets the old below-level-15 multiplier.

## B4 Armor (`Eternity.Rules.Armor.NoHighLevelTerm = 1`)

Reduction = armor / (armor + 400 + 85 * attacker level), cap 75%. Attackers below level 60 are unchanged.

| attacker level | victim armor | reduction before -> after | a 1000 physical hit lands for |
|---|---|---|---|
| 60 | 1000 | 14.53% -> 15.38% | 855 -> 847 |
| 60 | 3000 | 33.77% -> 35.29% | 663 -> 648 |
| 60 | 5000 | 45.95% -> 47.62% | 541 -> 524 |
| 60 | 8000 | 57.63% -> 59.26% | 424 -> 408 |
| 63 | 3000 | 29.17% -> 34.27% | 709 -> 658 |
| 63 | 5000 | 40.70% -> 46.49% | 593 -> 536 |

75% cap against a level 63: 17,265 armor after (21,855 before). Compare the Mados armor tooltip against the same-level column and verify with fixed-damage hits. Armor penetration rating: its cap `(armor + constant) / 3` uses the same constant, so it follows.

## B6 Rage decay (`Eternity.Rules.RageDecayPerSecond`, 1 -> 1.25)

Out of combat a full bar (100 rage) empties in 100 s before, 80 s after. The tick stays 2 seconds: 2.0 rage a tick before, 2.5 after (the bar shows 2, 3, 2, 3). `Rate.Rage.Loss` in the conf multiplies this and must stay 1.

## B7 Energy (`Eternity.Rules.SmoothEnergy`, 0 -> 1)

Added 2026-12-24 on the owner's word ("make sure energy regeneration isn't 20 per tick but more gradual similar to forever"). The switch undoes, for a realm that sets it, the three things this fork's commit 7b966ff0fe9 did in `Player.cpp`: energy is granted on every server update by elapsed time (10 a second), not as 20 in the 2 second block; the two unit fields that held -10 for rogues and druids (which cancelled the client's own 10-a-second prediction) now carry "server rate minus 10"; and the exact value goes to the client every 2 seconds as in stock, with the client predicting in between.

Test: rogue or cat-form druid at 100 energy, spend 60 (bar at 40), stand still.

| | key off (and Centurion) | key on |
|---|---|---|
| what the bar does | sits at 40, then jumps to 60, 80, 100, one jump every 2 seconds | climbs one point at a time, about 10 a second |
| time from 40 back to 100 | 4 to 6 seconds, depending on where in the 2 second cycle the energy was spent | 6.0 seconds, whenever it was spent |
| a 40-energy ability at 35 energy | usable only after the next jump | usable 0.5 seconds later |
| Adrenaline Rush (+100%) | +40 per jump | climbs 20 a second |

Same total per second either way for the base rate and for percent auras (10 * Rate.Energy * percent). One difference on purpose: flat energy auras (`SPELL_AURA_MOD_POWER_REGEN` on energy, an amount per 5 seconds) are worth almost nothing in the tick code today, because it multiplies by the last update's milliseconds in whole numbers; with the key on they give their full amount. If a Forever talent uses that aura, compare its real gain with its tooltip.

Client: no change needed as far as the source shows. The Mados client (`WoW/Source/Object/Unit.cpp` `GetPowerRegenBase`, `Unit_C.cpp` `DoPowerRegen`) predicts energy every 100 ms as 10 a second plus the unit field, the same as the 3.3.5 client, with CVar `predictedPower` on by default. Read in source only, not seen in a running client: if the bar still moves in steps with the key on, check `/console predictedPower` is 1 first.

Not changed: the death knight ghoul's energy (`Creature::Regenerate`, 20 every 2 seconds; its client-side prediction was never switched off, and Eternity has no death knights). Druids regenerate energy in every form, as before.

## B8 Pet focus (`Eternity.Rules.PetFocusPerSecond`, 6 -> 10)

Focus still arrives every 4 seconds: 24 a tick before, 40 after. An empty bar is full after 5 ticks (20 s) before, 3 ticks (12 s) after. Talents that add focus regeneration add on top, as before.

## B9 Warlock pet health (`Eternity.Rules.WarlockPet.HealthPerOwnerStamina`, 0 -> 2)

Pet max health rises by 2 * the warlock's Stamina (before the pet's own percent health modifiers), and follows the warlock's Stamina when gear changes. Warlock with 300 Stamina: every demon +600 health. Before: nothing from the master's Stamina. Applies to the warlock's real pet (imp, voidwalker, succubus, felhunter, felguard), not to guardians such as Infernals.

## B10 Hunter pet crit and Expertise

`Eternity.Rules.HunterPet.InheritOwnerCrit = 1`: the pet's crit chance for melee swings and physical abilities (Claw, Bite) is the higher of the hunter's melee and ranged crit from the character sheet, plus the pet's own crit auras and talents. Before: 5% plus its own auras. A hunter showing 22.50% ranged crit: pet 22.5% after, 5% before. The pet has no crit line on its sheet: count crits in the combat log over a few hundred swings. Interpretation to confirm: the hunter's chance REPLACES the 5% (a hunter below 5% lowers the pet's).

`Eternity.Rules.HunterPet.InheritOwnerExpertise = 1`: the target's dodge and parry chance against the pet drop by 0.25% per point of the hunter's Expertise (the main-hand number on the hunter's sheet). 20 Expertise: -5% dodge and -5% parry. Before: 0. Also only visible as fewer dodges and parries in the log.

## B11 Resistance (`Eternity.Rules.Resistance.CapPointsPerAttackerLevel`, 0 -> 5)

Average share resisted = 0.75 * resistance / (5 * caster level), cap 75%. Before: resistance / 300, cap 75%, whatever the caster's level.

| caster level | resistance | average resisted before -> after |
|---|---|---|
| 60 | 75 | 25.0% -> 18.8% |
| 60 | 150 | 50.0% -> 37.5% |
| 60 | 225 | 75.0% -> 56.2% |
| 60 | 300 | 75.0% -> 75.0% |
| 63 | 225 | 75.0% -> 53.6% |
| 63 | 315 | 75.0% -> 75.0% |

This is more than the level scaling the audit notes asked for: the guide's "315 resistance for the cap against a level 63" only holds if the cap sits at 5 * level, and the core today reaches the cap at 225. So with 5 resistance is also worth a quarter less against level 60 casters than on Centurion. Setting the key to 3.75 keeps level 60 exactly as it is (cap at 225) and only adds the scaling (cap at 236 against a level 63). Owner's call; guides are the only source.

## Historical verification of the original implementation (2026-12-24)

- (`EternityStatRules.cpp` and `Player.cpp` compiled again after the energy rule was added, with the same result and the two new symbols matching.)
- `EternityStatRules.cpp`, `StatSystem.cpp`, `Player.cpp`, `Creature.cpp` and `Unit.cpp` each compiled to a real object file with the project's recorded MSVC command line (C++20, precompiled header bypassed, base `origin/CENTURION` 230af89c13): 0 errors. One warning, not from this change (`Player.cpp(9353)` C4700, an older function).
- `dumpbin /symbols`: all 11 `EternityRules::` functions are defined as external symbols in `EternityStatRules.obj`, and the 11 references in the other four objects carry exactly the same decorated names, so the calls will link.
- Not verified: the Linux clang build Jenkins runs, a link of the whole server, and anything in a running realm. `src/server/game/CMakeLists.txt` collects sources by folder scan (`CollectSourceFiles`), so the new `Eternity` folder needs no CMake edit, only the CMake re-run a Jenkins build does anyway.
- With no key set every function returns the old constant (10, 20 rage units a tick, 24 focus a tick, 300, false, 0), and the hooks then run the same arithmetic on the same operands as before; this was read line by line, not measured.

## Not done here

- B5 rage generation (another branch), everything in section C.
- Forever's pet scaling auras 344, 418, 563, 593 (the audit's code list, "no handler").
- B12 downranking: the notes say leave.
- Hunter pet focus has the same step look (the client predicts 5 a second, the server grants a lump every 4 seconds); B8 changes the amount only.
