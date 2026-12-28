#!/bin/bash
# Plays the server's side of qa_gold.lua (rts-qa.ps1 -Drive): gold, the second Core finished and given peons, then a dozen enemies at it: the
# log says how long it stands. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "tele name $WHO TrtCore"; say "rts supplies $WHO 1500"; shots 2; say "tele name $WHO TrtAtCore"; shots 5; say "rts state $WHO"
say "tele name $WHO TrtMine"; shots 9; say "rts state $WHO"; say "rts hurry $WHO"; sleep 2
for i in 1 2 3 4 5; do say "rts train $WHO 12"; say "rts hurry $WHO"; sleep 1; done; shots 11; say "rts state $WHO"
say "rts recruit $WHO 1 4 4 4 40"; for i in $(seq 1 40); do gm "rts state $WHO" | grep "Core" | sed "s/^/[$(date +%T)] /" >> "$LOG"; sleep 3; done; say "rts state $WHO"
