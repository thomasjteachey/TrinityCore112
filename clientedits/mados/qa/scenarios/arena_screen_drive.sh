#!/bin/bash
# The realm's side of arena_screen.lua, started by rts-qa.ps1 -Drive: turns the screen on by .reload config, on the private
# test realm only, and leaves its settings file as it was.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
{
  "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" 'f=~/wow/servers/tc-rtstest/etc/worldserver.conf; cp -p $f $f.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Staff = 0\nCenturion.ArenaScreen.Z = 38\n" >> $f'
  $RTS_CMD '.reload config'; sleep 2
  $RTS_CMD '.arenascreen'
  "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" 'f=~/wow/servers/tc-rtstest/etc/worldserver.conf; mv $f.before-screen $f; grep -c "^Centurion.ArenaScreen" $f'
} > "$LOG" 2>&1
