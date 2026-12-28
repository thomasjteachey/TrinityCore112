#!/bin/bash
# match.sh <commit> <seconds> <match>...   on the server, called by match.ps1: tech-tree matches between two computers, side by side.
#   a match: the two openings (0 rush, 1 timing attack, 2 turtle), Alliance first, and gold for both at the start, e.g. 02 or 11+1500
# `rts state` every five seconds goes to ~/rts-check/match-1.log and on.
S=~/wow/tools/tanaris-setup; T=$S/testrealm.sh; C=$1 FOR=$2; shift 2; cd ~/rts-check || exit 1
$T stop > /dev/null; : > ~/wow/servers/tc-rtstest/logs/Crash.log; $S/build.sh install "$C" || exit 1; $T start | tail -1
for i in $(seq 1 40); do BOTS=$($T cmd "account onlinelist" | grep -a RTSBOT | sed -E "s/^-\[ *[A-Z0-9]+\]\[ *([A-Za-z]+)\].*/\1/"); [ "$(echo "$BOTS" | grep -c .)" -ge $# ] && break; sleep 3; done
k=0; for b in $BOTS; do
    k=$((k+1)); [ $# = 0 ] && break; m=$1; shift
    $T cmd "rts start $b tree" | head -1; sleep 1; $T cmd "rts plan $b 0 ${m:0:1}" | head -1; $T cmd "rts plan $b 1 ${m:1:1}" | head -1
    [ "$m" = "${m#*+}" ] || $T cmd "rts supplies $b ${m#*+}" | head -1
    ./sample.sh "$b" 5 "$FOR" match-$k.log &
done; wait
$T stop | tail -1; cat ~/wow/servers/tc-rtstest/logs/Crash.log
