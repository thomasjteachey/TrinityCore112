#!/bin/bash
# Plays the server's side for easier_bots.lua (rts-qa.ps1 -Drive). Logs to $1. Brings the high world bots online, makes every one of
# them eager to hunt, names them to the client and copies what the realm wrote about Madosprobe.
WHO=Madosprobe; LOG=$1; : > "$LOG"
RTS=${RTS_CMD% cmd}
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
server() { plink -agent -batch brokilodeluxe@192.168.1.226 "$1" 2>&1; }
names() { echo "SELECT CONCAT('bot ', name) FROM characters WHERE online = 1 AND account BETWEEN 76 AND 78 AND map IN (0, 1) AND level >= 56 AND class $1 ORDER BY guid LIMIT 5" | $RTS sql characters 2>> "$LOG" | tr -d '\r' | sed -n 's/^bot //p' | tr '\n' ' '; }
until gm "server info" | grep -qi "online players"; do sleep 3; done
# For this run only: other sessions use this realm too. The files are put back as soon as the realm has read them.
server 'cd ~/wow/servers/tc-rtstest/etc && cp -p worldserver.conf w.eb && cp -p playerbots.conf p.eb
  set_() { grep -qE "^$2[ ]*=" "$1" && sed -i -E "s|^($2[ ]*=).*|\1 $3|" "$1" || echo "$2 = $3" >> "$1"; }
  for k in "RandomPopulation.TargetMin 21" "RandomPopulation.TargetMax 21" "RandomPopulation.MinLevel 56" "Pve.Aggression.MinMinutes 1" "Pve.Aggression.MaxMinutes 1" "Pve.Aggression.TimidMinutes 0" "Pve.KillBreatherSeconds 60" "Pve.HunterSpacingMinutes 3"; do set_ playerbots.conf "Playerbot.${k% *}" "${k#* }"; done
  for k in "Return.StrikeChance 100" "Return.WarModeOffPercent 100" "Return.SpacingHours 4"; do set_ worldserver.conf "Centurion.Nemesis.${k% *}" "${k#* }"; done' >> "$LOG"
say "reload config"
server 'cd ~/wow/servers/tc-rtstest/etc && mv -f w.eb worldserver.conf && mv -f p.eb playerbots.conf && echo settings put back' >> "$LOG"
for i in $(seq 1 70); do
  A=$(names 'IN (1, 3, 4, 8, 9)'); H=$(names 'IN (2, 5, 7, 11)')
  [ -z "$A$H" ] || { say "announce QABOT $A"; say "announce QAHEAL $H"; }
  server "cd ~/wow/servers/tc-rtstest/logs; date '+now %T'; grep -hE '$WHO' Playerbot.log Server.log | grep -E 'engaging $WHO|teleported to a path-connected|came back from the dead|died; credited|laid to rest' | tail -400" > "$LOG.realm"
  echo "SELECT CONCAT('nemesis waiting ', COUNT(*), ', soonest in ', ROUND((CAST(MIN(returnAt) AS SIGNED) - UNIX_TIMESTAMP()) / 3600, 2), ' h') FROM character_bot_nemesis WHERE fallen = 1 AND returnAt > 0" | $RTS sql characters 2>> "$LOG" | tail -1 >> "$LOG"
  sleep 7
done
