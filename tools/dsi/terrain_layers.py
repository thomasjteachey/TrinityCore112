"""Restore original static terrain layers in a staged copy of a converted map.

python terrain_layers.py <staged World/Maps/2997> [map-id]

Run independently on each package's own ADTs. The final MCL8 IFF block
leaves all legacy data and offsets intact. Mados reads two BGRA8 weight
maps per extended chunk. RGB of map 0 holds weights 1..3, A is reserved
for shadow. RGBA of map 1 holds weights 4..7. Layer 0 gets the remainder.
"""
from pathlib import Path
import struct
import sys

import numpy as np

RECORD = 32 + 2 * 64 * 64 * 4
FOOTER = 256 * 2 + 8


def original(b):
    if b[-4:] != b'MCL8':
        return b
    size, = struct.unpack_from('<I', b, len(b) - 8)
    start = len(b) - size - 8
    if (start < 0 or size < FOOTER or (size - FOOTER) % RECORD or
            b[start:start+8] != struct.pack('<4sI', b'8LCM', size)):
        raise ValueError('invalid MCL8 trailer')
    return b[:start]


def texture_key(path):
    return path.lower().replace('/', '\\').removesuffix('.blp').removesuffix('_s')


def extend(b, tile, weights):
    b = original(b)
    if b[:4] != b'REVM' or b[12:16] != b'RDHM':
        raise ValueError('expected a converted ADT')
    index, names = struct.unpack_from('<II', b, 24)
    if b[20+index:24+index] != b'NICM' or b[20+names:24+names] != b'XETM':
        raise ValueError('missing MCIN or MTEX')
    length, = struct.unpack_from('<I', b, 24 + names)
    textures = b[28+names:28+names+length].rstrip(b'\0').decode('latin1').split('\0')
    slots = [0] * 256
    records = bytearray()
    for chunk in tile['chunks']:
        layers = chunk['layers']
        if len(layers) <= 4:
            continue
        x, y = chunk['ix'], chunk['iy']
        i = 16*y + x
        if not (0 <= x < 16 and 0 <= y < 16) or slots[i]:
            raise ValueError('invalid or repeated terrain chunk')
        offset, = struct.unpack_from('<I', b, 28 + index + 16*i)
        if b[offset:offset+4] != b'KNCM' or struct.unpack_from('<3I', b, offset+12) != (x, y, 4):
            raise ValueError(f'wrong fallback chunk at {x},{y}')
        if len(layers) > 8 or any(l['flags'] & ~0x300 for l in layers):
            raise ValueError(f'expected 5..8 static layers at {x},{y}')
        ids = [l['tex'] for l in layers]
        for k in ids:
            if texture_key(textures[k]) != texture_key(tile['textures'][k]):
                raise ValueError(f'texture {k} differs: {textures[k]} / {tile["textures"][k]}')

        # Round cumulative weights so the eight channels still sum to 255.
        ends = np.rint(weights(layers).cumsum(0) * 255).astype(np.int16)
        planes = np.zeros((8, 64, 64), np.uint8)
        planes[1:len(ids)] = np.diff(ends, axis=0)
        planes[0].fill(255)
        slots[i] = 1 + len(records) // RECORD
        records.extend(struct.pack('<8I', *(ids + [ids[0]] * (8 - len(ids)))))
        for order in ([3, 2, 1, 0], [6, 5, 4, 7]):
            records.extend(planes[order].transpose(1, 2, 0).tobytes())
    if not records:
        return b
    size = len(records) + FOOTER
    return b + struct.pack('<4sI', b'8LCM', size) + records + struct.pack('<256HI4s', *slots, size, b'MCL8')


def main(folder, map_id=2997):
    from reground import Forever, weights
    source = Forever(int(map_id))
    for x, y in sorted(source.tiles):
        path = Path(folder) / f'{map_id}_{x}_{y}.adt'
        before = path.read_bytes()
        tile = source.tile(x, y)
        if tile['tex_fdids']:
            tile['textures'] = [source.name(fid) if fid else tile['textures'][i]
                                for i, fid in enumerate(tile['tex_fdids'])]
        after = extend(before, tile, weights)
        if after != before:
            path.write_bytes(after)
            print(path.name, len(after) - len(before))


if __name__ == '__main__':
    main(*sys.argv[1:])
