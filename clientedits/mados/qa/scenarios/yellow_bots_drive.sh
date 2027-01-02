#!/bin/bash
# Plays the server's side for yellow_bots.lua (rts-qa.ps1 -Drive). Logs to $1. Names world bots to the client, hunters and warlocks
# first because of their pets, and counts what the tales would send with War Mode on and off.
WHO=Madosprobe; LOG=$1; : > "$LOG"
RTS=${RTS_CMD% cmd}
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
online() { echo "SELECT CONCAT('bot ', name) FROM characters WHERE online = 1 AND account BETWEEN 76 AND 78 AND map IN (0, 1) AND level >= 20 ORDER BY class IN (3, 9) DESC, RAND() LIMIT 6" | $RTS sql characters 2>> "$LOG" | tr -d '\r' | sed -n 's/^bot //p'; }
# The tales are on for this run only: other sessions use this realm too. The line is taken out again as soon as the realm has read it.
CONF='~/wow/servers/tc-rtstest/etc/worldserver.conf'
server() { plink -agent -batch brokilodeluxe@192.168.1.226 "$1" >> "$LOG" 2>&1; }
until gm "server info" | grep -qi "connected players"; do sleep 3; done
server "printf '# yellow_bots\\nCenturion.Tales.Enable = 1\\n' >> $CONF"
say "reload config"
server "sed -i '/^# yellow_bots\$/,+1d' $CONF"
until gm "tales odds $WHO" | grep -q "War Mode off"; do sleep 3; done
say "tales odds $WHO"
say "tales status"
for i in $(seq 1 40); do
  NAMES=$(online | tr '\n' ' ')
  [ -z "$NAMES" ] || say "announce QABOT $NAMES"
  sleep 6
done
