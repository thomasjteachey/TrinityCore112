#!/bin/bash
# The realm's side of arena_replay_end.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on
# with short replays, and leaves the settings file as it was.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  far 'cp -p worldserver.conf worldserver.conf.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = 38\nCenturion.ArenaScreen.Replay.AutoLength = 15\n" >> worldserver.conf'
  $RTS_CMD '.reload config'
  sleep 2; far 'mv worldserver.conf.before-screen worldserver.conf; grep -c "^Centurion.ArenaScreen" worldserver.conf'
} > "$LOG" 2>&1
