#!/bin/bash
# Plays the server's side of qa_fall.lua (rts-qa.ps1 -Drive): a dozen soldiers at the enemy's Core, and its health every few seconds. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
shots 1; say "tele name $WHO TrtHorde"; sleep 4; say "rts recruit $WHO 0 4 4 4 15"; sleep 1; say "rts do $WHO ORDER:7:A:1"
for i in $(seq 1 90); do gm "rts state $WHO" | grep "Horde Core\|^status" | sed "s/^/[$(date +%T)] /" >> "$LOG"; sleep 2; done; say "rts state $WHO"
