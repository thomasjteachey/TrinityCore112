"""Stage or verify the Legacy window in Eternity's realm MPQ. Never modifies an archive.

Put mpqread on PYTHONPATH. Pass the published eternity.MPQ, the current realm's
--realm-dbc, and the --art root containing Interface from build_legacy_window_art.py
and forever_icons.py. With --out, write only missing files and the merged SpellIcon
to a fresh directory. --base-dbc supplies the client's effective Achievement*.dbc
if absent from the realm archive. Without --out, check the packed files directly.
"""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

from mpqread import MPQ
from forever_icons import ICON_IDS, TREES, WINDOW_ICONS

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'blood_beneath_arena'))
from dbcrow import DBC

WINDOW = ['Legacy', 'BgTrack', 'BgChallenges', 'BgTrees', 'MicroUp', 'MicroDown', 'MicroDisabled']
# build_legacy_data.py allocates four additional icons for the perk trees.
LEGACY_ICONS = [5200, 5201, 5202, 5203, *ICON_IDS.values()]
CHALLENGES = {'Achievement': 96, 'Achievement_Category': 19, 'Achievement_Criteria': 102}


def textures():
    for name in [*WINDOW, *TREES.values()]:
        yield f'Interface/Centurion/Legacy/{name}.tga'
    for name in [*ICON_IDS, *WINDOW_ICONS]:
        yield f'Interface/Icons/{name}.blp'


def merge_icons(data, realm, scratch):
    # The client also has client-only spell icons. Never install the server table wholesale.
    path = scratch / 'SpellIcon.dbc'
    path.write_bytes(data)
    client, source = DBC(path), DBC(realm / path.name)
    if client.f != 2 or source.f != 2:
        raise ValueError('Unexpected SpellIcon layout')
    template = client.u(client.recs[0], 0)
    for icon in LEGACY_ICONS:
        row = source.row(icon)
        name = row and source.s(source.u(row, 1))
        if not name:
            raise ValueError(f'Missing realm SpellIcon {icon}')
        old = client.row(icon)
        if old is None:
            client.append(template, icon, strings={1: name})
        elif client.s(client.u(old, 1)) != name:
            raise ValueError(f'Conflicting client SpellIcon {icon}')
    client.save(str(path))
    return path.read_bytes()


def challenges(name, current, args, scratch):
    file = name + '.dbc'
    target = args.realm_dbc / file
    wanted = target.read_bytes()
    if current == wanted or not args.out:
        return wanted
    if current is None:
        if not args.base_dbc:
            raise ValueError(f'Missing {file} in archive. Supply --base-dbc to stage it.')
        current = (args.base_dbc / file).read_bytes()
    # The realm generator appends the Legacy records and their strings to the stock
    # client data. Reject a different base instead of overwriting unrelated edits.
    path = scratch / file
    path.write_bytes(current)
    base, full = DBC(path), DBC(target)
    if (full.f != base.f or full.n != base.n + CHALLENGES[name]
            or full.recs[:base.n] != base.recs or not full.strings.startswith(base.strings)):
        raise ValueError(f'{file} is not a pure Legacy extension of the client table')
    return wanted


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('--art', required=True, type=Path)
    parser.add_argument('--realm-dbc', required=True, type=Path)
    parser.add_argument('--base-dbc', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    archive = MPQ(str(args.archive))
    changes = {}

    def read(key):
        return archive.extract(key.replace('/', '\\'))

    for key in textures():
        wanted = (args.art / key).read_bytes()
        current = read(key)
        if not wanted or (current is not None and current != wanted):
            raise ValueError(f'Empty or conflicting texture: {key}')
        if current is None:
            changes[key] = wanted

    with TemporaryDirectory() as tmp:
        scratch = Path(tmp)
        key = 'DBFilesClient/SpellIcon.dbc'
        current = read(key)
        if not current:
            sys.exit('Missing client SpellIcon.dbc in realm archive')
        merged = merge_icons(current, args.realm_dbc, scratch)
        if current != merged:
            changes[key] = merged
        for name in CHALLENGES:
            key = f'DBFilesClient/{name}.dbc'
            current = read(key)
            wanted = challenges(name, current, args, scratch)
            if current != wanted:
                changes[key] = wanted

    if not changes:
        print('Legacy window textures, spell icons and challenge tables verified in the archive.')
        return
    if not args.out:
        sys.exit('Incomplete Legacy archive: ' + ', '.join(changes))
    args.out.mkdir()
    for key, data in changes.items():
        path = args.out / key
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    print(f'Staged {len(changes)} Legacy files in {args.out}')


if __name__ == '__main__':
    main()
