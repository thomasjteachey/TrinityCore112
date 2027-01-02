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
./testrealm.sh start 5400 || exit 1
for i in $(seq 1 60); do n=$(echo "SELECT COUNT(*) n FROM characters WHERE online=1" | ./testrealm.sh sql characters | tail -1); [ "$n" -ge 130 ] && break; sleep 3; done
echo "$n bots"; grep -aE "Tales: .*adventures" "$T/logs/Server.log" | tail -1
eval "$*"
