#!/bin/bash
# The realm's side of sprays.lua: moves the character and switches sprays off, over CenturionDev's console.
#   sprays_drive.sh <part> <log>
PART=$1; LOG=$2; : > "$LOG"
WHO=Madosprobe; [ "$PART" = 2 ] && WHO=Madoshunt
HOST=${QA_HOST:-brokilodeluxe@192.168.1.226}; AS=${QA_AS:-}      # QA_AS: the sudo in front, for an account that needs one
box() { "/c/Program Files/PuTTY/plink.exe" -agent -batch "$HOST" "$AS bash -c '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
gm() { box "~/wow/bin/soapcmd.sh centuriondev \"$1\""; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
conf() { box "sed -i \"s/^Centurion.Sprays.$1 = .*/Centurion.Sprays.$1 = $2/\" ~/wow/servers/tc-centuriondev/etc/worldserver.conf"; }
at() { while [ $((SECONDS - T)) -lt "$1" ]; do sleep 0.3; done; }
[ "$PART" = 3 ] && exit 0
there() { gm ".account onlinelist" | grep -q "$WHO"; }
for _ in $(seq 1 90); do there || break; sleep 1; done      # still there from the last run
for _ in $(seq 1 120); do there && break; sleep 1; done
T=$SECONDS; echo "[$(date +%T)] $WHO is online" >> "$LOG"
say ".reload game_tele"         # run_qa.ps1 has put the places in by now
if [ "$PART" = 1 ]; then
  at 62; say ".tele name $WHO SprayZombie"
  at 104; say ".tele name $WHO SprayHall"
  at 128; say ".tele name $WHO SprayWall"
else
  at 140; say ".tele name $WHO SprayFall"
  at 156; conf Enable 0; say ".reload config"
fi
