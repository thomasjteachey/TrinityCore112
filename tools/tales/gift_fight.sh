#!/bin/bash
# Who wins against one of the tales' fighters gets its keepsake, and money the second time. No client: a bot stands in for the player.
# From the PC, on the War for Tanaris test realm with the rows of keepsakes.py in its world database:  gift_fight.sh [<stand-in> <tale>]
# A bot that has been one character stays that one, so the tale has to be one that some other free bot there has for its own.
cd "$(dirname "$0")/../.." || exit 1
R=tools/tanaris/realm/rts.sh; ME=${1:-Haladan}; TALE=${2:-scorekeeper}
CONF='~/wow/servers/tc-rtstest/etc/worldserver.conf'; LOGFILE='~/wow/servers/tc-rtstest/logs/Server.log'
server() { plink -agent -batch brokilodeluxe@192.168.1.226 "$1"; }
gm() { bash $R cmd "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
money() { gm "saveall" > /dev/null; sleep 2; echo "SELECT CONCAT('money ', money) FROM characters WHERE name = '$ME'" | bash $R sql characters | tr -d '\r' | sed -n 's/^money //p'; }
# Two free places in the backpack, or it comes by post.
echo "DELETE i FROM character_inventory i JOIN characters c ON c.guid = i.guid WHERE c.name = '$ME' AND i.bag = 0 AND i.slot IN (37, 38)" | bash $R sql characters
server "printf '# gift_fight\\nCenturion.Tales.Enable = 1\\nCenturion.Tales.FirstMinutes = 60\\nCenturion.Tales.Asides.Enable = 0\\n' >> $CONF"
bash $R start 900; server "sed -i '/^# gift_fight\$/,+3d' $CONF"
trap "bash $R stop" EXIT
for i in $(seq 1 40); do O=$(gm "tales person $ME"); grep -q "stands in" <<< "$O" && break; sleep 3; done; echo "$O"
for round in 1 2; do
  echo "== round $round, money before: $(money)"
  for i in $(seq 1 45); do O=$(gm "tales force $TALE $ME near"); grep -q "set out" <<< "$O" && break; sleep 3; done; echo "$O ($i tries)"
  for i in $(seq 1 60); do
    O=$(gm "tales strike $ME 200"); echo "$O"
    echo "$O" | grep -q "Nobody is playing\| strikes" && break
    sleep 1
  done
  sleep 6; echo "money after: $(money)"
  server "grep -a '^Tale \\|^Tales\\|leaves .* with\\|in the letter' $LOGFILE | tail -5"
  gm "tales stop"; sleep 2
done
