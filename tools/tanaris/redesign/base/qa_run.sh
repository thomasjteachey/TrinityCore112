#!/bin/bash
# qa_run.sh <server commit> <client exe> <pack.MPQ> <out folder> <rides|siege|buildings|gold|fall|camera>...   this folder's client tests, one after the other in
# the shared queue. A turn that comes before the server's build is finished is given up and taken again.
cd "$(dirname "$0")" && H=$(pwd -W) && cd ../../../.. || exit 1
C=$1 X=$2 K=$3 O=$4; shift 4
cat "$H/base_world.sql" "$H/../field/field_world.sql" "$H/qa_setup.sql" > "$O/setup.sql"
for N in "$@"; do
    cat "$H/qa_common.lua" "$H/qa_$N.lua" > "$O/qa_$N.lua"
    for i in $(seq 1 15); do
        pwsh -NoProfile -File tools/tanaris/realm/rts-qa.ps1 -Server "$C" -Exe "$X" -Pack "$K" -Scenario "$O/qa_$N.lua" -Drive "$H/qa_${N}_drive.sh" -Sql "$O/setup.sql" -TimeoutSeconds 600 < /dev/null > "$O/run-$N.out" 2>&1
        grep -qE "no finished build|console mode" "$O/run-$N.out" || break; sleep 60; done
    grep -v "^archive\|failed to open\|extra attributes" "$O/run-$N.out" | tail -6; done
