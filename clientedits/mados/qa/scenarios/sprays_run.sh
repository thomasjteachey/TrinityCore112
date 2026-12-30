#!/bin/bash
# The three parts of sprays.lua one after the other. Hold the DevServer and Queue locks (mf-lock.ps1) around it.
#   sprays_run.sh <WowClient64.exe> [parts, default "1 2 3"]
# CenturionDev must run a build with sprays, Centurion.Sprays.Enable = 1, Cooldown = 5, Duration = 150, and have the
# box in item_template. The key is left at 1.
EXE=$1; PARTS=${2:-1 2 3}
cd "$(dirname "$0")" || exit 1
HERE=$(pwd -W); OUT=${QA_OUT:-$(mktemp -d)}; mkdir -p "$OUT"; OUTW=$(cd "$OUT" && pwd -W)
export QA_HOST=${QA_HOST:-brokilodeluxe@192.168.1.226}
sql() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$QA_HOST" "$QA_AS bash -c '~/wq.sh world'" < "$1"; }
conf() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$QA_HOST" "$QA_AS bash -c 'sed -i \"s/^Centurion.Sprays.Enable = .*/Centurion.Sprays.Enable = $1/\" ~/wow/servers/tc-centuriondev/etc/worldserver.conf; ~/wow/bin/soapcmd.sh centuriondev \".reload config\"'" | tail -1; }
for p in $PARTS; do
  sed "s/^local PART = 1/local PART = $p/" sprays.lua > "$OUT/sprays_part$p.lua"
  who=Madosprobe; place='1843.5,1590,93.4,3.09'; more=(-Sql "$HERE/sprays_setup.sql"); [ "$p" = 1 ] || more=()
  [ "$p" = 2 ] && { who=Madoshunt; place='1584.07,241.987,-52.1,0.05'; }
  [ "$p" = 3 ] && conf 0
  ./sprays_drive.sh "$p" "$OUT/drive$p.log" & drive=$!
  pwsh -NoProfile -File "$HERE/../run_qa.ps1" -Exe "$EXE" -Scenario "$OUTW/sprays_part$p.lua" -Character $who -Map 0 -Place "$place" -TimeoutSeconds 260 "${more[@]}" > "$OUT/run$p.log" 2>&1
  kill $drive 2>/dev/null; wait $drive 2>/dev/null
  run=$(ls -td /c/Projects/Gamedev/wow/clients/centurion-qa/qa-runs/*sprays_part"$p" 2>/dev/null | head -1)
  echo "== part $p: $run"; tail -2 "$OUT/run$p.log"
  cat "$run"/*.lua "$run"/*.txt 2>/dev/null | grep -a "SPR " | grep -a "CHECK\|ERROR\|RESULT" | sed 's/^[^"]*"//; s/",* *-*.*$//'
done
conf 1
