#!/usr/bin/env python3
"""Build the gamepad radial menu art for Mados from the WoW Forever client.

Reads Forever's own textures and atlas coordinates (UiTextureAtlas*.db2) out of
its CASC storage and writes 3.3.5-loadable TGAs plus the Lua coordinate table
CenturionGamePadRadial.lua reads:

  <out>/Wheel.tga      wheel, header / context backdrops, page dots, controller glyphs
                       (also used by the interact prompt, CenturionGamePadInteract.lua)
  <out>/Segments.tga   the selected and disabled wedges, pre-rotated for each of the
                       8 segments (Forever rotates them with SetRotation, which 3.3.5
                       textures lack)
  <out>/Icons.tga      the segment icons: up, down and disabled
  <lua>                CenturionGamePadRadialArt = { name = { file, l, r, t, b, w, h, uiW, uiH } }

usage: build_gamepad_radial_art.py <forever install> <out dir> <lua file>

Forever's GamepadRadial.xml draws these atlases at their own size (useAtlasSize),
so a piece's UI size is its pixel size. Icons use the "-c60" variants where they
exist, as the game does.
"""
import os
import sys

from build_combined_bags_art import ATLAS, ATLAS_MEMBER, Casc, open_blp, wdc5, write_tga
from PIL import Image

EMOTE_ICON = 3750314   # the icon Forever gives every emote segment

WHEEL = {
    'WheelBg': 'gamepad-radial-menu-wheelbg',
    'TopText': 'gamepad-radial-menu-toptext',
    'BottomText': 'gamepad-radial-menu-bottomtext',
    'DotActive': 'gamepad-radialgamemenu-cursorbg-neutral',
    'DotInactive': 'gamepad-radialgamemenu-cursorbg-inactive',
    'OptionHighlight': 'options_list_active',
}
# glyph name -> (Xbox letters, PlayStation shapes)
GLYPHS = {
    'LB': ('gamepad_ltr_lshoulder_64', 'gamepad_shp_lshoulder_64'),
    'RB': ('gamepad_ltr_rshoulder_64', 'gamepad_shp_rshoulder_64'),
    'B': ('gamepad_ltr_b_64', 'gamepad_shp_circle_64'),
    'DPADUP': ('gamepad_ltr_up_64', 'gamepad_shp_up_64'),
    'DPADDOWN': ('gamepad_ltr_down_64', 'gamepad_shp_down_64'),
    'DPADLEFT': ('gamepad_ltr_left_64', 'gamepad_shp_left_64'),
    'DPADRIGHT': ('gamepad_ltr_right_64', 'gamepad_shp_right_64'),
    # the rest, for the interact prompt (whatever button interact is bound to)
    'A': ('gamepad_ltr_a_64', 'gamepad_shp_cross_64'),
    'X': ('gamepad_ltr_x_64', 'gamepad_shp_square_64'),
    'Y': ('gamepad_ltr_y_64', 'gamepad_shp_triangle_64'),
    'LS': ('gamepad_gen_lstickin_64', 'gamepad_shp_lstickin_64'),
    'RS': ('gamepad_gen_rstickin_64', 'gamepad_shp_rstickin_64'),
    'START': ('gamepad_ltr_menu_64', 'gamepad_shp_menu_64'),
    'BACK': ('gamepad_ltr_view_64', 'gamepad_shp_share_64'),
}
ICONS = ['bags', 'character', 'talents', 'questlog', 'chat', 'gamemenu', 'spellbook',
         'groupfinder', 'fullmap', 'macros', 'guild', 'social', 'group', 'minimapsettings',
         'collections', 'stopwatch', 'calendar', 'controllermap', 'emotes']
SINGLE = {'PvP': 'crosshair_pvp_128', 'PvPOff': 'crosshair_unablepvp_128'}
SEGMENTS = {'Selected': 'gamepad-radial-menu-selected', 'Disabled': 'gamepad-radial-menu-disabled'}


def pack(pieces, W, H, name, out, coords, pad=2):
    """Shelf-pack {key: (image, uiW, uiH)} tallest first into one W x H TGA."""
    sheet = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    x = y = shelf = 0
    for key, (im, uw, uh) in sorted(pieces.items(), key=lambda kv: (-kv[1][0].height, kv[0])):
        if x + im.width > W:
            x, y, shelf = 0, y + shelf + pad, 0
        if y + im.height > H:
            sys.exit('%s is too small' % name)
        sheet.paste(im, (x, y))
        coords[key] = (name, x, x + im.width, y, y + im.height, W, H, uw, uh)
        x += im.width + pad
        shelf = max(shelf, im.height)
    write_tga(sheet, os.path.join(out, name))


def main():
    inst, out, lua = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    c = Casc(inst, 'wowf')
    c.load_root()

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
        return images[fdid].crop((m[5], m[7], m[6], m[8]))

    def first(*names):
        for n in names:
            if n.lower() in members:
                return crop(n)
        sys.exit('no atlas among ' + ', '.join(names))

    coords = {}

    wheel = {k: (im, im.width, im.height) for k, im in ((k, crop(v)) for k, v in WHEEL.items())}
    for key, (xbox, ps) in GLYPHS.items():
        for prefix, member in (('Xbox', xbox), ('PS', ps)):
            im = crop(member)
            wheel[prefix + key] = (im, im.width, im.height)
    pack(wheel, 1024, 1024, 'Wheel.tga', out, coords)

    # Forever: rotation = (index - 1) * 45 - 270 degrees, counter-clockwise like PIL's.
    segments = {}
    for key, member in SEGMENTS.items():
        base = crop(member)
        for i in range(8):
            im = base.rotate(i * 45 - 270, resample=Image.BICUBIC, expand=True)
            segments['%s%d' % (key, i + 1)] = (im, im.width, im.height)
    pack(segments, 1024, 1024, 'Segments.tga', out, coords)

    icons = {}
    for name in ICONS:
        icon = 'gamepad-radial-icon-' + name
        up = first(icon + '-c60', icon + '-up-c60', icon, icon + '-up')
        down = first(icon + '-down-c60', icon + '-down')
        off = first(icon + '-disabled-c60', icon + '-disabled')
        for state, im in (('', up), ('Down', down), ('Disabled', off)):
            icons['Icon_%s%s' % (name, state)] = (im, im.width, im.height)
    for key, member in SINGLE.items():
        im = crop(member)
        icons['Icon_' + key] = (im, im.width, im.height)
    emote = open_blp(fetch(EMOTE_ICON))
    icons['Icon_emote'] = (emote, 38, 38)
    pack({k: (im, w, h) for k, (im, w, h) in icons.items()}, 2048, 1024, 'Icons.tga', out, coords)

    lines = ['-- Generated by tc-lplus clientedits/mados/build_gamepad_radial_art.py from the',
             '-- WoW Forever client: { file, left, right, top, bottom, texture width, texture height,',
             '-- UI width, UI height }. Do not edit by hand.',
             'CenturionGamePadRadialArt = {']
    for name in sorted(coords):
        f, l, r, t, b, w, h, uw, uh = coords[name]
        lines.append('\t%s = { "%s", %d, %d, %d, %d, %d, %d, %g, %g },' % (name, f, l, r, t, b, w, h, uw, uh))
    lines.append('};')
    open(lua, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')
    print('wrote', out, 'and', lua, len(coords), 'pieces')


if __name__ == '__main__':
    main()
