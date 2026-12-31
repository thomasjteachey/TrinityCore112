#!/bin/bash
# kill_announcer_run.sh <client exe> <folder with the voice's .wav files>: kill_announcer.lua on CenturionDev, one login, about
# three minutes, with the client's own sound recorded. Exit 0 = every check passed and every line was heard.
# The caller holds the client queue (mf-lock.ps1 -Locks Queue).
EXE=$1; VOICE=$2; WHO=Madosprobe; HERE=$(cd "$(dirname "$0")" && pwd); QA=$(dirname "$HERE"); TMP=$(mktemp -d)
PROFILE='C:\Projects\Gamedev\wow\clients\centurion-qa'; P=$(cygpath -u "$PROFILE")
# until a published patch-R carries the files
mkdir -p "$P/Interface/Centurion/KillAnnouncer" && cp "$VOICE"/*.wav "$P/Interface/Centurion/KillAnnouncer/" || exit 1
pwsh -NoProfile -File "$(cygpath -w "$QA/record_client_sound.ps1")" -Profile "$PROFILE" -Out "$(cygpath -w "$TMP/sound.wav")" -WaitSeconds 200 -MaxSeconds 330 > "$TMP/sound.log" 2>&1 & S=$!
pwsh -NoProfile -File "$(cygpath -w "$QA/run_qa.ps1")" -Exe "$EXE" -Scenario "$(cygpath -w "$HERE/kill_announcer.lua")" -Map 1 -Place '1987.25,-4810.1,57.1,4.76' -TimeoutSeconds 330 2>&1 | grep -v "MPQ\|failed to open" | tee "$TMP/qa.log"
wait $S
RUN=$(sed -n 's/^run: \(.*\) (.*$/\1/p' "$TMP/qa.log" | tail -1)
[ -n "$RUN" ] || { cat "$TMP/sound.log"; echo "== kill announcer: no run"; rm -rf "$TMP"; exit 1; }
RUN=$(cygpath -u "$RUN"); cp "$TMP"/sound.* "$P/Logs/SESound.log" "$RUN/" 2>/dev/null; rm -rf "$TMP"
python "$(cygpath -m "$QA/kill_announcer_report.py")" "$(cygpath -m "$RUN")" "$(cygpath -m "$VOICE")"
