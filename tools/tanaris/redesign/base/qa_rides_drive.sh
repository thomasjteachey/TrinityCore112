#!/bin/bash
# Plays the server's side of qa_rides.lua (rts-qa.ps1 -Drive): a match with the tech tree and the second tier, each building that trains
# put up in front of the player and finished at once; what was hired is hurried out at the end. Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" | tee -a "$LOG"; }
until [ "$(powershell -NoProfile -c "[int]@(Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*$RTS_CLIENT*' }).Count" | tr -d '\r')" -ge 1 ]; do sleep 3; done
for i in $(seq 1 300); do out=$(gm "rts start $WHO tree"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out; case "$out" in *"started for"*) break;; esac; sleep 3; done
for i in $(seq 1 60); do gm "rts state $WHO" | grep -q "status 3" && break; sleep 1; done
say "reload game_tele" ; say "rts supplies $WHO 300"; sleep 12          # the main page, a locked building, the Core's page
say "rts supplies $WHO 9000"; say "rts do $WHO TECH:0"; sleep 3; say "rts hurry $WHO"; sleep 2
at=0
place() {   # the first spot round the sand where it may stand
    for yards in 48 60 75; do for turn in 0 40 80 120 160 200 240 280 320; do
        case "$(say "rts build $WHO $1 $yards $(( (at + turn) % 360 ))")" in *Built*) at=$(( (at + turn + 40) % 360 )); return;; esac
    done; done; echo "NOWHERE for $1" >> "$LOG"; }
for type in 3 4 5 6; do
    say "tele name $WHO TrtFlat" > /dev/null; sleep 2; place $type; T=$SECONDS; say "rts hurry $WHO"
    while [ $((SECONDS - T)) -lt 32 ]; do sleep 1; done
    say "rts state $WHO"
done
say "tele name $WHO TrtFlat"; for i in 1 2 3; do say "rts hurry $WHO"; sleep 2; done
sleep 6; say "rts state $WHO"; say "tele name $WHO TrtCore"; sleep 6; say "rts state $WHO"
