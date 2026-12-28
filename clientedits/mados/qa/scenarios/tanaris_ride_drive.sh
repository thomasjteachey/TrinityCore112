#!/bin/bash
# The server's side of tanaris_ride.lua (rts-qa.ps1 -Drive): starts the match, then writes where the server has the player. Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
until out=$(gm "rts start $WHO"); [[ $out == *"started for"* ]]; do [ "$out" = "$last" ] || echo "$out" >> "$LOG"; last=$out; sleep 3; done
until gm "rts state $WHO" | grep -q "status 3"; do sleep 1; done
echo "[$(date +%T)] tele: $(gm "tele name $WHO TrtFlat")" >> "$LOG"
for i in $(seq 1 90); do echo "[$(date +%T)] $(gm "rts state $WHO" | grep "stands at")" >> "$LOG"; sleep 0.5; done
