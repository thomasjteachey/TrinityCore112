#!/bin/bash
# One battleground with match music, start to finish, on CenturionDev:
#   match_music_run.sh <client exe> "Warsong Gulch"      the character fetches flags, flag room to flag room
#   match_music_run.sh <client exe> "Scarlet Chapel"     hands off, the bots play it
#   match_music_run.sh <client exe> "3v3 arena"          the same, a skirmish
# Run it in the background. Writes match_music_<name>.lua (the scenario) and drive.log to $OUT, adds two
# teleport points to the dev realm for the flag run and takes them away again.
EXE=$1; NAME=$2; HERE=$(cd "$(dirname "$0")" && pwd); OUT=${OUT:-/d/mados-forever/qa/match-music}
WHO=Madosprobe; HOST=brokilodeluxe@192.168.1.226; PLINK="/c/Program Files/PuTTY/plink.exe"
SCENARIO=match_music_$(tr 'A-Z ' 'a-z_' <<<"$NAME"); LOG=$OUT/$SCENARIO-drive.log
mkdir -p "$OUT"; : > "$LOG"
sed "s/@BATTLEGROUND@/$NAME/" "$HERE/match_music.lua" > "$OUT/$SCENARIO.lua"
gm() { "$PLINK" -agent -batch $HOST "~/wow/bin/soapcmd.sh centuriondev '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1" | tr '\n' ' ' | cut -c1-160)" >> "$LOG"; }
sql() { "$PLINK" -agent -batch $HOST '~/wq.sh world' >> "$LOG" 2>&1; }
[ "$NAME" = "3v3 arena" ] && AT=(1 '-1387.1,-71.1,159.95,0.75') || AT=(0 '-13191.3,285.4,20.93,0')
inside() { local p; p=$(gm "pinfo $WHO"); grep -q "Map: .*$NAME" <<<"$p" && ! grep -qi "offline" <<<"$p"; }
tap() { powershell -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$HERE/keep_awake.ps1")"; }
go() { say "revive $WHO"; say "tele name $WHO $1"; sleep "$2"; }

drive() {
    if [ "$NAME" = "3v3 arena" ]; then while sleep 45; do tap; done; fi
    # The client waits for its turn in the queue first, so this may take long.
    until inside; do sleep 5; done
    local t0=$SECONDS i; echo "[$(date +%T)] in $NAME" >> "$LOG"
    if [ "$NAME" = "Warsong Gulch" ]; then
        while [ $((SECONDS - t0)) -lt 122 ]; do sleep 1; done; tap
        for i in $(seq 1 30); do
            inside || break
            go MmFlagA 40; go MmFlagH 40; tap
        done
    else
        while inside; do tap; sleep 45; done
    fi
    echo "[$(date +%T)] over" >> "$LOG"
}
if [ "$NAME" = "Warsong Gulch" ]; then
    sql <<'SQL'
USE centuriondevworld;
REPLACE INTO game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES
(299750, 1537.0, 1481.3, 352.0, 0, 489, 'MmFlagA'), (299751, 919.4, 1434.4, 345.6, 3.1416, 489, 'MmFlagH');
SQL
    say "reload game_tele"
fi
drive & D=$!
pwsh -NoProfile -File 'D:\mados-forever\mf-qa.ps1' -Exe "$EXE" -Scenario "$(cygpath -w "$OUT/$SCENARIO.lua")" -Map ${AT[0]} -Place "${AT[1]}" -TimeoutSeconds 1500 2>&1 | tee "$OUT/$SCENARIO-qa.log" | tail -3
kill $D 2>/dev/null; wait $D 2>/dev/null
[ "$NAME" = "Warsong Gulch" ] && { echo "USE centuriondevworld; DELETE FROM game_tele WHERE id IN (299750, 299751);" | sql; say "reload game_tele"; }
RUN=$(sed -n 's/^run: \(.*\) (.*$/\1/p' "$OUT/$SCENARIO-qa.log" | tail -1)
[ -n "$RUN" ] && cp /c/Projects/Gamedev/wow/clients/centurion-qa/Logs/SESound.log "$(cygpath -u "$RUN")/" && cp "$LOG" "$(cygpath -u "$RUN")/drive.log"
echo "run folder: $RUN"
