#!/bin/bash
# victory_podium_run.sh <WowClient64.exe> "Arathi Basin, Warsong Gulch, arena" [horde|alliance: who wins] [full|short|off]
# One run of victory_podium.lua on CenturionDev, about a minute and a half a match (at most three: a client that does nothing is
# thrown out of its fourth). full: Centurion.VictoryPodium.Enable is off for the first 20 s of the first match, and that match gets
# the checks that need longer. off: the key stays off, nothing of it may be seen. The key is on again afterwards.
# QA_RUNNER: the runner to use, mf-qa.ps1 unless the caller holds the queue already (then a run_qa.ps1).
EXE=$1 MATCHES=$2 SIDE=${3:-horde} HOW=${4:-full}
WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log
PROFILE=/c/Projects/Gamedev/wow/clients/centurion-qa
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
key() {
  plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe sed -i 's/^Centurion.VictoryPodium.Enable.*/Centurion.VictoryPodium.Enable = $1/' /home/brokilodeluxe/wow/servers/tc-centuriondev/etc/worldserver.conf"
  echo "[$(date +%T)] key $1 | $(gm "reload config" | tr '\n' ' ' | cut -c1-200)" >> "$LOG"
}
drive() {
  local out
  # the client waits its turn in the queue first, and the realm may restart meanwhile: no command before its scenario is in place
  until cmp -s "$TMP/victory_podium.lua" "$PROFILE/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 3; done
  sleep 15
  key 0
  [ "$HOW" = off ] && return
  until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 3; done
  echo "[$(date +%T)] first match: $out" >> "$LOG"
  sleep 20
  key 1
}
{ echo "PODIUM = { matches = { \"${MATCHES//, /\", \"}\" }, side = \"$SIDE\", full = $([ "$HOW" = full ] && echo true || echo false), expect = $([ "$HOW" = off ] && echo 0 || echo nil) }"
  cat "$HERE/victory_podium.lua"; } > "$TMP/victory_podium.lua"
case $MATCHES in
  arena*) AT=(-Map 1 -Place '1987.25,-4810.1,57.1,4.76') ;;
  *) AT=(-Map 0 -Place '-13227.5,234.6,33.6,1.57') ;;
esac
D=
[ "$HOW" = short ] || { drive & D=$!; }
pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/victory_podium.lua")" "${AT[@]}" -TimeoutSeconds 400
[ -n "$D" ] && { kill $D 2>/dev/null; key 1; }          # also after a run that was cut short
gm "kick $WHO" >> "$LOG"        # a client that quit leaves its character standing there for a minute
cat "$LOG"; rm -rf "$TMP"
