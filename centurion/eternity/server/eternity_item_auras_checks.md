# Eternity aura checks

Run `eternity_item_auras.sql` on the Eternity world database after the item scripts import and before starting the updated server. Reimporting the original item scripts replaces the area rules. The migration can be applied again. The jump input change also needs the private Mados client update.

## Checking the world database after import

Use MySQL XML snapshots for the read-only check. From a checkout with access to the world database, run the following in Bash. The check catches stale multipliers left on base spells as well as missing scripts, area rules, target restrictions and procs.

```bash
snapshot=$(mktemp -d)
for table in spell_script_names spell_proc eternity_area_group eternity_aura_while eternity_display_kind eternity_spell_versus; do
    mysql --defaults-file="$HOME/itemforge/my.cnf" --xml --raw eternityworld -e "SELECT * FROM $table" > "$snapshot/$table.xml" || exit 1
done
mysql --defaults-file="$HOME/itemforge/my.cnf" --xml --raw eternityworld -e "SELECT * FROM creature_template WHERE entry=221104" > "$snapshot/creature_template.xml"
python3 centurion/eternity/tools/qa/check_item_auras.py "$snapshot"
```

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
| Seed of Renewal | Kill a marked humanoid, beast or dragonkin within 30 seconds. The blossom should stay at the death location for one minute. Check party healing inside and outside 20 yards, and that expiry and dispel do not spawn it. |
| Libram of Holy Alacrity | Try friendly and hostile Holy Shock. Divine Light should neither benefit nor use the buff. The next Holy Light should cast 200 ms faster and consume it once. |
| Potion of Predatory Senses | Stand still for three seconds with a moving stealthed enemy in sight within 15 yards. Only the drinker should see marks at one-second intervals. Check the enemy stays stealthed and out of combat. Stop the enemy, move it behind a wall or out of range, and try a friendly unit. Expect no marks. Moving the drinker resets the wait while the 90-second aura continues. |

## Remaining fidelity gaps

Healing Blossom uses Eternity's Wild Flower display 24890 and reports healing under Seed of Renewal. Forever spell 443631 supplies the one-minute summon duration through duration index 3. Spell 443464 supplies the 20-yard radius, two-second interval, 24 base healing and 0.022 coefficient. The audit cannot establish behavior for zero-trigger markers such as Lightning Aura (1307007) or server-only effects from raw durations alone. These require separate gameplay verification or additional source data.
