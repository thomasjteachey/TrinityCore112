"""Check staged WDBCs, plus the local project's art dependencies when available."""
import argparse
import sys
from pathlib import Path

from stage import ART, CLIENT, DBC, catalog


def check_tables(root, out):
    mounts = catalog()
    tables = set()
    for path in out.rglob('*.dbc'):
        before = DBC(str(root / path.relative_to(out)))
        db = DBC(str(path))
        assert before.recs == db.recs[:before.n] and db.strings.startswith(before.strings), path
        rows = dict(zip(db.ids(), db.recs))
        models = {}
        for m in mounts:
            model = models.setdefault(m.model, m.entry)
            r = rows[model if path.stem == 'CreatureModelData' else m.entry]
            u = lambda k: db.u(r, k)
            s = lambda k: db.s(u(k))
            if path.stem == 'Spell':
                assert (s(136), u(133), u(110)) == (m.name, m.spell_icon, m.entry), path
                assert [u(k) for k in (71, 72, 73, 81, 95, 96, 97)] == [6, 6, 0, 99, 78, 32, 0], path
            elif path.stem == 'SkillLineAbility':
                assert [u(k) for k in (1, 2, 3, 4)] == [777, m.entry, 0, 0], path
            elif path.stem == 'Item':
                assert [u(k) for k in (1, 2, 5)] == [15, 5, m.item_display], path
            elif path.stem == 'CreatureDisplayInfo':
                assert (u(1), u(5), s(6), s(7)) == (model, m.alpha, str(m.texture1), str(m.texture2 or '')), path
                assert abs(db.fl(r, 4) - m.scale) < 1e-5, path
            elif path.stem == 'CreatureModelData':
                assert s(2) == rf'{ART}\{m.model}.mdx' and abs(db.fl(r, 16) - m.mount_height) < 1e-5, path
            else:
                raise ValueError(path)
        tables.add(path.relative_to(out))
    expected = set()
    for folder in [Path("centurion"), Path("eternity"), *(Path("client") / pack for pack in CLIENT)]:
        for table in ("CreatureModelData", "CreatureDisplayInfo", "Item", "Spell", "SkillLineAbility"):
            path = folder / (table + ".dbc")
            if (root / path).exists():
                expected.add(path)
    assert tables == expected, tables ^ expected
    print(f'{len(tables)} tables checked for {len(mounts)} mounts. Existing data preserved.')


def check_art(out, tools):
    sys.path.insert(0, str(tools))
    import build_art
    import convert_m2
    import source

    build_art.start()
    models, textures = {}, set()
    for path in (out / 'art.txt').read_text().splitlines():
        name, fid = build_art.find(path.lower())[0]
        assert fid == int(Path(name).stem), path
        data = source.by_id(fid, Path(name).suffix)
        if name.endswith('.blp'):
            assert data and build_art.usable(data), name
            textures.add(fid)
            continue
        result = convert_m2.convert(fid, data, build_art.model_texture)
        convert_m2.validate(result.m2, result.skin)
        # The mount point must resolve through the attachment lookup, not just exist.
        lookup = [v for v, in convert_m2.records(result.m2, 248, 'h')]
        attachments = list(convert_m2.records(result.m2, 240, 'I36s'))
        assert lookup[34] >= 0 and attachments[lookup[34]][0] == 34, name
        for texture in result.textures:
            assert build_art.usable(source.by_id(texture, '.blp')), texture
        models[fid] = {v[0] for v in convert_m2.records(result.m2, 80, '4I')}
    for m in catalog():
        assert m.texture1 in textures and (not m.texture2 or m.texture2 in textures), m
        assert (12 in models[m.model]) == bool(m.texture2) and not models[m.model] - {0, 11, 12}, m
    print(f'{len(models)} models and {len(textures)} display textures checked.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--art-tools', type=Path)
    args = parser.parse_args()
    check_tables(args.root, args.out)
    if args.art_tools:
        check_art(args.out, args.art_tools)
