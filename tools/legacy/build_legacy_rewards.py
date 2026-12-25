"""The rewards of the Legacy reward track: Forever's four, at Forever's 15, 25, 40 and 55 Legacy Points.

  build_legacy_rewards.py --dbc <dir> --out-dbc <dir> [--out-sql <dir>]

--dbc holds the target's own Spell, Item, ItemDisplayInfo, CreatureDisplayInfo and CreatureModelData; run it
once on the server's files and once on the client's. Rows are only added; rows of an earlier run are replaced.
Run it AFTER build_legacy_data.py (that one refuses files that already carry its rows).
The art is made by clientedits/mados/build_legacy_art.py.
"""
import argparse, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'blood_beneath_arena'))
from dbcrow import DBC  # noqa: E402

MOUNT, CUB, CONJURE, FAIR_GAME, SHOT, HIT, SCORE, QUITTER = range(96140, 96148)
I_HOLSTER, I_CUB, I_TABARD, I_REINS, I_RIFLE = range(96201, 96206)
C_CUB, C_MOUNT = 96211, 96212
D_CUB, D_MOUNT = 40301, 40302               # CreatureDisplayInfo
M_MOUNT = 4301                              # CreatureModelData
D_TABARD = 991201                           # ItemDisplayInfo
D_RIFLE, D_CUB_ITEM, D_REINS_ITEM = 3699, 59467, 59466     # stock displays
WILEY = 6791
# reward id, points, item, quest (Forever's quest ids), title
REWARDS = [(1, 15, I_HOLSTER, 96339, 'Replica Ironforge Air Rifle'), (2, 25, I_CUB, 96340, 'Spectral Bear Cub'),
           (3, 40, I_TABARD, 96341, 'Spectral Bear Tabard'), (4, 55, I_REINS, 96342, 'Reins of the Spectral Bear')]

# Spell.dbc fields
ATTR, ATTR_EX, ATTR_EX2, ATTR_EX3, CAST, DURATION, RANGE, SPEED = 4, 5, 6, 7, 28, 40, 46, 47
EFFECT, DIE, BP, TARGET_A, AURA, ITEM_TYPE, MISC, TRIGGER = 71, 74, 80, 86, 95, 107, 110, 116
VISUAL, ICON, NAME, DESC, TOOLTIP = 131, 133, 136, 170, 187
NOT_CANCELABLE, DEBUFF = 0x80000000, 0x04000000
NO_THREAT, NO_AGGRO, ALWAYS_HIT = 0x400, 0x20000, 0x40000
SELF, ANY_UNIT = 1, 25
TWO_SECONDS = 5                                 # SpellCastTimes
FOREVER_LONG, SEC_2_5, SEC_40 = 21, 66, 64                  # SpellDuration
IC_RIFLE, IC_SHOT, IC_BEAR = 2926, 538, 3895                # SpellIcon


def unsigned(v):
    return v - (1 << 32) if v >= 1 << 31 else v


def fresh(dbc, ids):
    """Drop what an earlier run added, so the result is the same each time."""
    before = dbc.n
    dbc.recs = [r for r in dbc.recs if struct.unpack_from('<I', r, 0)[0] not in ids]
    dbc.n = len(dbc.recs)
    return before - dbc.n


def spells(path_in, path_out):
    d = DBC(path_in)
    if d.f != 234:
        raise SystemExit('unexpected Spell.dbc')
    fresh(d, set(range(96140, 96148)))

    def add(src, new, name, desc='', tip='', **k):
        ints = {ATTR_EX2: 0}
        for f, v in k.pop('ints', {}).items():
            ints[f] = unsigned(v)
        d.append(src, new, ints=ints, strings={NAME: name, DESC: desc, TOOLTIP: tip})

    dummy = lambda n=1: {**{EFFECT + i: 6 for i in range(n)}, **{AURA + i: 4 for i in range(n)},     # noqa: E731
                         **{TARGET_A + i: SELF for i in range(n)}, **{DIE + i: 1 for i in range(n)},
                         **{BP + i: -1 for i in range(n)}, VISUAL: 0, ATTR: 0, ATTR_EX: 0, 9: 0, 10: 0}
    add(54753, MOUNT, 'Spectral Bear', 'Calls or dismisses a ghostly bear you can ride. This is a very fast mount.',
        'Increases speed by $s2%.', ints={MISC: C_MOUNT, ICON: IC_BEAR})
    add(61855, CUB, 'Spectral Bear Cub', 'Right Click to summon and dismiss your spectral bear cub.', ints={MISC: C_CUB})
    add(67538, CONJURE, 'Conjure Rifle', 'Takes the air rifle out of its holster for a friendly shootout.',
        ints={EFFECT: 24, DIE: 1, BP: 0, ITEM_TYPE: I_RIFLE, TARGET_A: SELF, CAST: TWO_SECONDS, ICON: IC_RIFLE})
    add(65582, FAIR_GAME, 'Fair Game!', '', 'Others with a Replica Ironforge Air Rifle can shoot you.',
        ints={**dummy(), ATTR: NOT_CANCELABLE, DURATION: FOREVER_LONG, ICON: IC_RIFLE})
    add(67538, SHOT, 'BB Shot', 'Fires straight ahead. Stuns the first player hit who also has a Replica Ironforge Air Rifle equipped.',
        ints={EFFECT: 3, DIE: 1, BP: 0, ITEM_TYPE: 0, TARGET_A: SELF, CAST: TWO_SECONDS, VISUAL: 0, ICON: IC_SHOT})
    add(67532, HIT, 'BB Shot', '', 'Hit by an air rifle!',
        ints={EFFECT: 6, AURA: 12, DIE: 1, BP: 0, TARGET_A: ANY_UNIT, TRIGGER: 0, DURATION: SEC_2_5, ICON: IC_SHOT,
              ATTR: DEBUFF, ATTR_EX: NO_THREAT, ATTR_EX3: NO_AGGRO | ALWAYS_HIT,
              RANGE: 6, SPEED: 0})                  # Forever's; the stock row has a 5 yard minimum
    add(65582, SCORE, 'Air Rifle Score', '', 'You are in an air rifle shootout. Your score is told after every hit.',
        ints={**dummy(2), DURATION: FOREVER_LONG, ICON: IC_RIFLE})
    add(65582, QUITTER, 'Quitter', '', 'You just left an air rifle shootout and cannot fire an air rifle.',
        ints={**dummy(), ATTR: NOT_CANCELABLE | DEBUFF, DURATION: SEC_40, ICON: IC_RIFLE})
    d.save(path_out)


def displays(src, out):
    d = DBC(os.path.join(src, 'CreatureModelData.dbc'))
    fresh(d, {M_MOUNT})
    d.append(2975, M_MOUNT, strings={2: 'Creature\\SpectralBearMount\\SpectralBearMount.mdx'})
    d.save(os.path.join(out, 'CreatureModelData.dbc'))

    d = DBC(os.path.join(src, 'CreatureDisplayInfo.dbc'))
    fresh(d, {D_CUB, D_MOUNT})
    d.append(16189, D_CUB, ints={5: 102}, floats={4: 0.25})             # Forever: quarter size, 40% opaque
    d.append(27567, D_MOUNT, ints={1: M_MOUNT, 5: 255, 6: 0}, floats={4: 1.0}, strings={7: 'SpectralBearMountSaddle'})
    d.save(os.path.join(out, 'CreatureDisplayInfo.dbc'))

    d = DBC(os.path.join(src, 'ItemDisplayInfo.dbc'))
    fresh(d, {D_TABARD})
    for need in (D_RIFLE, D_CUB_ITEM, D_REINS_ITEM):
        if d.row(need) is None:
            raise SystemExit('ItemDisplayInfo %d missing' % need)
    d.append(32026, D_TABARD, strings={5: 'INV_Tabard_Legacy_SpectralBear', 18: 'Tabard_Legacy_SpectralBear_Chest_TU',
                                       19: 'Tabard_Legacy_SpectralBear_Chest_TL'})
    d.save(os.path.join(out, 'ItemDisplayInfo.dbc'))

    d = DBC(os.path.join(src, 'Item.dbc'))      # id, class, subclass, sound, material, display, inventory type, sheath
    fresh(d, set(range(96201, 96206)))
    for i, cls, sub, mat, disp, inv in ((I_HOLSTER, 15, 4, 1, D_RIFLE, 0), (I_CUB, 15, 2, -1, D_CUB_ITEM, 0),
                                        (I_TABARD, 4, 0, 7, D_TABARD, 19), (I_REINS, 15, 5, -1, D_REINS_ITEM, 0),
                                        (I_RIFLE, 15, 4, 1, D_RIFLE, 26)):
        d.append(43599, i, ints={1: cls, 2: sub, 3: -1, 4: mat, 5: disp, 6: inv, 7: 0})
    d.save(os.path.join(out, 'Item.dbc'))


def q(v):
    return str(v) if isinstance(v, (int, float)) else "'" + v.replace("'", "''") + "'"


def sql():
    out = ["-- Legacy reward track: Forever's four rewards, handed out as quests by Innkeeper Wiley in Ratchet.",
           '-- Built by tools/legacy/build_legacy_rewards.py. Run after 01_world_legacy.sql (which empties legacy_track_reward).',
           '-- World database. Safe to run again.']

    def ids(rows):
        return ', '.join(str(r) for r in rows)

    def ins(table, rows):
        cols = list(rows[0])
        out.append('INSERT INTO `%s` (%s) VALUES' % (table, ', '.join('`%s`' % c for c in cols)))
        out.append(',\n'.join('(' + ', '.join(q(r[c]) for c in cols) + ')' for r in rows) + ';')

    base = dict(entry=0, **{'class': 15}, subclass=0, SoundOverrideSubclass=-1, name='', displayid=0, Quality=3, Flags=0,
                BuyCount=1, InventoryType=0, AllowableClass=-1, AllowableRace=-1, ItemLevel=1, RequiredLevel=0,
                RequiredSkill=0, RequiredSkillRank=0, maxcount=0, stackable=1, spellid_1=0, spelltrigger_1=0,
                spellcharges_1=0, spellcooldown_1=-1, spellcategorycooldown_1=-1, spellid_2=0, spelltrigger_2=0,
                spellcooldown_2=-1, spellcategorycooldown_2=-1, bonding=1, description='', Material=-1, BagFamily=0,
                duration=0, flagsCustom=0)
    rifle = 'Built to scale, with a sundial in the stock and a scorekeeper that never blinks.'
    items = [
        dict(base, entry=I_HOLSTER, subclass=4, name='Holstered Replica Ironforge Air Rifle', displayid=D_RIFLE, maxcount=1,
             spellid_1=CONJURE, spellcooldown_1=10000, description=rifle, Material=1),
        dict(base, entry=I_CUB, subclass=2, name='Spectral Bear Cub', displayid=D_CUB_ITEM, Flags=64, spellid_1=55884,
             spellcharges_1=-1, spellid_2=CUB, spelltrigger_2=6, BagFamily=4096,
             description='Teaches you how to summon this companion.'),
        dict(base, **{'class': 4}) | dict(entry=I_TABARD, name='Spectral Bear Tabard', displayid=D_TABARD, InventoryType=19,
                                          maxcount=1, Material=7),
        dict(base, entry=I_REINS, subclass=5, name='Reins of the Spectral Bear', displayid=D_REINS_ITEM, Quality=4, Flags=64,
             RequiredLevel=60, RequiredSkill=762, RequiredSkillRank=150, spellid_1=55884, spellcharges_1=-1,
             spellid_2=MOUNT, spelltrigger_2=6, description='Teaches you how to summon this mount.  This is a very fast mount.'),
        # out of the holster for an hour of real time, conjured
        dict(base, entry=I_RIFLE, subclass=4, name='Replica Ironforge Air Rifle', displayid=D_RIFLE,
             Flags=0x100C2,     # Forever's: conjured, no wait after equipping, lasts an hour of real time
             InventoryType=26,
             maxcount=1, spellid_1=FAIR_GAME, spelltrigger_1=1, spellid_2=SHOT, spelltrigger_2=0, spellcooldown_2=3000,
             description=rifle, Material=1, duration=3600, flagsCustom=1),
    ]
    out.append('DELETE FROM `item_template` WHERE `entry` IN (%s);' % ids(i['entry'] for i in items))
    ins('item_template', items)

    creature = dict(entry=0, modelid1=0, name='', minlevel=1, maxlevel=1, faction=35, speed_walk=1, speed_run=1.14286, scale=1,
                    BaseAttackTime=2000, RangeAttackTime=2000, unit_class=1, unit_flags2=2048, type=1, flags_extra=0)
    out.append('DELETE FROM `creature_template` WHERE `entry` IN (%d, %d);' % (C_CUB, C_MOUNT))
    ins('creature_template', [dict(creature, entry=C_CUB, modelid1=D_CUB, name='Spectral Bear Cub', faction=188, type=12, flags_extra=64),
                              dict(creature, entry=C_MOUNT, modelid1=D_MOUNT, name='Spectral Bear')])
    out.append('DELETE FROM `creature_model_info` WHERE `DisplayID` IN (%d, %d);' % (D_CUB, D_MOUNT))
    ins('creature_model_info', [dict(DisplayID=D_CUB, BoundingRadius=0.3, CombatReach=0.5, Gender=2, DisplayID_Other_Gender=0),
                                dict(DisplayID=D_MOUNT, BoundingRadius=0.6, CombatReach=1.5, Gender=2, DisplayID_Other_Gender=0)])

    quests = [r[3] for r in REWARDS]
    out.append('DELETE FROM `quest_template` WHERE `ID` IN (%s);' % ids(quests))
    # Accept, then hand in: the points are checked when the quest is taken. A one-step (auto-complete) quest
    # would not be safe, the core does not test its conditions when the reward is taken.
    ins('quest_template', [dict(
        ID=quest, QuestType=2, QuestLevel=-1, MinLevel=1, QuestSortID=17, RewardItem1=item, RewardAmount1=1,
        LogTitle='Legacy Reward: ' + title,
        LogDescription='Collect your reward from Innkeeper Wiley in Ratchet.',
        QuestDescription="Word of what you and yours have done gets around, $N, even as far as Ratchet. "
                         "Someone who wished to stay unnamed left this with me for a hero with %d Legacy Points." % points,
        AreaDescription='', QuestCompletionLog='Return to Innkeeper Wiley in Ratchet.')
        for _, points, item, quest, title in REWARDS])
    out.append('DELETE FROM `quest_offer_reward` WHERE `ID` IN (%s);' % ids(quests))
    ins('quest_offer_reward', [dict(ID=x, Emote1=1, RewardText='Here you are, $N. You have earned it.') for x in quests])
    for table in ('creature_queststarter', 'creature_questender'):
        out.append('DELETE FROM `%s` WHERE `quest` IN (%s);' % (table, ids(quests)))
        ins(table, [dict(id=WILEY, quest=x) for x in quests])

    out.append('DELETE FROM `conditions` WHERE `SourceTypeOrReferenceId` = 19 AND `SourceEntry` IN (%s);' % ids(quests))
    ins('conditions', [dict(SourceTypeOrReferenceId=19, SourceGroup=0, SourceEntry=quest, SourceId=0, ElseGroup=0,
                            ConditionTypeOrReference=27, ConditionTarget=0, ConditionValue1=1, ConditionValue2=3, ConditionValue3=0,
                            NegativeCondition=0, ErrorType=0, ErrorTextId=0, ScriptName='condition_legacy_reward',
                            Comment='Legacy Reward: %s - %d Legacy Points' % (title, points))
                       for _, points, _, quest, title in REWARDS])

    out.append("ALTER TABLE `legacy_track_reward` MODIFY `kind` TINYINT UNSIGNED NOT NULL "
               "COMMENT '1 item, 2 title, 3 spell, 4 gold, 5 honor, 6 quest (param1 item shown, param2 quest)';")
    out.append('DELETE FROM `legacy_track_reward` WHERE `id` IN (%s);' % ids(r[0] for r in REWARDS))
    ins('legacy_track_reward', [dict(id=i, level=points, kind=6, param1=item, param2=quest, scope=1, comment=title)
                                for i, points, item, quest, title in REWARDS])
    scripts = [(SHOT, 'spell_legacy_bb_shot'), (FAIR_GAME, 'spell_legacy_fair_game')]
    out.append('DELETE FROM `spell_script_names` WHERE `spell_id` IN (%s);' % ids(s[0] for s in scripts))
    ins('spell_script_names', [dict(spell_id=a, ScriptName=b) for a, b in scripts])
    return '\n'.join(out) + '\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dbc', required=True)
    ap.add_argument('--out-dbc', required=True)
    ap.add_argument('--out-sql')
    a = ap.parse_args()
    if os.path.abspath(a.dbc) == os.path.abspath(a.out_dbc):
        raise SystemExit('the output directory must not be the source directory')
    os.makedirs(a.out_dbc, exist_ok=True)
    spells(os.path.join(a.dbc, 'Spell.dbc'), os.path.join(a.out_dbc, 'Spell.dbc'))
    displays(a.dbc, a.out_dbc)
    if a.out_sql:
        os.makedirs(a.out_sql, exist_ok=True)
        open(os.path.join(a.out_sql, '03_world_legacy_rewards.sql'), 'w', encoding='utf8', newline='\n').write(sql())


if __name__ == '__main__':
    main()
