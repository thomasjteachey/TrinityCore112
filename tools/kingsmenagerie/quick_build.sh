#!/bin/bash
# On the game box: quick_build.sh <tree with our src/> <worldserver to write>    our files compiled and linked against the objects of the
# last Eternity build. For tests only, and only while the headers they use are the same there: a release is built by Jenkins.
set -euo pipefail
SRC=$1 OUT=$2; B=$(ls -d /var/lib/jenkins/workspace/CENTURION/ETERNITY-TC/*pipeline)/build; O=$(mktemp -d); trap 'rm -rf $O' EXIT
python3 - "$B" "$SRC" "$O" <<'P'
import json,sys,subprocess,shlex,os
from concurrent.futures import ThreadPoolExecutor
b,src,o=sys.argv[1:]; J={os.path.basename(x['file']):x for x in json.load(open(b+'/compile_commands.json')) if '/scripts/Custom/' in x['file'] or '/game/' in x['file']}
def go(name):
    path=name; name=os.path.basename(name); e=J.get(name) or J['KnownCompanions.cpp' if '/game/' in path else 'pet_garden.cpp']; a=shlex.split(e['command']); i=a.index('-o'); a[i+1]=f'{o}/{name}.o'; a=[x for x in a if x!=e['file']]+[f'{src}/src/server/{path}']
    a[1:1]=[f'-I{src}/src/server/scripts/Custom',f'-I{src}/src/server/game/Miscellaneous',f'-I{src}/src/server/game','-I'+os.path.dirname(e['file'])]; r=subprocess.run(['nice','-n','15']+a,cwd=e['directory'],capture_output=True,text=True); return name,r.returncode,'\n'.join(l for l in r.stderr.splitlines() if 'error' in l)
with ThreadPoolExecutor(3) as x: bad=[r for r in x.map(go,['game/Entities/Player/Player.cpp','game/Miscellaneous/KingsMenagerie.cpp']+['scripts/Custom/'+n for n in ('kings_menagerie.cpp','pet_garden.cpp','custom_script_loader.cpp')]) if r[1]]
print(bad or 'compiled'); sys.exit(bool(bad))
P
nice cp "$B/src/server/scripts/libscripts.a" "$O/libscripts.a"; nice ar r "$O/libscripts.a" "$O"/*.o 2> /dev/null
cd "$B/src/server/worldserver"; nice -n 15 bash -c "$(sed -E "s# -o worldserver # -o $OUT #; s#\.\./scripts/libscripts\.a#$O/libscripts.a#" CMakeFiles/worldserver.dir/link.txt)"; ls -la "$OUT"; echo "built in $SECONDS s"
