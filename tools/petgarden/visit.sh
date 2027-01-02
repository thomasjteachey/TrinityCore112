#!/bin/bash
# visit.sh    on the game box, with the private test realm (tc-rtstest) running: visit.py with two accounts made for it.
# Madoshunt and Madosshape, characters of the QA account there, are lent to them and given back.
set -eu
M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }
HERE=$(cd "$(dirname "$0")" && pwd); HOST=Madoshunt; GUEST=Madosshape
one=$(M rtstest_characters -e "SELECT guid FROM characters WHERE name='$HOST'"); two=$(M rtstest_characters -e "SELECT guid FROM characters WHERE name='$GUEST'")
back() { M rtstest_characters -e "DELETE FROM character_inventory WHERE item BETWEEN 90000000 AND 90000009; DELETE FROM item_instance WHERE guid BETWEEN 90000000 AND 90000009; UPDATE characters SET account=440 WHERE guid IN ($one,$two)"; M rtstest_auth -e "DELETE FROM account WHERE id IN (990001,990002)"; }
trap back EXIT; [ -n "$one" ] && [ -n "$two" ] || { echo "no $HOST or $GUEST on the test realm"; exit 1; }
pets=10673,24696   # Bombay Cat and Murky
k1=$(head -c 40 /dev/urandom | xxd -p -c 80); k2=$(head -c 40 /dev/urandom | xxd -p -c 80)
for n in 1 2; do k=k$n
  M rtstest_auth -e "DELETE FROM account WHERE id=99000$n; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE id=440; UPDATE a SET id=99000$n, username='GARDENQA$n', email='', reg_mail='', online=0, session_key_auth=UNHEX('${!k}'); INSERT INTO account SELECT * FROM a"; done
M rtstest_characters -e "UPDATE characters SET account=990001, money=1000000, map=0, position_x=-13221, position_y=224, position_z=33.3, instance_id=0, online=0 WHERE guid=$one;
  UPDATE characters SET account=990002, map=1, position_x=1600, position_y=-4400, position_z=10, instance_id=0, online=0 WHERE guid=$two;
  UPDATE characters SET health=5000, playerFlags=playerFlags & ~16 WHERE guid IN ($one,$two); DELETE FROM character_aura WHERE guid IN ($one,$two) AND spell IN (8326, 20584); DELETE FROM corpse WHERE guid IN ($one,$two);    -- alive, whatever the last visit did to them
  DELETE FROM character_spell WHERE guid IN ($one,$two) AND spell IN ($pets);
  INSERT INTO character_spell (guid, spell, active, disabled) SELECT g.g, s.s, 1, 0 FROM (SELECT $one g UNION SELECT $two) g, (SELECT ${pets/,/ s UNION SELECT }) s;"
# full, busy: every companion there is for the host, and for the guest; both forget them again
if [ "${WHAT:-}" = full ] || [ "${WHAT:-}" = busy ]; then
  ALL=$(python3 -c "
import struct,sys
b=open(sys.argv[1],'rb').read(); n,f,r,s=struct.unpack_from('<4I',b,4); rows=(struct.unpack_from('<3i',b,20+i*r) for i in range(n))
print(','.join(sorted({str(row[2]) for row in rows if row[1]==778})))" "$HOME/wow/servers/tc-rtstest/data/dbc/SkillLineAbility.dbc")
  HAD=$(M rtstest_characters -e "SELECT CONCAT('(',guid,',',spell,',',active,',',disabled,')') FROM character_spell WHERE guid IN ($one,$two) AND spell IN ($ALL)" | paste -sd,)
  forget() { M rtstest_characters -e "DELETE FROM character_spell WHERE guid IN ($one,$two) AND spell IN ($ALL); INSERT INTO character_spell (guid, spell, active, disabled) VALUES $HAD"; }
  trap 'forget; back' EXIT
  M rtstest_characters -e "INSERT IGNORE INTO character_spell (guid, spell, active, disabled) VALUES $(for g in $one $two; do for s in ${ALL//,/ }; do echo "($g,$s,1,0)"; done; done | paste -sd,)"
fi
export HOST_NAME=$HOST GUEST_NAME=$GUEST REALM=$(awk -F= '/^RealmID/{gsub(/ /,"",$2);print $2}' "$HOME/wow/servers/tc-rtstest/etc/worldserver.conf" | tr -d '\r')
printf 'GARDENQA1 %s\nGARDENQA2 %s\n' "$k1" "$k2" | timeout 560 python3 "$HERE/visit.py" 8103 "$one" "$two"
