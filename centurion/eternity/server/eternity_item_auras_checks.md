# Eternity aura checks

Run `eternity_item_auras.sql` on the Eternity world database after the item scripts import and before starting the updated server. Reimporting the original item scripts replaces the area rules. The migration can be applied again. The jump input change also needs the private Mados client update.

## Offline data check

With the Eternity conversion tools (`build_data.py`, `fdb.py` and their dependencies) on PYTHONPATH, run
`python centurion/eternity/tools/qa/check_aura_data.py SERVER_DBC_DIR EXTRACTED_CLIENT_DBC_DIR`.
Use the active realm tables and the client realm overlay. The check uses the local preconversion baseline, class and item manifests and hotfixed Forever data.

This compares timers, stacks, charges, periodic intervals, trigger references and the signed amounts for the regional equipment effects. It does not execute the server scripts. The source snapshot had 5,509 candidate auras, including 4,226 with Forever SpellEffect records. Helpers and realm-only records have no direct Forever comparison. The movement interrupt on Stopwatch is present in both source tables and deliberately cleared at server load.

## Predatory Senses client data

With the same PYTHONPATH and the local Forever visual and art converters available, run
`python centurion/eternity/tools/stage_predatory_senses.py EXTRACTED_CLIENT_DBC_DIR NEW_STAGE_DIR`.
Use fresh Eternity client tables. The script stages four client tables, the model, its skin and four textures for the Eternity overlay. It refuses occupied IDs and existing output directories. Keep the files local until a separate client data release. The server needs the updated scripts and SQL binding. The visual helper belongs only in the client.

Forever spell 1250900 uses visual 167321, ground kit 240683 and effect 52233. Animation kit 33385 selects sequence 158 (733 ms). The staged model maps it to Mados's default sequence. The potion specifies a three-second wait and one-second ticks. The server treats the unlabeled third value as a 15-yard radius and shows a mark on every eligible tick. Forever's server-side probability and exact range remain unconfirmed.

## Gameplay checks for a test realm

| Case | Expected result |
|---|---|
| The Hanging Thread, item 278939 | No ground or air jump for up to 10 seconds. Walking, turning and falling still work. An unrelated hit or a failed knockback leaves it active. The first actual knockback consumes it without moving or interrupting the player. Other damage from the hit remains. A second push works. Check ordinary and destination knockbacks and Magnetic Displacement. |
| Other realms | Lord Cobrahn's poison (17330) leaves jumping alone. Burrow still blocks jumping. |
| Inverted Stopwatch, item 278975 | Backpedal immediately, turn, stop and resume. The aura lasts 12 seconds and triples backwards speed only. Apply and remove a slow during it. Expire or cancel it with a slow active and verify the slow remains. |
| Gahz'rilla Fang and Propellerstorm | Static Electricity builds during sustained movement, stops growing when stationary and resets on use. Propellerstorm hits once at the landing point. No burst on cancellation, water entry or timeout. |
| Regional bonuses | Equip outside the matching area, cross in both directions and equip inside it. Check immediately on equip and within one second of a crossing. Briarwood Reed gives 15 then 30 in a swamp. Jewel of the Guard Captain gives 8 then 24 in forest or grassland. Arena Grand Master grants damage reduction only in the Battle Ring or The Maul. |
| Golden Banana and Mysticbloom Seed | Golden Banana gives 16 for 15 seconds normally and 32 for 30 seconds when used in forest or grassland. Crossing changes the amount without restarting the timer. Only the conditional Stamina from the seed depends on location. |
| Targets | Worgenbane rejects ordinary wolves. Irresistible Scent requires a Furbolg out of combat. Grim Fetish affects swine only. Theka's Last Breath stuns only Qiraji and Silithid. Flamebreak grants the second Agility amount with a living elemental nearby. Forever gives no distance, so this uses 10 yards at cast time. |
| Shields | Deplete Damage Sigmoid and check one burst. Let it expire with capacity left and check no burst. Renewing Flame heals exactly the Fire amount absorbed. On a disposable test character, a lethal hit consumes the equipped Failsafe Phylactery and grants 3 seconds of immunity. Nonlethal damage leaves it intact. |
| Procs and control | Gold-plated and Stoneform Shoulders arm on combat entry and spend once on physical damage. Debt Collection requires a resist. Holy Shock arms the Libram for one Holy Light. Check Eternal Power and Rock Sentinel inside and outside combat. Check bomb stuns survive their own impact and end on subsequent damage. |
| Potion of Predatory Senses | Stand still for three seconds with a moving stealthed enemy in sight within 15 yards. Only the drinker should see marks at one-second intervals. Check the enemy stays stealthed and out of combat. Stop the enemy, move it behind a wall or out of range, and try a friendly unit. Expect no marks. Moving the drinker resets the wait while the 90-second aura continues. |

## Remaining fidelity gaps

Seed of Renewal filters targets, but the corpse's Healing Blossom is absent from the realm tables. Forever gives its healing tick and radius without an object lifetime. The audit also cannot establish behavior for zero-trigger markers such as Lightning Aura (1307007) or server-only effects from raw durations alone. These require separate gameplay verification or additional source data.
