# Eternity aura stacking audit

Compared the Eternity world data on 2026-12-28 with ForeverCore
`54d0dfb7a9`, its base groups, five world updates and the local Forever
DB2 index. The starting server was `f72c78137855`. The Spell.dbc SHA-256 was
`324929062ea6f4e4dfd3c584a3857b9c1348013a7a0852c38514401fe71e59df`.

## Findings

Both cores check exclusive groups **before** the different-caster flag and
the non-area periodic fallback. A caster refreshing their own spell still
uses the existing aura. Different casters had six periodic spells blocked
by inherited rules, including 35 spell IDs with ranks.

| Aura | First ID | IDs | Old group |
| --- | ---: | ---: | ---: |
| Renew | 139 | 10 | 1131 |
| Rejuvenation | 774 | 11 | 1144 |
| Regrowth | 8936 | 9 | 1169 |
| Other Rejuvenation | 8070 | 1 | 1167 |
| Viper Sting | 3034 | 3 | 1159 |
| Cadaver Worms | 16143 | 1 | 50002 |

The SQL retires 58 conflicting rules and imports 138 groups using Eternity's
first ranks. Seven camp groups already matched. It preserves realm food buffs
and the separate per-warlock Bane rule. It also corrects rank priority,
blessings, judgements, armor reductions, attack slows, scrolls, flasks,
elixirs, foods, totem effects and other class buffs. Group 1400920 compares
each stat separately. Earlier exclusive groups still take priority.

The offline comparison found 5,546 differing pairs of first spell IDs before
the migration and zero afterward. This includes self-pairs and all combinations
within large consumable groups. It measures cross-caster group decisions,
not a count of distinct spells or an in-game result. The comparison covers
19,991 shared roots from 65,290 realm records, using talent and SQL chains.
Only spell IDs present on Eternity can be assigned. Forever's Well Fed
1283082 and 1302064 are absent, as are 11 base group members without a
Forever Classic name. Every installed spell named Well Fed was already grouped.
The inherited rank chain starting at 409521 and its group 1240 have no
corresponding realm spell. They are outside the active comparison.

## Server behavior to verify in game

With `Eternity.Rules.ForeverClasses = 1`, check these after a separately
authorized build and application of `eternity_aura_stacking.sql` to
`eternityworld` after the class and item imports, before server startup.
The SQL and code belong together. In particular the server takes over
one blessing per paladin from group 1010. No client data change is required.

- Have two healers apply each HoT, at equal and different ranks. Check two
  casters in the combat log and refresh one. Only that caster's timer should
  reset. Regrowth should still land its direct heal.
- Repeat with Viper Sting, Cadaver Worms, Shadow Word: Pain and Corruption.
  Switching stings replaces only that hunter's sting. One warlock can keep a
  Bane and a Curse. Two Banes from that warlock replace each other.
- Check Vicious Maul (1245164) from two attackers. The percent damage rule
  still excludes area targeting. Forever's weapon-percent periodic aura has
  no matching realm effect. Wrath aura 70 means extra attacks.
- Check Power Word: Shield, Sunder versus Expose Armor and Demoralizing
  Shout versus Roar. A weaker effect should bounce. Ties favor more effects.
  Check Sunder still builds its stacks and one paladin can replace their own
  blessing. Two paladins can keep different blessings. The latest Judgement
  of Light replaces Light across ranks and casters, independently of Wisdom.
- Use two stat scrolls and an overlapping multi-stat elixir. Check actual
  stat changes, including removal of the strongest bonus. Mark of the Wild
  stays up and only one flask and one food buff remain. Arcane Might should
  leave Arcane Intellect up. Find Treasure stays beside the selected tracker.
- Check unchained timed buff ranks from one caster. Ritual Dagger's stat
  and Power Overwhelming's linked cost reduction stay fixed as stacks grow.
  Prayer of Mending already divides out jump stacks in the priest script.
- Repeat representative checks on Centurion with the option off. Its rules,
  tracking setting and spell groups should remain unchanged.

## Scope and reproduction

The raw separate-caster bit differed on only Emerald Communion among 10,739
matching aura records. Keep its intentional council damage-sharing links.
The active Reckoning script uses 1326084, independent of Wrath's 20178.
Saber Slash and Trail Snack place their periodic effects on linked spells
1410081 and 1520022. Focal Blast uses a periodic line attack from 1241501
instead of a periodic debuff on 1241514. These conversion choices were left
intact. This audit does not compare encounter timing or unrelated spell tuning.

For a read-only replay, put the server's Spell.dbc and Talent.dbc beside
these numeric, tab-separated query results without headings in SNAPSHOT.

| File | Query on eternityworld |
| --- | --- |
| groups | `SELECT id, spell_id FROM spell_group` |
| rules | `SELECT group_id, stack_rule FROM spell_group_stack_rules` |
| ranks.tsv | `SELECT first_spell_id, spell_id, s.rank FROM spell_ranks s` |

Run from the server repository with the trusted local ForeverCore source,
database dumps and unpacked DB2 index. The test runs SQL on in-memory SQLite
tables and checks that applying it twice produces the same rows. It does
not run worldserver or replace the gameplay checks.

```powershell
python centurion/eternity/tools/qa/check_aura_stacking.py SNAPSHOT ../ForeverCore ../../data/forever-db2/index
```
