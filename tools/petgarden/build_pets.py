"""Pet Garden and the Random Pet box: everything but the ground (garden.py) and the server code (pet_garden.cpp).

  python build_pets.py --base DIR --server DIR --items stock_items.tsv --creatures creatures.tsv --legends legends.tsv --out DIR

--base    the client's own tables as players have them now (dumped from the published packs)
--server  the realm's tables as the server reads them now
--items   the realm's items that teach or cast a companion spell (tab output of the query in the README below)
--legends entry, name, modelid1 of the creatures in legends.txt, from creature_template
--out     client-W/ (goes into patch-W), client-A/ (patch-enUS-A), server-dbc/, world.sql

What it does
  Forever's companions   the 33 WoW: Forever companions the realm lacks: model, skins, icon, creature, spell, item. A look whose
                         model and skins the client already has is one new display row; any other brings Forever's own model
                         under Creature\\PetGarden\\, so no file of the client (or of an HD pack) is replaced.
  old companions         the companions from before the Burning Crusade have the effect 97 in Spell.dbc, which was "summon critter"
                         then and does nothing now: they become ordinary companions (effect 28), and their items teach them.
  the box                item 204200 "Random Pet" with one row a companion, on GamBot (920023), slot 5
  the garden             map 1700, its area, light and difficulty; keeper, fruit trees, the addon shrine and its pets, ornaments, texts; what each kind is gifted in
"""
import argparse, collections, json, math, os, re, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools')
sys.path[:0] = [os.path.join(TOOLS, 'art'), TOOLS, os.path.join(TOOLS, 'forevercore')]
import fdb, source, convert_m2, build_art                                         # noqa: E402
from chain import Chain                                                           # noqa: E402
from dbcfile import Dbc, f2u, u2f                                                 # noqa: E402

U = lambda v: int(v) & 0xffffffff
MAP, AREA, AREA_BIT, KEEPER, FRUIT, BOX, GAMBOT = 1700, 30640, 3839, 925700, 925701, 204200, 920023
KEEPER_GUIDS, FRUIT_GUIDS = (925700, 925701), 5925701                             # fixed, clear of every spawn of ours
CENTRE = -266.67
BARREL, SHRINE, ORNAMENT, TILE, SHRINE_AT = 925711, 925706, 925710, 925730, (-34.0, -17.0)                       # as in pet_garden.cpp
LEGEND, LEGEND_END = 925800, 926299                                                # the addon shrine's pets, as in pet_garden.cpp
PET_LIKE = 11327                                                                  # Zergling: a stock ground companion
SPELL_LIKE, ITEM_LIKE = 35239, 29364                                              # Brown Rabbit: a companion of the 3.3.5 form
PROFILES = ('all', 'players', 'stock')                                        # original.MPQ has no tables
MODEL_FIRST, ICON_FIRST, LOOK_FIRST, ABILITY_FIRST = 110001, 24401, 992001, 25101
RUN, SWIM, FLY, POWER, STAMINA = range(5)

# (spell, creature, item or None, name). Forever's five furbolgs and six ents (spells 1309436-1309507) are not here: their files are
# still encrypted in its client and nothing in it gives them out. The three from the 2004 collector's edition (Diablo, Zergling, Panda) are here already.
FOREVER = [
    (104047, 55571, 74610, None), (104049, 55574, 74611, None), (1250013, 249698, 249895, None), (1250014, 249699, 249896, None),
    (1250015, 249700, 249897, None), (1250016, 249702, 249898, None), (1281641, 259842, 268109, None), (1283932, 260580, 268879, None),
    (1286629, 261680, 269830, None), (1290131, 263559, None, "Child of By'zaali"), (1295738, 265797, 274956, None), (1297608, 266735, 275682, None),
    (1299341, 267842, 276275, None), (1302196, 268707, 277508, None), (1302650, 268840, 277714, None), (1308283, 271368, 280347, None),
    (1308870, 271636, 280456, None), (1309420, 271867, 280614, None), (1309423, 271870, 280615, None), (1309545, 271913, 280697, None),
    (1309546, 271914, 280699, None), (1309547, 271915, 280703, None), (1309730, 271979, 280794, None), (1309736, 271980, 280795, None),
    (1309752, 271993, 280801, None), (1312880, 273391, 282047, None), (1313392, 273554, 282291, None), (1314120, 273956, 282637, None),
    (1315267, 274334, 284176, None), (1315451, 274412, 284214, None), (1316778, 274947, 284664, None), (1318286, 275487, 285354, None),
    (1320758, 276331, 286604, None)]
OWN_NAME = {8221035: 'wisp', 7867342: 'azurky'}     # models Forever's list has no name for
SPELL_ICON = {1309545, 1309546}                                                   # the spell's picture says more than the item's
# Forever's server makes these smaller, its files do not say by how much: a companion is about as big as the cats and the whelplings
SCALE = {249698: .35, 249699: .35, 249700: .35, 249702: .35, 263559: .7, 271368: .2, 271867: .45, 273956: .3, 275487: .75, 276331: .25}
# the realm's items that are not for the box: doubles, things worn, a two-minute doll
NOT_IN_BOX = {12185, 15778, 21325, 21579, 40110, 46831, 44972, 44723, 46892, 46821, 54857}

# what each kind is gifted in: the first line that fits its name
GIFTS = [
    (r'turtle|speedy|snapjaw', SWIM, STAMINA), (r'penguin|chilly|pengu', SWIM, RUN), (r'frog|toad|mojo|gustjumper', SWIM, RUN),
    (r'murloc|murky|lurky|murkimus|gurky|grunty|azurky|murki|terky', SWIM, POWER), (r'shark|crocolisk|toothy|muckbreath|snarly|chuck|crawdad|strand|magical crawdad', SWIM, POWER),
    (r'proto-drake|onyxian|nether ?whelp|spirit.*whelp', FLY, POWER),
    (r'whelp|dragonhawk|dragon ?orb|sprite darter|darter|faerie|celestial|wyrmling|tiny (red|green) dragon|faeling|miniwing|hippogryph|gryphon|wind rider|phoenix|nether ray', FLY, RUN),
    (r'owl|cockat|scorchling|macaw|senegal|parrot|moth|firefly|batling|kite|sporebat|tickbird|condor|bat\b|lantern|squirrelflying|shadowgale', FLY, STAMINA),
    (r'wisp|willy|haunt|skull|phylactery|flame|spirit|peddlefeet|tentacle', FLY, STAMINA),
    (r'chicken|plymouth|egbert|strider|chick\b|galestrider|turkey|plump|hatchling|raptor|mechanopeep', RUN, STAMINA),
    (r'cat\b|kitten|kitty|bombay|cornish|maine|tabby|siamese|calico|worg|wolf|tiger|rabbit|hare|squirrel|prairie dog|ferret|fawn|fox|pug|wolpertinger|dog|rat\b|monkey|bananas', RUN, POWER),
    (r'bear|elekk|pachyderm|peanut|cub|panda|minimule|furbolg|stinker|pig|wiggles|lucky|lamb|poley|frosty', STAMINA, POWER),
    (r'diablo|minfernal|core hound|zergling|thor|xt\b|tyrael|yeti|grunt|squire|gruntling|warbot|bot\b|bombling|smoky|rocket|clockbot|mechanical|constructor|robot', POWER, RUN),
    (r'cockroach|scorpion|smolderweb|spider|weevil|grubthor|baitling|cobra|racer|snake|kingsnake|boa|serpent|by.zaali|worm', RUN, SWIM),
    (r'slime|oozeling|wasteling|jubling', SWIM, STAMINA), (r'ent\b|lashling|sproutling|squashling|broom|treant', STAMINA, POWER),
    (r'oracle|wolvar|familiar|trader|marionette|competition|monk|helper|snowman|reindeer|fetish|elemental|chip|onyx', POWER, STAMINA)]


def q(t): return "'" + str(t).replace('\\', '\\\\').replace("'", "''") + "'"


def gifts(name):
    for rx, a, b in GIFTS:
        if re.search(rx, name, re.I): return a, b
    return RUN, STAMINA


class Build:
    def __init__(self, a):
        self.a, self.chain = a, Chain()
        build_art._chain = self.chain                                             # its texture rules ask what the client has
        self.C = {n: Dbc(os.path.join(a.base, n + '.dbc')) for n in ('Spell', 'SpellIcon', 'CreatureDisplayInfo', 'CreatureModelData', 'Map', 'AreaTable', 'MapDifficulty',
                                                                       'Light', 'SkillLineAbility', 'Item', 'ItemDisplayInfo')}
        self.S = {n: Dbc(os.path.join(a.server, n + '.dbc')) for n in ('Spell', 'CreatureDisplayInfo', 'CreatureModelData', 'Map', 'AreaTable', 'MapDifficulty', 'SkillLineAbility', 'Item')}
        self.stock = {n: Dbc(os.path.join(a.base, n + '.dbc')) for n in ('Spell',)}
        self.names, self.sql, self.notes = source.names, [], []
        self.model_rows, self.textures, self.sleeps, self.kinds, self.skins, self.pool = {}, {}, {}, {}, {}, []
        self.next_model, self.next_icon, self.next_look = MODEL_FIRST, ICON_FIRST, LOOK_FIRST

    # ---- files
    def write(self, path, data):
        p = os.path.join(self.a.out, 'client-W', path.replace('\\', os.sep)); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(data)

    def both(self, table, row, text=()):
        """One row into the client's table and the server's; text = {column: string}."""
        for side in (self.C, self.S):
            if table not in side: continue
            t = side[table]; r = list(row)
            assert len(r) == t.fields, (table, len(r), t.fields)
            for k, v in dict(text).items(): r[k] = t.add_string(v)
            t.rows = [x for x in t.rows if x[0] != r[0]] if any(x[0] == r[0] for x in t.rows) else t.rows
            t.rows.append(r)

    def icon(self, fid):
        """(spell icon id, name) of one of Forever's icons; brings the picture if the client lacks it."""
        path = self.names[fid].replace('/', '\\'); name = os.path.splitext(path.split('\\')[-1])[0]
        name = re.sub(r'_\d{7}$', '', name)
        full = 'Interface\\Icons\\' + name
        if self.chain.where(full + '.blp') is None:
            d, _ = build_art.texture(source.by_id(fid, '.blp'), False); self.write(full + '.blp', d)
        t = self.C['SpellIcon']
        if not hasattr(self, 'icons'): self.icons = {t.s(r[1]).lower(): r[0] for r in t.rows}
        if full.lower() not in self.icons:
            t.rows.append([self.next_icon, t.add_string(full)]); self.icons[full.lower()] = self.next_icon; self.next_icon += 1
        return self.icons[full.lower()], name

    def item_look(self, icon):
        t = self.C['ItemDisplayInfo']
        if not hasattr(self, 'looks'):
            self.looks = {}
            for r in t.rows:
                if not any(r[1:5]) and r[5] and not any(r[15:23]): self.looks.setdefault(t.s(r[5]).lower(), r[0])
            self.look_like = t.by_id()[20629]
        if icon.lower() not in self.looks:
            r = list(self.look_like); r[0], r[5] = self.next_look, t.add_string(icon); t.rows.append(r); self.looks[icon.lower()] = self.next_look; self.next_look += 1
        return self.looks[icon.lower()]

    # ---- looks
    def client_model(self, path):
        """The client's CreatureModelData row of this file, if there is one."""
        t = self.C['CreatureModelData']
        if not hasattr(self, 'by_path'):
            self.by_path = {}
            for r in t.rows: self.by_path.setdefault(os.path.splitext(t.s(r[2]).lower())[0], r)
        return self.by_path.get(os.path.splitext(path.lower().replace('/', '\\'))[0])

    def twin_skins(self, d, model, skins, looks, models):
        """Forever's rows name the skins of the original model. Where a table has an HD one in its place, that one wants other skins, and perhaps
        one more (a slime's trail: without it a white disc). So an original creature with this model and these skins shows what the table uses."""
        if not hasattr(self, 'twins'):
            c, m = (Dbc(os.path.join(self.a.base, 'stock', n + '.dbc')) for n in ('CreatureDisplayInfo', 'CreatureModelData')); self.twins = collections.defaultdict(list)
            files = {i: os.path.splitext(m.s(x[2]).lower())[0] for i, x in m.by_id().items()}
            for x in c.rows: self.twins[files.get(x[1]), tuple(c.s(v).lower() for v in x[6:9])].append(x[0])
            self.files = {}
        if id(models) not in self.files: self.files[id(models)] = {i: os.path.splitext(models.s(x[2]).lower())[0] for i, x in models.by_id().items()}, looks.by_id(), models    # held: an id is only its own while it lives
        files, rows, _ = self.files[id(models)]
        for i in self.twins.get((model, tuple(v.lower() for v in (list(skins) + ['', '', ''])[:3])), ()):
            if i in rows and files.get(rows[i][1]) == model:
                found = [looks.s(v) for v in rows[i][6:9]]
                if [v.lower() for v in found] == [v.lower() for v in (list(skins) + ['', '', ''])[:3]]: break
                self.notes.append('display %d: skins %s as on display %d' % (d, found, i)); return found
        return (list(skins) + ['', '', ''])[:3]

    def display(self, d):
        """The display row d of Forever in the client's and the server's tables."""
        t = self.C['CreatureDisplayInfo']
        if d in t.by_id(): return
        r, md = self.cdi[d], self.cmd
        m = md[r['ModelID']]; fid = m['FileDataID']; path = self.names.get(fid) or ''
        skins = [f for f in r['TextureVariationFileDataID'][:3] if f]
        ours = self.client_model(path)
        have = ours is not None and self.chain.where(os.path.splitext(path)[0] + '.m2') and all(
            self.chain.where(self.names.get(f, '?')) and os.path.dirname(self.names[f]) == os.path.dirname(path) for f in skins)      # the client looks for them beside the model
        scale = r['CreatureModelScale'] * m['ModelScale']
        if have:
            row = ours; tex = [os.path.splitext(self.names[f].split('/')[-1])[0] for f in skins]; how = 'the client\'s own model'
        else:
            row, folder = self.own_model(m, fid, path)
            tex = []
            for f in skins:
                n = re.sub(r'^\d+_', '', os.path.splitext((self.names.get(f) or 'skin_%d' % f).split('/')[-1])[0]); n = n if not n.isdigit() else 'skin_' + n
                if (folder, n) not in self.textures:
                    b, note = build_art.texture(source.by_id(f, '.blp'), False); self.write('%s\\%s.blp' % (folder, n), b); self.textures[folder, n] = f
                tex.append(n)
            how = 'Forever\'s model in ' + folder
        scale /= u2f(row[4])
        like = next((x for x in t.rows if x[1] == row[0]), None)                 # sound and size class as another look of that model
        new = [d, row[0], like[2] if like else 0, 0, f2u(scale), r['CreatureModelAlpha'], 0, 0, 0, 0, like[10] if like else 0, like[11] if like else 0, 0, 0, 0, 0]
        self.skins[d] = tex, os.path.splitext(self.C['CreatureModelData'].s(row[2]).lower())[0]
        if have: tex = self.twin_skins(d, self.skins[d][1], tex, t, self.C['CreatureModelData'])
        for k in range(3):                                                       # what every other look of this model has, ours needs as well
            others = [x for x in t.rows if x[1] == row[0]]
            assert not others or any(not x[6 + k] for x in others) or (tex + ['', '', ''])[k], 'display %d has no skin %d' % (d, k + 1)
        self.both('CreatureDisplayInfo', new, {6 + k: v for k, v in enumerate(tex) if v})
        self.notes.append('display %d: %s, %s, scale %.3g' % (d, how, tex, scale))

    def own_model(self, m, fid, path):
        # The client keeps loaded models by file name alone, so a name the game already has would show the wrong animal.
        name = 'pg_' + (OWN_NAME.get(fid) or os.path.splitext(path.split('/')[-1])[0].lower())
        folder = 'Creature\\PetGarden\\' + name
        if fid in self.model_rows: return self.model_rows[fid], folder

        def texture_name(f):
            p = (self.names.get(f) or '').replace('/', '\\')
            if p and self.chain.where(p) and self.chain.read(p) == source.by_id(f, '.blp'): return p
            n = os.path.splitext(p.split('\\')[-1])[0] if p else ''
            n = re.sub(r'^\d+_', '', n); n = n if n and not n.isdigit() else 'tex_%d' % f
            return '%s\\%s.blp' % (folder, n)
        r = convert_m2.convert(fid, source.by_id(fid, '.m2'), texture_name)
        convert_m2.validate(r.m2, r.skin)
        self.write('%s\\%s.m2' % (folder, name), r.m2); self.write('%s\\%s00.skin' % (folder, name), r.skin)
        for f, n in r.textures.items():
            if n.lower().startswith(folder.lower()):
                b, _ = build_art.texture(source.by_id(f, '.blp'), False); self.write(n, b)
        self.notes.append('model %s: %d bytes, %s' % (name, len(r.m2), '; '.join(sorted(set(r.notes)))))
        g = m['GeoBox']; F = f2u
        row = [self.next_model, 0, 0, U(m['SizeClass']), F(m['ModelScale']), U(m['BloodID']), 0, F(0), F(0), F(1), 0, 0, 0, 0, F(m['CollisionWidth']), F(m['CollisionHeight']),
               F(m['MountHeight'])] + [F(v) for v in g] + [F(1), F(1), F(0), F(0), F(0)]
        self.next_model += 1
        self.both('CreatureModelData', row, {2: '%s\\%s.mdx' % (folder, name)})
        self.model_rows[fid] = row; self.sleeps[row[0]] = self.has_sleep(r.m2)
        return row, folder

    @staticmethod
    def has_sleep(m2):
        n, at = struct.unpack_from('<2I', m2, 28)
        return bool({struct.unpack_from('<H', m2, at + 64 * i)[0] for i in range(n)} & {100})

    def sleeps_of(self, display):
        t, m = self.C['CreatureDisplayInfo'].by_id() if not hasattr(self, '_d') else self._d, None
        self._d = t
        if display not in t: return False
        m = t[display][1]
        if m not in self.sleeps:
            md = self.C['CreatureModelData']; row = md.by_id().get(m)
            p = os.path.splitext(md.s(row[2]))[0] + '.m2' if row else ''
            d = self.chain.read(p) if p and self.chain.where(p) else None
            self.sleeps[m] = bool(d) and d[:4] == b'MD20' and self.has_sleep(d)
        return self.sleeps[m]

    # ---- the parts
    def forever(self):
        self.cdi, self.cmd = fdb.load('CreatureDisplayInfo'), fdb.load('CreatureModelData')
        creatures, items, sparse = fdb.load('Creature'), fdb.load('Item'), fdb.load('ItemSparse')
        look = {}
        for r in sorted(fdb.load('CreatureXDisplayInfo').values(), key=lambda r: r['OrderIndex']): look.setdefault(r['CreatureID'], r)
        misc = {}
        for r in fdb.load('SpellMisc').values(): misc.setdefault(r['SpellID'], r)
        spell, tab, sql = self.C['Spell'], self.C['SkillLineAbility'], self.sql
        like, slike = spell.by_id()[SPELL_LIKE], self.S['Spell'].by_id()[SPELL_LIKE]
        ability = next(r for r in tab.rows if r[2] == SPELL_LIKE and r[1] == 778)
        ilike = self.C['Item'].by_id()[ITEM_LIKE]
        made, npcs, spare = [], [], BOX + 1
        for k, (s, c, item, name) in enumerate(FOREVER):
            x = look[c]; d = x['CreatureDisplayInfoID']; self.display(d)
            name = name or creatures[c]['Name_lang']
            fid = items[item]['IconFileDataID'] if item and s not in SPELL_ICON else misc[s]['SpellIconFileDataID']
            icon, icon_name = self.icon(fid)
            text = 'Right Click to summon and dismiss your %s.' % name
            for side, base in ((spell, like), (self.S['Spell'], slike)):
                r = list(base); r[0], r[71], r[110], r[113], r[133] = s, 28, c, 41, icon
                r[136], r[170] = side.add_string(name), side.add_string(text)
                assert not any(x[0] == s for x in side.rows); side.rows.append(r)
            r = list(ability); r[0], r[2] = ABILITY_FIRST + k, s; self.both('SkillLineAbility', r)
            if item: n, quality, price = sparse[item]['Display_lang'], sparse[item]['OverallQualityID'], sparse[item]['SellPrice']
            else: item, spare, n, quality, price = spare, spare + 1, name, 1, 1250
            view = self.item_look(icon_name)
            r = list(ilike); r[0], r[5] = item, view; self.both('Item', r)
            made.append((item, n, view, quality, price, s)); npcs.append((c, name, d, SCALE.get(c, 1)))
            self.pool.append((item, n)); self.kinds[c] = (name, d)
        assert spare == BOX + 2, spare
        ids = ','.join(str(c) for c, *_ in npcs); ds = sorted({d for _, _, d, _ in npcs} - self.displays_before)
        sql += ['-- WoW: Forever\'s companions', 'DELETE FROM creature_template WHERE entry IN (%s);' % ids,
                'DROP TEMPORARY TABLE IF EXISTS pg_pet;', 'CREATE TEMPORARY TABLE pg_pet AS SELECT * FROM creature_template WHERE entry = %d;' % PET_LIKE]
        for c, n, d, z in npcs:
            sql += ['UPDATE pg_pet SET entry = %d, name = %s, modelid1 = %d, scale = %g;' % (c, q(n), d, z), 'INSERT INTO creature_template SELECT * FROM pg_pet;']
        sql += ['DROP TEMPORARY TABLE pg_pet;', 'DELETE FROM creature_model_info WHERE DisplayID IN (%s);' % ','.join(map(str, ds)),
                'INSERT INTO creature_model_info (DisplayID, BoundingRadius, CombatReach, Gender, DisplayID_Other_Gender) VALUES %s;' % ', '.join('(%d,0.3,0.5,2,0)' % d for d in ds)]
        self.item_rows(ITEM_LIKE, made)

    def item_rows(self, like, made):
        self.sql += ['DELETE FROM item_template WHERE entry IN (%s);' % ','.join(str(m[0]) for m in made), 'DROP TEMPORARY TABLE IF EXISTS pg_item;',
                     'CREATE TEMPORARY TABLE pg_item AS SELECT * FROM item_template WHERE entry = %d;' % like]
        for i, n, view, quality, price, s in made:
            self.sql += ['UPDATE pg_item SET entry = %d, name = %s, displayid = %d, Quality = %d, BuyPrice = %d, SellPrice = %d, bonding = 0, spellid_2 = %d;' % (i, q(n), view, quality, price * 4, price, s),
                         'INSERT INTO item_template SELECT * FROM pg_item;']
        self.sql.append('DROP TEMPORARY TABLE pg_item;')

    def old(self):
        """The companions of 2004 to 2006 summon again; the realm's items teach them."""
        done = set()
        ours = {r[2] for r in self.C['SkillLineAbility'].rows if r[1] == 778}
        for side in (self.C, self.S):
            n = 0
            for r in side['Spell'].rows:
                if r[0] in ours and r[71] == 97:
                    r[71], r[113] = 28, 41; n += 1; done.add(r[0])
                    for k in range(52, 68): r[k] = 0 if k >= 60 else r[k] if r[k] in (0, 0xffffffff) else 0      # Winter's Veil pets asked for a snowball
            self.notes.append('%d companion spells had the effect 97' % n)
        lines = [l.split('\t') for l in open(self.a.items, encoding='utf-8').read().split('\n')[1:] if l.strip()]
        by = self.C['Spell'].by_id(); teach = []
        view = collections.defaultdict(set)
        for l in lines:
            s, i, n, cls, sub = int(l[0]), int(l[1]), l[2], int(l[3]), int(l[4])
            if cls != 15 or i in NOT_IN_BOX: continue
            assert by[s][71] == 28, (s, n)
            self.pool.append((i, n)); self.kinds.setdefault(by[s][110], (self.C['Spell'].s(by[s][136]).replace('Summon ', ''), None)); view[s].add(i)
            if int(l[17]) == s: teach.append((i, s))
            if sub != 2:
                for side in (self.C, self.S):
                    r = side['Item'].by_id().get(i)
                    if r: r[2] = 2
        for s, v in view.items(): assert len(v) == 1, (s, v)
        self.sql += ['-- companions whose item called the pet itself now teach it'] + [
            'UPDATE item_template SET subclass = 2, spellid_1 = 55884, spelltrigger_1 = 0, spellcharges_1 = -1, spellcooldown_1 = -1, spellcategory_1 = 0, spellcategorycooldown_1 = -1, '
            'spellid_2 = %d, spelltrigger_2 = 6, spellcharges_2 = 0, spellcooldown_2 = -1, spellcategory_2 = 0, spellcategorycooldown_2 = -1, Flags = Flags | 64, '
            "description = IF(description = '', 'Teaches you how to summon this companion.', description) WHERE entry = %d;" % (s, i) for i, s in teach]
        self.sql.append('UPDATE item_template SET subclass = 2 WHERE class = 15 AND entry IN (%s);' % ','.join(str(i) for i, _ in self.pool))
        self.sql.append('UPDATE item_template SET RequiredReputationFaction = 0, RequiredReputationRank = 0 WHERE entry IN (%s);' % ','.join(str(i) for i, _ in self.pool))
        self.notes.append('%d items teach their companion now instead of calling it' % len(teach))

    def box(self):
        n = len(self.pool); assert len({i for i, _ in self.pool}) == n
        r = list(self.C['Item'].by_id()[200032]); r[0], r[5] = BOX, 20629; self.both('Item', r)
        self.sql += ['-- the box', 'DELETE FROM item_template WHERE entry = %d;' % BOX, 'DROP TEMPORARY TABLE IF EXISTS pg_item;',
                     'CREATE TEMPORARY TABLE pg_item AS SELECT * FROM item_template WHERE entry = 200032;',
                     "UPDATE pg_item SET entry = %d, name = 'Random Pet', displayid = 20629, description = 'Pool: %d';" % (BOX, n), 'INSERT INTO item_template SELECT * FROM pg_item;',
                     'DROP TEMPORARY TABLE pg_item;', 'DELETE FROM item_loot_template WHERE Entry = %d;' % BOX,
                     'INSERT INTO item_loot_template (Entry, Item, Reference, Chance, QuestRequired, LootMode, GroupId, MinCount, MaxCount, Comment) VALUES\n%s;' % ',\n'.join(
                         '(%d,%d,0,0,0,1,1,1,1,%s)' % (BOX, i, q('Random Pet - ' + t)) for i, t in sorted(self.pool)),
                     'DELETE FROM npc_vendor WHERE entry = %d AND item = %d;' % (GAMBOT, BOX),
                     'INSERT INTO npc_vendor (entry, slot, item, maxcount, incrtime, ExtendedCost) VALUES (%d, 5, %d, 0, 0, 0);' % (GAMBOT, BOX)]

    def garden(self):
        # tables of the place
        M = next(r for r in self.C['Map'].rows if r[0] == 1685); r = list(M)
        r[0], r[2], r[3], r[4], r[22], r[57], r[58], r[59], r[60], r[61], r[62], r[63], r[65] = MAP, 1, 0, 0, AREA, 25, f2u(1), 0, f2u(-13225.6), f2u(222.3), 0xffffffff, 0, 5
        self.both('Map', r, {1: 'PetGarden', 5: 'Pet Garden'})
        r = list(next(r for r in self.C['AreaTable'].rows if r[0] == 12))
        r[0], r[1], r[2], r[3], r[4], r[10], r[28] = AREA, MAP, 0, AREA_BIT, 0x800, 0, 0                                      # a sanctuary: visitors of both sides
        for side in (self.C, self.S): assert not any(x[3] == AREA_BIT or x[0] == AREA for x in side['AreaTable'].rows)
        self.both('AreaTable', r, {11: 'Pet Garden'})
        r = list(next(r for r in self.C['MapDifficulty'].rows if r[1] == 1685)); r[0], r[1], r[21] = 6012, MAP, 10; self.both('MapDifficulty', r)
        L = self.C['Light']                                                       # Goldshire's daylight for the whole map
        near = min((x for x in L.rows if x[1] == 0 and u2f(x[5])), key=lambda x: (u2f(x[2]) / 36 - 17066.67 + 64) ** 2 + (u2f(x[4]) / 36 - 17066.67 - 9449) ** 2)
        L.rows.append([16870, MAP, 0, 0, 0, 0, 0] + near[7:]); self.notes.append('light of row %d' % near[0])

        import garden
        sql = self.sql
        sql += ['-- the garden', 'DELETE FROM instance_template WHERE map = %d;' % MAP,
                "INSERT INTO instance_template (map, parent, script, allowMount) VALUES (%d, 0, 'instance_pet_garden', 0);" % MAP,
                'DELETE FROM creature_template WHERE entry = %d;' % KEEPER, 'DROP TEMPORARY TABLE IF EXISTS pg_npc;',
                'CREATE TEMPORARY TABLE pg_npc AS SELECT * FROM creature_template WHERE entry = %d;' % GAMBOT,
                "UPDATE pg_npc SET entry = %d, name = 'Poppy Thistlewick', subname = 'Pet Garden', modelid1 = %d, scale = 1, npcflag = 1, type = 7, minlevel = 30, maxlevel = 30, "
                "ScriptName = 'npc_pet_garden_keeper';" % (KEEPER, self.a.keeper_look), 'INSERT INTO creature_template SELECT * FROM pg_npc;', 'DROP TEMPORARY TABLE pg_npc;',
                'DELETE FROM creature WHERE guid IN (%d, %d);' % KEEPER_GUIDS,
                'INSERT INTO creature (guid, id, map, spawnMask, phaseMask, modelid, equipment_id, position_x, position_y, position_z, orientation, spawntimesecs, curhealth) VALUES '
                '(%d, %d, 0, 1, 1, 0, 0, %s, 300, 1000), (%d, %d, %d, 1, 1, 0, 0, %s, 300, 1000);' % (KEEPER_GUIDS[0], KEEPER, self.a.outside, KEEPER_GUIDS[1], KEEPER, MAP, '%.3f, %.3f, %.3f, 2.5' % (CENTRE - 41, CENTRE + 13, garden.height(-41, 13)))]
        fruit = [('Oranges', 435, 1.9, .72), ('Melons', 434, 1.15, .74), ('Pears', 473, 1.1, .87), ('Apples', 433, 1.7, .8), ('Bananas', 367, 1.45, .48)]      # size and height; what they raise: run, swim, fly, power, stamina
        sql += ['DELETE FROM gameobject_template WHERE entry BETWEEN %d AND %d;' % (FRUIT, FRUIT + 4),
                'DELETE FROM gameobject WHERE id BETWEEN %d AND %d;' % (FRUIT, FRUIT + 4)]
        for k, (n, view, size, high) in enumerate(fruit):                        # three on each tree; pet_garden.cpp knows them by their guids
            sql += ["INSERT INTO gameobject_template (entry, type, displayId, name, IconName, size, ScriptName) VALUES (%d, 10, %d, %s, 'Interact', %g, 'go_pet_garden_fruit');" % (
                        FRUIT + k, view, q(n), size)]
            for i, (x, y, z) in enumerate(garden.fruits(k)):
                sql += ['INSERT INTO gameobject (guid, id, map, spawnMask, phaseMask, position_x, position_y, position_z, orientation, rotation2, rotation3, spawntimesecs, animprogress, state) '
                        'VALUES (%d, %d, %d, 1, 1, %.3f, %.3f, %.3f, %.3f, %.5f, %.5f, 60, 100, 1);' % (FRUIT_GUIDS + 20 + 3 * k + i, FRUIT + k, MAP, CENTRE + x, CENTRE + y, z - high / 2, 2 * i, math.sin(i), math.cos(i))]
        # the addon shrine, and what pets bring back from expeditions: pet_garden.cpp puts those up (ORNAMENTS there has their places)
        ORNAMENTS = [('Old Rowboat', 124, .7), ('Great Pearl', 429, .8), ("Ship's Anchor", 4873, .5), ('Coral Tree', 887, .6), ('Laughing Tiki', 653, .6), ('Troll Gong', 1827, .8),
                     ('Stone Bear', 6821, .5), ('Giant Drum', 3613, .6), ('Moon Lantern', 6540, .8), ('Globe', 5265, 1), ('Floating Crystal', 1667, .5), ('Elven Fountain', 439, .6)]
        x, y = SHRINE_AT
        sql += ['DELETE FROM gameobject_template WHERE entry BETWEEN %d AND %d;' % (SHRINE, SHRINE + 15), 'DELETE FROM gameobject WHERE id = %d;' % SHRINE,
                "INSERT INTO gameobject_template (entry, type, displayId, name, IconName, size, ScriptName) VALUES (%d, 10, 2048, 'Addon Shrine', 'Interact', %g, 'go_pet_garden_shrine');" % (SHRINE, .8),
                'INSERT INTO gameobject (guid, id, map, spawnMask, phaseMask, position_x, position_y, position_z, orientation, rotation2, rotation3, spawntimesecs, animprogress, state) '
                'VALUES (%d, %d, %d, 1, 1, %.3f, %.3f, %.3f, 1.1, %.5f, %.5f, 60, 100, 1);' % (FRUIT_GUIDS + 5, SHRINE, MAP, CENTRE + x, CENTRE + y, garden.height(x, y), math.sin(.55), math.cos(.55)),
                'INSERT INTO gameobject_template (entry, type, displayId, name, size) VALUES %s;' % ', '.join('(%d, 5, %d, %s, %g)' % (ORNAMENT + k, d, q(n), z) for k, (n, d, z) in enumerate(ORNAMENTS))]
        # the fields: pet_garden.cpp puts these up for each player (Tile, CROPS there)
        FIELD = [('Weeds', 7886, .75), ('Dry Soil', 20, 1.5), ('Wet Soil', 49, 1.15), ('Wheat', 2315, 2.1), ('Sunflower', 8426, 1.5), ('Redberries', 28, .58), ('Pumpkin', 60, .72), ('Moon Lily', 3253, 1.4)]
        sql += ['DELETE FROM gameobject_template WHERE entry BETWEEN %d AND %d;' % (TILE, TILE + 9),
                "INSERT INTO gameobject_template (entry, type, displayId, name, IconName, size, ScriptName) VALUES %s;" % ', '.join("(%d, 10, %d, %s, 'Interact', %g, 'go_pet_garden_tile')" % (TILE + k, d, q(n), z) for k, (n, d, z) in enumerate(FIELD))]
        # the barrels of the game with three of them
        sql += ['DELETE FROM creature_template WHERE entry = %d;' % BARREL, 'DROP TEMPORARY TABLE IF EXISTS pg_npc;', 'CREATE TEMPORARY TABLE pg_npc AS SELECT * FROM creature_template WHERE entry = %d;' % PET_LIKE,
                "UPDATE pg_npc SET entry = %d, name = 'Barrel', subname = '', modelid1 = 29775, scale = .8, npcflag = 0, type = 10, ScriptName = 'npc_pet_garden_barrel';" % BARREL,
                'INSERT INTO creature_template SELECT * FROM pg_npc;', 'DROP TEMPORARY TABLE pg_npc;']
        for i, text in json.load(open(os.path.join(HERE, 'texts.json'), encoding='utf-8')).items():
            sql += ['DELETE FROM npc_text WHERE ID = %s;' % i, 'INSERT INTO npc_text (ID, text0_0, text0_1, Probability0) VALUES (%s, %s, %s, 1);' % (i, q(text), q(text))]

    def legends(self):
        """The addon shrine's pets (legends.txt): creatures of the world made about a yard tall, that nothing else gives out."""
        looks = {}
        for l in open(self.a.legends, encoding='utf-8').read().split('\n')[1:]:
            v = l.split('\t')
            if len(v) >= 3: looks[int(v[0])] = int(v[2])
        displays, models, letters = self.C['CreatureDisplayInfo'].by_id(), self.C['CreatureModelData'].by_id(), 'RSFPT'
        rows, kinds, n = [], [], 0
        for l in open(os.path.join(HERE, 'legends.txt'), encoding='utf-8'):
            if l.startswith('#') or not l.strip(): continue
            rarity, like, name, gift, less = (l.strip() + '|1').split('|')[:5]; entry = LEGEND + n; n += 1
            d = displays[looks[int(like)]]; m = models[d[1]]
            m2 = self.chain.read(os.path.splitext(self.C['CreatureModelData'].s(m[2]))[0] + '.m2')
            count, at = struct.unpack_from('<2I', m2, 0x3c); box = []
            for k in range(3):                                                   # without the few points a cape or a weapon puts far out
                v = sorted(struct.unpack_from('<f', m2, at + 48 * i + 4 * k)[0] for i in range(count)); box.append((v[int(count * .99) - 1] - v[int(count * .01)]) * u2f(m[4]) * u2f(d[4]))
            count, at = struct.unpack_from('<2I', m2, 28); moves = {struct.unpack_from('<H', m2, at + 64 * i)[0] for i in range(count)}
            assert 4 in moves, (name, 'cannot walk')
            tier = 'REL'.index(rarity); size = min(1.15 / box[2], 1.9 / max(box[0], box[1])) * (1, 1.05, 1.15)[tier] * float(less)
            rows.append((entry, name, d[0], size, tier)); kinds.append((entry, tier, letters.index(gift[0]), letters.index(gift[1]), int(100 in moves), name))
        assert len({r[1] for r in rows}) == n and LEGEND + n <= LEGEND_END
        self.sql += ['-- the pets of the addon shrine', 'DELETE FROM creature_template WHERE entry BETWEEN %d AND %d;' % (LEGEND, LEGEND_END), 'DROP TEMPORARY TABLE IF EXISTS pg_pet;',
                     'CREATE TEMPORARY TABLE pg_pet AS SELECT * FROM creature_template WHERE entry = %d;' % PET_LIKE]
        for c, name, d, size, tier in rows:                                      # the silver dragon around their portrait: rare, rare elite
            self.sql += ['UPDATE pg_pet SET entry = %d, name = %s, modelid1 = %d, scale = %.4g, `rank` = %d;' % (c, q(name), d, size, (4, 2, 2)[tier]), 'INSERT INTO creature_template SELECT * FROM pg_pet;']
        self.sql += ['DROP TEMPORARY TABLE pg_pet;', 'DROP TABLE IF EXISTS pet_garden_legend;',
                     'CREATE TABLE pet_garden_legend (entry INT UNSIGNED NOT NULL PRIMARY KEY, rarity TINYINT UNSIGNED NOT NULL COMMENT \'0 rare, 1 epic, 2 legendary\', '
                     'first TINYINT UNSIGNED NOT NULL, second TINYINT UNSIGNED NOT NULL COMMENT \'gifts: 0 run, 1 swim, 2 fly, 3 power, 4 stamina\', '
                     'sleeps TINYINT UNSIGNED NOT NULL DEFAULT 0, comment VARCHAR(80) NOT NULL DEFAULT \'\') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;',
                     'INSERT INTO pet_garden_legend VALUES\n%s;' % ',\n'.join('(%d,%d,%d,%d,%d,%s)' % (c, t, a, b, z, q(name)) for c, t, a, b, z, name in kinds)]
        self.notes.append('%d pets for the addon shrine: %s' % (n, collections.Counter('REL'[k[1]] for k in kinds)))

    def species(self):
        names = ['run', 'swim', 'fly', 'power', 'stamina']; rows = []
        looks = {}
        for l in open(self.a.creatures, encoding='utf-8').read().split('\n')[1:]:
            v = l.split('\t')
            if len(v) >= 3: looks[int(v[0])] = (v[1], int(v[2]))
        for s in self.C['SkillLineAbility'].rows:
            if s[1] != 778: continue
            r = self.by.get(s[2])
            if r and r[71] == 28 and r[110] not in self.kinds and r[110] in looks: self.kinds[r[110]] = (looks[r[110]][0], None)
        for c, (n, d) in sorted(self.kinds.items()):
            if c in looks and d is None: n, d = looks[c]
            a, b = gifts(n); z = bool(d) and self.sleeps_of(d); rows.append((c, a, b, int(z), n))
        self.sql += ['-- what each kind is gifted in (0 run, 1 swim, 2 fly, 3 power, 4 stamina) and whether it can lie down to sleep', 'DROP TABLE IF EXISTS pet_garden_species;',
                     'CREATE TABLE pet_garden_species (entry INT UNSIGNED NOT NULL PRIMARY KEY, first TINYINT UNSIGNED NOT NULL, second TINYINT UNSIGNED NOT NULL, '
                     'sleeps TINYINT UNSIGNED NOT NULL DEFAULT 0, comment VARCHAR(80) NOT NULL DEFAULT \'\') ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;',
                     'INSERT INTO pet_garden_species VALUES\n%s;' % ',\n'.join('(%d,%d,%d,%d,%s)' % (c, a, b, z, q('%s: %s, %s' % (n, names[a], names[b]))) for c, a, b, z, n in rows)]
        self.notes.append('%d kinds, %d sleep; gifts %s' % (len(rows), sum(r[3] for r in rows), collections.Counter(names[r[1]] for r in rows)))
        plain = [r[4] for r in rows if not any(re.search(g[0], r[4], re.I) for g in GIFTS)]
        self.notes.append('no gift line fits: ' + ', '.join(plain))

    def profiles(self):
        """The model profiles (CenturionOptions\\ModelProfiles) have creature tables of their own and stand above patch-W: what is only in patch-W
        does not exist for their players, and patch-W's tables above theirs put the original head under an HD face. So each gets our rows added."""
        for name in PROFILES:
            d = os.path.join(self.a.out, 'client-' + name, 'DBFilesClient'); os.makedirs(d, exist_ok=True)
            models = Dbc(os.path.join(self.a.base, name, 'CreatureModelData.dbc'))
            for n, text in (('CreatureDisplayInfo', (6, 7, 8, 9)), ('CreatureModelData', (2,))):
                t, ours = Dbc(os.path.join(self.a.base, name, n + '.dbc')), self.C[n]
                assert t.fields == ours.fields, (name, n)
                have = {r[0] for r in t.rows}; new = [list(r) for r in ours.rows if r[0] not in have]
                for r in new:
                    for k in text: r[k] = t.add_string(ours.s(r[k])) if r[k] else 0
                    if n == 'CreatureDisplayInfo' and r[0] in self.skins:
                        skins, model = self.skins[r[0]]
                        for k, v in enumerate(self.twin_skins(r[0], model, skins, t, models)): r[6 + k] = t.add_string(v) if v else 0
                t.rows += new; t.save(os.path.join(d, n + '.dbc'))
                self.notes.append('profile %s: %d rows added to %s' % (name, len(new), n))

    def run(self):
        out = self.a.out
        for d in ('client-W', 'client-A', 'server-dbc') + tuple('client-' + p for p in PROFILES):
            shutil.rmtree(os.path.join(out, d), ignore_errors=True)
        self.displays_before = set(self.C['CreatureDisplayInfo'].by_id())
        self.old(); self.forever(); self.box(); self.garden(); self.legends(); self.by = self.C['Spell'].by_id(); self.species()
        for d, names, side in (('client-W/DBFilesClient', ('Spell', 'SpellIcon', 'CreatureDisplayInfo', 'CreatureModelData', 'Map', 'AreaTable', 'MapDifficulty', 'Light'), self.C),
                               ('client-A/DBFilesClient', ('SkillLineAbility', 'Item', 'ItemDisplayInfo'), self.C), ('server-dbc', tuple(self.S), self.S)):
            os.makedirs(os.path.join(out, d), exist_ok=True)
            for n in names: side[n].save(os.path.join(out, d, n + '.dbc'))
        self.profiles()
        with open(os.path.join(out, 'world.sql'), 'w', encoding='utf-8', newline='\n') as f:
            f.write('-- Pet Garden and the Random Pet box. Written by tools/petgarden/build_pets.py; safe to run again.\nSTART TRANSACTION;\n' + '\n'.join(self.sql) + '\nCOMMIT;\n')
        with open(os.path.join(out, 'notes.txt'), 'w', encoding='utf-8') as f: f.write('\n'.join(self.notes) + '\n')
        print('\n'.join(self.notes)); print('box: %d companions' % len(self.pool))


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    for n in ('base', 'server', 'items', 'creatures', 'legends', 'out'): p.add_argument('--' + n, required=True)
    p.add_argument('--keeper-look', type=int, default=25791)
    p.add_argument('--outside', default='-13226.5, 221.6, 33.24, 0')
    a = p.parse_args()
    sys.path.insert(0, HERE)
    Build(a).run()
