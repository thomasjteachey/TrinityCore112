#!/bin/bash
# Plays the server's side of qa_buildings.lua (rts-qa.ps1 -Drive): every building in turn wherever there is room round the level sand, a
# soldier of every class, the Core's tiers. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "rts supplies $WHO 300"; shots 1; flat; say "rts supplies $WHO 9000"; shots 4      # previews, and a Barracks built by the client's own click
say "rts do $WHO TECH:0"; sleep 2; say "rts hurry $WHO"
n=4; for type in 3 4 5 6 7; do flat; place $type; shots $((n + 1)); say "rts hurry $WHO"; n=$((n + 3)); shots $n; done
flat; for soldier in 3 4 5 6 7 8 9 10 11; do say "rts train $WHO $soldier"; done; shots 20; for i in 1 2 3 4; do say "rts hurry $WHO"; sleep 2; done
sleep 10; say "rts state $WHO"; shots 21; say "tele name $WHO TrtCore"; shots 22; say "rts do $WHO TECH:1"; sleep 1; say "rts hurry $WHO"; sleep 8; say "rts state $WHO"
