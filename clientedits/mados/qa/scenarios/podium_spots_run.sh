#!/bin/bash
# podium_spots_run.sh <WowClient64.exe> <file with the lines of podium_spots.lua's SPOTS table>
# One run of podium_spots.lua on CenturionDev, then one sheet of all its pictures, places.jpg in the run folder. Exit code 0 = there
# is a picture of every place. QA_RUNNER: the runner to use, mf-qa.ps1 unless the caller holds the queue already.
HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d)
{ echo "SPOTS = {"; cat "$2"; echo "}"; cat "$HERE/podium_spots.lua"; } > "$TMP/podium_spots.lua"
OUT=$(pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$1")" -Scenario "$(cygpath -w "$TMP/podium_spots.lua")" -Map 1 -Place '1581,-4409.4,7.8,5.66' -TimeoutSeconds 420 2>&1)
rm -rf "$TMP"
RUN=$(sed -n 's/^run: \(.*\) ([0-9]* s, .*/\1/p' <<< "$OUT" | tail -1)
[ -n "$RUN" ] || { tail -20 <<< "$OUT"; echo "the client did not run"; exit 1; }
RUN=$(cygpath -u "$RUN"); grep "TIMEOUT" <<< "$OUT"
SAID=$(tac "$RUN/MadosSelfTestLog.lua" | awk '{ print } /SPOT run starts/ { exit }' | tac | sed 's/^[^"]*"//; s/",* *-*.*$//')
echo "$SAID"
python "$(cygpath -w "$HERE/../podium_spots_sheet.py")" "$(cygpath -w "$RUN")"
WANTED=$(grep -o '{ *-\?[0-9][^{}]*}' "$2" | wc -l); GOT=$(grep -c "SPOT picture" <<< "$SAID")
echo "run: $RUN"
echo "== $GOT of $WANTED places"
[ "$GOT" = "$WANTED" ]
