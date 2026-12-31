#!/bin/bash
# release_packs.sh build <build_pets.py's --out>   the five client packs with our files in them, made on the server from the ones that are live
#                                                  now, in ~/petgarden-release. Publishes nothing. Everything else in them must stay as it was.
# release_packs.sh check                           are the packs they were made from still the live ones?
# release_packs.sh publish                         check, then publish the five (before the realm restarts, see README.md)
set -e
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
R() { "$P" -agent -batch $H "$@"; }
case $1 in
build)
  O=$2; S=$(mktemp -d); mkdir -p $S/{patch-W,patch-enUS-A,all,players,stock}
  for d in client-W client client-art; do cp -r "$O/$d/." $S/patch-W/; done; rm -f $S/patch-W/*.png
  cp -r "$O/client-A/." $S/patch-enUS-A/; for p in all players stock; do cp -r "$O/client-$p/." $S/$p/; done
  tar czf - -C $S . | R 'cd; rm -rf ~/petgarden-release/{in,new,x}; mkdir -p ~/petgarden-release/in; tar xzf - -C ~/petgarden-release/in'; rm -rf $S
  R 'bash -s' < "$(dirname "$0")/release_packs_server.sh";;
check) R 'cd ~/petgarden-release && for n in patch-W patch-enUS-A all players stock; do cmp $n.live.sha256 /var/www/html/downloads/mados/patches/$n.sha256 && echo "$n: base is live"; done';;
publish) "$0" check | tee /dev/stderr | grep -c "base is live" | grep -qx 5 || { echo "a pack changed since: build again"; exit 1; }
  R 'cd ~/petgarden-release/new && python3 ~/wow/tools/mados-release/publish-mados-patch.py $(for n in patch-W patch-enUS-A all players stock; do echo --mpq $PWD/$n.MPQ; done)';;
*) sed -n 2,5p "$0"; exit 1;;
esac
