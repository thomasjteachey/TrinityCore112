#!/usr/bin/env python3
"""Build the Cooldown Viewer's category table for the Mados client.

WoW Forever keeps, per class (and for a few class + race pairs), the list of
spells its Cooldown Manager offers and the category each one starts in. Those
are facts: spell ids, a category number, an order, a few flags and the ids of
the other ranks or of the aura a talent applies. This script reads them from
the extracted Forever tables (centurion/eternity/tools/fdb.py), keeps the rows
Centurion can show (the spell, or one of its linked spells, is in Centurion's
Spell.dbc under the same name) and writes them as a C++ table:

    <Mados source>/WoW/Source/Ui/CooldownViewerData.inc

Centurion's own talents and abilities come after them, from the hand-written lists in
cooldown_viewer_centurion.py, which also name the ids a Centurion player holds in place of
Forever's. Rows added there have the id 1000000 * (category + 1) + spell, so a saved layout
keeps pointing at the same ability when the table is built again.

It also writes a report of what was left out and of the Centurion class
abilities with a cooldown that Forever's lists do not mention.

usage: build_cooldown_viewer_data.py <Mados source root> [report.txt]
"""
import collections
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TC = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(TC, 'centurion', 'eternity', 'tools'))
import fdb  # noqa: E402
import cooldown_viewer_centurion as centurion  # noqa: E402

DBC = os.path.join(TC, 'centurion', 'dbc')
WRAPPED = os.path.join(TC, 'src', 'server', 'game', 'Spells', 'WrappedSpells.h')

CLASS_NAMES = {1: 'Warrior', 2: 'Paladin', 3: 'Hunter', 4: 'Rogue', 5: 'Priest', 6: 'Death Knight',
               7: 'Shaman', 8: 'Mage', 9: 'Warlock', 11: 'Druid'}
CATEGORY_NAMES = {0: 'Essential', 1: 'Utility', 2: 'TrackedBuff', 3: 'TrackedBar', 4: 'GroupBuff',
                  5: 'SpecAgnosticEssential', 6: 'SpecAgnosticTracked', 7: 'EquipSlotEssential',
                  8: 'EquipSlotTracked'}

# Spell.dbc columns (3.3.5)
S_ID, S_CATEGORY, S_ATTR = 0, 1, 4
S_RECOVERY, S_CAT_RECOVERY = 29, 30
S_SPELL_LEVEL = 39
S_NAME, S_RANK = 136, 153
S_FAMILY = 208
# same id, another spell on Centurion: Heaven's Fury (Forever: Improved Starfire), zzOLDHoly Strike
REWORKED = {16850, 679}
ATTR_PASSIVE = 0x40
ATTR_HIDDEN = 0x80


def dbc(name):
    data = open(os.path.join(DBC, name), 'rb').read()
    magic, count, fields, record_size, string_size = struct.unpack_from('<4sIIII', data, 0)
    assert magic == b'WDBC', name
    records = data[20:20 + count * record_size]
    strings = data[20 + count * record_size:]

    def text(offset):
        return strings[offset:strings.find(b'\0', offset)].decode('utf-8', 'replace')

    rows = [struct.unpack_from('<%dI' % (record_size // 4), records, i * record_size) for i in range(count)]
    return rows, text


def wrappers():
    """Spell -> the spell a player holds instead of it (the server's WrappedSpells table)."""
    text = open(WRAPPED, encoding='utf-8').read()
    text = text[text.index('Entries[]'):]
    text = re.sub(r'//.*', '', text[:text.index('};')])
    pairs = re.findall(r'\{\s*(\d+)\s*,\s*(\d+)\s*\}', text)
    assert len(pairs) > 50, 'WrappedSpells.h no longer looks the way this reads it'
    return {int(wrapped): int(wrapper) for wrapped, wrapper in pairs}


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out_path = os.path.join(sys.argv[1], 'WoW', 'Source', 'Ui', 'CooldownViewerData.inc')
    report_path = sys.argv[2] if len(sys.argv) > 2 else None

    sets = fdb.load('CooldownSet')
    set_spells = fdb.load('CooldownSetSpell')
    set_links = fdb.load('CooldownSetLinkedSpell')
    specs = fdb.load('ChrSpecialization')
    forever_names = fdb.load('SpellName')
    conditions = fdb.load('PlayerCondition')

    spell_rows, spell_text = dbc('Spell.dbc')
    spells = {row[S_ID]: row for row in spell_rows}

    def cent_name(spell_id):
        row = spells.get(spell_id)
        return spell_text(row[S_NAME]) if row else None

    def forever_name(spell_id):
        return (forever_names.get(spell_id) or {}).get('Name_lang')

    def usable(spell_id):
        """In Centurion's Spell.dbc, and the same spell there as in Forever.

        Ids both games took from the old client are the same spell even where
        one of them renamed it (Hand of Freedom, Curse of Agony); the ids in
        REWORKED are the ones Centurion turned into something else."""
        name = cent_name(spell_id)
        other = forever_name(spell_id)
        if name is None or other is None:
            return False
        if name.startswith('zzOLD'):
            return False    # a spell the old client retired; nobody can learn it
        if name == other:
            return True
        return spell_id < 100000 and spell_id not in REWORKED

    # the other ranks of a talent: a player with rank 3 no longer knows rank 1
    talent_rows, _ = dbc('Talent.dbc')
    talent_ranks = {}
    for row in talent_rows:
        ranks = [spell for spell in row[4:13] if spell]
        for spell in ranks:
            talent_ranks[spell] = ranks

    held_as = wrappers()

    def held_instead(spell_ids):
        """The ids a Centurion player can hold in place of these, beyond the ids themselves."""
        found = []
        for spell_id in spell_ids:
            for other in centurion.OTHER_IDS.get(spell_id, ()):
                if other not in found and other not in spell_ids:
                    found.append(other)
        for spell_id in list(spell_ids) + list(found):
            other = held_as.get(spell_id)
            if other and other not in found and other not in spell_ids:
                found.append(other)
        for spell_id in found:
            assert spell_id in spells, 'spell %d is not in Spell.dbc' % spell_id
        return found

    def with_talent_ranks(known):
        known = list(known)
        for spell_id in list(known):
            for rank in talent_ranks.get(spell_id, ()):
                if rank not in known:
                    known.append(rank)
        return known

    links_by_row = collections.defaultdict(list)
    link_flag_field = [key for key in next(iter(set_links.values())) if key.startswith('Field_')][0]
    for link in sorted(set_links.values(), key=lambda link: link['ID']):
        links_by_row[link['CooldownSetSpellID']].append((link['SpellID'], link[link_flag_field]))

    # ---- sets: class, race ------------------------------------------------
    out_sets = []
    set_index = {}
    for set_id, row in sorted(sets.items()):
        class_id = 0
        spec = specs.get(row['ChrSpecialization'])
        if spec:
            class_id = spec['ClassID']
        race_mask = 0
        condition = conditions.get(row['PlayerConditionID'])
        if row['PlayerConditionID']:
            if not condition:
                continue
            masks = condition['RaceMasks']
            if masks[1]:
                continue  # a race only Forever has
            race_mask = masks[0]
            assert race_mask, 'set %d has a condition that is not a race' % set_id
        set_index[set_id] = len(out_sets)
        out_sets.append((set_id, class_id, race_mask))

    # ---- rows -------------------------------------------------------------
    out_rows, out_links, out_known, out_labels = [], [], [], []
    dropped, renamed, promoted, lost_links, reheld, moved = [], [], [], [], [], []
    covered_names = collections.defaultdict(set)   # class id -> names Forever lists
    for row in sorted(set_spells.values(), key=lambda row: (row['CooldownSetID'], row['OrderIndex'], row['ID'])):
        set_id = row['CooldownSetID']
        if set_id not in set_index:
            continue
        class_id = out_sets[set_index[set_id]][1]
        main = row['SpellID']
        links = links_by_row.get(row['ID'], [])
        name = forever_name(main) or '?'
        covered_names[class_id].add(name)
        covered_names[class_id].add(cent_name(main))
        for link, _ in links:
            covered_names[class_id].add(forever_name(link) or '?')
            covered_names[class_id].add(cent_name(link))

        if row['EquipSlot']:
            out_rows.append(dict(id=row['ID'], set=set_index[set_id], spell=0, category=row['Category'],
                                 flags=row['Flags'], order=row['OrderIndex'], slot=row['EquipSlot'],
                                 links=(len(out_links), 0), known=(len(out_known), 0), label=-1, name=name))
            continue

        if main in centurion.GIVEN_ELSEWHERE:
            moved.append((class_id, row, name))
            continue
        good_links = [(link, flags) for link, flags in links if usable(link)]
        missing_links = [link for link, _ in links if not usable(link)]
        spell = main
        label = -1
        if cent_name(main) is not None and cent_name(main) != name:
            renamed.append((class_id, row, name, cent_name(main), usable(main)))
        if not usable(main):
            if not good_links:
                dropped.append((class_id, row, name, len(links)))
                continue
            spell = good_links[0][0]
            promoted.append((class_id, row, name, spell, cent_name(spell)))
            if cent_name(spell) != name:
                label = len(out_labels)
                out_labels.append(name)
        elif missing_links:
            lost_links.append((class_id, row, name, missing_links))

        if row['Category'] in (0, 1) and spell in centurion.STANDS_FOR:
            reheld.append((class_id, row, name, [centurion.STANDS_FOR[spell]]))
            spell = centurion.STANDS_FOR[spell]
        flags_out = row['Flags']
        others = held_instead([spell] + [link for link, _ in good_links if link != spell])
        if others:
            good_links += [(other, 0) for other in others]
            flags_out |= centurion.HIGHEST
            reheld.append((class_id, row, name, others))
        link_ids = [link for link, _ in good_links if link != spell]
        link_start = len(out_links)
        for link, flags in good_links:
            if link != spell:
                out_links.append((link, flags))

        # what "the player has this" looks at: the condition's spells when the
        # row has one, else the spell, its talent ranks and its linked spells
        known = []
        condition = conditions.get(row['PlayerConditionID']) if row['PlayerConditionID'] else None
        if condition:
            known = [spell_id for spell_id in condition.get('SpellID', []) if spell_id and usable(spell_id)]
        if not known:
            known = [spell] + link_ids
        known += [other for other in held_instead(known) if other not in known]
        if spell in centurion.BROUGHT_BY:
            known = list(centurion.BROUGHT_BY[spell])
        known = with_talent_ranks(known)
        known_start = len(out_known)
        out_known.extend(known)

        out_rows.append(dict(id=row['ID'], set=set_index[set_id], spell=spell, category=row['Category'],
                             flags=flags_out, order=row['OrderIndex'], slot=0,
                             links=(link_start, len(link_ids)), known=(known_start, len(known)),
                             label=label, name=name))

    # ---- Centurion's own rows, by hand -------------------------------------
    forever_rows = len(out_rows)
    set_of = {(class_id, race_mask): index for index, (_, class_id, race_mask) in enumerate(out_sets)}
    taken = {row['id'] for row in out_rows}
    listed = {(out_sets[row['set']][1], row['category'], row['spell']) for row in out_rows}
    for order, extra in enumerate(centurion.ROWS):
        for spell_id in [extra['spell']] + extra['links'] + extra['known']:
            assert spell_id in spells or spell_id in centurion.CLIENT_ONLY, '%s: no spell %d' % (extra['name'], spell_id)
        name = cent_name(extra['spell']) or centurion.CLIENT_ONLY[extra['spell']]
        assert name == extra['name'], '%d is %s, not %s' % (extra['spell'], name, extra['name'])
        who = (extra['class_id'], extra['race_mask'])
        assert (who[0], extra['category'], extra['spell']) not in listed, '%s is listed twice' % name
        listed.add((who[0], extra['category'], extra['spell']))
        if who not in set_of:
            set_of[who] = len(out_sets)
            out_sets.append((100000 + who[0] * 1000 + who[1], who[0], who[1]))
        row_id = 1000000 * (extra['category'] + 1) + extra['spell']
        while row_id in taken:
            row_id += 500000    # one spell, two classes
        taken.add(row_id)
        known = with_talent_ranks(extra['known'])
        out_rows.append(dict(id=row_id, set=set_of[who], spell=extra['spell'], category=extra['category'],
                             flags=extra['flags'], order=1000 + order, slot=0,
                             links=(len(out_links), len(extra['links'])), known=(len(out_known), len(known)),
                             label=-1, name=name + ' (Centurion)'))
        out_links.extend((link, 0) for link in extra['links'])
        out_known.extend(known)
        covered_names[who[0]].update([name] + [cent_name(link) for link in extra['links']])

    # ---- write the table --------------------------------------------------
    lines = [
        '// Generated by tc-lplus clientedits/mados/build_cooldown_viewer_data.py. Do not edit.',
        '// Which spells the Cooldown Viewer offers each class, and where each one starts.',
        '',
        'static const CooldownViewerSet s_cooldownSets[] = {',
        '    // set, class (0 = any), race mask (0 = any)',
    ]
    for set_id, class_id, race_mask in out_sets:
        lines.append('    { %d, %d, 0x%X },' % (set_id, class_id, race_mask))
    lines += ['};', '', 'static const CooldownViewerLink s_cooldownLinks[] = {', '    // spell, flags']
    for link, flags in out_links:
        lines.append('    { %d, %d },' % (link, flags))
    if not out_links:
        lines.append('    { 0, 0 },')
    lines += ['};', '', 'static const int32_t s_cooldownKnownSpells[] = {']
    for start in range(0, len(out_known), 12):
        lines.append('    ' + ' '.join('%d,' % spell for spell in out_known[start:start + 12]))
    lines += ['};', '', 'static const char* const s_cooldownLabels[] = {']
    for label in out_labels:
        lines.append('    "%s",' % label.replace('\\', '\\\\').replace('"', '\\"'))
    if not out_labels:
        lines.append('    "",')
    lines += ['};', '', 'static const CooldownViewerRow s_cooldownRows[] = {',
              '    // cooldown id, set index, spell, category, flags, order, equip slot, first link, links,',
              '    // first known spell, known spells, label']
    for row in out_rows:
        lines.append('    { %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d },   // %s' % (
            row['id'], row['set'], row['spell'], row['category'], row['flags'], row['order'], row['slot'],
            row['links'][0], row['links'][1], row['known'][0], row['known'][1], row['label'],
            row['name'].replace('\\', '/')))
    lines += ['};', '']
    with open(out_path, 'w', newline='\n', encoding='utf-8') as handle:
        handle.write('\n'.join(lines))
    print('wrote %s: %d sets, %d rows, %d links, %d known spells' % (
        out_path, len(out_sets), len(out_rows), len(out_links), len(out_known)))

    # ---- report -----------------------------------------------------------
    report = []
    say = report.append
    total = sum(1 for row in set_spells.values() if row['CooldownSetID'] in set_index)
    say('Cooldown Viewer data: Forever has %d rows in %d sets.' % (len(set_spells), len(sets)))
    say('%d sets (%d rows) are for races only Forever has, or have no rows; of the other %d rows,'
        % (len(sets) - len(out_sets), len(set_spells) - total, total))
    say('%d are kept, %d are left out and %d are replaced by hand-written ones.' % (forever_rows, len(dropped), len(moved)))
    say('%d rows are Centurion\'s own, chosen by hand (cooldown_viewer_centurion.py).' % (len(out_rows) - forever_rows))
    say('')
    say('Kept rows per class and category:')
    per = collections.Counter((out_sets[row['set']][1], row['category']) for row in out_rows)
    for class_id in sorted({key[0] for key in per}):
        say('  %-12s %s' % (CLASS_NAMES.get(class_id, 'Any class'),
                            ', '.join('%s %d' % (CATEGORY_NAMES[cat], per[(class_id, cat)])
                                      for cat in sorted(CATEGORY_NAMES) if per[(class_id, cat)])))
    say('')
    say('Left out: neither the spell nor any linked spell is in Centurion Spell.dbc (%d rows)' % len(dropped))
    for class_id in sorted({entry[0] for entry in dropped}):
        names = collections.OrderedDict()
        for entry in dropped:
            if entry[0] == class_id:
                names.setdefault('%s [%s]' % (entry[2], CATEGORY_NAMES[entry[1]['Category']]), 0)
        say('  %s: %s' % (CLASS_NAMES.get(class_id, 'Any class (race sets)'), '; '.join(names)))
    say('')
    say('Shown through a linked spell: the row\'s own id is Forever-only (%d rows)' % len(promoted))
    for class_id, row, name, spell, spell_name in promoted:
        say('  %s: %s -> %d %s [%s]' % (CLASS_NAMES.get(class_id, 'Any'), name, spell, spell_name,
                                       CATEGORY_NAMES[row['Category']]))
    say('')
    say('A Centurion player holds these under other ids, or through a talent (%d rows)' % len(reheld))
    for class_id, row, name, others in reheld:
        say('  %s: %s [%s] also %s' % (CLASS_NAMES.get(class_id, 'Any'), name, CATEGORY_NAMES[row['Category']],
                                      ', '.join('%d' % other for other in others)))
    say('')
    say('Racial priest rows replaced by the hand-written ones: %s' % ', '.join(
        '%s [%s]' % (name, CATEGORY_NAMES[row['Category']]) for _, row, name in moved))
    say('')
    say('Added by hand for Centurion:')
    for row in out_rows[forever_rows:]:
        _, class_id, race_mask = out_sets[row['set']]
        say('  %s%s: %s [%s]%s' % (CLASS_NAMES.get(class_id, 'Any class'), ', race mask 0x%X' % race_mask if race_mask else '',
                                   row['name'][:-len(' (Centurion)')], CATEGORY_NAMES[row['category']],
                                   ' starts hidden' if row['flags'] & centurion.HIDDEN else ''))
    say('')
    say('Same id under another name on Centurion: %d rows' % len(renamed))
    seen = set()
    for class_id, row, name, other, kept in renamed:
        key = (class_id, row['SpellID'])
        if key in seen:
            continue
        seen.add(key)
        say('  %s: %d Forever "%s", Centurion "%s": %s' % (
            CLASS_NAMES.get(class_id, 'Any'), row['SpellID'], name, other,
            'kept (same spell, renamed)' if kept else 'left out (another spell here)'))
    say('')
    say('Kept, but some linked spells (other ranks or the aura a talent applies) are Forever-only: %d rows' % len(lost_links))
    for class_id, row, name, missing in lost_links:
        say('  %s: %s [%s] lacks %s' % (CLASS_NAMES.get(class_id, 'Any'), name, CATEGORY_NAMES[row['Category']],
                                       ', '.join('%d %s' % (link, forever_name(link)) for link in missing[:4])
                                       + (' ...' if len(missing) > 4 else '')))

    # Centurion class abilities with a cooldown that neither Forever nor the hand-written list names
    skill_lines, skill_text = dbc('SkillLine.dbc')
    class_lines = {row[0]: skill_text(row[3]) for row in skill_lines if row[1] == 7}
    abilities, _ = dbc('SkillLineAbility.dbc')
    uncovered = collections.defaultdict(dict)
    for row in abilities:
        skill_line, spell_id, class_mask = row[1], row[2], row[4]
        if skill_line not in class_lines or spell_id not in spells:
            continue
        spell = spells[spell_id]
        cooldown = max(spell[S_RECOVERY], spell[S_CAT_RECOVERY])
        if cooldown < 2000 or spell[S_ATTR] & (ATTR_PASSIVE | ATTR_HIDDEN):
            continue
        name = spell_text(spell[S_NAME])
        for class_id in CLASS_NAMES:
            if class_id == 6 or not class_mask & (1 << (class_id - 1)):
                continue
            if name in covered_names[class_id] or name in covered_names[0]:
                continue
            entry = uncovered[class_id].setdefault(name, [spell_id, cooldown, 999, False])
            if spell_id > entry[0]:
                entry[0] = spell_id
            entry[1] = max(entry[1], cooldown)
            entry[2] = min(entry[2], spell[S_SPELL_LEVEL])
            entry[3] = entry[3] or spell_id in talent_ranks or spell_id >= 80000
    say('')
    say('Centurion class abilities with a cooldown of 2 s or more that neither list names')
    say('(class skill lines of SkillLineAbility.dbc, by name; highest id, longest cooldown and the level')
    say('of the first rank shown; "custom" = a Centurion talent or a Centurion spell id. Spells above')
    say('level 60 are in the client data whether or not the realm teaches them.)')
    for class_id in sorted(uncovered):
        say('  %s (%d):' % (CLASS_NAMES[class_id], len(uncovered[class_id])))
        for name, (spell_id, cooldown, level, custom) in sorted(uncovered[class_id].items(),
                                                              key=lambda item: (item[1][2] > 60, item[0])):
            say('    %-34s %6d  %5gs  level %-3d %s' % (name, spell_id, cooldown / 1000.0, level,
                                                      next((why for start, why in centurion.LEFT_OUT.items() if name.startswith(start)),
                                                           'custom' if custom else '')))

    text = '\n'.join(report) + '\n'
    if report_path:
        with open(report_path, 'w', encoding='utf-8') as handle:
            handle.write(text)
        print('wrote', report_path)
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main()
