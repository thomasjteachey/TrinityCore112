#!/bin/bash
# stage_client.sh <staging folder> <out.MPQ>   the client's own three tables with our rows, and an archive to test with (rts-qa.ps1 -Pack).
# The release goes into patch-W (tools/dsi/pack_w.py with <staging folder>/pack), whose tables win.
set -e
H=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd); O=$1; rm -rf "$O/tables" "$O/pack"; mkdir -p "$O/tables" "$O/pack/DBFilesClient"
python - "$O/tables" <<'P'
import os, sys
sys.path.insert(0, os.environ.get('ETERNITY_TOOLS', r'C:\Projects\Gamedev\wow\servers\tc-lplus\centurion\eternity\tools') + r'\art')
import chain; c = chain.Chain()
for t in ('Spell', 'Vehicle', 'VehicleSeat'): open(os.path.join(sys.argv[1], t + '.dbc'), 'wb').write(c.read('DBFilesClient\\%s.dbc' % t))
P
python "$H/garrison_rows.py" "$O/tables" "$O/pack/DBFilesClient"
S=plink; command -v plink > /dev/null || S="/c/Program Files/PuTTY/plink.exe"; W='~/rts-check/garrison-pack'; T=brokilodeluxe@192.168.1.226
tar czf - -C "$O/pack" . | "$S" -agent -batch $T "rm -rf $W; mkdir -p $W/s; cd $W/s; tar xzf -; find . -type f -printf '%P\n' > ../files; xargs -d '\n' smpq -c -M 1 -q ../new.MPQ < ../files"
"$S" -agent -batch $T "cat $W/new.MPQ; rm -rf $W" > "$2"; ls -l "$2"
