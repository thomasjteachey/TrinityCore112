#!/bin/bash
# The two light files of map_light.py to players: the live Mados runtime with only those replaced. From the PC (Git Bash):
#   publish_light.sh live <folder>                fetches the two files players have now: make yours from these
#   publish_light.sh stage <folder>               builds the new runtime.zip on the server and checks it; nothing is published
#   publish_light.sh publish                      publishes the staged one, if the live runtime is still the one it was made from; prints the new version
#   publish_light.sh drop                         removes the staged one
# The old runtime is kept in ~/patch-backups/runtime.*.<time>. Undo = publish-mados-patch.py --runtime <that runtime.zip>.
set -euo pipefail
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"
R() { "$P" -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '$1'"; }
case "${1:-}" in
live) mkdir -p "$2"; for f in ar_world_light hd_forever_light; do R "unzip -p /var/www/html/downloads/mados/patches/runtime.zip forever_data/$f.txt" > "$2/$f.txt"; done; wc -l "$2"/*.txt;;
stage)
  tar cf - -C "$2" ar_world_light.txt hd_forever_light.txt | R 'mkdir -p /tmp/maplight && tar xf - -C /tmp/maplight'
  R 'cat > /tmp/maplight/stage.py && cd /tmp/maplight && python3 stage.py && python3 ~/wow/tools/mados-release/publish-mados-patch.py --runtime /tmp/maplight/runtime.zip --check-only' <<'PY'
import shutil, zipfile
LIVE, NAMES = '/var/www/html/downloads/mados/patches/runtime', ['forever_data/ar_world_light.txt', 'forever_data/hd_forever_light.txt']
version = open(LIVE + '.version').read().strip(); new = {n: open(n.split('/')[1], 'rb').read() for n in NAMES}
with zipfile.ZipFile(LIVE + '.zip') as a, zipfile.ZipFile('runtime.zip', 'w', allowZip64=True) as b:
    for n in NAMES:
        old = a.read(n).splitlines(); gone = set(old) - set(new[n].splitlines())
        assert not gone, ('the live file has lines yours has not: make yours from the live one', sorted(gone)[:3])
        print(n, 'lines added:', len(new[n].splitlines()) - len(old))
    for item in a.infolist():
        if item.filename in NAMES:
            b.writestr(item, new[item.filename], item.compress_type, 6)
        else:
            with a.open(item) as f, b.open(zipfile.ZipInfo(item.filename, item.date_time), 'w', force_zip64=False) if item.compress_type == zipfile.ZIP_STORED else b.open(item, 'w') as g:
                shutil.copyfileobj(f, g, 1 << 20)
with zipfile.ZipFile(LIVE + '.zip') as a, zipfile.ZipFile('runtime.zip') as b:
    x, y = ({i.filename: (i.CRC, i.file_size) for i in z.infolist()} for z in (a, b))
    assert list(x) == list(y) and set(n for n in x if x[n] != y[n]) <= set(NAMES), 'something else differs'
open('from.version', 'w').write(version); print('made from runtime', version, '-', sum(x[n] != y[n] for n in x), 'files differ of', len(x))
PY
  ;;
publish)
  R 'set -e; cd /tmp/maplight; L=/var/www/html/downloads/mados/patches; [ "$(cat from.version)" = "$(tr -d "\r\n" < $L/runtime.version)" ] || { echo "the live runtime moved on: stage again"; exit 1; }
    T=$(date +%Y%m%d-%H%M); for f in version sha256 zip; do cp -p $L/runtime.$f ~/patch-backups/runtime.$f.$T; done; cp -p $L/versions.json ~/patch-backups/versions.json.$T-runtime
    python3 ~/wow/tools/mados-release/publish-mados-patch.py --runtime /tmp/maplight/runtime.zip | tail -5; echo "live runtime: $(cat $L/runtime.version), the old one is kept as $T"';;
drop) R 'rm -rf /tmp/maplight';;
*) sed -n 2,8p "$0"; exit 1;;
esac
