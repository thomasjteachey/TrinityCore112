# Eternity periodic damage and combat audit

Compared the Eternity server at `55b3dce53b`, shared source at `176db44e3c` and
ForeverCore `54d0dfb7a9` on 2026-12-28. The data comparison used Forever
1.60.1.71619 with hotfixes and the realm's Spell.dbc, SHA-256
`324929062ea6f4e4dfd3c584a3857b9c1348013a7a0852c38514401fe71e59df`.
These are source and data checks. The gameplay checks below need a server running the change.

## What changed

Forever's `Aura::CanPeriodicTickCrit` uses Attributes8 bit 0x200 with a veto from
`SPELL_ATTR2_CANT_CRIT`. The 3.3.5 record ends at Attributes7. The old conversion
used the separate trigger inheritance bit, missing poisons, item spells and the
damage component of mixed spells such as Hellfire. Keep inheritance independent.

Of 2,655 rows with periodic damage, percent damage or leech, 301 have the Forever
flag. 206 already had the inheritance bit and 95 lacked it. Blood Heal (37487)
has inheritance alone. A flag permits a roll subject to the caster and damage
class. Both cores return zero from `SpellCritChanceTaken` for damage class NONE,
including Sul'thraze (11658), Siphon Health (18652) and Cloud of Chained Essence
(1300240). Uncontrolled creatures have no player crit source. Do not count all
301 as new player DoTs.

The same comparison now covers healing. There are 374 flagged IDs among
3,205 damage, leech and healing rows combined. Skullforge Brand has both a
damage and a healing effect. An inheritance bit alone cannot give Mass
Regeneration a critical tick.

With `Eternity.Rules.ForeverClasses = 1`, periodic crits use current stats.
Bleeds, stings and periodic heals use a 50% base bonus. The old linear
resistance setting is bypassed. Triggered spells retain their own inheritance
path. No new configuration, client, DBC or SQL update is required.

Run from this repository after changing the conversion or the Forever tables.
Use trusted local indices from the same build as the manifest. Add `--write` to
the second command to regenerate the header, then review the changed IDs.

```text
python -m unittest discover -s centurion/eternity/tools/qa -p test_periodic_crit.py
python centurion/eternity/tools/periodic_crit.py <server-Spell.dbc> <manifest.json> <forever-db2/index>
```

## Gameplay checks

Use an equal-level target with zero resistance, no absorbs or crit damage talents.
Check combat log critical flags and proc results as well as damage.

1. Apply Corruption, Shadow Word: Pain and Bane of Agony. Add and remove a large
   crit buff during each aura without refreshing. Subsequent ticks should follow
   the buff. Check the same behavior on Drain Life and Deadly Poison.
2. Compare a normal Rip, Rupture or Serpent Sting tick with a critical tick.
   A normal 100 becomes 150 before modifiers. A direct weapon crit still gets
   its usual bonus. Repeat against a higher-level creature and separate misses
   and partial resists from crit frequency.
3. Check Hellfire's self tick separately from the triggered enemy hit. Ignite,
   Deep Wound and Void Plague stay ineligible even with a target crit debuff.
4. Apply Renew and Rejuvenation. Change crit buffs between ticks and verify
   crit results follow current stats. Mass Regeneration stays ineligible.
5. On Centurion and Centurion Dev ordinary DoTs still do not roll. Leech
   and healing retain the saved chance and existing damage calculations.

## Combat changes and gameplay checks

The formulas in `EternityCombat.h` have deterministic checks in
`tests/game/EternityCombat.cpp`. Use the following cases to verify combat
logs on an Eternity build. Keep gear, talents and target stats fixed except
for the variable being tested.

| Rule | Expected result |
|---|---|
| Resistance | The signed share is R / (abs(R) + 8 × caster level + 19), capped at 75%. Nonbinary spells gain level resistance against higher-level creatures. Compare equal-level hits at 0 and 150 resistance. |
| Periodic resistance | Drain Life and most DoTs use a tenth of the usual share. Devouring Plague, Pyroblast and Starshards ticks use the full share. Blizzard waves are hits. Flamestrike's cast is binary and its ground damage uses a tenth. |
| Binary spells | Frostbolt, Earth Shock, Immolate and Hurricane should fully resist or land without partial resistance. Flame Shock and plain nukes can partially resist. |
| Excess piercing | Against a level 60 target at zero resistance, 5 piercing on a level 60 caster gives no bonus. With 6, full-share hits can gain 10% or 20%. Check landed binary hits and Mind Flay and Insect Swarm ticks. Ordinary tenth-share ticks and Hurricane gain none. |
| Damage scaling | Change spell power during Corruption. Check that damage changes immediately and that fractional points accumulate per target. Leech rolls the base fraction per tick. Rip, Garrote and Rupture capture AP and spent points on application, then receive current damage modifiers once. Check Soul Siphon with one to three qualifying effects. |
| Direct spell crits | Compare landed direct spells at equal level and +3. No extra level crit penalty applies. Death Coil ranks 6789, 17925 and 17926 can crit. |
| Weapon skill | At 300 weapon skill against 315 creature defense, white swings lose 3 crit points and glance 40% of the time. A glancing hit deals 55–75% damage for a warrior or 1–45% for a wand class. Extra weapon skill improves the damage roll. Specials skip the swing skill adjustment. |
| Armor | With 75% mitigation a positive hit of 1 stays 1, a hit of 5 becomes 1 and a hit of 6 becomes 2. Zero stays zero. |

The four Health Funnel helpers and Wrack use fractional base values recovered
from the converted class records. Recheck their mapping and the separate
Hurricane damage spell IDs when changing the DBC conversion.
