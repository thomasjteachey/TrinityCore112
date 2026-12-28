"""The hero's spells for a realm's and the client's Spell.dbc, after the others' (garrison_rows.py, base's add_rows.py); in any order:

    python3 hero_rows.py <folder with Spell.dbc> [<out folder>]

Every row is a copy of the Goblin Workshop's own spell (90216) in the same table with its own fields and words. Rows made before are
replaced, never doubled; the new file is written beside the old one and moved over it. The numbers in the words are those of
TanarisWarCamps.h, which is where they count: the spells ask the war for the hero's rank.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'garrison'))
import garrison_rows as G

ATTR, EX2, EX3, TARGETS, CAST, COOLDOWN, INTERRUPT, DURATION, RANGE, STACK = 4, 6, 7, 16, 28, 29, 31, 40, 46, 49
EFFECT, DIE, BASE, TARGET_A, TARGET_B, RADIUS, AURA, EVERY, MISC, MISC_B, TRIGGER = 71, 74, 80, 86, 89, 92, 95, 98, 110, 113, 116
VISUAL, ICON, NAME, TEXT, BUFF, GCD, DAMAGE_CLASS, SCHOOL = 131, 133, 136, 170, 187, 205, 213, 225
SELF, AURA_EFFECT, GROUND_AURA, DAMAGE, DUMMY = 1, 6, 27, 2, 3
MOUNTED, ABILITY = 0x01000000, 0x10

SPELLS = [
    (95550, 'Battle Cry', 'Your soldiers within 40 yards, and you, hit 25% harder for 10 sec. Second rank: 40%.', '$s1% more damage.',
     {ATTR: MOUNTED | ABILITY, COOLDOWN: 45000, DURATION: 1, EFFECT: AURA_EFFECT, DIE: 1, BASE: 24, TARGET_A: 22, TARGET_B: 30, RADIUS: 23, AURA: 79, MISC: 127, VISUAL: 246, ICON: 456, SCHOOL: 1}),
    (95551, 'War Banner', 'Plants a banner where you stand. For 15 sec your soldiers within 20 yards of it, and you, are healed for 2% of their health every second. Second rank: 3%.', 'Healed by the War Banner.',
     {ATTR: ABILITY, COOLDOWN: 60000, DURATION: 8, EFFECT: GROUND_AURA, DIE: 1, BASE: 1, TARGET_A: 18, TARGET_B: 31, RADIUS: 9, AURA: 20, EVERY: 1000, VISUAL: 6801, ICON: 1704, SCHOOL: 2}),
    (95552, 'Bombardment', 'Calls down five shells on the spot you point at, after 2 sec. of warning. They hit whoever stands within 12 yards of it, and buildings four times as hard. Second rank: more than half as hard again.', None,
     {ATTR: ABILITY, TARGETS: 0x40, COOLDOWN: 60000, DURATION: 35, RANGE: 14, EFFECT: GROUND_AURA, DIE: 1, BASE: 0, TARGET_A: 29, RADIUS: 32, AURA: 4, VISUAL: 10386, ICON: 3760, SCHOOL: 4}),
    (95553, 'Recall', 'Takes you and every soldier within 40 yards back to your Core. Do not move while you cast it.', None,
     {ATTR: ABILITY, CAST: 171, INTERRUPT: 1, COOLDOWN: 240000, EFFECT: DUMMY, TARGET_A: SELF, VISUAL: 220, ICON: 776, SCHOOL: 64}),
    (95554, 'Bombardment', 'A shell of the bombardment.', None,
     {ATTR: 0x100, EX2: 0x4, EX3: 0x20040000, TARGETS: 0x40, RANGE: 13, EFFECT: DAMAGE, DIE: 1, BASE: 0, TARGET_A: 87, TARGET_B: 16, RADIUS: 13, VISUAL: 2897, ICON: 3760, DAMAGE_CLASS: 1, SCHOOL: 4}),
    (95555, 'Hero', 'A little stronger with every level.', '$s1% more health, damage and healing.',
     {ATTR: 0x80000000, EX3: 0x100000, DURATION: 21, STACK: 5, ICON: 3361, SCHOOL: 1,
      EFFECT: AURA_EFFECT, DIE: 1, BASE: 3, TARGET_A: SELF, AURA: 133,
      EFFECT + 1: AURA_EFFECT, DIE + 1: 1, BASE + 1: 3, TARGET_A + 1: SELF, AURA + 1: 79, MISC + 1: 127,
      EFFECT + 2: AURA_EFFECT, DIE + 2: 1, BASE + 2: 3, TARGET_A + 2: SELF, AURA + 2: 136}),
]
# What the workshop's spell has and these do not, unless they say so: instant, no cooldown or duration, range self, no targets, nothing else.
PLAIN = {ATTR: 0, 5: 0, EX2: 0, EX3: 0, 8: 0, 9: 0, 10: 0, 11: 0, TARGETS: 0, CAST: 1, COOLDOWN: 0, 30: 0, INTERRUPT: 0, DURATION: 0, RANGE: 1, STACK: 0, VISUAL: 0, VISUAL + 1: 0,
         GCD: 0, GCD + 1: 0, DAMAGE_CLASS: 0, DAMAGE_CLASS + 1: 0, **{f + i: 0 for f in (EFFECT, DIE, BASE, TARGET_A, TARGET_B, RADIUS, AURA, EVERY, MISC, MISC_B, TRIGGER) for i in range(3)}}


def main(folder, out=None):
    rows, words = G.read(os.path.join(folder, 'Spell.dbc'), 234); like = next(r for r in rows if r[0] == 90216); new = []
    for id, name, text, buff, fields in SPELLS:
        row = list(like); row[0] = id
        for k, v in {**PLAIN, **fields}.items(): row[k] = v
        for k, t in ((NAME, name), (TEXT, text), (BUFF, buff)):
            row[k] = len(words) if t else 0
            if t: words += t.encode() + b'\0'
        new.append(row)
    G.write(os.path.join(out or folder, 'Spell.dbc'), rows, words, new, len(rows))


if __name__ == '__main__': main(*sys.argv[1:3])
