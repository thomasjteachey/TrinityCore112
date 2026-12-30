#!/bin/bash
# victory_podium_run.sh <WowClient64.exe> <ab|arena> [seconds of play] [alliance|horde] [expected places: 0 with the conf key off]
# One run of victory_podium.lua: the client through mf-qa.ps1, and the match's start and end over CenturionDev's console.
# QA_RUNNER is the runner to use, mf-qa.ps1 unless the caller holds the queue already (then run_qa.ps1 beside this folder).
# Arathi Basin is ended for the given side after the seconds of play; an arena is left to end by itself, at the latest after them.
EXE=$1 WHERE=$2 PLAY=${3:-75} SIDE=${4:-horde} EXPECT=${5:-nil}
WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log
PROFILE=/c/Projects/Gamedev/wow/clients/centurion-qa
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1" | tr '\n' ' ' | cut -c1-200)" >> "$LOG"; }
drive() {
  local out
  # the client waits its turn in the queue first, and the realm may restart meanwhile: no command before its scenario is in place
  until cmp -s "$TMP/victory_podium_$WHERE.lua" "$PROFILE/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 3; done
  sleep 20
  until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 4; done
  echo "[$(date +%T)] $out" >> "$LOG"
  sleep "$PLAY"
  say "bgend $WHO $SIDE"
}
{ echo "PODIUM = { where = \"$WHERE\", expect = $EXPECT }"; cat "$HERE/victory_podium.lua"; } > "$TMP/victory_podium_$WHERE.lua"
case $WHERE in
  arena) AT=(-Map 1 -Place '1987.25,-4810.1,57.1,4.76') ;;
  *) AT=(-Map 0 -Place '-13227.5,234.6,33.6,1.57') ;;
esac
drive & D=$!
pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/victory_podium_$WHERE.lua")" "${AT[@]}" -TimeoutSeconds 330
kill $D 2>/dev/null
say "kick $WHO"        # a client that quit leaves its character standing there for a minute
cat "$LOG"; rm -rf "$TMP"
