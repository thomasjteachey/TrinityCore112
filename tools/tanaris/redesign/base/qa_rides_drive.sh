#!/bin/bash
# Plays the server's side of qa_rides.lua (rts-qa.ps1 -Drive): the second tier, then each building that trains is put up in front of the
# player and finished at once; what was hired is hurried out at the end. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "rts supplies $WHO 300"; shots 2                                    # the main page and the Core's
say "rts supplies $WHO 9000"; say "rts do $WHO TECH:0"; sleep 2; say "rts hurry $WHO"
n=2; for type in 3 4 5 6 8; do flat; place $type; say "rts hurry $WHO"; [ $type -gt 4 ] || { n=$((n + 1)); shots $n; say "rts hurry $WHO"; }; n=$((n + 2)); shots $n; sleep 4; done   # in it, and out of it again
say "rts state $WHO"; flat; place 7; say "rts hurry $WHO"; sleep 2; say "rts do $WHO TECH:2"; for i in 1 2 3 4; do say "rts hurry $WHO"; sleep 2; done; say "rts state $WHO"; shots 15
say "tele name $WHO TrtCore"; sleep 6
