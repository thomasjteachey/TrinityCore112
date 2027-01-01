#!/bin/bash
# play_of_the_game_run.sh <WowClient64.exe> [matches, default "keyoff watch escape off cancel empty"] [seconds of play for each, default "75 75 75 15 0 0"]
# play_of_the_game.lua through mf-qa.ps1, and the start and end of each match over CenturionDev's console. All in one login, about
# ten minutes; "leave late" with "50 50" are the two that are left out by default. QA_RUNNER: the runner to use when the caller
# holds the queue already (run_qa.ps1 beside this folder). QA_SECONDS: the client is stopped after that.
# The realm's settings Centurion.PlayOfTheGame.* are set for the run and put back after it. The arena is left to end by itself, at
# the latest after its seconds; cancel and empty end because we leave. Exit code 1 if anything was not as it should be.
EXE=$1; read -ra MATCHES <<< "${2:-keyoff watch escape off cancel empty}"; read -ra PLAY <<< "${3:-75 75 75 15 0 0}"
WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log
PROFILE=${QA_PROFILE:-/c/Projects/Gamedev/wow/clients/centurion-qa}
REALM=/home/brokilodeluxe/wow/servers/tc-centuriondev; CONF=$REALM/etc/worldserver.conf
on_realm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -s" 2>/dev/null; }
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
note() { echo "[$(date +%T)] $*" >> "$LOG"; }
# What the realm has said of plays. A reload empties its log, so this comes before each one.
collect() { echo "grep -a 'Play of the Game' $REALM/logs/Server.log" | on_realm >> "$TMP/realm.log"; }
settings() {        # lines of worldserver.conf, in place of whatever it says of plays now
  collect
  { echo "sed -i -e '/^Centurion\.PlayOfTheGame\./d' -e '\$a\\' $CONF"; echo "cat >> $CONF <<'END'"; [ -n "$1" ] && echo "$1"; echo END; } | on_realm
  note "settings: ${1//$'\n'/, } $(gm "reload config" | tr '\n' ' ' | cut -c1-80)"
}
play() { settings "Centurion.PlayOfTheGame.Enable = $1"$'\n'"Centurion.PlayOfTheGame.MinScore = 1"$'\n'"Centurion.PlayOfTheGame.Measure = 1"; ENABLED=$1; }
wanted() { [ "$1" = keyoff ] && echo 0 || echo 1; }
drive() {
  local out n before
  # the client waits its turn in the queue first: no command before its scenario is in place
  until cmp -s "$TMP/play_of_the_game.lua" "$PROFILE/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 3; done
  sleep 20
  for n in "${!MATCHES[@]}"; do
    # Between two matches: the one before is over (or the player is about to walk out of it), the next has not begun.
    if [ "$(wanted "${MATCHES[n]}")" != "$ENABLED" ]; then
      [[ $before == cancel || $before == empty ]] && sleep 28 || sleep 3
      play "$(wanted "${MATCHES[n]}")"
    fi
    before=${MATCHES[n]}
    case ${MATCHES[n]} in
      escape | cancel)      # an arena: its bots come a little after the player, and without them it is over at once
        until out=$(gm "pinfo $WHO"); [[ $out == *"Map: "* && $out != *"Map: Kalimdor"* ]]; do sleep 2; done
        sleep 10 ;;
    esac
    until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* ]]; do sleep 2; done
    note "${MATCHES[n]}: $out"
    case ${MATCHES[n]} in
      cancel | empty) continue ;;       # the scenario walks out
      escape) for ((t = 0; t < ${PLAY[n]:-75}; t += 6)); do sleep 5; [[ $(gm "bgstart $WHO") == *"not in a battleground"* ]] && continue 2; done ;;
      *) sleep "${PLAY[n]:-60}" ;;
    esac
    note "${MATCHES[n]}: $(gm "bgend $WHO horde" | tr '\n' ' ' | cut -c1-200)"
  done
}
finish() {
  trap - EXIT
  kill $D 2>/dev/null; wait $D 2>/dev/null
  note "kick: $(gm "kick $WHO" | tr '\n' ' ' | cut -c1-120)"     # a client that quit leaves its character standing there
  settings "$BEFORE"
}
{ printf 'MATCHES = {'; printf ' "%s",' "${MATCHES[@]}"; echo ' }'; cat "$HERE/play_of_the_game.lua"; } > "$TMP/play_of_the_game.lua"
BEFORE=$(echo "grep '^Centurion\.PlayOfTheGame\.' $CONF" | on_realm)
play "$(wanted "${MATCHES[0]}")"
[ "$(echo "grep -c '^Centurion\.PlayOfTheGame\.' $CONF" | on_realm)" = 3 ] || { cat "$LOG"; echo "the realm's settings could not be set"; rm -rf "$TMP"; exit 1; }
: > "$TMP/realm.log"        # what was there before is not ours
drive & D=$!
trap finish EXIT
OUT=$(pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/play_of_the_game.lua")" -Map 1 -Place '1987.25,-4810.1,57.1,4.76' -TimeoutSeconds "${QA_SECONDS:-960}" 2>&1)
finish
RUN=$(sed -n 's/^run: \(.*\) ([0-9]* s, .*/\1/p' <<< "$OUT" | tail -1)
[ -n "$RUN" ] || { cat "$LOG"; tail -20 <<< "$OUT"; echo "the client did not run"; rm -rf "$TMP"; exit 1; }
RUN=$(cygpath -u "$RUN"); grep "TIMEOUT" <<< "$OUT"
cp "$LOG" "$RUN/drive.log"; cp "$TMP/realm.log" "$RUN/realm.log"; cat "$LOG"; rm -rf "$TMP"
SAID=$(tac "$RUN/MadosSelfTestLog.lua" | awk '{ print } /PLAY .*run starts/ { exit }' | tac | grep -a "CHECK\|ERROR\|quit\|frames, longest\|on the way out" | sed 's/^[^"]*"//; s/",* *-*.*$//')
echo "$SAID"
python "$(cygpath -w "$HERE/../play_of_the_game_realm.py")" "$(cygpath -w "$RUN/realm.log")" "${MATCHES[@]}"; REALM_BAD=$?
echo "run: $RUN"
BAD=$(grep -c "CHECK FAIL\|ERROR" <<< "$SAID"); GOOD=$(grep -c "CHECK ok" <<< "$SAID")
echo "== client: $GOOD ok, $BAD bad, $(grep -q "quit: done" <<< "$SAID" && echo finished || echo "NOT finished"); realm: $([ $REALM_BAD = 0 ] && echo ok || echo "NOT ok")"
[ "$BAD" = 0 ] && [ "$REALM_BAD" = 0 ] && grep -q "quit: done" <<< "$SAID"
