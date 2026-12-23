#!/usr/bin/env python3
"""Build the Combined Backpack art for Mados from the WoW Forever client.

Reads Forever's own textures and atlas coordinates (UiTextureAtlas*.db2) out of
its CASC storage and writes 3.3.5-loadable TGAs plus the Lua coordinate table
CenturionCombinedBags.lua reads:

  <out>/Bags.tga        every non-tiling piece, packed
  <out>/EdgeTop.tga     the frame's tiling metal edges, one tile each
  <out>/EdgeBottom.tga
  <out>/EdgeLeft.tga
  <out>/EdgeRight.tga
  <out>/BagSort.wav     the Clean Up sound (needs ffmpeg on PATH)
  <lua>                 CenturionCombinedBagsArt = { name = { file, l, r, t, b, w, h, uiW, uiH } }

usage: build_combined_bags_art.py <forever install> <out dir> <lua file>

Forever (product wowf) draws its frames with the "-c60" atlas variants; where
those exist they are used, as the game does. The -2x pieces are drawn at half
their pixel size.
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, '..', '..', '..', '..', 'tools', 'forevershaders'))
sys.path.insert(0, TOOLS)
from casc import Casc  # noqa: E402
from PIL import Image  # noqa: E402

ATLAS_MEMBER = 897532
ATLAS = 897470
WHITE_ICON_FRAME = 651080          # Interface\Common\WhiteIconFrame.blp
SORT_SOUND = 1045703               # sound\interface\ui_bagsorting_01.ogg

# name used in Lua -> (atlas member, UI scale). UI size = pixel size * scale.
PIECES = {
    'TopLeft': ('ui-frame-portraitmetal-cornertopleftsmall-c60-2x', 0.5),
    'TopRight': ('ui-frame-metal-cornertopright-c60-2x', 0.5),
    'BottomLeft': ('ui-frame-metal-cornerbottomleft-c60-2x', 0.5),
    'BottomRight': ('ui-frame-metal-cornerbottomright-c60-2x', 0.5),
    'BgBottomLeft': ('uiframebackground-nineslice-cornerbottomleft', 1),
    'BgBottomRight': ('uiframebackground-nineslice-cornerbottomright', 1),
    'CloseUp': ('redbutton-exit-c60', 1),
    'CloseDown': ('redbutton-exit-pressed-c60', 1),
    'CloseDisabled': ('redbutton-exit-disabled-c60', 1),
    'CloseHighlight': ('redbutton-highlight-c60', 1),
    'SortUp': ('bags-button-autosort-up', 0.5),
    'SortDown': ('bags-button-autosort-down', 0.5),
    'RoundHighlight': ('bags-roundhighlight', 1),
    'JunkCoin': ('bags-junkcoin', 1),
    'CoinLeft': ('common-coinbox-left', 0.5),
    'CoinRight': ('common-coinbox-right', 0.5),
    'CoinCenter': ('_common-coinbox-center', 0.5),
    'SearchLeft': ('common-search-border-left-c60', 0.5),
    'SearchMiddle': ('common-search-border-middle-c60', 0.5),
    'SearchRight': ('common-search-border-right-c60', 0.5),
    'SearchIcon': ('common-search-magnifyingglass', 1),
    'SearchClear': ('common-search-clearbutton', 1),
    'ItemSlot': ('bags-item-slot64-c60-2x', 0.5),
}
EDGES = {
    'EdgeTop': '_ui-frame-metal-edgetop-c60-2x',
    'EdgeBottom': '_ui-frame-metal-edgebottom-c60-2x',
    'EdgeLeft': '!ui-frame-metal-edgeleft-c60-2x',
    'EdgeRight': '!ui-frame-metal-edgeright-c60-2x',
}


def wdc5(data, string_fields=()):
    """Rows of a WDC5 table: {id: [field values]}. Enough for the atlas tables."""
    assert data[:4] == b'WDC5'
    hdr = '<IIIIIIIIIHHIIIIIII'
    (rc, fc, rs, sts, th, lh, minid, maxid, loc, flags, idx, tfc, bpo, lcc, fsis, cds, pds, scount) = struct.unpack_from(hdr, data, 136)
    off = 136 + struct.calcsize(hdr)
    secs = [struct.unpack_from('<QIIIIIIII', data, off + 40 * i) for i in range(scount)]
    off += 40 * scount + 4 * tfc
    finfo = [struct.unpack_from('<HHIIIII', data, off + 24 * i) for i in range(fsis // 24)]
    off += fsis
    pallet = data[off:off + pds]
    off += pds + cds
    pal_off, po = [], 0
    for f in finfo:
        pal_off.append(po)
        if f[3] in (3, 4):
            po += f[2]
    blocks, R, S = [], b'', b''
    for tact, foff, src, ssz, ore, idls, rels, omc, ctc in secs:
        recs = data[foff:foff + src * rs]
        p = foff + src * rs
        strs = data[p:p + ssz]
        p += ssz
        ids = struct.unpack_from('<%dI' % (idls // 4), data, p) if idls else None
        blocks.append((len(R), src, ids, tact, recs))
        R += recs
        S += strs
    rows = {}
    for base, src, ids, tact, recs in blocks:
        if tact and not any(recs[:64]):
            continue                       # encrypted section we have no key for
        for r in range(src):
            rec = R[base + r * rs: base + (r + 1) * rs]
            vals = []
            for fi, (bo, bs, ads, st, v1, v2, v3) in enumerate(finfo):
                v = int.from_bytes(rec[bo // 8:(bo + bs + 7) // 8 + 1], 'little') >> (bo % 8) & ((1 << bs) - 1)
                if st == 0 and fi in string_fields:
                    so = base + r * rs + bo // 8 + v - len(R)
                    v = S[so:S.find(b'\0', so)].decode('utf-8', 'replace')
                elif st == 3:
                    v = struct.unpack_from('<I', pallet, pal_off[fi] + 4 * v)[0]
                vals.append(v)
            rows[ids[r] if ids else vals[idx]] = vals
    return rows


def open_blp(data):
    """BLP2 to RGBA. PIL reads the DXT and palette kinds, not uncompressed BGRA (encoding 3)."""
    if data[:4] == b'BLP2' and data[8] == 3:
        w, h = struct.unpack_from('<II', data, 12)
        off = struct.unpack_from('<I', data, 20)[0]
        return Image.frombytes('RGBA', (w, h), data[off:off + w * h * 4], 'raw', 'BGRA')
    with tempfile.NamedTemporaryFile(suffix='.blp', delete=False) as t:
        t.write(data)
    try:
        return Image.open(t.name).convert('RGBA')
    finally:
        os.unlink(t.name)


def main():
    inst, out, lua = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    c = Casc(inst, 'wowf')
    c.load_root()      # fresh: the cached root.pkl can predate the art

    def fetch(fid):
        ents = c.root[fid]
        ck = next((e[0] for e in ents if e[1] & 2), ents[0][0])
        return c.by_ckey(ck)

    members = {v[0].lower(): v for v in wdc5(fetch(ATLAS_MEMBER), {0}).values() if isinstance(v[0], str)}
    atlases = wdc5(fetch(ATLAS))
    images = {}

    def crop(member):
        m = members[member.lower()]
        fdid = atlases[m[2]][1]
        if fdid not in images:
            images[fdid] = open_blp(fetch(fdid))
        left, right, top, bottom = m[5], m[6], m[7], m[8]
        return images[fdid].crop((left, top, right, bottom))

    crops = {name: (crop(member), scale) for name, (member, scale) in PIECES.items()}
    crops['IconBorder'] = (open_blp(fetch(WHITE_ICON_FRAME)), 37 / 64)

    # Shelf-pack, tallest first, 2 px apart.
    W, H, pad = 1024, 512, 2
    sheet = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    x = y = shelf = 0
    coords = {}
    for name, (im, scale) in sorted(crops.items(), key=lambda kv: -kv[1][0].height):
        if x + im.width > W:
            x, y, shelf = 0, y + shelf + pad, 0
        if y + im.height > H:
            sys.exit('Bags.tga is too small')
        sheet.paste(im, (x, y))
        coords[name] = ('Bags.tga', x, x + im.width, y, y + im.height, W, H, im.width * scale, im.height * scale)
        x += im.width + pad
        shelf = max(shelf, im.height)
    write_tga(sheet, os.path.join(out, 'Bags.tga'))

    for name, member in EDGES.items():
        im = crop(member)
        tile = Image.new('RGBA', (256, 256), (0, 0, 0, 0))
        tile.paste(im, (0, 0))
        write_tga(tile, os.path.join(out, name + '.tga'))
        coords[name] = (name + '.tga', 0, im.width, 0, im.height, 256, 256, im.width / 2, im.height / 2)

    lines = ['-- Generated by tc-lplus clientedits/mados/build_combined_bags_art.py from the',
             '-- WoW Forever client: { file, left, right, top, bottom, texture width, texture height,',
             '-- UI width, UI height }. Do not edit by hand.',
             'CenturionCombinedBagsArt = {']
    for name in sorted(coords):
        f, l, r, t, b, w, h, uw, uh = coords[name]
        lines.append('\t%s = { "%s", %d, %d, %d, %d, %d, %d, %g, %g },' % (name, f, l, r, t, b, w, h, uw, uh))
    lines.append('};')
    open(lua, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')

    ogg = os.path.join(out, 'BagSort.ogg')
    open(ogg, 'wb').write(fetch(SORT_SOUND))
    try:
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', ogg, os.path.join(out, 'BagSort.wav')], check=True)
        os.unlink(ogg)
    except (OSError, subprocess.CalledProcessError) as e:
        print('BagSort.wav not made (%s); BagSort.ogg left in place' % e)
    print('wrote', out, 'and', lua)


def write_tga(im, path):
    """Uncompressed 32-bit, bottom-left origin: what the 3.3.5 loader reads."""
    w, h = im.size
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, w, h, 32, 8)
    body = im.transpose(Image.FLIP_TOP_BOTTOM).tobytes('raw', 'BGRA')
    open(path, 'wb').write(header + body)


if __name__ == '__main__':
    main()
