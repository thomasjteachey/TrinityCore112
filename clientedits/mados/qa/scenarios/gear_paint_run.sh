#!/bin/bash
# gear_paint.lua on the private test realm (tools/tanaris/realm): takes a turn in the PC's client queue for each part,
# or one for all of them inside mf-lock.ps1 -Locks Queue.
#   gear_paint_run.sh <WowClient64.exe> <server commit built with rts.sh> [parts, default "1 2 3 4"]
# Part 3 needs a bot that wears paint, which bots never do: build the server once more from
#   git apply clientedits/mados/qa/scenarios/gear_paint_bots.patch      (throwaway: never push or deploy that build)
# and give it as BOTS=<commit>. Without it the check "another player, painted" fails.
EXE=$1; SRV=$2; PARTS=${3:-1 2 3 4}
cd "$(dirname "$0")" || exit 1
HERE=$(pwd -W); OUT=$(mktemp -d); OUTW=$(cd "$OUT" && pwd -W); REALM="$HERE/../../../../tools/tanaris/realm"
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"
"$P" -agent -batch brokilodeluxe@192.168.1.226 'f=~/wow/servers/tc-rtstest/etc/worldserver.conf; grep -q "^Centurion.GearPaint.Enable" $f || printf "\nCenturion.GearPaint.Enable = 1\n" >> $f'
for p in $PARTS; do
  sed "s/^local PART = 1/local PART = $p/" gear_paint.lua > "$OUT/gear_paint_part$p.lua"
  more=(-Server "$SRV" -Sql "$HERE/gear_paint_setup.sql"); [ "$p" != "${PARTS%% *}" ] && more=(-Server "${BOTS:-$SRV}")
  pwsh -NoProfile -File "$REALM/rts-qa.ps1" -Exe "$EXE" -Scenario "$OUTW/gear_paint_part$p.lua" -Map 1 -Place '-7100,-3770,9,0' -TimeoutSeconds 420 "${more[@]}" > "$OUT/run$p.log" 2>&1
  tail -4 "$OUT/run$p.log"; grep -q "^run: " "$OUT/run$p.log" || { cat "$OUT/run$p.log"; echo "part $p did not run"; exit 1; }
  run=$(ls -td /c/Projects/Gamedev/wow/clients/centurion-qa-rts/qa-runs/*gear_paint_part"$p" 2>/dev/null | head -1)
  echo "== part $p: $run"
  # the log keeps the part before it too: only from the last login on
  awk '/in world/{n=NR} {l[NR]=$0} END{for(i=n;i<=NR;i++)print l[i]}' "$run"/MadosSelfTestLog.lua | grep -a "PNT " | grep -a "CHECK\|ERROR\|RESULT\|told\|dab" | sed 's/^[^"]*"//; s/",* *-*.*$//'
done
