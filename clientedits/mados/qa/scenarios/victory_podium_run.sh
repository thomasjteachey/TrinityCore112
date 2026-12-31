#!/bin/bash
# victory_podium_run.sh <WowClient64.exe> "Arathi Basin, Warsong Gulch, arena" [horde|alliance: who wins] [full|short|form]
# One run of victory_podium.lua on CenturionDev, about a minute and a half a match (at most three: a client that does nothing is
# thrown out of its fourth). full: before them a short match on the first map with Centurion.VictoryPodium.Enable = 0, which has to
# end as ever, and the first match gets the checks that need longer. The key is on afterwards. Exit code 0 = every check passed.
# form: as short, the player among the winners in the look of a cat (victory_podium.lua); the only match is "arena".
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
  until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 3; done
  echo "[$(date +%T)] first match: $out" >> "$LOG"
  sleep 34      # that one is over by then, and the next has not begun
  key 1
}
{ echo "PODIUM = { matches = { \"${MATCHES//, /\", \"}\" }, side = \"$SIDE\", full = $([ "$HOW" = full ] && echo true || echo false), form = $([ "$HOW" = form ] && echo true || echo false) }"
  cat "$HERE/victory_podium.lua"; } > "$TMP/victory_podium.lua"
case $MATCHES in
  arena*) AT=(-Map 1 -Place '1987.25,-4810.1,57.1,4.76') ;;
  *) AT=(-Map 0 -Place '-13227.5,234.6,33.6,1.57') ;;
esac
D=
[ "$HOW" != full ] || { drive & D=$!; }
OUT=$(pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/victory_podium.lua")" "${AT[@]}" -TimeoutSeconds 420 2>&1)
[ -n "$D" ] && { kill $D 2>/dev/null; key 1; }          # also after a run that was cut short
gm "kick $WHO" >> "$LOG"        # a client that quit leaves its character standing there for a minute
cat "$LOG"; rm -rf "$TMP"
RUN=$(sed -n 's/^run: \(.*\) ([0-9]* s, .*/\1/p' <<< "$OUT" | tail -1)
[ -n "$RUN" ] || { tail -20 <<< "$OUT"; echo "the client did not run"; exit 1; }
RUN=$(cygpath -u "$RUN"); grep "TIMEOUT" <<< "$OUT"
SAID=$(tac "$RUN/MadosSelfTestLog.lua" | awk '{ print } /POD run starts/ { exit }' | tac | sed 's/^[^"]*"//; s/",* *-*.*$//')
grep "CHECK\|ERROR\|shows\|place\|step\|shot [0-9]* \|burst\|quit" <<< "$SAID"
BAD=$(grep -c "CHECK FAIL\|ERROR" <<< "$SAID"); GOOD=$(grep -c "CHECK ok" <<< "$SAID")
echo "run: $RUN"
echo "== $GOOD ok, $BAD bad, $(grep -q "quit: done" <<< "$SAID" && echo finished || echo "NOT finished")"
[ "$BAD" = 0 ] && grep -q "quit: done" <<< "$SAID"
