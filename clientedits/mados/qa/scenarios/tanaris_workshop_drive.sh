#!/bin/bash
# Starts the match for tanaris_workshop.lua over CenturionDev's console and builds a workshop on flat sand. Logs to $1.
# Start it when the client starts, not while you wait for the queue: it takes over whichever Madosprobe comes online first.
WHO=Madosprobe; LOG=$1; : > "$LOG"
gm() { "/c/Program Files/PuTTY/plink.exe" -agent -batch brokilodeluxe@192.168.1.226 "~/wow/bin/soapcmd.sh centuriondev '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
for i in $(seq 1 100); do out=$(gm "rts start $WHO"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out; case "$out" in *"started for"*) break;; esac; sleep 3; done
for i in $(seq 1 60); do gm "rts state $WHO" | grep -q "status 3" && break; sleep 2; done
say "reload game_tele"; say "tele name $WHO TrtFlat"; sleep 3; say "rts supplies $WHO 3000"; say "rts workshop $WHO 45"; say "rts state $WHO"
