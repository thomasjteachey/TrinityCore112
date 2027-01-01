#!/bin/bash
# The realm's side of arena_live.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen and the
# tales on, lets sixty bots in, and has two of them duel and some of them meet in a match. Leaves the settings as they were.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
gm() { echo "> $1"; $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
{
  far 'for f in worldserver playerbots; do cp -p $f.conf $f.conf.before-screen; done
    printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = 38\nCenturion.Tales.Enable = 1\n" >> worldserver.conf
    sed -i "s/^\(Playerbot.RandomPopulation.Target\(Min\|Max\)\) *=.*/\1 = 60/" playerbots.conf'
  gm '.reload config'
  # Read by now; the runner may end us at any moment, so the files go back at once.
  sleep 3; far 'for f in worldserver playerbots; do mv $f.conf.before-screen $f.conf; done; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  sleep 20
  NAMES=$(echo "SELECT name FROM characters WHERE online = 1 AND level = 60 AND map IN (0, 1) ORDER BY RAND() LIMIT 12;" | ${RTS_CMD% cmd} sql characters | tr -d '\r' | grep -v '^name$')
  echo "bots: $(echo $NAMES)"
  n=0
  for who in $NAMES; do
    [ $n -lt 4 ] || break
    gm ".tales person $who" | tee /dev/stderr | grep -q "stands in" || continue
    tale=$([ $((n % 2)) = 0 ] && echo challenge || echo duel)
    gm ".tales force $tale $who near" | tee /dev/stderr | grep -q "set out" && { n=$((n + 1)); CAST="$CAST $who"; }
  done
  for round in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do
    sleep 10
    for who in $CAST; do gm ".tales answer $who yes"; gm ".bgstart $who"; done
    gm '.arenascreen'
  done
  gm '.tales status'
} > "$LOG" 2>&1
