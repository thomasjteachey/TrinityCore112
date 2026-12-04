import json, re, html, subprocess, sys
C = '--defaults-file=/home/brokilodeluxe/itemforge/my.cnf'
x = subprocess.run(['mysql', C, '--xml', '--raw', '-e',
                    "SELECT content, saved_at FROM website.design_notes WHERE slug='altcapstone'"],
                   capture_output=True, text=True, check=True).stdout
content = html.unescape(re.search(r'<field name="content">(.*?)</field>', x, re.S).group(1))
saved = re.search(r'<field name="saved_at">(.*?)</field>', x).group(1)
rows = json.loads(content)
open('notes_before.json', 'w').write(content)
hit = [r for r in rows if r[0] == 'Hunter' and r[1] == 'Survival']
assert len(hit) == 1, hit
r = hit[0]
print('before:', json.dumps(r, ensure_ascii=False))
if len(sys.argv) > 1 and sys.argv[1] == 'apply':
    r[4] = "Wyvern's Leap"
    r[5] = ('Jump once more while in the air. The second jump takes the direction you are moving and your current '
            'movement speed, so it can turn you around mid-air. Up a ramp-less balcony or over a gap: yes. Onto '
            'rooftops, wall tops or out of bounds: no - the client stops you at the edge like an invisible rail and '
            'the server refuses the landing. Not while mounted or swimming, and not after a knockback or Disengage '
            'until you land. No cooldown. Maps need surface data (WSG first).')
    r[6] = 'Live 2026-12-04 (server #284, client-tweaks 1.00046); WSG only, untested in a client' if len(sys.argv) > 2 and sys.argv[2] == 'live' else 'Staged - not built yet (code + WSG data ready, untested in a client)'
    r[7] = 'C++ + client DLL + per-map data'
    r[8] = 'Spells 81540 (talent), 81541 (marker); data/doublejump/489.djs'
    r[9] = ('Needs an in-client test: second jump feel, the edge rail on WSG roofs and walls, and that legit balcony '
            'shortcuts never get corrected. Other maps need their own surface file (contrib/doublejump/djsurf_gen.py).')
    new = json.dumps(rows, ensure_ascii=False, separators=(',', ':'))
    sql = ("UPDATE website.design_notes SET content = CONVERT(0x%s USING utf8mb4), saved_at = NOW(), username = 'Claude' "
           "WHERE slug = 'altcapstone' AND saved_at = '%s';\nSELECT ROW_COUNT();\n" % (new.encode('utf-8').hex(), saved))
    out = subprocess.run(['mysql', C, '-N', '-B'], input=sql, capture_output=True, text=True, check=True).stdout
    print('rows updated:', out.strip(), '(was saved', saved, ')')
