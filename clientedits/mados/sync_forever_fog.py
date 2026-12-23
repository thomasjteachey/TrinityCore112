"""Refresh the Mados V2 fog tracks from a local WoW Forever installation.

Pass --data the forever_data directory from the current runtime. Without
--output this compares only. Stage the result as forever_data/hd_forever_fog.txt
in a copy of that runtime, leaving the other world-light tables untouched.
"""

import argparse
from collections import defaultdict
from hashlib import md5
import math
from pathlib import Path
import struct
import sys


LIGHT_DATA = 1375580
VOLUME_FOG = 7492879
# WDC5 layouts for wowf 1.60.1.71619. Column indices below depend on these.
LAYOUTS = {LIGHT_DATA: 0x360DA016, VOLUME_FOG: 0x24290E20}
FLOAT_COLUMNS = (5, 6, 7, 8, 10, 11, 12, 14, 15, 25, 26)
DRAW_LAYER = 8


def records(casc, file_id, fields):
    """Read selected scalar fields and the parent for each physical record."""
    (entry,) = casc.root[file_id]
    data = casc.by_ckey(entry[0])
    if not data or md5(data).digest() != entry[0] or data[:4] != b'WDC5':
        raise ValueError(f'Invalid local DB2 {file_id}')
    (count, _, stride, _, _, layout, _, _, _, _, _, columns, _, _,
     storage_size, _, palette_size, sections) = struct.unpack_from('<9I2H7I', data, 136)
    if layout != LAYOUTS[file_id] or sections != 1 or storage_size != columns * 24:
        raise ValueError(f'Unsupported {file_id} layout {layout:#x}')
    key, start, rows, strings, _, ids, relations, sparse, copies = struct.unpack_from('<Q8I', data, 204)
    offset = start + rows * stride + strings + ids
    if (key or sparse or copies or rows != count or not rows or relations != 12 + rows * 8
            or offset + relations != len(data) or struct.unpack_from('<I', data, offset)[0] != rows):
        raise ValueError(f'Unsupported section or relationships in {file_id}')
    parents = {index: parent for parent, index in struct.iter_unpack('<II', data[offset + 12:])}
    if parents.keys() != set(range(rows)):
        raise ValueError(f'Missing or duplicate relationship in {file_id}')

    descriptors = 244 + columns * 4
    palette = descriptors + storage_size
    readers = {}
    for column in range(columns):
        bit, width, size, kind = struct.unpack_from('<HHII', data, descriptors + column * 24)
        if column in fields:
            if kind not in (1, 3, 5) or bit + width > stride * 8 or not width:
                raise ValueError(f'Unsupported packing in {file_id} field {column}')
            lookup = struct.unpack_from(f'<{size // 4}I', data, palette) if kind == 3 else None
            readers[column] = bit, (1 << width) - 1, lookup
        if kind in (3, 4):
            palette += size
    if palette != descriptors + storage_size + palette_size or readers.keys() != set(fields):
        raise ValueError(f'Invalid field table in {file_id}')
    for index in range(rows):
        pos = start + index * stride
        packed = int.from_bytes(data[pos:pos + stride], 'little')
        values = {}
        for column, (bit, mask, lookup) in readers.items():
            value = (packed >> bit) & mask
            values[column] = lookup[value] if lookup is not None else value
        yield parents[index], values


def read_forever(casc):
    # LightDataGlobalVolumeFog -> LightData -> light setting and half-minute key.
    times = {}
    for setting, row in records(casc, LIGHT_DATA, (0, 2)):
        if row[0] in times:
            raise ValueError('Duplicate LightData ID')
        times[row[0]] = setting, row[2] & 0xffff
    layers = {}
    for parent, row in records(casc, VOLUME_FOG, (1, 2, 3, 22, 23, *FLOAT_COLUMNS)):
        if not row[22] & DRAW_LAYER:
            continue
        key = (*times[parent], row[23])
        if key in layers:
            raise ValueError(f'Duplicate Forever fog layer {key}')
        floats = struct.unpack('<11f', struct.pack('<11I', *(row[i] for i in FLOAT_COLUMNS)))
        layers[key] = (row[22], row[1], row[2], row[3], *floats)
    return layers


def mapped_settings(data):
    lights = {}
    for line in (data / 'ar_world_light.txt').read_bytes().splitlines():
        if line.startswith(b'R Light '):
            light, continent = line.split()[2:4]
            lights[int(light)] = int(continent)
    mapped = set()
    for line in (data / 'hd_forever_light.txt').read_bytes().splitlines():
        if line.startswith(b'L '):
            light, continent, *slots = map(int, line.split()[1:])
            if len(slots) != 8 or lights.get(light) != continent:
                raise ValueError(f'Invalid light mapping for light {light}')
            mapped.update(slot for slot in slots if slot)
    return mapped


def parse(data):
    lines = data.decode('ascii').splitlines()
    header, rows, times = [], {}, defaultdict(set)
    for line in lines:
        if not rows and (line.startswith('#') or line == 'V 2'):
            header.append(line)
            continue
        parts = line.split()
        if len(parts) != 19 or parts[0] != 'F' or len(line) >= 510:
            raise ValueError(f'Invalid fog record {line!r}')
        key = setting, time, layer = tuple(map(int, parts[1:4]))
        times[setting].add(time)
        if (key in rows or not 0 <= time < 2880 or not 0 <= layer < 3
                or len(times[setting]) > 32 or not int(parts[4]) & DRAW_LAYER
                or not all(math.isfinite(float(x)) for x in parts[8:])):
            raise ValueError(f'Invalid layer or time key {key}')
        rows[key] = line
    if 'V 2' not in header or not rows or list(rows) != sorted(rows):
        raise ValueError('Expected a sorted Mados V2 fog file')
    return header, rows


def format_row(key, values):
    setting, time, layer = key
    flags, sun, base, shadow, *floats = values
    # Nine significant digits are enough for a lossless strtof round trip.
    return (f'F {setting} {time} {layer} {flags} {sun:06X} {base:06X} {shadow:06X} '
            + ' '.join(format(x, '.9g') for x in floats))


def merge(data, mapped, forever):
    header, old = parse(data)
    # Replace entire tracks. Keeping obsolete keys changes interpolation between
    # their neighbours. Unmapped tracks and Mados-only settings stay verbatim.
    shared = mapped & {k[0] for k in forever}
    if not shared or not any(key[0] in shared for key in old):
        raise ValueError('No matching Forever fog profiles')
    new = {k: line for k, line in old.items() if k[0] not in shared}
    for key, values in forever.items():
        if key[0] not in shared:
            continue
        line = old.get(key)
        if line:
            fields = line.split()
            previous = (int(fields[4]), *(int(c, 16) for c in fields[5:8]), *map(float, fields[8:]))
            if struct.pack('<4I11f', *previous) == struct.pack('<4I11f', *values):
                new[key] = line
                continue
        new[key] = format_row(key, values)
    eol = '\r\n' if b'\r\n' in data else '\n'
    result = (eol.join(header + [new[k] for k in sorted(new)]) + eol).encode('ascii')
    parse(result)
    print(f'{len(shared)} mapped profiles, {len(new)} total rows, '
          f'{len(new.keys() - old.keys())} added, {len(old.keys() - new.keys())} removed, '
          f'{sum(old[k] != new[k] for k in old.keys() & new.keys())} updated')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--forever', type=Path, required=True, help='WoW folder containing .build.info')
    parser.add_argument('--data', type=Path, required=True)
    parser.add_argument('--casc-tools', type=Path, required=True, help='Directory containing forevershaders/casc.py')
    parser.add_argument('--output', type=Path, help='New staging file, never overwrites the input')
    args = parser.parse_args()
    sys.path.insert(0, str(args.casc_tools))
    from casc import Casc
    casc = Casc(str(args.forever), 'wowf')
    casc.load_root()
    print('WoW Forever', casc.version)
    original = (args.data / 'hd_forever_fog.txt').read_bytes()
    result = merge(original, mapped_settings(args.data), read_forever(casc))
    if args.output:
        with args.output.open('xb') as out:
            out.write(result)


if __name__ == '__main__':
    main()
