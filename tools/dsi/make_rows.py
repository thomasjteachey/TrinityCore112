"""Centurion's table rows for Darkspear Islands (map 2997) -> rows.json beside this file.

    python make_rows.py <stage>       the stage of stage_land.py; clutter models and sounds are added to it

The rows are the Eternity port's (centurion/eternity/tools/world/dungeons, from Forever's client), cut down to this map, compared with
Centurion's own tables instead of Eternity's, and given Centurion's ids where Forever's are far above anything here (OWN).
Ends with a check that everything a row names is there.
"""
import glob, json, os, shutil, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ETERNITY = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
REPORT = r'D:\eternity-world\dungeons\reports\2997'; LIVE = r'D:\eternity-world\live-pack\DBFilesClient'; DUNGEONS = r'D:\eternity-world\dungeons\stage'
sys.path[:0] = [os.path.join(ETERNITY, *p) for p in (('world', 'dungeons'), ('world',), (), ('art',), ('forevercore',))]
import tables, dbc335, forever_rows as fr
from dbcfile import Dbc
from apply_rows import score_label

MAP, ZONE = 2997, 16606
SPELL = 92310                                   # Forever's 1284560
AREA_BIT = 3834                                 # and the four after it; the client's field ends at 4095
GO_DISPLAY = {122880: 11990, 122921: 11991, 118240: 11992, 127538: 11993}       # flag, capture point, the two gates
CREATURE_DISPLAY, CREATURE_MODEL = {143514: 40270}, {17357: 3570}               # the piranha


def eternity(table, ids):
    d = Dbc(os.path.join(LIVE, table + '.dbc')); by = d.by_id(); return [dbc335.to_dict(d, table, by[i]) for i in ids]


def main(stage):
    R = tables.rows(); have = fr.ours; out = {}; new = lambda t, rows: [r for r in rows if r['ID'] not in have(t)]
    for t in ('AreaPOI', 'WorldSafeLocs', 'WorldStateUI', 'BattlemasterList', 'PvpDifficulty', 'MapDifficulty', 'WorldMapArea', 'Map', 'Light', 'AreaTable'):
        keys = [k for k in ('ContinentID', 'Continent', 'MapID', 'MapID[0]') if k in R[t][0]] or ['ID']
        out[t] = [dict(r) for r in R[t] if any(r[k] == MAP for k in keys)]
    for n, r in enumerate(sorted(out['AreaTable'], key=lambda r: r['ID'])): r['AreaBit'] = AREA_BIT + n
    out['LoadingScreens'] = [r for r in R['LoadingScreens'] if r['ID'] == out['Map'][0]['LoadingScreenID']]
    # light: the settings the two lights use, with their colour and distance bands
    par = {r['LightParamsID[%d]' % i] for r in out['Light'] for i in range(8)} - {0}
    out['LightParams'] = new('LightParams', [r for r in R['LightParams'] if r['ID'] in par]); mine = {r['ID'] for r in out['LightParams']}
    out['LightIntBand'] = [r for r in R['LightIntBand'] if (r['ID'] - 1) // 18 + 1 in mine]
    out['LightFloatBand'] = [r for r in R['LightFloatBand'] if (r['ID'] - 1) // 6 + 1 in mine]
    out['LightSkybox'] = new('LightSkybox', [r for r in R['LightSkybox'] if r['ID'] in {p['LightSkyboxID'] for p in out['LightParams']}])
    # clutter, buildings, sounds
    out.update(fr.ground_effects(json.load(open(os.path.join(REPORT, 'ground_effects.json')))))
    for p in sorted({r['Doodadpath'][:-4] for r in out['GroundEffectDoodad']}):
        for f in glob.glob(os.path.join(DUNGEONS, 'World', 'NoDXT', 'Detail', p + '*')):
            to = os.path.join(stage, 'World', 'NoDXT', 'Detail', os.path.basename(f)); os.makedirs(os.path.dirname(to), exist_ok=True); shutil.copy2(f, to)
    out.update(fr.wmo_areas(stage))
    for r in out['WMOAreaTable']:                               # a building of Forever's may name an area only Forever has
        if r['AreaTableID'] not in have('AreaTable') and r['AreaTableID'] not in {a['ID'] for a in out['AreaTable']}: r['AreaTableID'] = 0
    out.update(fr.area_sounds(out, stage))
    # what the battleground stands up
    s = dict(next(r for r in R['Spell'] if r['ID'] == 1284560)); s['ID'] = SPELL; out['Spell'] = [s]
    for t, ids in (('GameObjectDisplayInfo', GO_DISPLAY), ('CreatureDisplayInfo', CREATURE_DISPLAY), ('CreatureModelData', CREATURE_MODEL)):
        out[t] = eternity(t, ids)
        for r in out[t]: r['ID'] = ids[r['ID']]
    for r in out['CreatureDisplayInfo']: r['ModelID'] = CREATURE_MODEL[r['ModelID']]
    out = {t: sorted(r, key=lambda x: x['ID']) for t, r in sorted(out.items()) if r}
    out['WorldStateUI'] = [score_label(r) for r in out['WorldStateUI']]
    bad = [(t, r['ID']) for t, rows in out.items() for r in rows if r['ID'] in have(t)
           and r != (score_label(have(t)[r['ID']]) if t == 'WorldStateUI' else have(t)[r['ID']])]
    if bad: raise SystemExit('ids Centurion uses for something else: %s' % bad[:20])

    # everything a row names
    def known(t, i): return i in (0, -1) or i in have(t) or i in {r['ID'] for r in out.get(t, ())}
    REF = {('AreaTable', 'AmbienceID'): 'SoundAmbience', ('AreaTable', 'ZoneMusic'): 'ZoneMusic', ('AreaTable', 'IntroSound'): 'ZoneIntroMusicTable', ('AreaTable', 'ParentAreaID'): 'AreaTable',
           ('SoundAmbience', 'AmbienceID[0]'): 'SoundEntries', ('SoundAmbience', 'AmbienceID[1]'): 'SoundEntries', ('ZoneMusic', 'Sounds[0]'): 'SoundEntries', ('ZoneMusic', 'Sounds[1]'): 'SoundEntries',
           ('WMOAreaTable', 'AmbienceID'): 'SoundAmbience', ('WMOAreaTable', 'ZoneMusic'): 'ZoneMusic', ('WMOAreaTable', 'IntroSound'): 'ZoneIntroMusicTable',
           ('LightParams', 'LightSkyboxID'): 'LightSkybox', ('Map', 'LoadingScreenID'): 'LoadingScreens', ('Map', 'AreaTableID'): 'AreaTable', ('Spell', 'SpellVisualID[0]'): 'SpellVisual', ('Spell', 'SpellIconID'): 'SpellIcon',
           ('CreatureDisplayInfo', 'ModelID'): 'CreatureModelData', ('AreaPOI', 'AreaID'): 'AreaTable', ('WorldMapArea', 'AreaID'): 'AreaTable', **{('Light', 'LightParamsID[%d]' % i): 'LightParams' for i in range(8)},
           **{('GroundEffectTexture', 'DoodadID[%d]' % i): 'GroundEffectDoodad' for i in range(4)}}
    lost = sorted({(t, c, r[c], to) for (t, c), to in REF.items() for r in out.get(t, ()) if not known(to, r[c])})
    print({t: len(r) for t, r in out.items()}); print('named but not there:', lost)
    print('models the script needs:', [r['ModelName'] for t in ('GameObjectDisplayInfo', 'CreatureModelData') for r in out[t]])
    json.dump(out, open(os.path.join(HERE, 'rows.json'), 'w', encoding='utf-8', newline='\n'), indent=0, sort_keys=True)
    if lost: raise SystemExit(1)


main(sys.argv[1])
