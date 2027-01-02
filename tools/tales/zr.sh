#!/bin/bash
# zr.sh <kept build> <label> [scene|zone ...]: waits for the test-realm slot, plays the zone scenes, always stops the realm.
export TALES_TREE=${TALES_TREE:-tc-talestest}; S=$(cd "$(dirname "$0")" && pwd); K=$HOME/wow/tools/tanaris-setup/build/kept; B=$HOME/wow/servers/$TALES_TREE/bin; R=$S/testrealm.sh
C=$1; L=$2; shift 2
until [ -f $K/$C.commit ]; do sleep 3; done
cp $K/$C $B/worldserver.zs && mv -f $B/worldserver.zs $B/worldserver && cp $K/$C.commit $B/commit || exit 1
$R start 3300 2>&1 | tail -2; trap '$R stop; echo ALLDONE' EXIT
for i in $(seq 1 40); do n=$(echo "SELECT COUNT(*) FROM characters WHERE online=1" | $R sql characters | tail -1); [ "$n" -gt 120 ] && break; sleep 2; done; echo "bots online: $n"
grep -a "only happen in one zone\|left out\|Zone scene" $HOME/wow/servers/$TALES_TREE/logs/Server.log | tail -5
[ -z "${FLING:-}" ] || timeout 400 python3 -u $S/fling.py $FLING
timeout 2700 python3 -u $S/zone_scenes.py "$@"; cp $S/zone-result.txt $S/zone-result-$L.txt
