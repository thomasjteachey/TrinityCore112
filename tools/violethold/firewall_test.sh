#!/bin/bash
# firewall_test.sh <visit.py>    on the game box, with a private test realm (TREE, DB) running: firewall_test.py with an account made for it.
# Madoshunt there becomes a level 60 human mage; only ever on a copy, whose name must start with rtstest_.
set -eu
TREE=${TREE:-tc-fwtest}; DB=${DB:-rtstest_fw}; case $DB in rtstest_*) ;; *) echo "not a test database"; exit 1;; esac
M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }
HERE=$(cd "$(dirname "$0")" && pwd); export MAGE_NAME=Madoshunt; one=$(M ${DB}_characters -e "SELECT guid FROM characters WHERE name='$MAGE_NAME'"); [ -n "$one" ]
C="$HOME/wow/servers/$TREE/etc/worldserver.conf"; export REALM=$(awk -F= '/^RealmID/{gsub(/ /,"",$2);print $2}' "$C" | tr -d '\r'); PORT=$(awk -F= '/^WorldServerPort/{gsub(/ /,"",$2);print $2}' "$C" | tr -d '\r')
k=$(head -c 40 /dev/urandom | xxd -p -c 80)
M ${DB}_auth -e "DELETE FROM account WHERE id=990001; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE id=440; UPDATE a SET id=990001, username='FIREWALLQA', email='', reg_mail='', online=0, session_key_auth=UNHEX('$k'); INSERT INTO account SELECT * FROM a;
  DELETE FROM account_access WHERE AccountID=990001; INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) VALUES (990001, 3, -1, 'test')"
M ${DB}_characters -e "UPDATE characters SET account=990001, race=1, class=8, level=60, map=0, position_x=-13221, position_y=224, position_z=33.3, instance_id=0, online=0, health=3000, power1=5000 WHERE guid=$one;
  DELETE FROM character_spell WHERE guid=$one; DELETE FROM character_talent WHERE guid=$one; DELETE FROM character_aura WHERE guid=$one; DELETE FROM character_action WHERE guid=$one"
printf 'FIREWALLQA %s\n' "$k" | timeout 180 python3 "$HERE/firewall_test.py" "$PORT" "$one" "$1"
