#!/bin/bash
# battle_wear_match_run.sh <WowClient64.exe> <profile folder> [parts: "stealth valley"] [Madoshunt|Madosprobe]
# One run of battle_wear_match.lua. The caller holds the Queue lock. Over CenturionDev's console it starts and ends
# Alterac Valley on the pictures the scenario takes ("go", "end"). It changes no setting of the realm. Only Madoshunt can log in stealthed.
EXE=$1 PROFILE=$2 PARTS=${3:-stealth valley} WHO=${4:-Madoshunt}
HERE=$(cd "$(dirname "$0")" && pwd); TMP=$(mktemp -d); LOG=$TMP/drive.log; SHOTS=$(cygpath -u "$PROFILE")/Screenshots
[ $WHO = Madoshunt ] && SETUP=battle_wear_match_setup.sql || SETUP=battle_wear_life_setup.sql
gm() { plink -batch claudeops@192.168.1.226 "sudo -n -u brokilodeluxe bash -c '~/wow/bin/soapcmd.sh centuriondev \"$1\"'" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1 | $(gm "$1" | tr '\n' ' ' | sed 's/<[^>]*>/ /g; s/  */ /g' | cut -c1-160)" >> "$LOG"; }
pictures() { until [ "$(find "$SHOTS" -type f -newer "$TMP/battle_wear_match.lua" 2>/dev/null | wc -l)" -ge $1 ]; do sleep 1; done; }
begin() { local out; until out=$(gm "bgstart $WHO"); [[ $out == *"Skipped"* || $out == *"started already"* ]]; do sleep 2; done; echo "[$(date +%T)] started: $1" >> "$LOG"; }
drive() {
  local part n=0
  until cmp -s "$TMP/battle_wear_match.lua" "$(cygpath -u "$PROFILE")/Interface/AddOns/MadosSelfTest/Scenario.lua"; do sleep 2; done
  for part in $PARTS; do
    case $part in
      stealth) n=$((n + 2)) ;;
      valley) pictures $((n + 9)); begin valley; pictures $((n + 10)); say "bgend $WHO horde" ;;
    esac
  done
}
{ echo "WEAR_PARTS = { \"${PARTS// /\", \"}\" }"; cat "$HERE/battle_wear_match.lua"; } > "$TMP/battle_wear_match.lua"
drive & D=$!
pwsh -NoProfile -File "${QA_RUNNER:-C:\Projects\Gamedev\wow\servers\tc-lplus\clientedits\mados\qa\run_qa.ps1}" -Exe "$(cygpath -w "$EXE")" \
  -Scenario "$(cygpath -w "$TMP/battle_wear_match.lua")" -Profile "$PROFILE" -Character $WHO -Map 1 -Place '1987.25,-4810.1,57.1,4.76' \
  -Sql "$(cygpath -w "$HERE/$SETUP")" -TimeoutSeconds 480
kill $D 2>/dev/null
say "kick $WHO"        # a client that quit leaves its character standing there for a minute
sleep 5
plink -agent -batch brokilodeluxe@192.168.1.226 '~/wq.sh world' < "$HERE/battle_wear_match_cleanup.sql"
cat "$LOG"; rm -rf "$TMP"
