#!/bin/bash
# The realm's side of arena_spells.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on and
# shows a saved match with rogues and mages. Leaves the settings as they were.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  far 'cp -p worldserver.conf worldserver.conf.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = 38\n" >> worldserver.conf'
  $RTS_CMD '.reload config'
  # Read by now; the runner may end us at any moment, so the file goes back at once.
  sleep 2; far 'mv worldserver.conf.before-screen worldserver.conf; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  $RTS_CMD '.arenascreen replay 11'
} > "$LOG" 2>&1
