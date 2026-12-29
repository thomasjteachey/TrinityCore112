#!/bin/bash
# Plays the server's side of qa_gold.lua (rts-qa.ps1 -Drive): gold, the second Core finished and given peons, and struck down again. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "tele name $WHO TrtCore"; say "rts supplies $WHO 1500"; shots 2; say "tele name $WHO TrtAtCore"; shots 5; say "rts state $WHO"
say "tele name $WHO TrtMine"; shots 7; sleep 1; say "rts clear $WHO 3"; shots 10; sleep 1; say "rts hurry $WHO"; sleep 2
for i in 1 2 3; do say "rts train $WHO 12"; say "rts hurry $WHO"; sleep 1; done; say "rts state $WHO"; shots 11; sleep 1; say "rts clear $WHO 3"; shots 12; say "rts state $WHO"
