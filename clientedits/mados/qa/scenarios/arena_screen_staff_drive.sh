#!/bin/bash
# The realm's side of arena_screen_staff.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on,
# leaves the settings file as it was, and writes the queue beside its table, whose order must be the same. Before that somebody who is
# away "pays" 12345 copper for a video: the test takes it out, and the mail with the gold must appear in the log, once.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  echo "DELETE FROM mail WHERE messageType = 3 AND sender = 925710; DELETE FROM arena_screen_queue;
    INSERT INTO arena_screen_queue (id, video, length, title, owner, owner_name, paid)
    SELECT 1, 'jNQXAC9IVRw', 200, 'Of one who is away', guid, name, 12345 FROM characters WHERE online = 0 AND name <> 'Madosprobe' ORDER BY guid LIMIT 1;" | ${RTS_CMD% cmd} sql characters
  far 'cp -p worldserver.conf worldserver.conf.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = 38\n" >> worldserver.conf'
  $RTS_CMD '.reload config'
  sleep 2; far 'mv worldserver.conf.before-screen worldserver.conf; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  for round in $(seq 60); do
    echo "--- $(date +%T)"
    $RTS_CMD '.arenascreen' 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'
    echo "SELECT id, title, length, paid FROM arena_screen_queue ORDER BY id;
      SELECT 'MAIL', receiver, money, subject, body FROM mail WHERE messageType = 3 AND sender = 925710;" | ${RTS_CMD% cmd} sql characters
    sleep 1
  done
} > "$LOG" 2>&1
