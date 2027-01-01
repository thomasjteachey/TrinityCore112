#!/bin/bash
# wildforge_ember_run.sh <WowClient64.exe> <server commit, a finished rts.sh build> <pack.MPQ>
# The ember and orb tests on the private test realm. Run it inside the client queue, which keeps everybody else off the realm:
#   pwsh -NoProfile -File D:\mados-forever\mf-lock.ps1 -Locks Queue -Command "& 'C:\Program Files\Git\bin\bash.exe' <this> ..."
# The realm gets the ember's rows in its Item.dbc, Spell.dbc and world database and keeps them: nothing else is changed by them. Its data
# files can be hard links to those of other realms, so they are replaced, never written into.
set -eo pipefail; export LC_ALL=C.UTF-8
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../../../.." && pwd); RTS="$ROOT/tools/tanaris/realm/rts.sh"
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
EXE=$1; SERVER=$2; PACK=$3; WORK=$(mktemp -d)
bash "$RTS" stop || true
# Only the last six builds are kept, and the queue can be longer than that: a copy put aside in ~/rts-check/ember goes back
"$P" -agent -batch $H "cd ~/wow/tools/tanaris-setup/build/kept; f=\$(ls ~/rts-check/ember/${SERVER:0:10} 2>/dev/null) && { ln -f \$f . 2>/dev/null; cp \$f.commit .; touch ${SERVER:0:10}; } || true"
# The bot of the second test has to come along; put back at the end
CONF='~/wow/servers/tc-rtstest/etc/playerbots.conf'
trap '"$P" -agent -batch $H "[ ! -f $CONF.before-ember ] || mv -f $CONF.before-ember $CONF"' EXIT
"$P" -agent -batch $H "[ -f $CONF.before-ember ] || cp -p $CONF $CONF.before-ember; sed 's/^\(Playerbot.Pve.DeclineGroupInvites\).*/\1 = 0/' $CONF.before-ember > $CONF; grep -n '^Playerbot.Pve.DeclineGroupInvites' $CONF"
tar czf - -C "$ROOT/tools/rolledgear" make_ember.py | "$P" -agent -batch $H 'set -e; T=$HOME/wow/servers/tc-rtstest; W=$(mktemp -d); cd $W; tar xzf -
  python3 make_ember.py out $T/data/dbc/Item.dbc $T/data/dbc/Spell.dbc >&2; for f in Item Spell; do cp out/$f.dbc $T/data/dbc/$f.dbc.new; mv -f $T/data/dbc/$f.dbc.new $T/data/dbc/$f.dbc; done
  sed -i "/^Centurion.RolledGear.\(Ember\|Orb\)/d" $T/etc/worldserver.conf
  printf "%s\n" "Centurion.RolledGear.Ember = 100" "Centurion.RolledGear.Orb.Drop = 100" "Centurion.RolledGear.Orb.Quest = 100" "Centurion.RolledGear.Orb.Ascension = 0" "Centurion.RolledGear.Orb.Ascension.Hard = 100" >> $T/etc/worldserver.conf; cat out/ember.sql; rm -r $W' > "$WORK/ember.sql"
bash "$RTS" sql world < "$WORK/ember.sql"
# .npc add writes its creatures to the database: those a broken run left behind stand there as a pack and kill the character
echo "DELETE FROM creature WHERE id = 7432 AND guid > 923000 AND map = 1 AND position_x BETWEEN 7650 AND 7880 AND position_y BETWEEN -4220 AND -3980;" | bash "$RTS" sql world
for n in ${TESTS:-wildforge_ember wildforge_colors wildforge_tags wildforge_orbs wildforge_drops wildforge_bench wildforge_ember_after}; do      # the last goes on with what the one before it left
  echo "===== $n"
  MF_HELD=Queue pwsh -NoProfile -File "$(cygpath -w "$ROOT/tools/tanaris/realm/rts-qa.ps1")" -Exe "$EXE" -Server "$SERVER" -Pack "$PACK" -Map 1 -Place '7766.5,-4100.8,697.6,2.66' \
    -TimeoutSeconds 520 -Scenario "$(cygpath -w "$HERE/$n.lua")" > "$WORK/$n.txt" 2>&1 || true
  run=$(grep -oP '^run: \K.*(?= \(\d+ s)' "$WORK/$n.txt" | tail -1 | tr -d '\r' || true); [ -n "$run" ] || { echo "NO RUN"; tail -12 "$WORK/$n.txt"; exit 1; }
  echo "$run"; grep '^TIMEOUT' "$WORK/$n.txt" || true
  L=$(cygpath -u "$run")/MadosSelfTestLog.lua; from=$(grep -n 'in world' "$L" | tail -1 | cut -d: -f1)
  tail -n +"${from:-1}" "$L" | grep "EMBER\|ORBS\|COLORS\|BENCH\|TAGS\|ROLLED" > "$WORK/$n.log"; cp "$WORK/$n.log" "$(cygpath -u "$run")/ember.log"
  echo "$(grep -c 'CHECK ok' "$WORK/$n.log") ok, $(grep -c 'CHECK FAIL' "$WORK/$n.log") failed, finished: $(grep -c 'EMBER done\|ORBS done\|COLORS done\|BENCH done\|TAGS done\|ROLLED done' "$WORK/$n.log")"; grep 'CHECK FAIL' "$WORK/$n.log" || true
done
"$P" -agent -batch $H 'grep -a "Wildforge Ember" ~/wow/servers/tc-rtstest/logs/Playerbot.log | tail -5; grep -a "RolledGear\|ember\|94700" ~/wow/servers/tc-rtstest/logs/DBErrors.log ~/wow/servers/tc-rtstest/logs/Server.log | tail -5'
echo "SELECT itemEntry, randomPropertyId FROM item_instance WHERE itemEntry BETWEEN 300000 AND 305199 AND (randomPropertyId < 0 OR randomPropertyId > 65535) LIMIT 8; SHOW COLUMNS FROM item_instance LIKE 'randomPropertyId'; SELECT i.itemEntry, i.count, m.subject, m.body FROM mail_items x JOIN item_instance i ON i.guid = x.item_guid JOIN mail m ON m.id = x.mail_id WHERE i.itemEntry BETWEEN 305900 AND 305918; SELECT itemEntry, randomPropertyId, HEX(flags) FROM item_instance WHERE flags & 0x00C00000;" | bash "$RTS" sql characters
rm -r "$WORK"
