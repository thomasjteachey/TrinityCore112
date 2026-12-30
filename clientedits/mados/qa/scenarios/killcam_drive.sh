#!/bin/bash
# killcam_drive.sh <client profile>: the realm's part of killcam.lua, run beside the client by run_batch.ps1.
# The client asks for the next case with a .tga screenshot (its others are .jpg). Each time CenturionDev's console raises
# Madosprobe, and moves it where the case needs it: seven deaths in one login instead of seven logins.
SHOTS="$(cygpath -u "$1")/Screenshots"; WHO=Madosprobe; HOST=brokilodeluxe@192.168.1.226; PLINK="/c/Program Files/PuTTY/plink.exe"
gm() { "$PLINK" -agent -batch $HOST "~/wow/bin/soapcmd.sh centuriondev '$1'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d' | tr '\n' ' ' | cut -c1-160; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1")"; }
sql() { "$PLINK" -agent -batch $HOST '~/wq.sh world'; }
clean() { echo "DELETE FROM centuriondevworld.game_tele WHERE id IN (299760, 299761);" | sql; say "reload game_tele"; }
trap 'clean; exit' TERM INT
echo "REPLACE INTO centuriondevworld.game_tele (id, position_x, position_y, position_z, orientation, map, name) VALUES
(299760, 2224.3, -1783.7, 68, 2.618, 0, 'KcMages'), (299761, -13207, 275, 160, 0, 0, 'KcSky');" | sql
say "reload game_tele"
# after case:  1 off  2 watch  3 move  4 escape  5 release  6 hold (mages)
for next in "" "" "" "" KcMages KcSky; do
    n=$((n + 1)); until=$((SECONDS + 240))
    until [ "$(ls "$SHOTS"/*.tga 2>/dev/null | wc -l)" -ge $n ]; do [ $SECONDS -gt $until ] && { echo "no call $n from the client"; break 2; }; sleep 0.5; done
    say "revive $WHO"
    [ -n "$next" ] && say "tele name $WHO $next"
done
clean
