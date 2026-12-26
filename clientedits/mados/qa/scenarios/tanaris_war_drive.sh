#!/bin/bash
# Plays the match for tanaris_war.lua over CenturionDev's console. Logs to $1.
WHO=Madosprobe; LOG=${1:-tanaris_war.log}; : > "$LOG"
gm() { "/c/Program Files/PuTTY/plink.exe" -agent -batch brokilodeluxe@192.168.1.226 "~/wow/bin/soapcmd.sh centuriondev '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
# Until the character is in the world and the match has it.
for i in $(seq 1 ${WAIT:-600}); do
    out=$(gm "rts start $WHO"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out
    case "$out" in *"started for"*) break;; esac; sleep 3
done
for i in $(seq 1 60); do gm "rts state $WHO" | grep -q "status 3" && break; sleep 2; done
say "rts state $WHO"; say "rts supplies $WHO 3000"; say "rts workshop $WHO 45"
for k in 0 0 1 2 0; do say "rts do $WHO TRAIN:$k"; done
say "rts do $WHO CANNON"
for i in 1 2 3 4; do sleep 18; say "rts state $WHO"; done
say "rts do $WHO ORDER:7:A:2"
for i in 1 2 3 4; do sleep 15; say "rts state $WHO"; done
say "rts watch $WHO"
# To the end of the match. A tap of Shift every other minute: five idle minutes make the
# client Away, and the server takes an Away player out of a battleground.
for i in $(seq 1 ${SOAK:-100}); do
    [ $((i % 6)) = 1 ] && powershell -NoProfile -ExecutionPolicy Bypass -File "$(dirname "$0")/keep_awake.ps1"
    sleep 15; say "rts state $WHO"
    tail -2 "$LOG" | grep -q "not in a War" && break
done
