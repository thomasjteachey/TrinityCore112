#!/bin/bash
# On the game box: fight.sh <slug> <world port> [seconds]    fight.py on the private realm tc-eternitytest_<slug>, which has to be stopped; it is
# started and stopped here.
# They play one after the other: the set is for one account only, and a realm gathers everybody at one spot, where one's enemies come for the others.
# ONLY='hers two'  only those.   WHAT=milestones  how the pieces are earned (milestones.py): King with none yet, and Alistair, a stranger to the realm.
set -euo pipefail
N=$1 PORT=$2 SECS=${3:-80}; T=$HOME/wow/servers/tc-eternitytest_$N; H=$(cd "$(dirname "$0")" && pwd); M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }
C=eternitytest_${N}_characters A=eternitytest_${N}_auth; running() { pgrep -f "^$T/bin/worldserver" > /dev/null; }; ! running || { echo "$T is running"; exit 1; }
NAMES=(King Alistair Morwyn); PIECES=(8 8 2); PLACES=('1,16226,16257,13.3' '0,-13225,222,33.3' '1,1600,-4400,10.5')
SETSLOTS='0:305920 2:305921 4:305922 8:305923 9:305924 5:305925 6:305926 7:305927'
ALL=$(python3 -c "
import struct,sys
b=open(sys.argv[1],'rb').read(); n,f,r,s=struct.unpack_from('<4I',b,4); rows=(struct.unpack_from('<3i',b,20+i*r) for i in range(n))
print(' '.join(sorted({str(row[2]) for row in rows if row[1]==778})))" "$T/data/dbc/SkillLineAbility.dbc")
cases=(); K=$(head -c 40 /dev/urandom | xxd -p -c 80); W=eternitytest_${N}_world
for i in 0 1 2; do name=${NAMES[$i]}; g=$(M $C -e "SELECT guid FROM characters WHERE name='$name'"); a=990100; [ "${WHAT:-}" != milestones ] || a=99010$i; k=$K; IFS=, read -r map x y z <<< "${PLACES[$i]}"
  sql="UPDATE characters SET account=$a, map=$map, position_x=$x, position_y=$y, position_z=$z, instance_id=0, online=0, health=3000, at_login=0 WHERE guid=$g; DELETE FROM character_aura WHERE guid=$g;"; n=0
  for s in $SETSLOTS; do [ $n -lt ${PIECES[$i]} ] || break; n=$((n+1)); slot=${s%:*}; id=${s#*:}
    it=$(M $C -e "SELECT item FROM character_inventory WHERE guid=$g AND bag=0 AND slot=$slot"); [ -n "$it" ] || it=$(M $C -e "SELECT guid FROM item_instance WHERE owner_guid=$g AND itemEntry=$id LIMIT 1")
    [ -n "$it" ] || it=$(M $C -e "CREATE TEMPORARY TABLE i SELECT * FROM item_instance WHERE owner_guid=$g LIMIT 1; SET @n=(SELECT MAX(guid)+1 FROM item_instance); UPDATE i SET guid=@n, count=1; INSERT INTO item_instance SELECT * FROM i; SELECT @n")
    sql+="DELETE FROM character_inventory WHERE item=$it; INSERT INTO character_inventory (guid, bag, slot, item) VALUES ($g, 0, $slot, $it);"
    sql+="UPDATE item_instance SET itemEntry=${s#*:}, randomPropertyId=0 WHERE guid=$it;"; done
  if [ $i -gt 0 ]; then sql+="INSERT IGNORE INTO character_spell (guid, spell, active, disabled) VALUES $(for s in $ALL; do printf '(%s,%s,1,0),' $g $s; done | sed 's/,$//');"; fi
  M $C -e "$sql"
  M $A -e "DELETE FROM account WHERE id=$a; DELETE FROM account_access WHERE AccountID=$a; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE username='CLAUDEOPS'; UPDATE a SET id=$a, username='MENAGERIE$((a - 990100))', email='', reg_mail='', online=0, session_key_auth=UNHEX('$k'); INSERT INTO account SELECT * FROM a; INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) VALUES ($a, 3, -1, 'test')"
  cases+=("MENAGERIE$((a - 990100)):$k:$g:$name:${PLACES[$i]}"); done
# all they can have learned, for the two with every pet
two="$(M $C -e "SELECT guid FROM characters WHERE name IN ('Alistair','Morwyn')" | paste -sd' ')"
python3 - "$T/data/dbc" $two > /tmp/menagerie-pets.$$ <<'P'
import struct,sys
def rows(n,k):
    b=open(f'{sys.argv[1]}/{n}.dbc','rb').read(); c,f,r,s=struct.unpack_from('<4I',b,4); return (struct.unpack_from(f'<{k}i',b,20+i*r) for i in range(c))
spells={r[2] for r in rows('SkillLineAbility',3) if r[1]==778}; pets=sorted({r[110+e] for r in rows('Spell',234) if r[0] in spells for e in range(3) if r[71+e]==28})
print('DELETE FROM pet_garden_pet WHERE guid IN (%s); INSERT INTO pet_garden_pet (guid,pet,run,swim,fly,power,stamina,races,wins,wish,race_rank,battle_rank) VALUES %s;' % (','.join(sys.argv[2:]), ','.join(f'({g},{p},100,100,100,100,100,0,0,0,0,0)' for g in sys.argv[2:] for p in pets)))
P
M $C < /tmp/menagerie-pets.$$; rm /tmp/menagerie-pets.$$
grep -q '^Centurion.KingsMenagerie.Account' $T/etc/worldserver.conf || echo 'Centurion.KingsMenagerie.Account = 990100' >> $T/etc/worldserver.conf
if [ "${WHAT:-}" = milestones ]; then her=${cases[0]#*:}; her=${her#*:}; her=${her%%:*}
  M $C -e "UPDATE characters SET map=0, position_x=-13221, position_y=224, position_z=33.3 WHERE name IN ('King','Alistair'); DELETE FROM pet_garden_farm WHERE guid=$her; DELETE FROM pet_garden_game WHERE guid=$her;
    UPDATE pet_garden_pet SET stage=0, race_rank=0, battle_rank=0 WHERE guid=$her; REPLACE INTO pet_garden (guid,fruit0,fruit1,fruit2,fruit3,fruit4,picked0,picked1,picked2,picked3,picked4,prize_day,ornaments) VALUES ($her,0,0,0,0,0,0,0,0,0,0,0,0);
    DELETE i FROM character_inventory i JOIN item_instance t ON t.guid=i.item WHERE t.owner_guid=$her AND t.itemEntry BETWEEN 305920 AND 305927; DELETE FROM item_instance WHERE owner_guid=$her AND itemEntry BETWEEN 305920 AND 305927; DELETE FROM kings_menagerie WHERE guid=$her" || [ $? = 1 ]; fi
cd $T/bin; rm -f $T/logs/*; setsid nohup nice -n 5 $T/bin/worldserver -c $T/etc/worldserver.conf < /dev/null > $T/logs/boot.out 2>&1 &
trap 'pkill -TERM -f "^$T/bin/worldserver" || true' EXIT; sleep 3
for i in $(seq 150); do ss -ltn | grep -q ":$PORT " && { echo "up after $((i + 3)) s"; break; }; running || { echo "the realm did not start"; tail -5 $T/logs/boot.out; exit 1; }; sleep 1; done
grep -hE '(spell|Spell|item|Item|set).*\b(9472[0-6]|30592[0-7]|1080)\b' $T/logs/DBErrors.log | head -5 || true
REALM=$(awk -F= '/^RealmID/{gsub(/[ \r]/,"",$2);print $2}' $T/etc/worldserver.conf); r=0; export REALM
if [ "${WHAT:-}" = milestones ]; then timeout 300 python3 "$H/milestones.py" $PORT $C "${cases[0]%:*:*}" "${cases[1]%:*:*}" | grep -v BSTA: || r=1
else for o in ${ONLY:-hers perfect two}; do ONLY=$o timeout 240 python3 "$H/fight.py" $PORT $SECS "${cases[@]}" || r=1; sleep 2; done; fi
sleep 4; running && echo 'the realm is still up' || { echo 'THE REALM IS GONE'; r=1; }; exit $r
