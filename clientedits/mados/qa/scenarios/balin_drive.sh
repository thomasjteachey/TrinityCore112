#!/bin/bash
# Plays Balin's Tomb for remote.lua over CenturionDev's console (.balin, .send message). Logs to $1.
#   run_qa.ps1 -Scenario scenarios/remote.lua -TimeoutSeconds 1500
WHO=${WHO:-Madosprobe}; LOG=${1:-balin_drive.log}; : > "$LOG"
gm() { "/c/Program Files/PuTTY/plink.exe" -agent -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe /home/brokilodeluxe/wow/bin/soapcmd.sh centuriondev '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" >> "$LOG"; }
b() { say "balin $1 $WHO $2"; }
qa() { gm "send message $WHO QA $1" > /dev/null; }
shot() { sleep "${2:-3}"; qa "shot $1"; echo "[$(date +%T)] shot $1" >> "$LOG"; sleep 3; }
go() { b go "$1"; sleep "${2:-4}"; }

for i in $(seq 1 ${WAIT:-900}); do
    out=$(gm "balin start $WHO"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out
    case "$out" in *"started for"*) break;; esac; sleep 2
done
for i in $(seq 1 60); do gm "balin state $WHO" | grep -q "^status" && break; sleep 2; done
sleep 6
qa "run RemoteLog(\"fog \" .. tostring(CenturionWarFog and strjoin(\" \", tostringall(CenturionWarFog()))))"
qa "zoom 30"; shot "selection room" 3; b state
b ask PICK:HC00; shot "picked"; b hurry 60; sleep 6
b state; shot "tomb" 2; qa "yaw 90"; shot "tomb right"; qa "yaw 90"; shot "tomb behind"
qa "run RemoteLog(\"fog \" .. strjoin(\" \", tostringall(CenturionWarFog())))"
for i in 1 2 3 4; do b hurry 20; sleep 4; done; b state; shot "siege"
sleep 12; b state; shot "siege on"; qa tally
b level 12; b safe
for i in 1 2 3 4 5 6 7 8 9; do b hurry 60; sleep 2; done; b state; shot "troll"
b kill 400; sleep 4; b state; b kill 400; sleep 3; b state
go "-14.8 118.8 0"; b state; shot "checkpoint 2"; qa "yaw 180"; shot "checkpoint 2 behind"; qa tally
go "-91.2 59.2 0"; b state; shot "checkpoint 3"
go "32 73.2 0"; b state; shot "checkpoint 4"
b safe; sleep 15; b state; shot "fight"; qa tally; b safe
go "115.2 -36.8 4.7" 8; b state; shot "balrog"; b safe; sleep 12; b state; shot "balrog fight"; b safe; qa tally
b kill 60; sleep 6; b state; b kill 60; sleep 5; b state; shot "balrog dead"
go "109.6 -170 4.7" 6; b state; shot "outside"
go "109.6 -200 3.1" 6; b state; shot "checkpoint 5"
go "-140 -172 3.1" 8; b state; shot "ambush"; b hurry 60; sleep 5; b state; shot "raid"
qa "run RemoteLog(\"fog \" .. strjoin(\" \", tostringall(CenturionWarFog())))"
for i in $(seq 1 ${RAIDS:-14}); do b hurry 120; sleep 2; done; b state; shot "ugluk"; qa tally
b kill 400; sleep 8; b state; shot "over" 5
qa quit
