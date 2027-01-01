#!/bin/bash
# waits for its turn, plays what it is asked to, and always stops the realm
S=$HOME/wow/tools/tales-setup; R=$S/testrealm.sh
$R start ${WAIT:-3300} 2>&1 | tail -3
$R status 2>/dev/null | head -1 | grep -qE 'realm: [0-9]' || { echo "did not start"; exit 1; }
trap '$R stop' EXIT
for i in $(seq 60); do n=$(echo "SELECT COUNT(*) FROM characters WHERE online=1 AND level BETWEEN 18 AND 55" | $R sql characters 2>/dev/null | tail -1); [ "${n:-0}" -ge 90 ] && break; sleep 3; done
echo "$n bots of use online"; $R cmd "tales status"; sleep 20
timeout ${LIMIT:-1500} python3 $S/${DRIVER:-drive.py} "$@"
[ -z "${FAR:-}" ] || { trap - EXIT; $S/far.sh; }
