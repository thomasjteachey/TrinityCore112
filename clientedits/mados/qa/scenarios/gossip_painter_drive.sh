#!/bin/bash
# The realm's side of gossip_painter.lua, started by rts-qa.ps1 -Drive, on the private test realm only: switches gossip and the
# painter on by .reload config and lets sixty bots in. Leaves the settings files as they were.
LOG=$1; H=${QA_HOST:-brokilodeluxe@192.168.1.226}
far() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$H" "cd ~/wow/servers/tc-rtstest/etc; $1"; }
{
  far 'for f in worldserver playerbots; do cp -p $f.conf $f.conf.before-gossip; done
    printf "\nCenturion.Gossip.Enable = 1\nCenturion.Painter.Enable = 1\n" >> worldserver.conf
    sed -i "s/^\(Playerbot.RandomPopulation.Target\(Min\|Max\)\) *=.*/\1 = 60/; s/^\(Playerbot.RandomPopulation.MinLevel\) *=.*/\1 = 10/" playerbots.conf'
  $RTS_CMD '.reload config'
  # Read by now; the runner may end us at any moment, so the files go back at once.
  sleep 3; far 'for f in worldserver playerbots; do mv $f.conf.before-gossip $f.conf; done'
  $RTS_CMD '.gossip status'; $RTS_CMD '.painter status'
} > "$LOG" 2>&1
