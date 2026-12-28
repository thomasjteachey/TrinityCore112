#!/bin/bash
# Plays the server's side for tanaris_control.lua (rts-qa.ps1 -Drive). Logs to $1.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
until out=$(gm "rts start $WHO"); [[ $out == *"started for"* ]]; do [ "$out" = "$last" ] || echo "$out" >> "$LOG"; last=$out; sleep 3; done
until gm "rts state $WHO" | grep -q "status 3"; do sleep 1; done
T=$SECONDS; at() { while [ $((SECONDS - T)) -lt $1 ]; do sleep 1; done; }
say "tele name $WHO TrtFlat"; sleep 4
say "rts supplies $WHO 1500"; say "rts workshop $WHO 60"; say "rts recruit $WHO 0 4 4 2 12"
at 30; say "rts state $WHO"
at 75; say "rts recruit $WHO 1 3 1 0 -30"       # three enemies beside those told to hold
for t in 80 90 100 115 130; do at $t; say "rts state $WHO"; say "server info"; done     # the info has the world's update times
at 135; say "rts recruit $WHO 0 1 0 0 60"; sleep 12; say "rts state $WHO"      # one more, by the workshop with the rally point
