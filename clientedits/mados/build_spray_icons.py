#!/usr/bin/env python3
"""List the WoW icons a player can win as a spray (the Random Spray box).

Reads every Interface\\Icons picture of the standard 3.3.5 enUS client, the ones every player has
whatever packs they run, leaves out blanks and copies of a picture already listed, and writes

  spray_icons.txt        beside this script, one name a line. The line number decides the icon's
                         number on the wire and in the database (first line = FIRST_ICON), so the
                         file only ever grows at the end: icons in it stay where they are, new
                         ones are added below
  <client>/WoW/Source/WorldClient/SprayIcons.cpp
  <server>/src/server/game/Miscellaneous/SprayIcons.h

usage: build_spray_icons.py --data <client Data dir> --client <centurion-mados> [--server <tc-lplus>]
                            [--sheet <png>]
       build_spray_icons.py --client ... --server ...      only writes the sources from the list

Needs C:\\Projects\\Gamedev\\wow\\tools\\mpqpy (mpqread.py), or MPQPY in the environment.
"""
import argparse
import hashlib
import io
import os
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
LIST = os.path.join(HERE, 'spray_icons.txt')
FIRST_ICON = 101        # 1 to 100 are kept for our own emblems
# Newest first: a patch's picture replaces the older one of the same name.
ARCHIVES = ['enUS/patch-enUS-3.MPQ', 'enUS/patch-enUS-2.MPQ', 'enUS/patch-enUS.MPQ',
            'enUS/lichking-locale-enUS.MPQ', 'enUS/expansion-locale-enUS.MPQ',
            'enUS/locale-enUS.MPQ']
FOLDER = 'interface\\icons\\'


def open_archive(path):
    sys.path.insert(0, os.environ.get('MPQPY', r'C:\Projects\Gamedev\wow\tools\mpqpy'))
    from mpqread import MPQ
    return MPQ(path)


def read_icons(job):
    """[(name, digest or None for a blank one, 32 x 32 RGB)] of some icons of one archive."""
    from PIL import Image
    import numpy as np
    path, names = job
    archive = open_archive(path)
    out = []
    for name in names:
        try:
            data = archive.extract(name)
            picture = Image.open(io.BytesIO(data)).convert('RGBA')
        except Exception as error:                      # a picture the client could not show either
            out.append((name, None, repr(error)[:80]))
            continue
        pixels = np.asarray(picture)
        width, height = picture.size
        seen = pixels[..., 3] > 8
        if width != height or width < 32 or seen.mean() < 0.5 or pixels[..., :3][seen].std() < 6:
            out.append((name, None, 'blank or not square'))
            continue
        small = picture.convert('RGB').resize((32, 32), Image.BOX)
        # the same picture saved twice may differ in a few bits of its compression
        digest = hashlib.md5((np.asarray(small, dtype=np.uint16) // 12).tobytes()).hexdigest()
        out.append((name, digest, small.tobytes()))
    return out


def collect(data):
    """{lower-case name: (name as written, digest, thumbnail)}, and what was left out."""
    jobs, taken = [], set()
    for archive in ARCHIVES:
        path = os.path.join(data, archive)
        listed = open_archive(path).extract('(listfile)').decode('latin1').replace(';', '\n')
        names = []
        for line in listed.split('\n'):
            name = line.strip()
            low = name.lower()
            if low.startswith(FOLDER) and low.endswith('.blp') and low not in taken:
                taken.add(low)
                names.append(name)
        jobs += [(path, names[i:i + 400]) for i in range(0, len(names), 400)]
    found, dropped = {}, []
    with ProcessPoolExecutor(max_workers=6) as pool:
        for rows in pool.map(read_icons, jobs):
            for name, digest, extra in rows:
                short = name[len(FOLDER):-4]
                if digest is None:
                    dropped.append((short, extra))
                else:
                    found[short.lower()] = (short, digest, extra)
    return found, dropped


def update_list(found):
    kept = []
    if os.path.exists(LIST):
        with open(LIST, encoding='ascii') as lines:
            kept = [line.rstrip('\n') for line in lines if line.strip()]   # some names end in a space
    pictures = {found[name.lower()][1] for name in kept if name.lower() in found}
    names = {name.lower() for name in kept}
    added = 0
    for low in sorted(found):
        short, digest, _ = found[low]
        if low in names or digest in pictures:
            continue
        pictures.add(digest)
        kept.append(short)
        added += 1
    with open(LIST, 'w', encoding='ascii', newline='\n') as out:
        out.write('\n'.join(kept) + '\n')
    return kept, added


def write_client(names, root):
    path = os.path.join(root, 'WoW', 'Source', 'WorldClient', 'SprayIcons.cpp')
    with open(path, 'w', encoding='ascii', newline='\n') as out:
        out.write('// Written by tc-lplus clientedits/mados/build_spray_icons.py from spray_icons.txt: do not edit.\n'
                  '// The WoW icons that can be sprayed, by number: the first is Sprays::FIRST_ICON. Only ever add at the end.\n\n'
                  '#include "Sprays.h"\n\n'
                  'const char* const Sprays::s_icons[] = {\n')
        for name in names:
            out.write('    "%s",\n' % name)
        out.write('};\n\nconst uint32_t Sprays::s_iconCount = sizeof(Sprays::s_icons) / sizeof(Sprays::s_icons[0]);\n')
    return path


def write_server(names, root):
    path = os.path.join(root, 'src', 'server', 'game', 'Miscellaneous', 'SprayIcons.h')
    with open(path, 'w', encoding='ascii', newline='\n') as out:
        out.write('// Written by clientedits/mados/build_spray_icons.py from spray_icons.txt: do not edit.\n\n'
                  '#ifndef TRINITY_SPRAYICONS_H\n#define TRINITY_SPRAYICONS_H\n\n'
                  '#include "Define.h"\n\n'
                  'namespace Sprays\n{\n'
                  '    // The WoW icons that come out of the Random Spray box have the numbers from here on; the client\n'
                  '    // knows which picture each one is.\n'
                  '    constexpr uint32 FIRST_ICON = %d;\n'
                  '    constexpr uint32 ICONS = %d;\n'
                  '}\n\n#endif\n' % (FIRST_ICON, len(names)))
    return path


def write_sheet(names, found, path):
    from PIL import Image
    columns = 80
    sheet = Image.new('RGB', (columns * 24, (len(names) + columns - 1) // columns * 24))
    for i, name in enumerate(names):
        row = found.get(name.lower())
        if row:
            picture = Image.frombytes('RGB', (32, 32), row[2]).resize((24, 24))
            sheet.paste(picture, (i % columns * 24, i // columns * 24))
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--data')
    parser.add_argument('--client')
    parser.add_argument('--server')
    parser.add_argument('--sheet')
    options = parser.parse_args()
    if options.data:
        found, dropped = collect(options.data)
        names, added = update_list(found)
        print('%d icons read, %d left out as blank or broken, %d in the list (%d new)'
              % (len(found) + len(dropped), len(dropped), len(names), added))
        for name, why in dropped[:12]:
            print('  left out: %s (%s)' % (name, why))
        if options.sheet:
            write_sheet(names, found, options.sheet)
    else:
        with open(LIST, encoding='ascii') as lines:
            names = [line.rstrip('\n') for line in lines if line.strip()]
    if options.client:
        print(write_client(names, options.client))
    if options.server:
        print(write_server(names, options.server))


if __name__ == '__main__':
    main()
