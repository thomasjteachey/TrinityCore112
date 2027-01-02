#!/bin/bash
# Plays the server's side for tale_gifts.lua (rts-qa.ps1 -Drive). Logs to $1. Switches the tales on for this run only, and tells the
# client when a letter with a keepsake in it has been sent: mail takes its time to be delivered, the row is there at once.
WHO=Madosprobe; LOG=$1; : > "$LOG"
RTS=${RTS_CMD% cmd}
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
letters() { echo "SELECT CONCAT('letters ', COUNT(*)) FROM mail_items m JOIN item_instance i ON i.guid = m.item_guid JOIN characters c ON c.guid = m.receiver WHERE c.name = '$WHO' AND i.itemEntry BETWEEN 306000 AND 306099" |
  $RTS sql characters 2>> "$LOG" | tr -d '\r' | sed -n 's/^letters //p'; }
CONF='~/wow/servers/tc-rtstest/etc/worldserver.conf'
server() { plink -agent -batch brokilodeluxe@192.168.1.226 "$1" >> "$LOG" 2>&1; }
until gm "server info" | grep -qi "online players"; do sleep 3; done
server "printf '# tale_gifts\\nCenturion.Tales.Enable = 1\\n' >> $CONF"
say "reload config"
server "sed -i '/^# tale_gifts\$/,+1d' $CONF"
say "tales gift reload"
BEFORE=$(letters)
online() { echo "SELECT CONCAT('bot ', name) FROM characters WHERE online = 1 AND account BETWEEN 76 AND 78 AND map IN (0, 1) AND level BETWEEN 58 AND 60 LIMIT 3" | $RTS sql characters 2>> "$LOG" | tr -d '\r' | sed -n 's/^bot //p'; }
for i in $(seq 1 150); do
  NAMES=$(online | tr '\n' ' ')
  [ -z "$NAMES" ] || gm "announce QABOT $NAMES" > /dev/null
  sleep 4
  NOW=$(letters)
  if [ -n "$NOW" ] && [ "$NOW" -gt "${BEFORE:-0}" ]; then say "announce WROTE $NOW"; BEFORE=$NOW; fi
done
