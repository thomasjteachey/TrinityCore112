#!/bin/bash
# The realm's side of arena_hang.lua, started by rts-qa.ps1 -Drive, on the private test realm only: hangs the screen at one
# height after the other, round and round until the runner ends it, with a saved match on. Leaves the settings as they were.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  for round in 1 2 3 4; do
    n=10
    for z in ${HEIGHTS:-38 46 54}; do
      n=$((n + 1))
      far "cp -p worldserver.conf worldserver.conf.before-screen; printf '\nCenturion.ArenaScreen.Enable = 1\nCenturion.ArenaScreen.Z = $z\nCenturion.ArenaScreen.MaxQueue = $n\n' >> worldserver.conf"
      $RTS_CMD '.reload config'; sleep 1
      far 'mv worldserver.conf.before-screen worldserver.conf'        # at once: the runner may end us at any moment
      [ $round$n = 111 ] && $RTS_CMD '.arenascreen replay 11'
      sleep 12
    done
  done
} > "$LOG" 2>&1
