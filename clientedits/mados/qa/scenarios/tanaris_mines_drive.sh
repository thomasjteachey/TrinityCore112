#!/bin/bash
# Plays the server's side for tanaris_mines.lua (rts-qa.ps1 -Drive), in step with its pictures. Logs to $1.
. "$(dirname "$0")/../../../../tools/tanaris/redesign/base/qa_drive.sh"; start
state() { say "rts state $WHO"; say "server info"; }
say "rts supplies $WHO 1500"; say "rts recruit $WHO 0 3 1 0 10"; state
shots 3; say "tele name $WHO TrtMine"; sleep 2; say "rts clear $WHO 3"; sleep 1; say "rts build $WHO 0 30 80"; sleep 2; shots 4; say "rts hurry $WHO"; sleep 1; state
shots 6; state; sleep 20; state
shots 7; say "rts recruit $WHO 1 8 3 0 30"; say "tele name $WHO TrtAtCore"; for i in 1 2 3 4 5 6; do sleep 4; state; done
shots 9; say "tele name $WHO TrtHorde"; sleep 3; say "rts recruit $WHO 0 4 2 0 15"; state
shots 11; say "tele name $WHO TrtAtCore"; state
