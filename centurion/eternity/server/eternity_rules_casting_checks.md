# Eternity casting rules: in-game checks

For the audit session, once a build carrying branch `claude/eternity-rules-casting-6ec0b2` runs on Eternity.
Code: `src/server/game/Eternity/EternityCastRules.cpp`. Keys: `eternity_rules_casting.conf` in this folder.

How to switch a rule: edit the key in tc-eternity's `worldserver.conf` and restart the Eternity realm. The keys
are read once at start-up; `.reload config` does not change them. "Key off" means the line is absent or 0,
which is Centurion's state at all times.

Every check has an ON result (key set as in the conf file) and an OFF result (key 0 or absent). Run the OFF
column once on Centurion's dev realm or on Eternity with the key removed: it must match today's behaviour.

Characters used below: A = the caster, B = a second player character (other account or a bot), both level 60
unless stated. `.list auras` on a target shows its auras by id.

## C1. Dispel with nothing to remove - `Eternity.Rules.DispelWithoutTarget`

| # | who does what | ON | OFF |
|---|---|---|---|
| 1.1 | Priest A casts Dispel Magic (527) on friendly B who has no magic debuff | cast goes off: mana spent, global cooldown starts, no error, nothing removed | red error "Nothing to dispel", no mana, no cooldown |
| 1.2 | Shaman A casts Purge (370) on a hostile creature with no buffs | goes off, mana and cooldown | "Nothing to dispel" |
| 1.3 | Mage A casts Remove Lesser Curse (475) on himself with no curse; paladin Cleanse (4987) / Purify (1152); druid Remove Curse (2782) / Cure Poison (8946); shaman Cure Poison (526), Cure Disease (2870) | each goes off | each refuses |
| 1.4 | Priest A casts Dispel Magic on B who HAS a magic debuff (mage B2 puts Frost Nova on him) | debuff removed as before | same |
| 1.5 | In a sanctuary (a capital city inn area flagged sanctuary, or Dalaran), shaman A casts Purge on a hostile-faction player who is not his duel partner | still refused "Nothing to dispel" (the sanctuary rule is kept) | refused |
| 1.6 | A creature that dispels (any mob with a dispel in its script) fights A while A has no buffs | the creature does not waste casts: the rule is for player-controlled casters only | same |

## C2. Vanish under Faerie Fire - `Eternity.Rules.VanishIgnoresFaerieFire` (0 / 1 / 2)

The owner has not yet said what Forever shows; value 1 is the plainest reading. Druid D casts Faerie Fire (770)
on rogue R, who is out of stealth.

| # | who does what | value 1 | value 2 | value 0 (off) |
|---|---|---|---|---|
| 2.1 | R casts Vanish (1856) | R disappears from D's screen; `.list auras` on R shows Vanish 11327 (or 11329 for rank 2) and Faerie Fire 770 both present; NO Stealth aura (1784-1787), no stealth action bar; combat and target dropped. After 10 sec R is visible again | as value 1, plus the Stealth aura and the stealth bar; Cheap Shot / Ambush usable. When the Vanish aura ends (10 sec) with Faerie Fire still on, Stealth drops within about half a second | R stays visible; neither 11327 nor Stealth on him (combat and roots are still cleared) |
| 2.2 | R (Faerie Fire on, not vanished) presses Stealth | fails, as today | fails, as today | fails |
| 2.3 | During the 10 sec of 2.1 R presses Stealth | fails | works while the Vanish aura lasts, then drops with it | n/a |
| 2.4 | D recasts Faerie Fire on R while R is vanished (needs D to still have R targeted, or use `.cast 770` from a GM with R targeted) | Vanish aura 11327 stays | 11327 and Stealth stay | n/a |
| 2.5 | Druid R2 in cat form with Faerie Fire on him presses Prowl; night elf with Faerie Fire presses Shadowmeld | both fail | both fail | both fail |
| 2.6 | Hunter H puts Flare (1543) under R; R casts Vanish inside it (no Faerie Fire) | R stays visible: Flare still blocks | same | same |
| 2.7 | R with no Faerie Fire casts Vanish | normal Vanish with Stealth, as today | same | same |

## C3. Diminishing returns from the table - `Eternity.Rules.DiminishingFromTable`

Needs table `eternity_spell_diminish` in `eternityworld` (131 rows). At start-up with the key on, the log shows
`>> Loaded 131 Eternity diminishing group overrides`; with the key off that line is absent and the table is not
queried. Durations below are against a PLAYER target B unless stated (most groups only diminish on players;
the stun groups and Distract also diminish on creatures). "Next within 15 sec" means cast after the first
effect ended and less than 15 sec later.

| # | who does what | ON | OFF |
|---|---|---|---|
| 3.1 | B is a druid. Mage polymorphs B (118); when it ends B shifts to cat form and a second druid casts Hibernate (2637) on him within 15 sec | Hibernate lasts half its duration (both are Forever's "Mez") | full duration (Hibernate is its own "sleep" group in the core) |
| 3.2 | Hunter's Entrapment (19185) roots B, then mage's Frostbite (12494) roots B within 15 sec | Frostbite half duration (both "Root (proc)") | full (Entrapment has its own group) |
| 3.3 | Priest casts Silence (15487) on B three times, each within 15 sec of the last ending | 1st, 2nd and 3rd all last the FULL 5 sec; 4th: "Immune" | 5 sec, 2.5 sec, 1.25 sec, then immune |
| 3.4 | Rogue Cheap Shot (1833) on B, then paladin Hammer of Justice (853) on B within 15 sec | Hammer of Justice half duration (both "Stun") | check and record: the core decides by class masks, which the conversion re-pointed |
| 3.5 | Rogue Kidney Shot (408) on B right after a Cheap Shot | Kidney Shot full duration (own group) | full |
| 3.6 | Rogue Gouge (1776) on B, then mage Polymorph on B within 15 sec | Polymorph half (both "Mez") | half (both "disorient" in the core) |
| 3.7 | Warlock Fear (5782) then priest Psychic Scream (8122) on B | Scream half (both "Fear") | half |
| 3.8 | Rogue casts Distract (1725) on a neutral out-of-combat creature four times; reset the cooldown between casts with `.cooldown`, each cast within 15 sec of the previous Distract debuff ending | 1st-3rd: creature turns for 10 sec each time; 4th: "Immune", creature does not turn | turns every time |
| 3.9 | Any pair in one group: wait more than 15 sec after the first ends, then cast the second | full duration again | same |
| 3.10 | A spell NOT in the table (Blind 2094, Hammer of Wrath, any creature stun) | behaves as with the key off | - |

If a group's third application should already be immune on Forever (the task text said "immune at the third
application"; the client table says ImmunityStacks = 3, read here as "immune once three applications are
counted", the same full / half / quarter / immune ladder the core has), change `immune_at` to 2 in the table
and restart: no code change is needed.

## C4. Lower trigger chance from outgrown ranks - `Eternity.Rules.LowRankProcPenaltyPct`

The real size is unknown. To make the check exact, test with the key at 100 (an outgrown rank then never
triggers), then set it back.

| # | who does what | ON, key = 100 | OFF (0) |
|---|---|---|---|
| 4.1 | Level 60 mage with Arcane Concentration 5/5 (12577), in combat with a target dummy, casts Frostbolt rank 1 (116, learned at 4) 100 times | Clearcasting (12536) never appears | appears about 10 times |
| 4.2 | Same mage casts his highest Frostbolt rank 100 times | Clearcasting about 10 times (the best available rank is never penalised) | about 10 times |
| 4.3 | Level 60 mage with Frostbite 3/3 (12497) casts Frostbolt rank 1 at a creature 60 times | Frostbite root (12494) never lands | lands at the talent's chance |
| 4.4 | Level 60 hunter with Improved Wing Clip 3/3 (1400049) uses Wing Clip rank 1 (2974) 40 times | the root (19229) never lands | lands at the talent's chance |
| 4.5 | Same hunter uses Wing Clip rank 3 (14268) | root lands at the talent's chance | same |
| 4.6 | `.levelup` a mage to exactly 16 (rank 1 Frostbolt is 12 levels below: not "more than 12") and repeat 4.1 | Clearcasting appears normally | normally |
| 4.7 | Fingers of Frost 2/2 (1400107): repeat 4.3 watching for Fingers of Frost (400669) | never from rank 1 Frostbolt | at the talent's chance. If it never appears even with the key off, the talent has no handler yet (it is two dummy auras): note it for the script pass |

With the key at its shipped value 50 the low-rank chance is halved: 4.1 gives about 5 in 100.

## C5. Clearcasting - `Eternity.Rules.ClearcastingForever`

| # | who does what | ON | OFF |
|---|---|---|---|
| 5.1 | Mage with Arcane Concentration 5/5, OUT of combat, casts Arcane Explosion (highest rank) at a critter or a target dummy that does not put him in combat, 100 times | Clearcasting never appears: every cast started out of combat | about 10 times |
| 5.2 | Same mage pulls a creature with Frostbolt from out of combat (20 pulls, drop combat between) | the opening Frostbolt never gives Clearcasting; the following casts can | the opener can |
| 5.3 | Same mage, in combat, Arcane Explosion hitting 8-10 creatures at once, 50 casts | about 5 Clearcasting (one 10% roll per cast) | about 30 (one roll per creature hit: 1 - 0.9^10 = 65% per cast) |
| 5.4 | Mage with Missile Barrage (400588) and both Clearcasting (12536) and Missile Barrage (400589) up casts Arcane Missiles | Clearcasting is still on him afterwards | Clearcasting is used up by the Arcane Missiles |
| 5.5 | Mage with Clearcasting only (no Missile Barrage buff) casts Arcane Missiles | Clearcasting used up | used up |
| 5.6 | Druid with Omen of Clarity (16864) casts Mark of the Wild on himself out of combat 100 times | Clearcasting (16870) never appears | can appear |
| 5.7 | Shaman with Elemental Focus (16164), in combat, crits with Lightning Bolt | Clearcasting (16246) appears as before | same |

Known limit: Blizzard's damage is a periodic area aura here, not a cast per tick, so 5.3's "one roll per
cast" does not cover it (each creature's tick still rolls); it does respect "not out of combat".

## C6. Pet stunned while a new one is summoned - `Eternity.Rules.StunPetWhileSummoning`

| # | who does what | ON | OFF |
|---|---|---|---|
| 6.1 | Warlock with an Imp out starts casting Summon Voidwalker (697) | the Imp is stunned at once ("Summoning Disorientation", 32752, 5 sec); the summon then replaces it as usual | Imp not stunned |
| 6.2 | The warlock cancels the cast after 1 sec | the Imp stays stunned for the rest of the 5 sec (stock behaviour of the spell) | - |
| 6.3 | Warlock with no pet summons one; a hunter uses Call Pet | no stun, nothing changes | - |

## Centurion must be unchanged

On Centurion (keys absent) spot-check 1.1 (refused), 2.1 (rogue stays visible), 3.3 (5 / 2.5 / 1.25 sec),
5.3 and 6.1 OFF columns, and confirm the start-up log has no `Eternity diminishing` line and no error about
`eternity_spell_diminish`.
