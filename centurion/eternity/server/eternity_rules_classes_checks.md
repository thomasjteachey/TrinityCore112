# Eternity: Forever's classes in server code, what to check after the build

Code: `src/server/game/Eternity/EternityClassRules.{h,cpp}`, `src/server/scripts/Spells/spell_eternity_*.cpp`.
Conf: `eternity_rules_classes.conf` (this folder), appended to tc-eternity's `worldserver.conf` only.
Data: `python build_sql.py --code` (tools) so `eternity_world.sql` also binds the scripts; without `--code` the
bindings are only in `eternity_world_code.sql`.

Nothing here has run on a server yet. Every file was compiled with the real build's flags; no line was played.

## Centurion must not change

Centurion's conf has none of the keys, so each of these must behave as before the build:

| Check on Centurion | Expect |
|---|---|
| Server log at start | no line that starts `>> Eternity:` and no `eternity_spell_` error |
| A wrapped spell (cast a class spell that Centurion wraps) | still wrapped |
| Pick-one capstone tier | still one of the two |
| Starfire | still snares as before |
| Druid enters Cat Form with tracking off | Track Humanoids (2598) still activates automatically |
| Healing Touch under attack | no pushback |
| Freezing Trap out of combat | still does not start combat |

## Eternity, with the conf block

| Check | Expect |
|---|---|
| Server log at start | `>> Eternity:` lines for spell overrides, exclusive kinds, helper spells; no `eternity_spell_` error |
| Druid: learn Shifting Power and the capstone beside it | both can be learned (the pick-one rule is off) |
| Druid enters Cat Form with tracking off, both before and after learning Track Humanoids | Cat Form passive (3025) applies. Neither the server (2598) nor the client (5225) starts tracking |
| In Cat Form, cast Track Humanoids (5225), then leave and re-enter Cat Form | Tracking works when selected, ends on exit and stays off on re-entry |
| Warrior with Improved Slam: press Slam | the Improved Slam spell is cast (cast time and damage of the replacement) |
| Paladin with Exorcist: Exorcism on a non-undead | castable, as the replacement spell allows |
| Warlock: Metamorphosis up, press the replaced buttons | the demon-form spells are cast |
| Paladin: Seal of Righteousness then Seal of Command | the first seal drops |
| Warlock: Bane of Agony + Curse of Recklessness on one target | both stay; a second Bane replaces the first |
| Paladin: Blessing of Might on a friend, then Blessing of Protection on them | Might drops (one Blessing per Paladin) |
| Hunter: Aspect of the Falcon then Aspect of the Hawk | Falcon drops |
| Priest: Divine Spirit then Prayer of Spirit | they replace each other |
| Warrior with Lingering Rage 5/5: leave combat with rage | rage holds for the talent's time, then decays |
| Rogue / cat druid with Poised: full energy out of combat | the Poised buff appears; the next ability costs less; it drops in combat |
| Warlock with Improved Health Funnel: channel Health Funnel | health lost per second is 15% / 30% lower |
| Moonkin Form: Omen of Clarity | can trigger again after half its usual cooldown |
| Hunter with Humanoid Slaying: crit a humanoid | crit damage up by the talent's percent |
| Shaman casts Chain Heal on a target with their own Riptide | The direct heal receives +50% and Riptide continues ticking. Neither jump receives the bonus, even if that ally also has Riptide. |
| Another Shaman casts Chain Heal on that same target | The second Shaman's cast gets no bonus from the first Shaman's Riptide. |
| Space three allies in a line 10 yards apart, with the middle one at full health and no other jump candidates | Casting on the first can reach the last through the middle ally. An injured candidate takes priority over a full-health candidate. |
| Gain or lose healing power during Riptide | The next noncritical tick reflects the change. The 15-second effect ticks immediately and every 3 seconds. |
| Druid learns Feral Charge or logs in with the talent | Feral Combat lists both Feral Charge (1238122) and Feral Charge (Cat) (414924) |
| Cast Feral Charge (Cat) in Cat Form, then Feral Charge in Bear Form after cooldown | Cat leaps behind the target, Bear still immobilizes and interrupts |
| Switch to a spec without Feral Charge, switch back, then reset talents | both spells disappear, return together, then disappear again |
| Big heal under attack | pushback (key `Centurion.HealPushbackImmunity = 0`) |
| Freezing Trap | starts combat (key `Centurion.NoCombatTraps = 0`) |

A cast that is swapped for another spell is still shown by the client under the button that was pressed. If the client
shows the pressed spell as "not ready" after a swapped cast, that is the first thing to report.

The blessing and bane groups, Humanoid / Monster Slaying and Feral Charge (Cat) use data only.
The Feral Charge link comes from `eternity_code_extra.sql` in eternityworld. Stage the Feral Combat entry
with `tools/stage_feral_charge.py` separately from Eternity's server and published client SkillLineAbility.dbc.

## Per-class spell scripts

Each `spell_ety_*` script is bound in `eternity_spell_scripts_<class>.tsv`; what each one does is in the comment above
its class in `spell_eternity_<class>.cpp`. Check each by its tooltip: the script exists because the tooltip promises
something the spell's data alone cannot do.
