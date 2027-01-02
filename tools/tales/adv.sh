#!/bin/bash
# adv.sh <build> <label> <command ...>: waits for the one test-realm slot, starts this realm with that build, waits for its bots,
# runs the command (in this folder), and always stops the realm again. Output: run_<label>.txt
set -u
cd "$HOME/wow/tools/adventures"; B=$1 L=$2; shift 2
until K=$(ls "$HOME/wow/tools/tanaris-setup/build/kept" | grep "^${B:0:10}" | grep -v "\." | head -1); [ -n "$K" ]; do sleep 3; done
T=$HOME/wow/servers/tc-talestest_adv
exec > "run_$L.txt" 2>&1
trap './testrealm.sh stop; echo FINISHED' EXIT
trap 'exit 1' TERM INT
cp "$HOME/wow/tools/tanaris-setup/build/kept/$K" "$T/bin/worldserver.new" && mv -f "$T/bin/worldserver.new" "$T/bin/worldserver"
# Nobody wears or keeps what the last session handed out.
echo "DELETE m FROM mail_items m JOIN item_instance i ON i.guid=m.item_guid WHERE i.itemEntry IN (43483,24535,26602,25798,25801,29455,18438,33799,24566,38693,13472,38738,35485,21759,33162,32191,3896,21036);
DELETE c FROM character_inventory c JOIN item_instance i ON i.guid=c.item WHERE i.itemEntry IN (43483,24535,26602,25798,25801,29455,18438,33799,24566,38693,13472,38738,35485,21759,33162,32191,3896,21036);
DELETE FROM item_instance WHERE itemEntry IN (43483,24535,26602,25798,25801,29455,18438,33799,24566,38693,13472,38738,35485,21759,33162,32191,3896,21036);" | ./testrealm.sh sql characters
./testrealm.sh start 5400 || exit 1
for i in $(seq 1 60); do n=$(echo "SELECT COUNT(*) n FROM characters WHERE online=1" | ./testrealm.sh sql characters | tail -1); [ "$n" -ge 130 ] && break; sleep 3; done
echo "$n bots"; grep -aE "Tales: .*adventures" "$T/logs/Server.log" | tail -1
eval "$*"
