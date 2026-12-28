#!/bin/bash
# stage_client.sh <staging folder> <out.MPQ>   models, then the client's tables with our rows, then an archive to test with (rts-qa.ps1 -Pack).
# The release goes into patch-W, whose tables win over every other archive's: tools/dsi/pack_w.py does that with the same staging folder.
set -e
H=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd); O=$1
python "$H/build_models.py" "$O"; cp "$O/models.json" "$H/models.json"; python "$H/make_sql.py"
rm -rf "$O/tables" "$O/pack"; mkdir -p "$O/tables" "$O/pack/DBFilesClient"
python - "$O/tables" <<'P'
import os, sys
sys.path.insert(0, os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art')
import chain; c = chain.Chain()
for t in ('CreatureModelData', 'CreatureDisplayInfo', 'GameObjectDisplayInfo', 'Spell', 'Vehicle', 'VehicleSeat'): open(os.path.join(sys.argv[1], t + '.dbc'), 'wb').write(c.read('DBFilesClient\\%s.dbc' % t))
P
python "$H/add_rows.py" dbc "$O/tables" "$O/pack/DBFilesClient"; cp -r "$O/World" "$O/pack/"
python "$H/../../build_war_console_art.py" "$O/art"; cp -r "$O/art/Interface" "$O/pack/"     # the console's art is in patch-R; a client that has not been updated lacks it
S=plink; command -v plink > /dev/null || S="/c/Program Files/PuTTY/plink.exe"; W='~/rts-check/base-pack'; T=brokilodeluxe@192.168.1.226
tar czf - -C "$O/pack" . | "$S" -agent -batch $T "rm -rf $W; mkdir -p $W/s; cd $W/s; tar xzf -; find . -type f -printf '%P\n' > ../files; xargs -d '\n' smpq -c -M 1 -q ../new.MPQ < ../files; cd ..; smpq -i new.MPQ | head -8 >&2"
"$S" -agent -batch $T "cat $W/new.MPQ; rm -rf $W" > "$2"; ls -l "$2"
