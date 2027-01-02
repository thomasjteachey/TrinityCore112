#!/bin/bash
# On the game box: build_server.sh        makes, in ~/kings-menagerie, what both realms and their client packs need. Changes nothing live.
#   sv/<realm>/    Item.dbc, ItemSet.dbc, Spell.dbc and kings_menagerie.sql from the realm's own tables (base.md5: what they were made from)
#   new/<pack>.MPQ the published packs with our rows; live/<pack>.sha256: the ones they were made from
# patch-W has to have the spells too: the client reads its Spell.dbc before patch-enUS-A's. Eternity's pack stands above both with its own tables.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); W=~/kings-menagerie; L=/var/www/html/downloads/mados/patches; S=~/wow/servers; T="Item.dbc ItemSet.dbc Spell.dbc"
mkdir -p $W/live $W/new; cd $W
realm() { set -e; rm -rf sv/$1; mkdir -p sv/$1; local d=$S/$1/data/dbc; (cd $d; md5sum $T) > sv/$1/base.md5; python3 "$H/make_set.py" sv/$1 $d/Item.dbc $d/ItemSet.dbc $d/Spell.dbc | sed "s/^/$1 /"; }
pack() { set -e; local n=$1 x=$W/x-$1; rm -rf $x; mkdir -p $x/old $x/new $x/back; cd $x
  cmp -s $L/$n.sha256 $W/live/$n.sha256 && [ -s $W/live/$n.MPQ ] || { cp $L/$n.sha256 $W/live/; nice unzip -p $L/$n.zip > $W/live/$n.MPQ; }
  cp $W/live/$n.MPQ $W/new/$n.MPQ
  (cd old; for t in $T; do nice smpq -x -q $W/live/$n.MPQ "DBFilesClient\\$t" > /dev/null 2>&1 || true; done)
  mkdir -p new/DBFilesClient; python3 "$H/make_set.py" new/DBFilesClient old/DBFilesClient/*.dbc | sed "s/^/$n /"; rm new/DBFilesClient/kings_menagerie.sql
  (cd new; nice smpq -a -f -q $W/new/$n.MPQ DBFilesClient/*.dbc)
  (cd back; nice smpq -x -q $W/new/$n.MPQ $(cd ../new; ls DBFilesClient/*.dbc | tr / '\\') > /dev/null 2>&1 || true)
  diff -rq new back && echo "$n: in the pack as made"
  diff <(smpq -l $W/live/$n.MPQ | awk '{print $NF}' | grep -v '^(' | sort) <(smpq -l $W/new/$n.MPQ | awk '{print $NF}' | grep -v '^(' | sort) && echo "$n: the same list of files"
  rm -rf $x; }
P=(); for r in tc-centurion tc-eternity; do (realm $r) & P+=($!); done; for n in patch-W patch-enUS-A eternity; do (pack $n) & P+=($!); done
bad=0; for p in "${P[@]}"; do wait $p || bad=1; done; [ $bad = 0 ] && echo "all made in $SECONDS s" || { echo 'SOMETHING FAILED'; exit 1; }
