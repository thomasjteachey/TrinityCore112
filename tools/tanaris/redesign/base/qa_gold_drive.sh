#!/bin/bash
# Plays the server's side of qa_gold.lua (rts-qa.ps1 -Drive): gold, the second Core finished and given peons, then a dozen enemies at it: the
# log says how long it stands. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "tele name $WHO TrtCore"; say "rts supplies $WHO 1500"; shots 2; say "tele name $WHO TrtAtCore"; shots 5; say "rts state $WHO"
say "tele name $WHO TrtMine"; shots 7; sleep 1; say "rts clear $WHO 3"; shots 10; sleep 1; say "rts hurry $WHO"; sleep 2
for i in 1 2 3; do say "rts train $WHO 12"; say "rts hurry $WHO"; sleep 1; done; say "rts state $WHO"; shots 11; sleep 1; say "rts clear $WHO 3"; shots 12; say "rts state $WHO"
say "tele name $WHO TrtHorde"; sleep 4; say "rts recruit $WHO 0 4 4 4 15"; sleep 1; say "rts do $WHO ORDER:7:A:1"
for i in $(seq 1 90); do gm "rts state $WHO" | grep "Horde Core\|^status" | sed "s/^/[$(date +%T)] /" >> "$LOG"; sleep 2; done; say "rts state $WHO"
