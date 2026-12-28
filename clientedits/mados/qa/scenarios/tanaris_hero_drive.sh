#!/bin/bash
# Plays the server's side for tanaris_hero.lua (rts-qa.ps1 -Drive). Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
until out=$(gm "rts start $WHO"); [[ $out == *"started for"* ]]; do [ "$out" = "$last" ] || echo "$out" >> "$LOG"; last=$out; sleep 3; done
until gm "rts state $WHO" | grep -q "status 3"; do sleep 1; done
T=$SECONDS; at() { while [ $((SECONDS - T)) -lt $1 ]; do sleep 1; done; }
say "tele name $WHO TrtCamp"; sleep 4; say "rts recruit $WHO 0 4 2 1 -8"
for t in 30 45 60 75; do at $t; say "rts state $WHO"; done      # the camp itself gives level 2
at 80; say "rts xp $WHO 0 150"; at 105; say "rts xp $WHO 0 200"; say "rts state $WHO"; at 115; say "rts xp $WHO 0 250"; for t in 130 135 140; do at $t; say "rts state $WHO"; done   # those recalled stay at the Core
