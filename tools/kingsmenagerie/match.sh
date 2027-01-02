#!/bin/bash
# On the game box: match.sh <world port> [bg|arena]...    match.py on a private copy of Centurion (kingrealm.sh new: tree tc-kingtest, databases rtstest_king_*),
# which has to be stopped; it is started and stopped here. King in the set with every pet fully trained, and a warrior of the Alliance.
set -euo pipefail
PORT=$1; shift; T=$HOME/wow/servers/tc-kingtest; H=$(cd "$(dirname "$0")" && pwd); C=rtstest_king_characters A=rtstest_king_auth
M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }; running() { pgrep -f "^$T/bin/worldserver" > /dev/null; }; ! running || { echo "$T is running"; exit 1; }
KING=$(M $C -e "SELECT guid FROM characters WHERE name='King'"); FOE=${FOE:-200037}; K=$(head -c 40 /dev/urandom | xxd -p -c 80); cases=()
for who in "$KING:990100" "$FOE:990101"; do g=${who%:*} a=${who#*:}
  M $C -e "UPDATE characters SET account=$a, map=0, position_x=-13225, position_y=222, position_z=33.3, instance_id=0, online=0, health=3000, at_login=0 WHERE guid=$g; DELETE FROM character_aura WHERE guid=$g; DELETE FROM character_battleground_data WHERE guid=$g"
  M $A -e "DELETE FROM account WHERE id=$a; DELETE FROM account_access WHERE AccountID=$a; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE username='CLAUDEOPS'; UPDATE a SET id=$a, username='MENAGERIE$((a - 990100))', email='', reg_mail='', online=0, session_key_auth=UNHEX('$K'); INSERT INTO account SELECT * FROM a; INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) VALUES ($a, 3, -1, 'test')"
  cases+=("MENAGERIE$((a - 990100)):$K:$g"); done
for s in 0:305920 2:305921 4:305922 8:305923 9:305924 5:305925 6:305926 7:305927; do it=$(M $C -e "SELECT item FROM character_inventory WHERE guid=$KING AND bag=0 AND slot=${s%:*}")
  M $C -e "UPDATE item_instance SET itemEntry=${s#*:}, randomPropertyId=0 WHERE guid=$it"; done
python3 - "$T/data/dbc" $KING "${TRAINED:-100}" > /tmp/king-pets.$$ <<'P'
import struct,sys
def rows(n,k):
    b=open(f'{sys.argv[1]}/{n}.dbc','rb').read(); c,f,r,s=struct.unpack_from('<4I',b,4); return (struct.unpack_from(f'<{k}i',b,20+i*r) for i in range(c))
g,t=sys.argv[2:]; spells={r[2] for r in rows('SkillLineAbility',3) if r[1]==778}; pets=sorted({r[110+e] for r in rows('Spell',234) if r[0] in spells for e in range(3) if r[71+e]==28})
print('DELETE FROM pet_garden_pet WHERE guid=%s; INSERT INTO pet_garden_pet (guid,pet,run,swim,fly,power,stamina,races,wins,wish,race_rank,battle_rank) VALUES %s;' % (g, ','.join(f'({g},{p},{t},{t},{t},{t},{t},0,0,0,0,0)' for p in pets)))
print('INSERT IGNORE INTO character_spell (guid,spell,active,disabled) VALUES %s;' % ','.join(f'({g},{s},1,0)' for s in sorted(spells)))
P
M $C < /tmp/king-pets.$$; rm /tmp/king-pets.$$
set_() { sed -i "/^$1 *=/d" $T/etc/worldserver.conf; echo "$1 = $2" >> $T/etc/worldserver.conf; }
set_ Centurion.KingsMenagerie.Account 990100; set_ PlayerSave.Stats.MinLevel 1; set_ PlayerSave.Stats.SaveOnlyOnLogout 0
cd $T/bin; rm -f $T/logs/*; setsid nohup nice -n 5 $T/bin/worldserver -c $T/etc/worldserver.conf < /dev/null > $T/logs/boot.out 2>&1 &
trap 'pkill -TERM -f "^$T/bin/worldserver" || true' EXIT; sleep 3
for i in $(seq 150); do ss -ltn | grep -q ":$PORT " && { echo "up after $((i + 3)) s"; break; }; running || { echo "the realm did not start"; tail -5 $T/logs/boot.out; exit 1; }; sleep 1; done
export REALM; REALM=$(awk -F= '/^RealmID/{gsub(/[ \r]/,"",$2);print $2}' $T/etc/worldserver.conf); r=0
for what in "${@:-bg arena}"; do timeout 400 python3 "$H/match.py" $PORT $C $what "${cases[@]}" || r=1; sleep 2; done
running && echo 'the realm is still up' || { echo 'THE REALM IS GONE'; r=1; }; exit $r
