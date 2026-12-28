#!/bin/bash
# check_compile.sh <slug> [files...]   does it compile with the server's own compiler? Seconds, no build, nothing installed.
# Sends the given .cpp and .h (default: what differs from origin/CENTURION under src/) to a folder of your slug's on the
# server and runs the compiler's syntax check on each .cpp, with the CenturionDev build's own command line. Run it from the
# repository's root, in Git Bash. Your files are found before the build tree's; a header that is not sent is CENTURION's,
# and so is what it includes from its own folder: name BattlegroundTRT.h as well when BattlegroundTRTWar.h changed.
set -e
SLUG=${1:?slug}; shift || true
[[ $SLUG =~ ^[a-z0-9-]+$ ]] || { echo "slug: a-z, 0-9, -"; exit 2; }
FILES=("$@")
[ ${#FILES[@]} -gt 0 ] || mapfile -t FILES < <( { git diff --name-only --diff-filter=d origin/CENTURION -- src; git ls-files -o --exclude-standard src; } | grep -E '\.(cpp|h)$' | sort -u)
[ ${#FILES[@]} -gt 0 ] || { echo "nothing to check"; exit 0; }
SSH="plink"; command -v plink > /dev/null || SSH="/c/Program Files/PuTTY/plink.exe"
tar cf - "${FILES[@]}" | "$SSH" -agent -batch brokilodeluxe@192.168.1.226 "D=~/rts-check/$SLUG; rm -rf \$D; mkdir -p \$D; tar xf - -C \$D"
"$SSH" -agent -batch brokilodeluxe@192.168.1.226 "python3 - ~/rts-check/$SLUG" <<'P'
import json, os, shlex, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
root = sys.argv[1]
tree = '/var/lib/jenkins/workspace/CENTURION/CENTURIONDEV-TC/CENTURIONDEV-TC-pipeline/'
rows = {r['file'].split('/src/server/', 1)[-1]: r for r in json.load(open(tree + 'build/compile_commands.json')) if '/src/server/' in r['file']}
sent = [os.path.join(d, f) for d, _, fs in os.walk(root) for f in fs]
own = sorted({os.path.dirname(f) for f in sent if f.endswith('.h')})
# and the folders above them: a header may be included as "Battlegrounds/Zones/X.h"
own += sorted({root + '/src/server/' + '/'.join(f.split('/src/server/', 1)[1].split('/')[:n]) for f in sent if f.endswith('.h') for n in range(1, f.split('/src/server/', 1)[1].count('/'))} - set(own))
def check(path):
    name = path.split('/src/server/', 1)[1]
    row = rows.get(name) or next((r for n, r in sorted(rows.items()) if os.path.dirname(n) == os.path.dirname(name)), None)
    if not row: return name, 1, 'no command line for this folder'
    args, out, i = shlex.split(row['command']), [], 0
    while i < len(args):
        a = args[i]
        if a in ('-o', '-Xclang', '-include'): i += 2; continue
        if a != '-c' and 'ccache' not in a and a != row['file'] and 'cmake_pch' not in a: out.append(a)
        i += 1
    out[1:1] = ['-I' + d for d in own]
    out += ['-I' + os.path.dirname(row['file']), '-fsyntax-only', path]
    run = subprocess.run(['nice'] + out, cwd=row['directory'], capture_output=True, text=True)
    return name, run.returncode, run.stderr
with ThreadPoolExecutor(4) as pool: results = list(pool.map(check, sorted(f for f in sent if f.endswith('.cpp'))))
for name, code, text in results:
    print('ok  ' if code == 0 else 'FAIL', name)
    if code: print('\n'.join(text.splitlines()[:30]))
sys.exit(any(code for _, code, _ in results))
P
