#!/bin/bash
# The realm's side of arena_motion.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on, lets
# sixty bots in and sends six of the Alliance into the ring below the test character again and again. Leaves the settings as they were.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
gm() { echo "> $1"; $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
{
  far 'for f in worldserver playerbots; do cp -p $f.conf $f.conf.before-screen; done
    printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Staff = 0\nCenturion.ArenaScreen.Z = 38\n" >> worldserver.conf
    sed -i "s/^\(Playerbot.RandomPopulation.Target\(Min\|Max\)\) *=.*/\1 = 60/" playerbots.conf'
  gm '.reload config'
  # Read by now; the runner may end us at any moment, so the files go back at once.
  sleep 3; far 'for f in worldserver playerbots; do mv $f.conf.before-screen $f.conf; done; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  sleep 15
  gm '.arenascreen replay'
  sleep 8
  for round in 1 2 3 4 5 6 7; do
    NAMES=$(echo "SELECT name FROM characters WHERE online = 1 AND map IN (0, 1) AND race IN (1, 3, 4, 7, 11) AND level = 60 AND name <> 'Madosprobe' ORDER BY guid LIMIT 6;" | ${RTS_CMD% cmd} sql characters | tr -d '\r' | grep -v '^name$')
    echo "bots: $(echo $NAMES)"
    for who in $NAMES; do gm ".tele name $who ScreenRing"; done
    sleep 10; gm '.arenascreen'
  done
} > "$LOG" 2>&1
