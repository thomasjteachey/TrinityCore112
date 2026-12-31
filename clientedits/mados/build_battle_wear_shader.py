"""Mados battle wear: writes the client's shader table from battle_wear_pattern.py.

    python build_battle_wear_shader.py <mados checkout>

The table (Engine/Source/Gx/CGxDeviceVulkan/wxl/src/vulkan/BattleWearTable.inc) is what BattleWear.hpp
splices behind a model shader's own texture read. Never edit the .inc by hand.

Layout: kConstants holds the float constants' bits. kCode holds the instructions one after another:
    (words << 16 | opcode), result type (0 float, 1..3 vec2..vec4), operands
An operand with its top bit set is a value: 0 the texel, 1 the position, 2 the normal, 3 the row, 4 the marks, then the
constants, then each instruction's result in turn. One without is a plain number. The last result is the
texel with the wear on it.
"""
import os
import sys

from battle_wear_pattern import EXT, INPUTS, OPS, order, wear

VALUE = 0x80000000
TYPES = {'f': 0, 'v2': 1, 'v3': 2, 'v4': 3}
EXT_INST = 12
TABLE = 'Engine/Source/Gx/CGxDeviceVulkan/wxl/src/vulkan/BattleWearTable.inc'


def table(pattern=None):
    constants, code = order(pattern or wear())
    number = {id(n): k for k, n in enumerate(list(INPUTS) + constants + code)}
    words = []
    for n in code:
        values = [VALUE | number[id(a)] for a in n.args]
        if n.kind in EXT:
            row = [TYPES[n.type], EXT[n.kind]] + values
            op = EXT_INST
        else:
            row = [TYPES[n.type]] + values + list(n.lit)
            op = OPS[n.kind]
        words += [(len(row) + 1) << 16 | op] + row
    return [n.lit[0] for n in constants], words, len(code)


def text():
    constants, words, count = table()

    def rows(values):
        lines = []
        for k in range(0, len(values), 10):
            lines.append('    ' + ', '.join('0x%xu' % v for v in values[k:k + 10]) + ',')
        return '\n'.join(lines)
    return ('// Written by tc-lplus clientedits/mados/build_battle_wear_shader.py; the pattern is battle_wear_pattern.py.\n'
            '// %d constants, %d instructions. Layout: see that script and BattleWear.hpp.\n'
            'inline constexpr uint32_t kConstants[] = {\n%s\n};\n'
            'inline constexpr uint32_t kCode[] = {\n%s\n};\n' % (len(constants), count, rows(constants), rows(words)))


if __name__ == '__main__':
    path = os.path.join(sys.argv[1], TABLE)
    with open(path, 'w', newline='\n') as f:
        f.write(text())
    print('wrote', path, len(table()[1]), 'words')
