#!/bin/bash
# podium_spots_run.sh <WowClient64.exe> <file with the lines of podium_spots.lua's SPOTS table>
# One run of podium_spots.lua on CenturionDev. QA_RUNNER: the runner to use, mf-qa.ps1 unless the caller holds the queue already.
HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d)
{ echo "SPOTS = {"; cat "$2"; echo "}"; cat "$HERE/podium_spots.lua"; } > "$TMP/podium_spots.lua"
pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$1")" -Scenario "$(cygpath -w "$TMP/podium_spots.lua")" -Map 1 -Place '1581,-4409.4,7.8,5.66' -TimeoutSeconds 400
rm -rf "$TMP"
