#!/bin/bash
# play_of_the_game_run.sh <WowClient64.exe> [matches, default "watch escape leave late off"] [seconds of play for each, default "75 150 50 50 15"]
# play_of_the_game.lua through mf-qa.ps1, and the start and end of each match over CenturionDev's console. All in one login,
# about ten minutes. QA_RUNNER: the runner to use when the caller holds the queue already (run_qa.ps1 beside this folder).
# The arena is left to end by itself, at the latest after its seconds.
EXE=$1; read -ra MATCHES <<< "${2:-watch escape leave late off}"; read -ra PLAY <<< "${3:-75 150 50 50 15}"
WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log
PROFILE=/c/Projects/Gamedev/wow/clients/centurion-qa
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
# What the realm said of plays: every line there is, oldest first.
realm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe grep -a 'Play of the Game' /home/brokilodeluxe/wow/servers/tc-centuriondev/logs/Server.log" 2>/dev/null; }
drive() {
  local out n
  # the client waits its turn in the queue first: no command before its scenario is in place
  until cmp -s "$TMP/play_of_the_game.lua" "$PROFILE/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 3; done
  sleep 20
  for n in "${!MATCHES[@]}"; do
    # The match before answers "has started already" until the player is out of it: only a countdown is a new one.
    until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* ]]; do sleep 3; done
    echo "[$(date +%T)] ${MATCHES[n]}: $out" >> "$LOG"
    if [ "${MATCHES[n]}" = escape ]; then
      for ((t = 0; t < ${PLAY[n]:-150}; t += 6)); do sleep 5; [[ $(gm "bgstart $WHO") == *"not in a battleground"* ]] && continue 2; done
    else
      sleep "${PLAY[n]:-60}"
    fi
    echo "[$(date +%T)] ${MATCHES[n]}: $(gm "bgend $WHO horde" | tr '\n' ' ' | cut -c1-200)" >> "$LOG"
  done
}
{ printf 'MATCHES = {'; printf ' "%s",' "${MATCHES[@]}"; echo ' }'; cat "$HERE/play_of_the_game.lua"; } > "$TMP/play_of_the_game.lua"
SAID=$(realm | wc -l)
drive & D=$!
trap 'kill $D 2>/dev/null' EXIT
pwsh -NoProfile -File "${QA_RUNNER:-D:\mados-forever\mf-qa.ps1}" -Exe "$(cygpath -w "$EXE")" -Scenario "$(cygpath -w "$TMP/play_of_the_game.lua")" -Map 1 -Place '1987.25,-4810.1,57.1,4.76' -TimeoutSeconds 960
kill $D 2>/dev/null
echo "[$(date +%T)] kick: $(gm "kick $WHO" | tr '\n' ' ' | cut -c1-120)" >> "$LOG"     # a client that quit leaves its character standing there
RUN=$(ls -td "$PROFILE"/qa-runs/*play_of_the_game 2>/dev/null | head -1)
cp "$LOG" "$RUN/drive.log"; cat "$LOG"; rm -rf "$TMP"
tac "$RUN/MadosSelfTestLog.lua" | awk '{ print } /PLAY .*run starts/ { exit }' | tac | grep -a "CHECK\|ERROR\|quit\|frames, longest" | sed 's/^[^"]*"//; s/",* *-*.*$//'
# With Centurion.PlayOfTheGame.Measure = 1 the realm says of every match what it cost, and that its recording is gone.
realm | tail -n "+$((SAID + 1))" > "$RUN/realm.log"; cat "$RUN/realm.log"
GONE=$(grep -c "thrown away" "$RUN/realm.log")
if [ "$GONE" -ge "${#MATCHES[@]}" ] && [[ $(grep "thrown away" "$RUN/realm.log" | tail -1) == *"Recorders left: 0."* ]]; then
  echo "CHECK ok: the realm threw away the recording of every match ($GONE)"
else
  echo "CHECK NOT: recordings thrown away: $GONE of ${#MATCHES[@]} matches (needs Measure = 1, and no other match on the realm)"
fi
echo "run: $RUN"
