"""The shark bites of Darkspear Islands: Forever's "Shark Attack" (1323184) and its bite (1286850), with Forever's look, sound and icon.

  python sharks.py build <work folder>              rows.json and files\\ in the work folder (once, both realms)
  python sharks.py rows <work folder> <centurion | eternity> <folder of 3.3.5 tables>      adds the rows to the tables that are there
  python sharks.py pack <work folder> <new folder>       Centurion's additions to patch-W: the tables that win in its client, with the rows, and
                                                         the files. Then pack_w.py; CHAIN_NEWER names a folder with the published patch-W
  python sharks.py sql <work folder> <centurion | eternity>                                what a realm's world database needs, to the screen

The spells go through the converter of Eternity's dungeon spells, the look through the one of its spell visuals, both with folders of their own:
nothing of Eternity's is written. Damage by share of health (effect 165) is plain damage here, and `eternity_spell_health_percent_damage` turns
the 20 into a fifth of the health (the sql). Centurion has the spells under its own numbers.
"""
import json, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
ATTACK, BITE = 1323184, 1286850
CENTURION = {ATTACK: 92311, BITE: 92312}
ICON, FIRST = 24311, {'SpellVisual': 291157, 'SpellVisualKit': 291157, 'SpellVisualEffectName': 291157, 'SpellVisualKitModelAttach': 291157, 'SoundEntries': 991157, 'SpellChainEffects': 29157, 'SpellVisualKitAreaModel': 29157}


def look(work):
    """Forever's visual of the bite as rows and files: (visual id, {table: {id: values}})"""
    sys.path[:0] = [os.path.join(TOOLS, p) for p in ('visuals', 'art', '')]
    import forever
    forever.OUT, forever.BASE = os.path.join(work, 'files'), os.path.join(work, 'base'); root = forever.ROOT; forever.T['SpellVisual']
    for p in (forever.OUT, forever.BASE): os.makedirs(p, exist_ok=True)
    forever.ROOT = work                                                          # what the converter remembers of models: ours
    from chain import Chain
    for n in (*FIRST, 'SpellMissileMotion'): open(os.path.join(forever.BASE, n + '.dbc'), 'wb').write(Chain().read('DBFilesClient\\%s.dbc' % n))
    import build_visuals as V, files
    from multiprocessing.dummy import Pool
    for t in FIRST: V.NEW[t] = FIRST[t]
    V.Out.__init__.__globals__['NEW'] = V.NEW; notes = []
    v = V.choose(BITE, notes); x = V.f_visual(v, notes, False)
    with Pool(1) as pool: models, made, bad = files.models({V.resolve(e) for e in V.effects_of(x)} - {None}, pool)
    b = V.Build(models); i, reused = b.visual(b.settle(x, notes), v, notes, 0); made.update(b.newfiles)
    print('visual %d -> %d%s; files: %s; missing: %s; notes: %s' % (v, i, ' (stock)' if reused else '', sorted(made), bad, notes)); forever.ROOT = root
    return i, {t: {k: r for k, r in rows.items()} for t, rows in b.o.rows.items() if rows}


def spells(work):
    """The two rows as the dungeons' converter makes them"""
    sys.path[:0] = [os.path.join(TOOLS, *p) for p in (('world', 'dungeons'), ('world',), ('forevercore',), ())]
    import spells as S
    b = S.loaded()
    for s in (ATTACK, BITE):
        for e in b.feff[s]:
            if e['Effect'] == 165: e['Effect'] = 2
    S.loaded = lambda: b; S.spells_need.need = lambda: ({}, None, None); S.HERE = S.CACHE = work
    open(os.path.join(work, 'spells_more.txt'), 'w').write('%d\n%d\n' % (ATTACK, BITE)); S.main()
    return json.load(open(os.path.join(work, 'spells.json'), encoding='utf-8'))


def build(work):
    os.makedirs(work, exist_ok=True)
    s = spells(work); visual, rows = look(work); out = s['rows']['Spell']
    extra = {t: r for t, r in s['rows'].items() if t != 'Spell' and r}
    print('further rows of the converter:', extra, 'icons', s['icons'])
    for r in out:
        if r['ID'] == BITE: r['EffectBasePoints[0]'] = 19                         # and one more: 20. The converter takes it for a share of a creature's damage
        r['SpellVisualID[0]'] = visual if r['ID'] == BITE else 0; r['SpellIconID'] = ICON
    icon = 'INV_ChihuahuaDogPet_Costume_Shark Blue'
    import source
    p = os.path.join(work, 'files', 'Interface', 'Icons', icon + '.blp'); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(source.by_id(6642735, '.blp'))
    json.dump({'Spell': out, 'SpellIcon': [{'ID': ICON, 'TextureFilename': 'Interface\\Icons\\' + icon}], 'visuals': rows}, open(os.path.join(work, 'rows.json'), 'w', encoding='utf-8'), indent=1)
    for r in out: print({k: v for k, v in r.items() if v not in (0, 0.0, '')})


def rows(work, realm, folder):
    sys.path[:0] = [os.path.join(TOOLS, *p) for p in (('visuals',), ('world', 'dungeons'), (), ('forevercore',))]
    import dbc335
    from dbcfile import Dbc
    from stage_visuals import merge
    R = json.load(open(os.path.join(work, 'rows.json'), encoding='utf-8')); new = CENTURION if realm == 'centurion' else {}
    for r in R['Spell']:
        r['ID'] = new.get(r['ID'], r['ID'])
        for k, v in r.items():
            if k.startswith('EffectTriggerSpell'): r[k] = new.get(v, v)
            elif isinstance(v, str): r[k] = re.sub(r'\$(\d{6,})', lambda m: '$%d' % new.get(int(m[1]), int(m[1])), v)
    for t in ('Spell', 'SpellIcon'):
        p = os.path.join(folder, t + '.dbc')
        if not os.path.exists(p): print('not in this folder:', t); continue
        d = Dbc(p); have = d.by_id(); assert not [r['ID'] for r in R[t] if r['ID'] in have], t
        d.rows += [dbc335.from_dict(d, t, r) for r in R[t]]; d.save(p + '.new'); os.replace(p + '.new', p); print(t, [r['ID'] for r in R[t]])
    for t, rs in R['visuals'].items():
        p = os.path.join(folder, t + '.dbc')
        if os.path.exists(p): merge(t, {int(k): r for k, r in rs.items()}, p, p); print(t, sorted(map(int, rs)))
        else: print('not in this folder:', t)


def pack(work, out):
    import shutil
    sys.path.insert(0, os.path.join(TOOLS, 'art'))
    import chain
    c = chain.Chain(); order = [a[0] for a in c.arch]; W = order.index('patch-W.MPQ'); db = os.path.join(out, 'DBFilesClient')
    if os.path.isdir(out): shutil.rmtree(out)
    shutil.copytree(os.path.join(work, 'files'), out); os.makedirs(db)
    for t in ['Spell', 'SpellIcon', *json.load(open(os.path.join(work, 'rows.json'), encoding='utf-8'))['visuals']]:
        n = 'DBFilesClient\\%s.dbc' % t; w = c.where(n); assert order.index(w) <= W, (t, w); print('%-22s from %s' % (t, w))
        open(os.path.join(db, t + '.dbc'), 'wb').write(c.read(n))
    for d, _, fs in os.walk(os.path.join(work, 'files')):
        for f in fs:
            r = os.path.relpath(os.path.join(d, f), os.path.join(work, 'files'))
            if c.where(r): os.remove(os.path.join(out, r)); print('the client has it already:', r, c.where(r))
    rows(work, 'centurion', db)


def sql(work, realm):
    """The rows themselves go into the realm's Spell.dbc: a triggered spell reaches the client only with a visual, and spell_dbc has no column for it"""
    new = CENTURION if realm == 'centurion' else {}; a, b = new.get(ATTACK, ATTACK), new.get(BITE, BITE)
    print("REPLACE INTO spell_script_names (spell_id, ScriptName) VALUES (%d, 'eternity_spell_health_percent_damage');" % b)
    print('REPLACE INTO spell_custom_attr (entry, attributes) VALUES (%d, 16777216);' % a)      # never saved: nobody logs in with it


if __name__ == '__main__': {'build': build, 'rows': rows, 'pack': pack, 'sql': sql}[sys.argv[1]](*sys.argv[2:])
