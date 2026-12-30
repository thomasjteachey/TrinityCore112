#!/bin/bash
# victory_podium_run.sh <WowClient64.exe> <matches: "arena ab", ab or arena> [alliance|horde] [expected places: 0 with the conf key off]
# One run of victory_podium.lua: the client through mf-qa.ps1, and the start and end of each match over CenturionDev's console.
# Arathi Basin is ended for the given side after 90 s of play (15 s with nothing expected); an arena ends by itself, at the latest
# after 100 s. QA_RUNNER: the runner to use, mf-qa.ps1 unless the caller holds the queue already (then a run_qa.ps1).
EXE=$1 MATCHES=$2 SIDE=${3:-horde} EXPECT=${4:-nil}
WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log
PROFILE=/c/Projects/Gamedev/wow/clients/centurion-qa
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1" | tr '\n' ' ' | cut -c1-200)" >> "$LOG"; }
drive() {
  local out m i
  # the client waits its turn in the queue first, and the realm may restart meanwhile: no command before its scenario is in place
  until cmp -s "$TMP/victory_podium.lua" "$PROFILE/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 3; done
  sleep 20
  for m in $MATCHES; do
    until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 3; done
    echo "[$(date +%T)] $m: $out" >> "$LOG"
    if [ $m = arena ]; then
      for i in $(seq 25); do sleep 4; [[ $(gm "bgstart $WHO") == *"not in a battleground"* ]] && break; done
      [ $i = 25 ] && say "bgend $WHO $SIDE"
      until [[ $(gm "bgstart $WHO") == *"not in a battleground"* ]]; do sleep 3; done
    else
      [ $EXPECT = 0 ] && sleep 15 || sleep 90
      say "bgend $WHO $SIDE"
      sleep 15
    fi
  done
}
{ echo "PODIUM = { matches = { \"${MATCHES// /\", \"}\" }, expect = $EXPECT }"; cat "$HERE/victory_podium.lua"; } > "$TMP/victory_podium.lua"
case $MATCHES in
  arena*) AT=(-Map 1 -Place '1987.25,-4810.1,57.1,4.76') ;;
  *) AT=(-Map 0 -Place '-13227.5,234.6,33.6,1.57') ;;
esac
drive & D=$!
pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/victory_podium.lua")" "${AT[@]}" -TimeoutSeconds 400
kill $D 2>/dev/null
say "kick $WHO"        # a client that quit leaves its character standing there for a minute
cat "$LOG"; rm -rf "$TMP"
