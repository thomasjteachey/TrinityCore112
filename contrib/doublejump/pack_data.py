#!/usr/bin/env python3
r"""Pack the tiled (DJS2) double-jump data as the launcher pack `doublejump-data`.

    pack_data.py --src out --maps 0,1,530,571 --dest /var/www/html/downloads/patches

Writes <dest>/doublejump-data.zip (entries doublejump/<map>.djs, deflated, so the
launcher's extract path '.' drops them into the client's doublejump\ folder),
checks every entry back against its source by md5, and bumps
doublejump-data.version LAST (format %s.%05d, no newline) so a failure never
advertises a half-written archive. Keeps the previous zip/version as .bak-<old>.
"""
import argparse, hashlib, os, shutil, zipfile


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', required=True)
    ap.add_argument('--maps', default='0,1,530,571')
    ap.add_argument('--dest', required=True)
    a = ap.parse_args()
    zp = os.path.join(a.dest, 'doublejump-data.zip')
    vp = os.path.join(a.dest, 'doublejump-data.version')
    old = open(vp).read().strip() if os.path.exists(vp) else None
    tmp = zp + '.tmp'
    files = [(os.path.join(a.src, f'{int(m):03d}.djs'), f'doublejump/{int(m):03d}.djs') for m in a.maps.split(',')]
    with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for src, name in files:
            z.write(src, name)
    with zipfile.ZipFile(tmp) as z:
        for src, name in files:
            if hashlib.md5(z.read(name)).digest() != hashlib.md5(open(src, 'rb').read()).digest():
                os.remove(tmp)
                raise SystemExit(f'{name}: round trip mismatch')
    if old:
        shutil.copy2(zp, f'{zp}.bak-{old}')
        shutil.copy2(vp, f'{vp}.bak-{old}')
    os.replace(tmp, zp)
    major, minor = (old or '1.00000').split('.')
    new = '%s.%05d' % (major, int(minor) + 1)
    with open(vp, 'w') as f:
        f.write(new)
    print(f'{zp}: {os.path.getsize(zp)} bytes, version {old} -> {new}')


if __name__ == '__main__':
    main()
