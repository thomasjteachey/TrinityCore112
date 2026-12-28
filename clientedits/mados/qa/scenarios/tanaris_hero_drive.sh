#!/bin/bash
# Plays the server's side for tanaris_hero.lua (rts-qa.ps1 -Drive). Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
until out=$(gm "rts start $WHO"); [[ $out == *"started for"* ]]; do [ "$out" = "$last" ] || echo "$out" >> "$LOG"; last=$out; sleep 3; done
until gm "rts state $WHO" | grep -q "status 3"; do sleep 1; done
T=$SECONDS; at() { while [ $((SECONDS - T)) -lt $1 ]; do sleep 1; done; }
say "tele name $WHO TrtCamp"; sleep 4; say "rts recruit $WHO 0 4 2 1 -8"
at 25; say "rts xp $WHO 0 100"; say "rts state $WHO"
at 50; say "rts state $WHO"; at 70; say "rts state $WHO"
at 75; say "rts xp $WHO 0 150"; at 90; say "rts xp $WHO 0 200"; say "rts state $WHO"; at 112; say "rts xp $WHO 0 250"; at 135; say "rts state $WHO"
