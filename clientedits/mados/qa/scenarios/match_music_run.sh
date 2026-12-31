#!/bin/bash
# match_music_run.sh <client exe>: one run of match_music.lua on CenturionDev, about ten minutes, one login.
# It starts and ends the three matches over the realm's console, carries the character between Warsong Gulch's flag rooms (two teleport
# points, there for this run only; a protective aura while it runs with the flag) and records the client's own sound. Exit 0 = every check
# passed. The caller holds the client queue. The film: ../make_match_music_film.py <run folder>.
EXE=$1; WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); QA=$(dirname "$HERE")
PROFILE='C:\Projects\Gamedev\wow\clients\centurion-qa'; TMP=$(mktemp -d); LOG=$TMP/drive.log; SHIELD=63364
WAV=/d/mados-forever/qa/match-music/sound.wav; mkdir -p "$(dirname "$WAV")"; rm -f "$WAV" "$WAV.start"
host() { "/c/Program Files/PuTTY/plink.exe" -agent -batch brokilodeluxe@192.168.1.226 "$@" 2>&1; }
gm() { host "~/wow/bin/soapcmd.sh centuriondev '$1'" | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1" | tr '\n' ' ' | sed 's/<SOAP.*//' | cut -c1-140)" >> "$LOG"; }
points() { host '~/wq.sh world' <<<"USE centuriondevworld; DELETE FROM game_tele WHERE id IN (299750, 299751); $1" >> "$LOG"; say "reload game_tele"; }
tap() { powershell -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$HERE/keep_awake.ps1")"; }
playing() { [[ $(gm "bgstart $WHO") == *"started already"* ]]; }
begin() { local out; until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 2; done; T0=$SECONDS; echo "[$(date +%T)] $1: $out" >> "$LOG"; }
finish() { playing && say "bgend $WHO horde"; while playing; do sleep 2; done; }          # nothing once the character is out
until_() { while [ $((SECONDS - T0)) -lt $1 ] && playing; do sleep 4; done; }
go() { say "revive $WHO"; say "tele name $WHO $1"; sleep "$2"; }
drive() {
    until cmp -s "$HERE/match_music.lua" "$(cygpath -u "$PROFILE")/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 2; done
    sleep 15
    begin arena; until_ 110; finish; tap
    begin warsong; say "remote aura $WHO $SHIELD"; sleep 16
    for step in A:42 H:26 A:15 H:26 A:15 H:12 A:15 H:26 A:15 H:26; do
        { [ $((SECONDS - T0)) -lt 235 ] && playing; } || break
        go "MmFlag${step%:*}" "${step#*:}"; tap
    done
    finish; say "remote unaura $WHO $SHIELD"
    begin throne; tap; until_ 100; tap; until_ 200; finish
}
from=$(date +%s)
points "INSERT INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES (299750, 1537.0, 1481.3, 352.0, 0, 489, 'MmFlagA'), (299751, 919.4, 1434.4, 345.6, 3.1416, 489, 'MmFlagH');"
drive & D=$!
pwsh -NoProfile -File "$(cygpath -w "$QA/record_client_sound.ps1")" -Profile "$PROFILE" -Out "$(cygpath -w "$WAV")" -WaitSeconds 240 -MaxSeconds 720 > "$TMP/sound.log" 2>&1 & S=$!
pwsh -NoProfile -File "$(cygpath -w "$QA/run_qa.ps1")" -Exe "$EXE" -Scenario "$(cygpath -w "$HERE/match_music.lua")" -Map 1 -Place '1987.25,-4810.1,57.1,4.76' -TimeoutSeconds 670 2>&1 | grep -v "MPQ\|failed to open" | tee "$TMP/qa.log"
kill $D 2>/dev/null; wait $D 2>/dev/null; wait $S
say "remote unaura $WHO $SHIELD"; say "kick $WHO"; points ""
RUN=$(sed -n 's/^run: \(.*\) (.*$/\1/p' "$TMP/qa.log" | tail -1)
[ -n "$RUN" ] || { cat "$TMP/qa.log" "$LOG"; echo "== match music: no run"; rm -rf "$TMP"; exit 1; }
RUN=$(cygpath -u "$RUN"); cp "$LOG" "$RUN/drive.log"; cp "$(cygpath -u "$PROFILE")/Logs/SESound.log" "$RUN/"
[ -f "$WAV" ] && ffmpeg -hide_banner -loglevel error -y -i "$WAV" -af volume=20dB -c:a flac -sample_fmt s16 "$RUN/sound.flac" && cp "$WAV.start" "$RUN/sound.flac.start" && rm -f "$WAV" "$WAV.start"
cat "$TMP/sound.log" "$LOG"; rm -rf "$TMP"
python "$(cygpath -m "$QA/match_music_report.py")" "$(cygpath -m "$RUN")"
