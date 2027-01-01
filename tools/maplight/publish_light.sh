#!/bin/bash
# The light file of map_light.py to players: the live Mados runtime with only forever_data/ar_world_light.txt replaced. From the PC (Git Bash):
#   publish_light.sh stage <ar_world_light.txt>   builds the new runtime.zip on the server and checks it; nothing is published
#   publish_light.sh publish                      publishes the staged one, if the live runtime is still the one it was made from; prints the new version
#   publish_light.sh drop                         removes the staged one
# The old runtime is kept in ~/patch-backups/runtime.*.<time>. Undo = publish-mados-patch.py --runtime <that runtime.zip>.
set -euo pipefail
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"
R() { "$P" -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '$1'"; }
case "${1:-}" in
stage)
  grep -q "^R Light " "$2"
  R 'mkdir -p /tmp/maplight && cat > /tmp/maplight/ar_world_light.txt' < "$2"
  R 'cat > /tmp/maplight/stage.py && cd /tmp/maplight && python3 stage.py && python3 ~/wow/tools/mados-release/publish-mados-patch.py --runtime /tmp/maplight/runtime.zip --check-only' <<'PY'
import shutil, zipfile
LIVE, NAME = '/var/www/html/downloads/mados/patches/runtime', 'forever_data/ar_world_light.txt'
version = open(LIVE + '.version').read().strip(); new = open('ar_world_light.txt', 'rb').read()
with zipfile.ZipFile(LIVE + '.zip') as a, zipfile.ZipFile('runtime.zip', 'w', allowZip64=True) as b:
    old = a.read(NAME); gone = set(old.splitlines()) - set(new.splitlines())
    assert not gone, ('the live file has lines yours has not: make yours from the live one', sorted(gone)[:3])
    print('lines added:', len(new.splitlines()) - len(old.splitlines()))
    for item in a.infolist():
        if item.filename == NAME:
            b.writestr(item, new, item.compress_type, 6)
        else:
            with a.open(item) as f, b.open(zipfile.ZipInfo(item.filename, item.date_time), 'w', force_zip64=False) if item.compress_type == zipfile.ZIP_STORED else b.open(item, 'w') as g:
                shutil.copyfileobj(f, g, 1 << 20)
with zipfile.ZipFile(LIVE + '.zip') as a, zipfile.ZipFile('runtime.zip') as b:
    x, y = ({i.filename: (i.CRC, i.file_size) for i in z.infolist()} for z in (a, b))
    assert list(x) == list(y) and [n for n in x if x[n] != y[n]] == [NAME], 'something else differs'
open('from.version', 'w').write(version); print('made from runtime', version, '- one file differs of', len(x))
PY
  ;;
publish)
  R 'set -e; cd /tmp/maplight; L=/var/www/html/downloads/mados/patches; [ "$(cat from.version)" = "$(tr -d "\r\n" < $L/runtime.version)" ] || { echo "the live runtime moved on: stage again"; exit 1; }
    T=$(date +%Y%m%d-%H%M); for f in version sha256 zip; do cp -p $L/runtime.$f ~/patch-backups/runtime.$f.$T; done; cp -p $L/versions.json ~/patch-backups/versions.json.$T-runtime
    python3 ~/wow/tools/mados-release/publish-mados-patch.py --runtime /tmp/maplight/runtime.zip | tail -5; echo "live runtime: $(cat $L/runtime.version), the old one is kept as $T"';;
drop) R 'rm -rf /tmp/maplight';;
*) sed -n 2,7p "$0"; exit 1;;
esac
