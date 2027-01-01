#!/bin/bash
# The realm's side of arena_shape_crash.lua, started by rts-qa.ps1 -Drive, on the private test realm only: turns the screen on and
# points it at Madosprobe, again whenever his minute and a half is over. Leaves the settings file as it was.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
gm() { echo "$(date +%T) > $1"; $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
{
  far 'cp -p worldserver.conf worldserver.conf.before-screen; printf "\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = 38\n" >> worldserver.conf'
  gm '.reload config'
  # Read by now; the runner may end us at any moment, so the file goes back at once.
  sleep 2; far 'mv worldserver.conf.before-screen worldserver.conf; grep -c "^Centurion.ArenaScreen" worldserver.conf'
  for try in $(seq 60); do
    SAID=$(gm '.arenascreen show Madosprobe'); echo "$SAID"
    case "$SAID" in *[Nn]ot*|*[Nn]obody*|*[Cc]annot*|*syntax*) sleep 3;; *) sleep 88;; esac
  done
} > "$LOG" 2>&1
