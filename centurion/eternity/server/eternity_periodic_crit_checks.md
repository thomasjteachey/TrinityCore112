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

With `Eternity.Rules.ForeverClasses = 1`, eligible damage and leech ticks read
the player's current chance before target modifiers. Bleeds and stings use the
same 50% base bonus as magic ticks. Direct hits, healing and inherited trigger
chances retain their own paths. No client or realm data update is required.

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
4. Check that periodic heals retain their previous behavior. On Centurion and
   Centurion Dev ordinary DoTs still do not roll and leech uses the saved chance.

## Further engine differences to review

These findings cover the combat paths adjacent to periodic damage. They are
separate balance changes and were left out of the crit fix.

| Priority | Difference from ForeverCore | Focused check |
|---|---|---|
| High | Forever's `Unit::ClassicTickResistShare` applies one tenth of the usual resistance share to most ticks. Devouring Plague, Pyroblast and Starshards use the full share. Eternity's `CalcAbsorbResist` passes no tick context and uses the full share. | Compare Drain Life and Devouring Plague on a high-resistance target. Measure the resisted fraction over many ticks. |
| High | Forever skips partial resists for binary spells after the hit roll. Eternity checks binary resistance at hit time in `WorldObject::MagicSpellHitResult`, then `Unit::CalcSpellResistedDamage` can roll partial resistance again. Forever also uses a curved resistance formula and can reward excess spell penetration. Eternity uses linear scaling capped at 75% and clamps negative resistance to zero. | Check landed binary hits for partial resists, then test nonbinary spells at zero, moderate and excess penetration. |
| High | Forever's `HandlePeriodicDamageAurasTick` recalculates caster damage bonuses each tick and carries fractional damage forward. Eternity's unit auras apply bonuses in `AuraEffect::CalculateAmount` and store whole points. Ground effects have a separate path. | Change spell power mid-Corruption. Compare total damage across full casts at adjacent spell power values. |
| Medium | Eternity still subtracts 0.7 percentage points per creature level on direct spell crit rolls. Forever has no such term. Eternity also forces Death Coil 6789, 17925 and 17926 to never crit in `SpellMgr`. The Forever flags and fixes lack that veto. | Compare direct spells against equal-level and +3 targets. Verify Death Coil's effect type and crit eligibility before removing the override. |
| Medium | Against a creature 15 defense points above capped weapon skill, Eternity subtracts 4.8 crit points and rolls 24% glancing. Forever subtracts 3 points on swings and rolls 40% glancing. Its glancing damage also depends on skill and class. | Compare level 60 white swings against a level 63 creature with 300 weapon skill. Separate swings from specials. |
| Medium | Forever uses the same explicit flag and current stats for periodic healing. Eternity still uses the saved chance and inheritance for heals, including Mass Regeneration. | Test Renew and Mass Regeneration with a crit buff applied after the cast. |
| Low | Eternity rounds armor-reduced damage up. Forever rounds to nearest with a minimum of one for positive hits. | Compare low-damage swings at fixed armor. |
