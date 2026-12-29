#!/bin/bash
# Plays the server's side of qa_siege.lua (rts-qa.ps1 -Drive): the second tier, the Goblin Workshop, then a Forge. Logs to $1.
. "$(dirname "$0")/qa_drive.sh"; start
say "rts supplies $WHO 9000"; say "rts do $WHO TECH:0"; sleep 2; say "rts hurry $WHO"; flat; place 8; say "rts hurry $WHO"; shots 2; sleep 6; say "rts hurry $WHO"; shots 3
flat; place 7; say "rts hurry $WHO"; shots 5; sleep 1; say "rts hurry $WHO"; say "rts state $WHO"
