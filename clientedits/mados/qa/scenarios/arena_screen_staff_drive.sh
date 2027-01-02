#!/bin/bash
# The realm's side of arena_screen_staff.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on,
# leaves the settings file as it was, and writes the queue beside its table, whose order must be the same.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  far 'cp -p worldserver.conf worldserver.conf.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Staff = 1\nCenturion.ArenaScreen.Z = 38\n" >> worldserver.conf'
  $RTS_CMD '.reload config'
  sleep 2; far 'mv worldserver.conf.before-screen worldserver.conf; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  for round in $(seq 60); do
    echo "--- $(date +%T)"
    $RTS_CMD '.arenascreen' 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'
    echo "SELECT id, title, length, paid FROM arena_screen_queue ORDER BY id;" | ${RTS_CMD% cmd} sql characters
    sleep 1
  done
} > "$LOG" 2>&1
