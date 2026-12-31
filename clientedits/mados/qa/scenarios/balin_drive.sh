#!/bin/bash
# Plays Balin's Tomb for remote.lua over CenturionDev's console (.balin, .send message). Logs to $1.
#   run_qa.ps1 -Scenario scenarios/remote.lua -TimeoutSeconds 1500
WHO=${WHO:-Madosprobe}; LOG=${1:-balin_drive.log}; : > "$LOG"
# GM_CMD: a program that runs one console command on the realm the client is on. Never point this at a realm other sessions test on:
# it takes whichever Madosprobe logs in.
gm() { "${GM_CMD:?a program that runs a console command on your own test realm}" "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
b() { say "balin $1 $WHO $2"; }
qa() { gm "send message $WHO QA $1" > /dev/null; }
shot() { sleep "${2:-3}"; qa "shot $1"; echo "[$(date +%T)] shot $1" >> "$LOG"; sleep 2; [ -n "$3" ] && b fog; sleep 1; }
go() { b go "$1"; sleep "${2:-4}"; }
# the same view with the fog and without it
ab() { shot "$1" "$2" fog; qa 'run CenturionWarFog("X")'; shot "$1, no fog" 1; qa 'run SendAddonMessage("CCGAMEREQ", "BLT:FOG", "WHISPER", UnitName("player"))'; sleep 1; }

for i in $(seq 1 ${WAIT:-900}); do
    out=$(gm "balin start $WHO"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out
    case "$out" in *"started for"*) break;; esac; sleep 2
done
for i in $(seq 1 60); do gm "balin state $WHO" | grep -q "^status" && break; sleep 2; done
# The opening plays as the player arrives: drums, "ORCS!", "Shut the gate!", with yells and bubbles.
shot "opening 1" 0; shot "opening 2" 0; shot "opening 3" 0; shot "opening 4" 0
qa "run RemoteLog(\"fog \" .. tostring(CenturionWarFog and strjoin(\" \", tostringall(CenturionWarFog()))))"
qa "zoom 30"; shot "selection room" 3; b state
b ask PICK:HC00; shot "picked"
for i in $(seq 1 40); do gm "balin state $WHO" | grep -q "^status 3" && break; sleep 0.5; done; shot "the gate breaks" 0
sleep 3
b state; ab "tomb" 2; qa "yaw 90"; shot "tomb right"; qa "yaw 90"; shot "tomb behind"
qa "run RemoteLog(\"fog \" .. strjoin(\" \", tostringall(CenturionWarFog())))"
for i in 1 2 3 4; do b hurry 20; sleep 4; done; b state; shot "siege"
sleep 12; b state; shot "siege on"; qa tally
b level 30; for i in 4 4 4 4 4 4 4 4 4 0 1 2 3; do b ask LEARN:$i > /dev/null; done   # the health is in the attribute points
b deathless; b kill 60
for i in 1 2 3 4 5 6 7 8 9; do b hurry 60; sleep 1; done
go "45 126 3.1" 6; b state; shot "troll" 1; b kill 45; sleep 5; b state
go "-14.8 118.8 0"; ab "checkpoint 2" 3; qa "yaw 180"; shot "checkpoint 2 behind" 1
for g in 3 4 5 6 7 8 9 10 11 12 16 17 18; do b open $g > /dev/null; done
# x, y, facing, yards the kill afterwards reaches, name: ten seconds of each boss fight
while read -r x y o k name; do
    go "$x $y $o" 10; b state; shot "$name" 0; qa tally; b kill "$k"; sleep 2
done <<'BOSSES'
-31 80 1.5 45 Ukharros
-102.5 100 4.7 45 Angmar
-57.6 116 1.5 45 Malice
-119.7 132 1.5 45 Shuluk
-170 95 3.1 45 Glarug and Ghol
124 212 0.7 45 Watcher
115 20 4.7 45 Arashgul
BOSSES
sleep 12; b state; shot "Arashgul risen" 0; b kill 45
go "115.2 -36.8 4.7" 6; go "160 78 0.0" 12; b state; shot "Balrog" 0; sleep 10; shot "Balrog fight" 0; qa tally; b kill 60; sleep 5; b state
go "109.6 -170 4.7" 6; b state; ab "outside" 3
go "109.6 -200 3.1" 6; b state; shot "checkpoint 5"
go "-140 -172 3.1" 8; b state; shot "ambush"; b hurry 60; sleep 5; b state; shot "raid"; qa tally
qa "run RemoteLog(\"fog \" .. strjoin(\" \", tostringall(CenturionWarFog())))"
for i in $(seq 1 6); do b hurry 120; sleep 2; done
go "160 -176 0" 10; b state; shot "Ugluk" 0; sleep 10; b state; shot "Ugluk fight" 0; qa tally
for i in 1 2 3 4; do b kill 60; sleep 11; done; b state; shot "over" 3
qa quit
