#!/bin/bash
# Plays the match for the console scenario over CenturionDev's console. Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
# On CenturionDev, or where rts-qa.ps1 says: RTS_CMD runs a console command, RTS_CLIENT is the test client's folder.
gm() { if [ -n "$RTS_CMD" ]; then $RTS_CMD "$1"; else "/c/Program Files/PuTTY/plink.exe" -agent -batch brokilodeluxe@192.168.1.226 "~/wow/bin/soapcmd.sh centuriondev '$1'"; fi 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
mine() { powershell -NoProfile -c "[int]@(Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*${RTS_CLIENT:-centurion-qa-tanmap}*' }).Count" | tr -d '\r'; }
until [ "$(mine)" -ge 1 ]; do sleep 3; done
for i in $(seq 1 300); do out=$(gm "rts start $WHO"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out; case "$out" in *"started for"*) break;; esac; sleep 3; done
at() { while [ $((SECONDS - T)) -lt $1 ]; do sleep 1; done; }
for i in $(seq 1 60); do gm "rts state $WHO" | grep -q "status 3" && break; sleep 1; done
T=$SECONDS   # the scenario follows these: a look at a slope by the Core, then level sand (TrtFlat, tanaris_workshop_setup.sql)
say "reload game_tele"; say "rts supplies $WHO 1500"; at 15; say "tele name $WHO TrtFlat"
at 45; say "rts workshop $WHO 45"; for k in 0 0 1 2; do say "rts do $WHO TRAIN:$k"; done; say "rts do $WHO CANNON"
at 90; say "rts state $WHO"; say "tele name $WHO TrtGadget"
