"""Build the Legacy system's data: DBC rows (client and server) and the world/characters SQL.

  python build_legacy_data.py --dbc <source dbc dir> --vendor-items <file> --out-dbc <dir> --out-sql <dir>

Input
  forever_legacy.json     ids, layout, names and criteria of Forever's Legacy trees and challenges (beside this file)
  <source dbc dir>        Spell.dbc, SpellIcon.dbc, Achievement.dbc, Achievement_Category.dbc and
                          Achievement_Criteria.dbc of the realm the rows are for, plus SkillLine.dbc and
                          SkillLineAbility.dbc (read only, to tell class spells from NPC ones) and
                          ItemDisplayInfo.dbc (read only, to prove the icon art exists). Never written to.
  --vendor-items          one item id per line: every item a vendor sells for gold on that realm
                          (SELECT DISTINCT v.item FROM npc_vendor v JOIN item_template i ON i.entry=v.item
                           WHERE v.ExtendedCost=0 AND i.BuyPrice>0). Decides which reagents Reagent Economy waives.

Output
  <out-dbc>/*.dbc         the five files with the new rows added
  <out-dbc>/README.md     what was added, the new icon rows
  <out-sql>/*.sql         tables and data, in the order to apply them

Run it again after the source files change; it refuses to run if one of its ids is already taken.
The perk numbers live in ONE place, the rank spells: the server reads them from the spell effects.
"""
import argparse, json, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'blood_beneath_arena'))
from dbcrow import DBC  # noqa: E402

LOC = 0xFF01FE          # the string-flags value stock rows carry after the 16 locale slots

# ---- id ranges (free on every realm's server files, checked 2026-12-24) -------------------------------
SPELL_BASE = 96000      # 96000-96199
ICON_BASE = 5200        # 5200-5299
CRITERIA_BASE = 31000   # 31000-31399

SPELL_PLACEHOLDER = SPELL_BASE          # "Unknown"
SPELL_DEDICATED_STUDY = SPELL_BASE + 110
SPELL_THRILL_HOT = SPELL_BASE + 111
SPELL_QUICK_BUFF = SPELL_BASE + 112
SPELL_REAGENT_CLASS = SPELL_BASE + 120  # + class id

# ---- spell field indices (3.3.5a Spell.dbc, 234 fields) ----------------------------------------------------
F_ATTR, F_ATTR_EX3, F_ATTR_EX6 = 4, 7, 10
F_TARGETS, F_CAST_TIME, F_RECOVERY, F_PROC_CHANCE, F_DURATION, F_RANGE, F_STACK = 16, 28, 29, 35, 40, 46, 49
F_REAGENT, F_REAGENT_COUNT, F_EQUIPPED_CLASS = 52, 60, 68
F_EFFECT, F_DIE, F_BP, F_TARGET_A, F_AURA, F_AMPLITUDE, F_MISC, F_EFF_CLASSMASK = 71, 74, 80, 86, 95, 98, 110, 122
F_ICON, F_NAME, F_RANK, F_DESC, F_TOOLTIP = 133, 136, 153, 170, 187
F_FAMILY, F_FAMILY_FLAGS, F_DMG_MULT, F_SCHOOL, F_BONUS_MULT = 208, 209, 216, 225, 229

ATTR_PASSIVE_HIDDEN = 0x40 | 0x80 | 0x100      # passive, not in the aura bar, not in the combat log (Forever's 448)
ATTR_EX3_NO_DONE_BONUS = 0x20000000
ATTR_EX3_DEATH_PERSISTENT = 0x00100000

EFFECT_DUMMY, EFFECT_APPLY_AURA = 3, 6
AURA_DUMMY, AURA_PERIODIC_HEAL, AURA_STEALTH_DETECT, AURA_PERIODIC_ENERGIZE = 4, 8, 17, 24
AURA_POWER_COST_PCT, AURA_SPEED_ALWAYS, AURA_REPUTATION_GAIN, AURA_NO_REAGENT, AURA_HONOR_GAIN = 72, 129, 156, 256, 281

# ---- the perks ---------------------------------------------------------------------------------------------
# node id -> perk. 'ranks': per rank a tuple of effect values (effect 1, effect 2). 'aura': per effect the aura
# the rank spell carries (dummy unless a stock aura does the whole job). 'apply': when the server puts the rank
# spell on the player as an aura: 0 never (a hook reads the number), 1 always, 2 outside battlegrounds,
# 3 only as a ghost. 'purchasable' 0: shown, never sold.
def pct(step, n):
    return [(step * r,) for r in range(1, n + 1)]

PERKS = {
    110290: dict(perk=1, ranks=pct(4, 5),
                 text="You are $s1% more likely to gain a point of skill whenever you use a profession, a secondary skill or a class craft."),
    110291: dict(perk=2, ranks=pct(20, 5),
                 text="Mining, gathering herbs and skinning turn up rare finds $s1% more often."),
    110289: dict(perk=3, ranks=pct(10, 5),
                 text="Each time you cook, there is a $s1% chance that one more portion comes out of the pan."),
    110286: dict(perk=4, ranks=pct(5, 2),
                 text="Vendors ask $s1% less gold for everything they sell."),
    110293: dict(perk=5, ranks=pct(25, 2),
                 text="With a lure on your fishing pole, each catch has a $s1% chance to bring in one more fish."),
    110284: dict(perk=6, ranks=[(3,)], dice=True,
                 text="Study the profession or secondary skill you are weakest in and gain 1 point of it. When both of your professions and all three secondary skills stand at 300, you find $s1 of one random elemental essence instead."),
    110301: dict(perk=7, ranks=[(4 * r, 4 * r) for r in range(1, 6)],
                 text="You build up rested experience $s1% faster and can store $s2% more of it."),
    110296: dict(perk=8, ranks=pct(1, 5),
                 text="Killing an enemy that is worth experience or honor restores $s1% of your maximum health and mana over $" + str(SPELL_THRILL_HOT) + "d. Does not work in dungeons, raids or battlegrounds."),
    110305: dict(perk=9, ranks=pct(5, 2), aura=(AURA_STEALTH_DETECT,), apply=2,
                 text="Adds ${$m1/5} to the level you count as when you try to spot stealthed enemies. Does not work in battlegrounds."),
    110298: dict(perk=10, ranks=[(9,), (8,), (7,), (6,), (5,)],
                 text="Your first talent point comes at level $s1 and you gain one every level after that. The total stays capped at 51."),
    110303: dict(perk=11, ranks=[(-5000,), (-10000,)],
                 text="Recently Bandaged wears off ${$m1/-1000} sec sooner on targets you bandage. Does not work in dungeons, raids or battlegrounds."),
    110300: dict(perk=12, ranks=[(50, 20)],
                 text="Flight masters charge you $s1% less, and your taxi mount flies $s2% faster."),
    110313: dict(perk=13, ranks=[(33,), (67,), (100,)],
                 text="The bonuses you get from eating food last $s1% longer."),
    110315: dict(perk=14, ranks=[(5, 60000), (10, 120000)], aura=(AURA_SPEED_ALWAYS, AURA_DUMMY), apply=3,
                 text="As a ghost you move $s1% faster. After you return to life, your helpful spells and abilities are free for ${$m2/60000} min, or until you enter combat."),
    110318: dict(perk=15, ranks=pct(8, 5),
                 text="Dying wears down your equipment $s1% less."),
    110319: dict(perk=16, ranks=pct(2, 5), aura=(AURA_HONOR_GAIN,), apply=1,
                 text="You earn $s1% more Honor Points."),
    110316: dict(perk=17, ranks=pct(50, 2),
                 text="The long-lasting class buffs you cast on a whole party or raid last $s1% longer."),
    110314: dict(perk=18, ranks=pct(2, 5), aura=(AURA_REPUTATION_GAIN,), apply=1,
                 text="You earn $s1% more reputation."),
    110309: dict(perk=19, ranks=[(1,)],
                 text="Your class spells no longer use up reagents that vendors sell."),
    # Forever-only: shown, never sold.
    110292: dict(perk=0, purchasable=0, spell_base=SPELL_BASE + 100, ranks=pct(5, 3),
                 text="When you hand in a crate to your faction's supply company, there is a $s1% chance that you earn double Merchant's Favor."),
    110304: dict(perk=0, purchasable=0, spell_base=SPELL_BASE + 105, ranks=[(8,), (17,), (25,)],
                 text="You can add features to your camp again $s1% sooner."),
}
PLACEHOLDER_TEXT = 'Nothing here yet.'
GATES = {110289: 5, 110286: 5, 110292: 5, 110293: 5, 110284: 10, 113508: 10, 113506: 10,
         110305: 5, 110298: 5, 110304: 5, 110303: 5, 110300: 10, 113511: 10, 113510: 10,
         110319: 5, 110316: 5, 110314: 5, 110309: 10, 113513: 10, 113512: 10}
TREE_NAMES = {1187: 'Professions', 1188: 'Adventure', 1189: 'Resourcefulness'}
NODE_FLAG_NEVER_PURCHASABLE = 2

# Dedicated Study's fallback when nothing is left to raise.
ESSENCES = [(7082, 'Essence of Air'), (7076, 'Essence of Earth'), (7078, 'Essence of Fire'), (7080, 'Essence of Water')]

# Gourmand covers every spell with the stock "food buff" attribute; these classic food buffs do not carry it.
FOOD_BUFFS = [18125, 18141, 18191, 18192, 18193, 18194, 18222, 22730, 25661, 46687]

# Permanence: the group versions of the long class buffs, found by name among the class's own spells.
PERMANENCE_NAMES = {
    6: ['Prayer of Fortitude', 'Prayer of Spirit', 'Prayer of Shadow Protection'],
    7: ['Gift of the Wild'],
    3: ['Arcane Brilliance', 'Dalaran Brilliance'],
    10: ['Greater Blessing of Might', 'Greater Blessing of Wisdom', 'Greater Blessing of Kings',
         'Greater Blessing of Sanctuary', 'Greater Blessing of Salvation', 'Greater Blessing of Light'],
}
FAMILY_CLASS = {3: 8, 4: 1, 5: 9, 6: 5, 7: 11, 8: 4, 9: 3, 10: 2, 11: 7}   # SpellFamilyName -> class id
CLASS_NAME = {1: 'Warrior', 2: 'Paladin', 3: 'Hunter', 4: 'Rogue', 5: 'Priest', 7: 'Shaman', 8: 'Mage', 9: 'Warlock', 11: 'Druid'}

# Forever icon names that 3.3.5 does not have -> stock 3.3.5 art used instead.
# Stand-ins from the 3.3.5 client; forever_icons.py replaces them with Forever's own afterwards.
ICON_MAP = {
    'classicon_warrior': 'inv_sword_27', 'classicon_paladin': 'inv_hammer_01', 'classicon_hunter': 'inv_weapon_bow_07',
    'classicon_rogue': 'inv_throwingknife_04', 'classicon_priest': 'inv_staff_30', 'classicon_shaman': 'inv_jewelry_talisman_04',
    'classicon_mage': 'inv_staff_13', 'classicon_warlock': 'spell_nature_drowsy', 'classicon_druid': 'inv_misc_monsterclaw_04',
    'inv_misc_basket_04': 'trade_fishing', 'achievement_guild_ridelikethewind': 'ability_mount_gryphon_01',
}
CLASS_TITLE = {1: 'Warrior', 2: 'Paladin', 3: 'Hunter', 4: 'Rogue', 5: 'Priest', 7: 'Shaman', 8: 'Mage', 9: 'Warlock', 11: 'Druid'}
SKILL_TITLE = {171: 'Alchemy', 164: 'Blacksmithing', 333: 'Enchanting', 202: 'Engineering', 165: 'Leatherworking', 197: 'Tailoring'}
REP_TITLE = {729: 'the Frostwolf Clan or the Stormpike Guard', 510: 'the Defilers or the League of Arathor',
             889: 'the Warsong Outriders or the Silverwing Sentinels'}
CHALLENGE_REWARD = 'Reward: %d Legacy Point%s'


def challenge_text(c):
    if c['kind'] == 'class_level':
        text = 'Bring a %s to level %d.' % (CLASS_TITLE[c['cls']], c['level'])
    elif c['kind'] == 'skill':
        text = 'Raise %s to %d.' % (SKILL_TITLE[c['skill']], c['value'])
    else:
        text = 'Become exalted with %s.' % REP_TITLE[c['factions'][0]]
    return text + (' Hardcore characters only.' if c['ruleset'] else '')


# Challenges Centurion cannot offer although their criteria type exists.
NOT_HERE = {62049: "Forever's own battleground factions (2798/2799) do not exist here",
            64029: "Forever's own battleground factions (2798/2799) do not exist here"}


def zero_row(dbc, new_id):
    if dbc.row(new_id) is not None:
        raise SystemExit('id %d already present in %s' % (new_id, dbc.path))
    if not hasattr(dbc, 'orig_n'):
        dbc.orig_n = dbc.n
        ids = list(dbc.ids())
        dbc.sorted_ids = ids == sorted(ids)
    r = bytearray(dbc.rs)
    struct.pack_into('<I', r, 0, new_id)
    dbc.recs.append(r)
    dbc.n += 1
    return r


def put(dbc, r, ints=None, floats=None, strings=None):
    for i, v in (ints or {}).items():
        struct.pack_into('<i' if v < 0 else '<I', r, i * 4, v)
    for i, v in (floats or {}).items():
        struct.pack_into('<f', r, i * 4, v)
    for i, v in (strings or {}).items():
        struct.pack_into('<I', r, i * 4, dbc.add_string(v))


def sql_str(s):
    return "'" + s.replace('\\', '\\\\').replace("'", "''") + "'"


class Builder:
    def __init__(self, a):
        self.a = a
        self.data = json.load(open(os.path.join(HERE, 'forever_legacy.json'), encoding='utf8'))
        src = a.dbc
        self.spell = DBC(os.path.join(src, 'Spell.dbc'))
        self.icon = DBC(os.path.join(src, 'SpellIcon.dbc'))
        self.ach = DBC(os.path.join(src, 'Achievement.dbc'))
        self.cat = DBC(os.path.join(src, 'Achievement_Category.dbc'))
        self.crit = DBC(os.path.join(src, 'Achievement_Criteria.dbc'))
        if (self.spell.f, self.icon.f, self.ach.f, self.cat.f, self.crit.f) != (234, 2, 62, 20, 31):
            raise SystemExit('unexpected DBC layout in %s' % src)
        self.icons = {}
        for r in self.icon.recs:
            p = self.icon.s(self.icon.u(r, 1)) or ''
            self.icons.setdefault(p.replace('/', '\\').split('\\')[-1].lower(), self.icon.u(r, 0))
        self.new_icons = []          # (id, basename)
        disp = DBC(os.path.join(src, 'ItemDisplayInfo.dbc'))
        self.item_icons = {(disp.s(disp.u(r, f)) or '').lower() for r in disp.recs for f in (5, 6)}
        self.vendor = {int(l) for l in open(a.vendor_items) if l.strip().isdigit()}
        self.readme = []
        self.world = []
        self.spell_rows = []         # (id, name, note)

    # -- icons ----------------------------------------------------------------------------------------------
    def icon_id(self, name):
        name = ICON_MAP.get(name.lower(), name)
        k = name.lower()
        if k not in self.icons:
            if k not in self.item_icons:
                raise SystemExit('icon %s is not stock 3.3.5 art: add it to ICON_MAP' % name)
            new_id = ICON_BASE + len(self.new_icons)
            r = zero_row(self.icon, new_id)
            put(self.icon, r, strings={1: 'Interface\\Icons\\' + name})
            self.icons[k] = new_id
            self.new_icons.append((new_id, name))
        return self.icons[k]

    # -- spells ---------------------------------------------------------------------------------------------
    def add_spell(self, sid, name, desc, icon, effects, attr=ATTR_PASSIVE_HIDDEN, attr_ex3=0, tooltip='', duration=0,
                  recovery=0, rank='', note=''):
        """effects: up to three dicts: effect, aura, value (or lo/hi for a rolled amount), misc, amplitude, classmask."""
        r = zero_row(self.spell, sid)
        ints = {F_ATTR: attr, F_ATTR_EX3: attr_ex3, F_CAST_TIME: 1, F_PROC_CHANCE: 101, F_DURATION: duration,
                F_RANGE: 1, F_EQUIPPED_CLASS: -1, F_ICON: self.icon_id(icon), F_SCHOOL: 1, F_RECOVERY: recovery,
                F_NAME + 16: LOC, F_RANK + 16: LOC, F_DESC + 16: LOC, F_TOOLTIP + 16: LOC}
        floats = {F_DMG_MULT: 1.0, F_DMG_MULT + 1: 1.0, F_DMG_MULT + 2: 1.0,
                  F_BONUS_MULT: 1.0, F_BONUS_MULT + 1: 1.0, F_BONUS_MULT + 2: 1.0}
        for i, e in enumerate(effects):
            ints[F_EFFECT + i] = e.get('effect', EFFECT_APPLY_AURA)
            ints[F_TARGET_A + i] = 1                         # the caster
            if ints[F_EFFECT + i] == EFFECT_APPLY_AURA:
                ints[F_AURA + i] = e.get('aura', AURA_DUMMY)
            if 'lo' in e:                                    # rolled: lo..hi
                ints[F_BP + i] = e['lo'] - 1
                ints[F_DIE + i] = e['hi'] - e['lo'] + 1
            else:                                            # stock convention: base = value - 1, one die side
                ints[F_BP + i] = e.get('value', 0) - 1
                ints[F_DIE + i] = 1
            ints[F_MISC + i] = e.get('misc', 0)
            ints[F_AMPLITUDE + i] = e.get('amplitude', 0)
            for w, m in enumerate(e.get('classmask', ())):
                ints[F_EFF_CLASSMASK + i * 3 + w] = m
        strings = {F_NAME: name, F_DESC: desc}
        if tooltip:
            strings[F_TOOLTIP] = tooltip
        if rank:
            strings[F_RANK] = rank
        put(self.spell, r, ints, floats, strings)
        self.spell_rows.append((sid, name, note))

    def build_trees(self):
        w = self.world
        self.add_spell(SPELL_PLACEHOLDER, 'Unknown', PLACEHOLDER_TEXT, 'inv_misc_questionmark',
                       [dict(value=0)], note='placeholder node')
        order = 0
        for t in self.data['trees']:
            order += 1
            w.append("INSERT INTO legacy_tree (tree, ui_order, flags, name) VALUES (%d, %d, 0, %s);"
                     % (t['id'], order, sql_str(TREE_NAMES[t['id']])))
            for n in t['nodes']:
                p = PERKS.get(n['id'])
                name = n['entries'][0]['name']
                icon = n['entries'][0]['icon']
                total = sum(e['maxRanks'] for e in n['entries'])
                flags = n['flags']
                if not p:                                    # placeholder
                    w.append("INSERT INTO legacy_tree_node (node, tree, pos_x, pos_y, type, flags, gate_points, perk, apply_aura, name) "
                             "VALUES (%d, %d, %d, %d, %d, %d, %d, 0, 0, 'Unknown');"
                             % (n['id'], t['id'], n['x'], n['y'], n['type'], flags | NODE_FLAG_NEVER_PURCHASABLE, GATES.get(n['id'], 0)))
                    e = n['entries'][0]
                    w.append("INSERT INTO legacy_tree_node_rank (node, `rank`, spell, entry, definition) VALUES (%d, 1, %d, %d, %d);"
                             % (n['id'], SPELL_PLACEHOLDER, e['id'], e['definition']))
                    continue
                if len(p['ranks']) != total:
                    raise SystemExit('node %d: %d ranks in Forever, %d here' % (n['id'], total, len(p['ranks'])))
                if not p.get('purchasable', 1):
                    flags |= NODE_FLAG_NEVER_PURCHASABLE
                base = p.get('spell_base', SPELL_BASE + p['perk'] * 5)
                w.append("INSERT INTO legacy_tree_node (node, tree, pos_x, pos_y, type, flags, gate_points, perk, apply_aura, name) "
                         "VALUES (%d, %d, %d, %d, %d, %d, %d, %d, %d, %s);"
                         % (n['id'], t['id'], n['x'], n['y'], n['type'], flags, GATES.get(n['id'], 0), p['perk'],
                            p.get('apply', 0), sql_str(name)))
                # which entry holds rank r: a Single node has one entry for all ranks, the Tiered one an entry per rank
                rank_entry = []
                for e in n['entries']:
                    rank_entry += [e] * e['maxRanks']
                auras = p.get('aura', ())
                for i, vals in enumerate(p['ranks']):
                    sid = base + i
                    effs = []
                    for k, v in enumerate(vals):
                        if p.get('dice'):
                            effs.append(dict(aura=AURA_DUMMY, lo=1, hi=v))
                        else:
                            effs.append(dict(aura=auras[k] if k < len(auras) else AURA_DUMMY, value=v))
                    self.add_spell(sid, name, p['text'], icon, effs, attr_ex3=ATTR_EX3_DEATH_PERSISTENT,
                                   rank='Rank %d' % (i + 1) if total > 1 else '',
                                   note='%s rank %d: %s' % (name, i + 1, '/'.join(str(v) for v in vals)))
                    e = rank_entry[i]
                    w.append("INSERT INTO legacy_tree_node_rank (node, `rank`, spell, entry, definition) VALUES (%d, %d, %d, %d, %d);"
                             % (n['id'], i + 1, sid, e['id'], e['definition']))
            for a, b, ty, vs in t['edges']:
                w.append("INSERT INTO legacy_tree_edge (from_node, to_node, type, visual_style) VALUES (%d, %d, %d, %d);" % (a, b, ty, vs))

    def build_helpers(self):
        w = self.world
        study = PERKS[110284]
        self.add_spell(SPELL_DEDICATED_STUDY, 'Dedicated Study', study['text'], 'inv_misc_book_08',
                       [dict(effect=EFFECT_DUMMY, lo=1, hi=3)], attr=0, recovery=23 * 3600 * 1000,
                       note='the spell the node teaches: 23 h cooldown, scripted')
        self.add_spell(SPELL_THRILL_HOT, 'Thrill of Adventure', 'Restores health and mana over time.', 'ability_hunter_huntervswild',
                       [dict(aura=AURA_PERIODIC_HEAL, value=1, amplitude=2000),
                        dict(aura=AURA_PERIODIC_ENERGIZE, value=1, amplitude=2000, misc=0)],
                       attr=0, attr_ex3=ATTR_EX3_NO_DONE_BONUS, duration=1,
                       tooltip='Restores $w1 health and $w2 mana every $t1 sec.',
                       note='the heal over time a kill gives: 10 s, 2 s ticks, amounts set by the server')
        self.add_spell(SPELL_QUICK_BUFF, 'The Quick and the Dead',
                       'Helpful spells and abilities are free. Ends when you enter combat.',
                       'spell_shadow_deadofnight', [dict(aura=AURA_POWER_COST_PCT, value=-100, misc=127)],
                       attr=0, duration=4,
                       tooltip='Helpful spells and abilities are free. Ends when you enter combat.',
                       note='the buff after a resurrection (2 min in the DBC, cut to 1 min at rank 1)')
        w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (2, 0, 20, 'Bountiful Harvest: a loot entry is scarce when its chance is below this percent');")
        w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (6, 0, %d, 'Dedicated Study: the spell the node teaches');" % SPELL_DEDICATED_STUDY)
        for i, (item, nm) in enumerate(ESSENCES):
            w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (6, %d, %d, %s);" % (i + 1, item, sql_str('Dedicated Study: ' + nm)))
        w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (8, 0, %d, 'Thrill of Adventure: heal over time');" % SPELL_THRILL_HOT)
        w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (11, 0, 11196, 'Field Medicine: Recently Bandaged');")
        w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (14, 0, %d, 'The Quick and the Dead: free helpful spells buff');" % SPELL_QUICK_BUFF)
        w.append("DELETE FROM spell_script_names WHERE spell_id = %d;" % SPELL_DEDICATED_STUDY)
        w.append("INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'spell_legacy_dedicated_study');" % SPELL_DEDICATED_STUDY)

    def build_class_lists(self):
        """Permanence's buff list and Reagent Economy's spell list and client masks, from the realm's own spells."""
        w = self.world
        s = self.spell
        # only spells a player's class can learn: the class skill lines of SkillLineAbility.dbc (NPC and test
        # spells share the family flags and would poison the masks)
        sl = DBC(os.path.join(self.a.dbc, 'SkillLine.dbc'))
        sla = DBC(os.path.join(self.a.dbc, 'SkillLineAbility.dbc'))
        class_lines = {sl.u(r, 0) for r in sl.recs if sl.i32(r, 1) == 7}
        learnable = {sla.u(r, 2) for r in sla.recs if sla.u(r, 1) in class_lines}
        by_family = {}
        for r in s.recs:
            fam = s.u(r, F_FAMILY)
            if fam in FAMILY_CLASS and s.u(r, 0) in learnable:
                by_family.setdefault(fam, []).append(r)
        # Permanence
        n_perm = 0
        for fam, names in PERMANENCE_NAMES.items():
            for r in by_family.get(fam, []):
                nm = s.s(s.u(r, F_NAME)) or ''
                if nm in names and any(s.u(r, F_EFFECT + i) for i in range(3)):
                    w.append("INSERT INTO legacy_perk_spell (perk, spell, comment) VALUES (17, %d, %s);" % (s.u(r, 0), sql_str(nm)))
                    n_perm += 1
        # Gourmand
        for sid in FOOD_BUFFS:
            r = s.row(sid)
            if r is not None:
                w.append("INSERT INTO legacy_perk_spell (perk, spell, comment) VALUES (13, %d, %s);" % (sid, sql_str(s.s(s.u(r, F_NAME)) or '')))
        # Reagent Economy
        report = []
        n_reag = 0
        for fam, rows in sorted(by_family.items()):
            cls = FAMILY_CLASS[fam]
            good = [0, 0, 0]; bad = [0, 0, 0]; free = []
            for r in rows:
                reag = [s.i32(r, F_REAGENT + i) for i in range(8) if s.i32(r, F_REAGENT + i) > 0 and s.i32(r, F_REAGENT_COUNT + i) > 0]
                if not reag:
                    continue
                fl = [s.u(r, F_FAMILY_FLAGS + i) for i in range(3)]
                if all(x in self.vendor for x in reag):
                    free.append((s.u(r, 0), fl))
                    good = [g | f for g, f in zip(good, fl)]
                else:
                    bad = [b | f for b, f in zip(bad, fl)]
            mask = [g & ~b & 0xFFFFFFFF for g, b in zip(good, bad)]
            uncovered = [sid for sid, fl in free if not any(f & m for f, m in zip(fl, mask))]
            for sid, fl in free:
                nm = s.s(s.u(s.row(sid), F_NAME)) or ''
                w.append("INSERT INTO legacy_perk_spell (perk, spell, comment) VALUES (19, %d, %s);" % (sid, sql_str(nm)))
                n_reag += 1
            if any(mask):
                aura = SPELL_REAGENT_CLASS + cls
                self.add_spell(aura, 'Reagent Economy', PERKS[110309]['text'], 'inv_misc_candle_02',
                               [dict(aura=AURA_NO_REAGENT, value=0, classmask=mask)], attr_ex3=ATTR_EX3_DEATH_PERSISTENT,
                               note='%s: the reagent mask the client reads (%08X %08X %08X)' % (CLASS_NAME[cls], mask[0], mask[1], mask[2]))
                w.append("INSERT INTO legacy_perk_param (perk, slot, value, comment) VALUES (19, %d, %d, %s);"
                         % (cls, aura, sql_str('Reagent Economy: reagent mask aura, ' + CLASS_NAME[cls])))
            report.append('| %s | %d | %08X %08X %08X | %s |' % (
                CLASS_NAME[cls], len(free), mask[0], mask[1], mask[2],
                ', '.join('%d %s' % (x, s.s(s.u(s.row(x), F_NAME))) for x in uncovered) or 'none'))
        self.readme += ['', '## Reagent Economy', '',
                        'Spells of each class whose reagents are all sold by a vendor (%d in all) are waived on the server.' % n_reag,
                        'The mask is what the stock client reads (`PLAYER_NO_REAGENT_COST_1`); it leaves out every bit a',
                        'spell with a reagent no vendor sells also uses. "Not in the mask" spells are waived by the server but',
                        'the stock client still asks for the reagent before sending the cast.', '',
                        '| Class | Spells waived | Mask | Not in the mask |', '| --- | --- | --- | --- |'] + report
        self.readme += ['', 'Permanence lengthens %d spells (the group versions of the long class buffs, by name).' % n_perm]

    # -- challenges -----------------------------------------------------------------------------------------
    def build_challenges(self):
        w = self.world
        d = self.data
        ported = [c for c in d['challenges'] if c['kind'] != 'forever_only' and c['id'] not in NOT_HERE]
        used = {c['category'] for c in ported}
        cats = {c['id']: c for c in d['categories']}
        for c in list(used):
            while cats[c]['parent'] in cats:
                c = cats[c]['parent']; used.add(c)
        for cid in sorted(used):
            c = cats[cid]
            r = zero_row(self.cat, cid)
            put(self.cat, r, {1: c['parent'], 18: LOC, 19: c['order']}, strings={2: c['name']})
        crit_id = CRITERIA_BASE
        n = 0
        for c in sorted(ported, key=lambda c: c['id']):
            r = zero_row(self.ach, c['id'])
            count = 1 if c['kind'] == 'reputation' else 0
            put(self.ach, r, {1: -1, 2: -1, 3: 0, 20: LOC, 37: LOC, 38: c['category'], 39: 0, 40: c['order'], 41: 0,
                              42: self.icon_id(c['icon']), 59: LOC, 60: count, 61: 0},
                strings={4: c['name'], 21: challenge_text(c), 43: CHALLENGE_REWARD % (c['points'], '' if c['points'] == 1 else 's')})
            cls = 0
            if c['kind'] == 'class_level':
                cls = c['cls']
                rows = [(5, 0, c['level'], 'Reach level %d' % c['level'], 2)]
            elif c['kind'] == 'skill':
                rows = [(7, c['skill'], c['value'], '%d skill' % c['value'], 1)]
            else:
                rows = [(46, f, c['standing'], 'Exalted', 0) for f in c['factions']]
            for order, (ty, asset, amount, text, flags) in enumerate(rows, 1):
                cr = zero_row(self.crit, crit_id)
                put(self.crit, cr, {1: c['id'], 2: ty, 3: asset, 4: amount, 25: LOC, 26: flags, 30: order}, strings={9: text})
                crit_id += 1
            w.append("INSERT INTO legacy_challenge (achievement, points, ruleset, class, enabled, comment) VALUES (%d, %d, %d, %d, 1, %s);"
                     % (c['id'], c['points'], c['ruleset'], cls, sql_str(c['name'] + (' (Hardcore)' if c['ruleset'] else ''))))
            n += 1
        left = [c for c in d['challenges'] if c not in ported]
        self.readme += ['', '## Challenges', '',
                        '%d achievements (ids %d-%d), %d categories, %d criteria (ids %d-%d).'
                        % (n, min(c['id'] for c in ported), max(c['id'] for c in ported), len(used), crit_id - CRITERIA_BASE, CRITERIA_BASE, crit_id - 1),
                        '', 'Not built (%d): Forever-only criteria, or factions Centurion does not have. They stay in' % len(left),
                        '`tools/legacy/forever_legacy.json` with their Forever ids; adding one later is a row in',
                        '`legacy_challenge` plus its Achievement rows.', '']
        for c in left:
            self.readme.append('- %d %s%s: %s' % (c['id'], c['name'], ' (Hardcore)' if c['ruleset'] else '',
                                                 NOT_HERE.get(c['id'], 'criteria types %s' % c.get('criteria_types'))))

    # -- output ---------------------------------------------------------------------------------------------
    def write(self):
        a = self.a
        os.makedirs(a.out_dbc, exist_ok=True)
        os.makedirs(a.out_sql, exist_ok=True)
        for dbc, name in ((self.spell, 'Spell.dbc'), (self.icon, 'SpellIcon.dbc'), (self.ach, 'Achievement.dbc'),
                          (self.cat, 'Achievement_Category.dbc'), (self.crit, 'Achievement_Criteria.dbc')):
            # keep the file in id order when it was; otherwise the new rows go last, in id order
            n0 = 0 if getattr(dbc, 'sorted_ids', True) else dbc.orig_n
            dbc.recs[n0:] = sorted(dbc.recs[n0:], key=lambda r: struct.unpack_from('<I', r, 0)[0])
            dbc.save(os.path.join(a.out_dbc, name))
        head = ['# Staged Legacy data', '',
                'Built by `tools/legacy/build_legacy_data.py` (tc-lplus) from the DBC files in `%s`.' % a.dbc.replace('\\', '/'),
                'Rows are added; nothing existing is changed. Rebuild from the target\'s own files before using them',
                'anywhere else (the client patch layer, the live realm): the files here carry that source\'s other rows.',
                '', '## Spells', '', '| Id | Name | What |', '| --- | --- | --- |']
        head += ['| %d | %s | %s |' % x for x in self.spell_rows]
        head += ['', '## New SpellIcon rows', '',
                 'Stock item icons that had no SpellIcon row. forever_icons.py then puts Forever\'s own icons where stand-ins are used.', '',
                 '| Id | Texture |', '| --- | --- |']
        head += ['| %d | %s |' % x for x in self.new_icons]
        open(os.path.join(a.out_dbc, 'README.md'), 'w', encoding='utf8', newline='\n').write('\n'.join(head + self.readme) + '\n')

        world = WORLD_SCHEMA + '\n'.join(self.world) + '\n'
        open(os.path.join(a.out_sql, '01_world_legacy.sql'), 'w', encoding='utf8', newline='\n').write(world)
        open(os.path.join(a.out_sql, '02_characters_legacy.sql'), 'w', encoding='utf8', newline='\n').write(CHAR_SCHEMA)
        print('spells %d, icons %d new, world sql %d statements' % (len(self.spell_rows), len(self.new_icons), len(self.world)))


WORLD_SCHEMA = """-- Legacy system: world database. Built by tools/legacy/build_legacy_data.py; apply as a whole (it replaces the data).
CREATE TABLE IF NOT EXISTS legacy_challenge (
  achievement INT UNSIGNED NOT NULL PRIMARY KEY,
  points TINYINT UNSIGNED NOT NULL DEFAULT 1,
  ruleset TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 normal characters, 1 Hardcore characters',
  class TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'only this class can earn it (0 any)',
  enabled TINYINT UNSIGNED NOT NULL DEFAULT 1,
  comment VARCHAR(100) NOT NULL DEFAULT ''
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_tree (
  tree INT UNSIGNED NOT NULL PRIMARY KEY,
  ui_order TINYINT UNSIGNED NOT NULL DEFAULT 0,
  flags INT UNSIGNED NOT NULL DEFAULT 0,
  name VARCHAR(50) NOT NULL DEFAULT ''
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_tree_node (
  node INT UNSIGNED NOT NULL PRIMARY KEY,
  tree INT UNSIGNED NOT NULL,
  pos_x INT NOT NULL DEFAULT 0,
  pos_y INT NOT NULL DEFAULT 0,
  type TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 single, 1 tiered',
  flags INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'bit 2: never purchasable',
  gate_points TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'points needed in nodes of this tree with a lower gate',
  perk TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'what the core does for it (0 nothing)',
  apply_aura TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'rank spell worn as an aura: 0 never, 1 always, 2 outside battlegrounds, 3 as a ghost',
  name VARCHAR(50) NOT NULL DEFAULT ''
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_tree_node_rank (
  node INT UNSIGNED NOT NULL,
  `rank` TINYINT UNSIGNED NOT NULL,
  spell INT UNSIGNED NOT NULL COMMENT 'describes the rank; its effect values are the perk numbers',
  entry INT UNSIGNED NOT NULL DEFAULT 0,
  definition INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (node, `rank`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_tree_edge (
  from_node INT UNSIGNED NOT NULL,
  to_node INT UNSIGNED NOT NULL,
  type TINYINT UNSIGNED NOT NULL DEFAULT 2,
  visual_style TINYINT UNSIGNED NOT NULL DEFAULT 1,
  PRIMARY KEY (from_node, to_node)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_perk_param (
  perk TINYINT UNSIGNED NOT NULL,
  slot TINYINT UNSIGNED NOT NULL,
  value INT NOT NULL DEFAULT 0,
  comment VARCHAR(100) NOT NULL DEFAULT '',
  PRIMARY KEY (perk, slot)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_perk_spell (
  perk TINYINT UNSIGNED NOT NULL,
  spell INT UNSIGNED NOT NULL,
  comment VARCHAR(100) NOT NULL DEFAULT '',
  PRIMARY KEY (perk, spell)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_track_level (
  level SMALLINT UNSIGNED NOT NULL PRIMARY KEY,
  threshold INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'progress needed to reach this level (unused while the track follows Legacy Points)'
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS legacy_track_reward (
  id INT UNSIGNED NOT NULL PRIMARY KEY,
  level SMALLINT UNSIGNED NOT NULL,
  kind TINYINT UNSIGNED NOT NULL COMMENT '1 item, 2 title, 3 spell, 4 gold, 5 honor',
  param1 INT UNSIGNED NOT NULL DEFAULT 0,
  param2 INT UNSIGNED NOT NULL DEFAULT 0,
  scope TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 once per account, 1 once per character',
  comment VARCHAR(100) NOT NULL DEFAULT ''
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DELETE FROM legacy_challenge;
DELETE FROM legacy_tree;
DELETE FROM legacy_tree_node;
DELETE FROM legacy_tree_node_rank;
DELETE FROM legacy_tree_edge;
DELETE FROM legacy_perk_param;
DELETE FROM legacy_perk_spell;
"""

CHAR_SCHEMA = """-- Legacy system: characters database (the account layer is per realm; the auth database is shared by realms).
CREATE TABLE IF NOT EXISTS account_legacy_challenge (
  account INT UNSIGNED NOT NULL,
  achievement INT UNSIGNED NOT NULL,
  guid INT UNSIGNED NOT NULL COMMENT 'the character that earned it first',
  name VARCHAR(12) NOT NULL DEFAULT '',
  date INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (account, achievement)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS character_legacy_node (
  guid INT UNSIGNED NOT NULL,
  node INT UNSIGNED NOT NULL,
  `rank` TINYINT UNSIGNED NOT NULL,
  PRIMARY KEY (guid, node)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
CREATE TABLE IF NOT EXISTS account_legacy_track_claim (
  account INT UNSIGNED NOT NULL,
  guid INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 for a once-per-account reward',
  reward INT UNSIGNED NOT NULL,
  date INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (account, guid, reward)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dbc', required=True)
    ap.add_argument('--vendor-items', required=True)
    ap.add_argument('--out-dbc', required=True)
    ap.add_argument('--out-sql', required=True)
    a = ap.parse_args()
    if os.path.abspath(a.dbc) == os.path.abspath(a.out_dbc):
        raise SystemExit('the output directory must not be the source directory')
    b = Builder(a)
    b.build_trees()
    b.build_helpers()
    b.build_class_lists()
    b.build_challenges()
    b.write()


if __name__ == '__main__':
    main()
