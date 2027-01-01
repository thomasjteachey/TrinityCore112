#!/bin/bash
# Crop Dusted's row for Centurion and its players, on the game box in ~/fart-release (release.sh on the PC copies it there):
#   stage    the row into copies of the realm's Spell.dbc and of the packs that are live now. Changes nothing live
#   check    are the live table and packs still those ours were made from? Else stage again
#   packs    backup, then publish patch-W and patch-enUS-A
#   realm    backup, then the realm's Spell.dbc, read at its next start
# Order: packs, realm, then a server build that has the code. Each step alone does no harm: without the row the cloud does nothing.
set -e; cd ~/fart-release; T=~/wow/servers/tc-centurion/data/dbc; B=~/patch-backups/fart; L=/var/www/html/downloads/mados/patches; PACKS='patch-W patch-enUS-A'
check() { cmp $T/Spell.dbc base/Spell.dbc; for n in $PACKS; do cmp $L/$n.sha256 base/$n.sha256; done; echo 'what is live is what ours was made from'; }
pack() { local n=$1 d; mkdir -p x/$n/{old,new,in}; cp base/$n.MPQ new/$n.MPQ
  (cd x/$n/old; smpq -x -q ../../../base/$n.MPQ > /dev/null 2>&1 || true)
  local f; f=$(cd x/$n/old; find . -iname Spell.dbc | sed 's#^\./##'); [ "$(grep -c . <<< "$f")" = 1 ] || { echo "$n: Spell.dbc: $f"; exit 1; }
  python3 tools/fartcloud/crop_dusted.py "x/$n/old/$f" "x/$n/in/$f"; (cd x/$n/in; smpq -a -f -q ../../../new/$n.MPQ "$f")
  (cd x/$n/new; smpq -x -q ../../../new/$n.MPQ > /dev/null 2>&1 || true)
  d=$(diff -rq x/$n/old x/$n/new | grep -v '(listfile)\|(attributes)' || true); [ "$(grep -c . <<< "$d")" = 1 ] || { echo "$n: more or less changed than ours:"; echo "$d"; exit 1; }
  cmp "x/$n/new/$f" "x/$n/in/$f"; python3 tools/fartcloud/compare.py "x/$n/old/$f" "x/$n/new/$f"; echo "$n: 1 of $(find x/$n/new -type f | wc -l) files changed"; }
case $1 in
stage) rm -rf ./base ./new ./x ./realm; mkdir -p base new x realm; cp $T/Spell.dbc base/
  python3 tools/fartcloud/crop_dusted.py base/Spell.dbc realm/Spell.dbc & r=$!
  for n in $PACKS; do cp $L/$n.sha256 base/; unzip -p $L/$n.zip > base/$n.MPQ; done; wait $r; python3 tools/fartcloud/compare.py base/Spell.dbc realm/Spell.dbc
  jobs=(); for n in $PACKS; do pack $n & jobs+=($!); done; for j in "${jobs[@]}"; do wait $j; done; rm -rf ./x; check;;
check) check;;
packs) for n in $PACKS; do cmp $L/$n.sha256 base/$n.sha256; done; mkdir -p $B-packs; for n in $PACKS; do cp -p $L/$n.* $B-packs/; done
  python3 ~/wow/tools/mados-release/publish-mados-patch.py --mpq $PWD/new/patch-W.MPQ --mpq $PWD/new/patch-enUS-A.MPQ;;
realm) cmp $T/Spell.dbc base/Spell.dbc; mkdir -p $B; cp -p $T/Spell.dbc $B/; cp realm/Spell.dbc $T/Spell.dbc.new; mv $T/Spell.dbc.new $T/Spell.dbc; cmp $T/Spell.dbc realm/Spell.dbc; echo installed;;   # never written into: could be a hard link
*) sed -n 2,7p "$0"; exit 1;; esac
