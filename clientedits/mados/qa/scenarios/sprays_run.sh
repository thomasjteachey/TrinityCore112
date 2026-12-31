#!/bin/bash
# The three parts of sprays.lua one after the other. Hold the DevServer and Queue locks (mf-lock.ps1) around it.
#   sprays_run.sh <WowClient64.exe> [parts, default "1 2 3"]
# CenturionDev must run a build with sprays, Centurion.Sprays.Enable = 1, Cooldown = 5, Duration = 150, and have the
# box in item_template. The key is left at 1. QA_PROFILE: another profile than centurion-qa; its Data must hold the art
# (a spray looks for its emblem in the archives only, unlike the windows).
EXE=$1; PARTS=${2:-1 2 3}; PROFILE=${QA_PROFILE:-C:/Projects/Gamedev/wow/clients/centurion-qa}
cd "$(dirname "$0")" || exit 1
HERE=$(pwd -W); OUT=${QA_OUT:-$(mktemp -d)}; mkdir -p "$OUT"; OUTW=$(cd "$OUT" && pwd -W)
export QA_HOST=${QA_HOST:-brokilodeluxe@192.168.1.226}
sql() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$QA_HOST" "$QA_AS bash -c '~/wq.sh world'" < "$1"; }
gm() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$QA_HOST" "$QA_AS bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" >/dev/null; }
conf() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$QA_HOST" "$QA_AS bash -c 'sed -i \"s/^Centurion.Sprays.Enable = .*/Centurion.Sprays.Enable = $1/\" ~/wow/servers/tc-centuriondev/etc/worldserver.conf; ~/wow/bin/soapcmd.sh centuriondev \".reload config\"'" >/dev/null; }
for p in $PARTS; do
  stamp=$(date +%Y%m%d-%H%M%S)-$p
  sed "s/^local PART = 1/local PART = $p/; s/^local RUN = \"[^\"]*\"/local RUN = \"$stamp\"/" sprays.lua > "$OUT/sprays_part$p.lua"
  who=Madosprobe; place='1774.2,238.1,61,0'; more=(-Sql "$HERE/sprays_setup.sql"); [ "$p" = 1 ] || more=()
  [ "$p" = 2 ] && who=Madoshunt
  [ "$p" = 2 ] && gm ".revive $who"     # it died in the last run
  [ "$p" = 3 ] && conf 0
  ./sprays_drive.sh "$p" "$OUT/drive$p.log" & drive=$!
  pwsh -NoProfile -File "$HERE/../run_qa.ps1" -Exe "$EXE" -Profile "$PROFILE" -Scenario "$OUTW/sprays_part$p.lua" -Character $who -Map 0 -Place "$place" -TimeoutSeconds 260 "${more[@]}" > "$OUT/run$p.log" 2>&1
  kill $drive 2>/dev/null; wait $drive 2>/dev/null
  run=$(ls -td "$PROFILE"/qa-runs/*sprays_part"$p" 2>/dev/null | head -1)
  echo "== part $p: $run"; tail -2 "$OUT/run$p.log"
  # the saved log holds the runs before this one too
  grep -ah "SPR " "$run"/*.lua | awk -v s="$stamp" 'index($0, "SPR START " s) { on = 1 } on { print } END { if (!on) print "\"SPR CHECK FAIL the scenario did not start" }' | grep -a "CHECK\|ERROR\|RESULT" | sed 's/^[^"]*"//; s/",* *-*.*$//'
done
conf 1
