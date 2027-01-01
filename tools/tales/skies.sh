#!/bin/bash
# skies.sh : the time slip and the skies of the tales on the private tales realm, one after the other. Always stops the realm.
S=$HOME/wow/tools/tales-setup; R=$S/testrealm.sh
echo "REPLACE INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (927000, -412, -662, 54.5, 2.4, 0, 'slipspot')" | $R sql world
$R start 600 2>&1 | tail -3
$R status 2>/dev/null | head -1 | grep -qE 'realm: [0-9]' || { echo "did not start"; exit 1; }
trap '$R stop' EXIT
for i in $(seq 40); do n=$(echo "SELECT COUNT(*) FROM characters WHERE online=1 AND level BETWEEN 18 AND 55" | $R sql characters 2>/dev/null | tail -1); [ "${n:-0}" -ge 60 ] && break; sleep 3; done
echo "$n bots of use online"; $R cmd "tales status"
[ -n "${NOSLIP:-}" ] || timeout 420 python3 $S/slip.py
timeout ${LIMIT:-420} python3 $S/sky.py "$@"
