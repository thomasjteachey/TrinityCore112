#!/bin/bash
# On the game box: fight.sh <slug> <world port> [seconds]    fight.py on the private realm tc-eternitytest_<slug>, which has to be stopped; it is
# started and stopped here. ONLY=hers,two    plays those alone: a realm gathers everybody at one spot, where one's enemies come for the others. King is the copy of the character the set was made for, with the pets she has; the two others get every companion there is.
set -euo pipefail
N=$1 PORT=$2 SECS=${3:-80}; T=$HOME/wow/servers/tc-eternitytest_$N; H=$(cd "$(dirname "$0")" && pwd); M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }
C=eternitytest_${N}_characters A=eternitytest_${N}_auth; running() { pgrep -f "^$T/bin/worldserver" > /dev/null; }; ! running || { echo "$T is running"; exit 1; }
NAMES=(King Alistair Morwyn); PIECES=(8 8 2); PLACES=('1,16226,16257,13.3' '0,-13225,222,33.3' '1,1600,-4400,10.5')
SETSLOTS='0:305920 2:305921 4:305922 8:305923 9:305924 5:305925 6:305926 7:305927'
ALL=$(python3 -c "
import struct,sys
b=open(sys.argv[1],'rb').read(); n,f,r,s=struct.unpack_from('<4I',b,4); rows=(struct.unpack_from('<3i',b,20+i*r) for i in range(n))
print(' '.join(sorted({str(row[2]) for row in rows if row[1]==778})))" "$T/data/dbc/SkillLineAbility.dbc")
cases=()
for i in 0 1 2; do name=${NAMES[$i]}; g=$(M $C -e "SELECT guid FROM characters WHERE name='$name'"); a=99010$i; k=$(head -c 40 /dev/urandom | xxd -p -c 80); IFS=, read -r map x y z <<< "${PLACES[$i]}"
  sql="UPDATE characters SET account=$a, map=$map, position_x=$x, position_y=$y, position_z=$z, instance_id=0, online=0, health=3000, at_login=0 WHERE guid=$g; DELETE FROM character_aura WHERE guid=$g;"; n=0
  for s in $SETSLOTS; do [ $n -lt ${PIECES[$i]} ] || break; n=$((n+1)); slot=${s%:*}; it=$(M $C -e "SELECT item FROM character_inventory WHERE guid=$g AND bag=0 AND slot=$slot"); [ -n "$it" ] || { echo "$name wears nothing in slot $slot"; exit 1; }
    sql+="UPDATE item_instance SET itemEntry=${s#*:}, randomPropertyId=0 WHERE guid=$it;"; done
  if [ $i -gt 0 ]; then sql+="INSERT IGNORE INTO character_spell (guid, spell, active, disabled) VALUES $(for s in $ALL; do printf '(%s,%s,1,0),' $g $s; done | sed 's/,$//');"; fi
  M $C -e "$sql"
  M $A -e "DELETE FROM account WHERE id=$a; DELETE FROM account_access WHERE AccountID=$a; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE username='CLAUDEOPS'; UPDATE a SET id=$a, username='MENAGERIE$i', email='', reg_mail='', online=0, session_key_auth=UNHEX('$k'); INSERT INTO account SELECT * FROM a; INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) VALUES ($a, 3, -1, 'test')"
  cases+=("MENAGERIE$i:$k:$g:$name:${PLACES[$i]}"); done
# all they can have learned, for the two with every pet
W=eternitytest_${N}_world; two="$(M $C -e "SELECT guid FROM characters WHERE name IN ('Alistair','Morwyn')" | paste -sd' ')"
python3 - "$T/data/dbc" $two > /tmp/menagerie-pets.$$ <<'P'
import struct,sys
def rows(n,k):
    b=open(f'{sys.argv[1]}/{n}.dbc','rb').read(); c,f,r,s=struct.unpack_from('<4I',b,4); return (struct.unpack_from(f'<{k}i',b,20+i*r) for i in range(c))
spells={r[2] for r in rows('SkillLineAbility',3) if r[1]==778}; pets=sorted({r[110+e] for r in rows('Spell',234) if r[0] in spells for e in range(3) if r[71+e]==28})
print('DELETE FROM pet_garden_pet WHERE guid IN (%s); INSERT INTO pet_garden_pet (guid,pet,run,swim,fly,power,stamina,races,wins,wish,race_rank,battle_rank) VALUES %s;' % (','.join(sys.argv[2:]), ','.join(f'({g},{p},100,100,100,100,100,0,0,0,0,0)' for g in sys.argv[2:] for p in pets)))
P
M $C < /tmp/menagerie-pets.$$; rm /tmp/menagerie-pets.$$
cd $T/bin; rm -f $T/logs/*; setsid nohup nice -n 5 $T/bin/worldserver -c $T/etc/worldserver.conf < /dev/null > $T/logs/boot.out 2>&1 &
trap 'pkill -TERM -f "^$T/bin/worldserver" || true' EXIT; sleep 3
for i in $(seq 150); do ss -ltn | grep -q ":$PORT " && { echo "up after $((i + 3)) s"; break; }; running || { echo "the realm did not start"; tail -5 $T/logs/boot.out; exit 1; }; sleep 1; done
grep -hE '(spell|Spell|item|Item|set).*\b(9472[0-6]|30592[0-7]|1080)\b' $T/logs/DBErrors.log | head -5 || true
REALM=$(awk -F= '/^RealmID/{gsub(/[ \r]/,"",$2);print $2}' $T/etc/worldserver.conf); r=0; REALM=$REALM timeout 240 python3 "$H/fight.py" $PORT $SECS "${cases[@]}" || r=1
sleep 4; running && echo 'the realm is still up' || { echo 'THE REALM IS GONE'; r=1; }; exit $r
