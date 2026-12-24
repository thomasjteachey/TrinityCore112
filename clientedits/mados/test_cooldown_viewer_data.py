"""Run with python test_cooldown_viewer_data.py <Mados source root>.

Checks the generated category table (Ui/CooldownViewerData.inc) against Centurion's own data: ids
and indices are sound, a row for a spell the server swaps for a wrapper knows the wrapper too, and
every Centurion talent ability with a cooldown is on its class's list. No client or realm needed.
"""
import os
import re
import sys

import build_cooldown_viewer_data as build
import cooldown_viewer_centurion as centurion

GCD = 1500


def table(text, name, width):
    body = re.sub(r'//.*', '', re.search(name + r'\[\] = \{(.*?)\n\};', text, re.S).group(1))
    numbers = [int(value, 0) for value in re.findall(r'-?(?:0x[0-9A-Fa-f]+|\d+)', body)]
    assert len(numbers) % width == 0, name
    return [tuple(numbers[i:i + width]) for i in range(0, len(numbers), width)]


def main():
    path = os.path.join(sys.argv[1], 'WoW', 'Source', 'Ui', 'CooldownViewerData.inc')
    text = open(path, encoding='utf-8').read()
    sets = table(text, 's_cooldownSets', 3)
    links = table(text, 's_cooldownLinks', 2)
    known = [entry[0] for entry in table(text, 's_cooldownKnownSpells', 1)]
    rows = table(text, 's_cooldownRows', 12)
    assert len({row[0] for row in rows}) == len(rows), 'a cooldown id is used twice'

    held_as = build.wrappers()
    listed = {}     # (class, race mask) -> spells its cooldown rows can show
    learned = {}    # row -> spells that mean the player has it
    for row in rows:
        row_id, set_index, spell, category, flags, _, slot, first_link, num_links, first_known, num_known, _ = row
        _, class_id, race_mask = sets[set_index]
        assert first_link + num_links <= len(links) and first_known + num_known <= len(known), row
        if slot:
            continue
        assert num_known, 'row %d can never be learned' % row_id
        learned[row_id] = known[first_known:first_known + num_known]
        for spell_id in learned[row_id]:
            wrapper = held_as.get(spell_id)
            assert not wrapper or wrapper in learned[row_id], 'row %d misses wrapper %d' % (row_id, wrapper)
        if category in (0, 1):
            shown = [spell] + [link for link, _ in links[first_link:first_link + num_links]]
            listed.setdefault((class_id, race_mask), set()).update(shown)

    spell_rows, spell_text = build.dbc('Spell.dbc')
    spells = {row[build.S_ID]: row for row in spell_rows}
    tabs = {row[0]: row for row in build.dbc('TalentTab.dbc')[0]}
    abilities = 0
    for talent in build.dbc('Talent.dbc')[0]:
        tab = tabs.get(talent[1])
        if not tab or not tab[20]:
            continue
        class_id = tab[20].bit_length()
        # a talent's ability, or the abilities a talent teaches
        ranks = [spell_id for spell_id in talent[4:13] if spell_id in spells]
        taught = [spells[spell_id][116 + i] for spell_id in ranks for i in range(3)
                  if spells[spell_id][71 + i] == 36]
        for spell_id in ranks + taught:
            spell = spells[spell_id]
            cooldown = max(spell[build.S_RECOVERY], spell[build.S_CAT_RECOVERY])
            name = spell_text(spell[build.S_NAME])
            if spell[build.S_ATTR] & build.ATTR_PASSIVE or cooldown <= GCD:
                continue
            if any(name.startswith(start) for start in centurion.LEFT_OUT):
                continue
            abilities += 1
            assert held_as.get(spell_id, spell_id) in listed[class_id, 0], \
                '%s: %d %s is on no list' % (build.CLASS_NAMES[class_id], spell_id, name)
    assert abilities > 80, abilities

    # the ones that went missing before: spells held as a wrapper, and Centurion's replacements
    for class_id, race_mask, spell_id, name in (
            (1, 0, 81492, 'Disarm'), (2, 0, 90526, 'Consecration'), (3, 0, 90460, 'Serpent Sting'),
            (3, 0, 81285, 'Mongoose Bite'), (3, 0, 81300, 'Bestial Wrath'), (4, 0, 90514, 'Sprint'),
            (7, 0, 81478, 'Grounding Totem'), (11, 0, 16979, 'Feral Charge - Bear'),
            (0, 2, 20572, 'Blood Fury'), (0, 32, 20549, 'War Stomp'), (0, 1, 20600, 'Perception')):
        assert spell_id in listed[class_id, race_mask], '%s is on no list' % name
    print('ok: %d rows, %d talent abilities with a cooldown all listed' % (len(rows), abilities))


if __name__ == '__main__':
    main()
