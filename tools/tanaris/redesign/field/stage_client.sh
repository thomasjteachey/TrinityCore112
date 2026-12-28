#!/bin/bash
# stage_client.sh <staging folder> <out.MPQ> [<console-art.MPQ>]   the client's own Spell.dbc with the hero's rows, as an archive to test with
# (rts-qa.ps1 -Pack); with the console's art in it when that archive is given. The release goes into patch-W, whose tables win:
# hero_rows.py runs there after garrison_rows.py and base's add_rows.py.
set -e
H=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd); O=$1; rm -rf "$O/tables" "$O/pack"; mkdir -p "$O/tables" "$O/pack/DBFilesClient"
python - "$O/tables" <<'P'
import os, sys
sys.path.insert(0, os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art')
import chain; c = chain.Chain()
for t in ('Spell', 'Vehicle', 'VehicleSeat'): open(os.path.join(sys.argv[1], t + '.dbc'), 'wb').write(c.read('DBFilesClient\\%s.dbc' % t))
P
python "$H/../../garrison/garrison_rows.py" "$O/tables" "$O/pack/DBFilesClient"
python "$H/hero_rows.py" "$O/pack/DBFilesClient"
S=plink; command -v plink > /dev/null || S="/c/Program Files/PuTTY/plink.exe"; W='~/rts-check/field-pack'; T=brokilodeluxe@192.168.1.226
tar czf - -C "$O/pack" . | "$S" -agent -batch $T "rm -rf $W; mkdir -p $W/s; cd $W/s; tar xzf -"
[ -z "$3" ] || "$S" -agent -batch $T "cat > $W/art.MPQ; cd $W/s; smpq -x ../art.MPQ > /dev/null; rm -f '(listfile)' '(attributes)'" < "$3"
"$S" -agent -batch $T "cd $W/s; find . -type f -printf '%P\n' > ../files; xargs -d '\n' smpq -c -M 1 -q ../new.MPQ < ../files; cat ../files >&2; cat ../new.MPQ; rm -rf $W" > "$2"; ls -l "$2"
