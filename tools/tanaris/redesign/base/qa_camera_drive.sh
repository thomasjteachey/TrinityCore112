#!/bin/bash
# Plays the server's side of qa_camera.lua (rts-qa.ps1 -Drive): the Core first, then each building one can sit in, finished at once. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "rts supplies $WHO 9000"; say "rts do $WHO TECH:0"; sleep 2; say "rts hurry $WHO"; shots 1; say "tele name $WHO TrtAtCore"
n=5; for type in 3 4 5 6 8; do shots $n; flat; place $type; say "rts hurry $WHO"; n=$((n + 4)); done
shots $n
