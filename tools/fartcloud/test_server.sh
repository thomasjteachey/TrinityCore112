#!/bin/bash
# test_server.sh    on the game box: test.py on the private test realm (tc-rtstest), which has to be stopped and to have a worldserver
# with custom_fart_cloud.cpp installed. Lends it a Spell.dbc with Crop Dusted and two scripted accounts, and takes everything back.
set -eu
T=$HOME/wow/servers/tc-rtstest; R=$HOME/wow/tools/tanaris-setup/testrealm.sh; HERE=$(cd "$(dirname "$0")" && pwd); cd "$HERE/../.."
M() { mysql --defaults-file="$HOME/itemforge/my.cnf" --default-character-set=utf8mb4 -N -B "$@"; }
for p in $(pgrep -x worldserver); do [ "$(readlink /proc/$p/cwd)" != "$T/bin" ] || { echo "the test realm is running: somebody else's"; exit 3; }; done
[ ! -e "$T/before-fart" ] || { echo "an earlier loan was never given back: $T/before-fart"; exit 1; }
one=$(M rtstest_characters -e "SELECT guid FROM characters WHERE name='Madoshunt'"); two=$(M rtstest_characters -e "SELECT guid FROM characters WHERE name='Madosshape'"); [ -n "$one" ] && [ -n "$two" ]
mkdir "$T/before-fart"
M rtstest_characters -e "SELECT CONCAT('UPDATE characters SET account=', account, ', map=', map, ', position_x=', position_x, ', position_y=', position_y, ', position_z=', position_z, ', health=', health, ' WHERE guid=', guid, ';') FROM characters WHERE guid IN ($one,$two)" > "$T/before-fart/characters.sql"
back() { "$R" stop || true; M rtstest_characters < "$T/before-fart/characters.sql"; M rtstest_characters -e "DELETE FROM character_aura WHERE guid IN ($one,$two) AND spell IN (94480, 642)"; M rtstest_auth -e "DELETE FROM account WHERE id IN (990001,990002); DELETE FROM account_access WHERE AccountID IN (990001,990002)"
  [ ! -e "$T/before-fart/Spell.dbc" ] || mv -f "$T/before-fart/Spell.dbc" "$T/data/dbc/Spell.dbc"; rm -r "$T/before-fart"; echo "given back"; }
trap back EXIT
python3 tools/fartcloud/crop_dusted.py "$T/data/dbc/Spell.dbc" "$T/before-fart/new.dbc"      # the realm's files are hard links: moved, never written into
mv "$T/data/dbc/Spell.dbc" "$T/before-fart/Spell.dbc"; mv "$T/before-fart/new.dbc" "$T/data/dbc/Spell.dbc"
k1=$(head -c 40 /dev/urandom | xxd -p -c 80); k2=$(head -c 40 /dev/urandom | xxd -p -c 80)
for n in 1 2; do k=k$n
  M rtstest_auth -e "DELETE FROM account WHERE id=99000$n; CREATE TEMPORARY TABLE a SELECT * FROM account WHERE id=440; UPDATE a SET id=99000$n, username='FARTQA$n', email='', reg_mail='', online=0, session_key_auth=UNHEX('${!k}'); INSERT INTO account SELECT * FROM a;
    DELETE FROM account_access WHERE AccountID=99000$n; INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) VALUES (99000$n, 3, -1, 'test')"; done
M rtstest_characters -e "UPDATE characters SET account=IF(guid=$one,990001,990002), map=0, position_x=-13221, position_y=224, position_z=33.3, instance_id=0, online=0, health=5000, playerFlags=playerFlags & ~16 WHERE guid IN ($one,$two);
  DELETE FROM character_aura WHERE guid IN ($one,$two) AND spell IN (8326, 20584, 94480); DELETE FROM corpse WHERE guid IN ($one,$two)"
"$R" start; export REALM=$(awk -F= '/^RealmID/{gsub(/ /,"",$2);print $2}' "$T/etc/worldserver.conf" | tr -d '\r')
printf 'FARTQA1 %s\nFARTQA2 %s\n' "$k1" "$k2" | timeout 120 python3 "$HERE/test.py" 8103 "$one" "$two" tools/petgarden/visit.py
