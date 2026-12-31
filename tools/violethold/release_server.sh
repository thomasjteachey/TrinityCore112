#!/bin/bash
# Firewall's data for Centurion and its players, on the game box in ~/firewall-release (release.sh on the PC copies it there):
#   stage    our rows into copies of the tables and packs that are live now; everything else in them must stay as it was. Changes nothing live
#   check    are the live tables and packs still those ours were made from? Else stage again
#   realm    backup, then the realm's Spell.dbc, SkillLineAbility.dbc and the script row. Read at the realm's next start
#   packs    backup, then publish patch-W and patch-enUS-A. New rows only: an older server never uses them
#   undo     the realm's tables and row as they were, for the start after that (the packs may stay)
# Order: realm, packs, then a server build that has the code. The code without the rows takes Combustion away and offers nothing for it.
set -e; cd ~/firewall-release; T=~/wow/servers/tc-centurion/data/dbc; B=~/patch-backups/firewall; L=/var/www/html/downloads/mados/patches
P() { python3 tools/dbc/violet_hold_firewall.py "$@"; }
pack() { # <pack> <tables of ours, a folder> <files...>
  local n=$1 src=$2; shift 2; cp base/$n.MPQ new/$n.MPQ; mkdir -p in/$n/DBFilesClient x/$n/{old,new}; for f in "$@"; do cp $src/$f in/$n/DBFilesClient/; (cd in/$n; smpq -a -f -q ../../new/$n.MPQ DBFilesClient/$f); done
  (cd x/$n/old; smpq -x -q ../../../base/$n.MPQ > /dev/null 2>&1 || true) & (cd x/$n/new; smpq -x -q ../../../new/$n.MPQ > /dev/null 2>&1 || true) & wait
  local d; d=$(diff -rq x/$n/old x/$n/new | grep -v '(listfile)\|(attributes)' || true); [ "$(grep -c . <<< "$d")" = $# ] || { echo "$n: more or less changed than ours:"; echo "$d"; exit 1; }
  for f in "$@"; do cmp x/$n/new/DBFilesClient/$f $src/$f; done; echo "$n: $# of $(find x/$n/new -type f | wc -l) files changed"; }
check() { cmp $T/Spell.dbc base/Spell.dbc; cmp $T/SkillLineAbility.dbc base/SkillLineAbility.dbc; for n in patch-W patch-enUS-A; do cmp $L/$n.sha256 base/$n.sha256; done; echo 'what is live is what ours was made from'; }
put() { for f in Spell SkillLineAbility; do cp $1/$f.dbc $T/$f.dbc.new; mv $T/$f.dbc.new $T/$f.dbc; done; }   # never written into: could be a hard link
case $1 in
stage) mkdir -p base new; for d in in x out from; do rm -rf ./$d; done; mkdir -p from/W from/A; cp $T/{Spell,SkillLineAbility}.dbc base/
  for n in patch-W patch-enUS-A; do cp $L/$n.sha256 base/; unzip -p $L/$n.zip > base/$n.MPQ; done
  (cd from/W; smpq -x -q ../../base/patch-W.MPQ DBFilesClient/Spell.dbc > /dev/null 2>&1 || true); (cd from/A; smpq -x -q ../../base/patch-enUS-A.MPQ DBFilesClient/Spell.dbc DBFilesClient/SkillLineAbility.dbc > /dev/null 2>&1 || true)
  P base out/realm; for n in W A; do P --overlay "$(dirname "$(find from/$n -iname Spell.dbc)")" out/$n; done
  ls out/*; pack patch-W out/W Spell.dbc; pack patch-enUS-A out/A Spell.dbc SkillLineAbility.dbc; for d in in x from; do rm -rf ./$d; done; check;;
check) check;;
realm) check; [ ! -e $B ] || { echo "$B exists: installed already"; exit 1; }; mkdir -p $B; cp -p $T/{Spell,SkillLineAbility}.dbc $B/; put out/realm; cmp $T/Spell.dbc out/realm/Spell.dbc
  echo "INSERT IGNORE INTO spell_script_names (spell_id, ScriptName) VALUES (94478, 'spell_vhr_firewall'); SELECT * FROM spell_script_names WHERE spell_id = 94478;" | ~/wqb.sh centurionworld;;
packs) for n in patch-W patch-enUS-A; do cmp $L/$n.sha256 base/$n.sha256; done; mkdir -p $B-packs; cp -p $L/patch-W.* $L/patch-enUS-A.* $B-packs/
  python3 ~/wow/tools/mados-release/publish-mados-patch.py --mpq $PWD/new/patch-W.MPQ --mpq $PWD/new/patch-enUS-A.MPQ;;
undo) for f in Spell SkillLineAbility; do cmp $T/$f.dbc out/realm/$f.dbc; done; put $B; echo 'DELETE FROM spell_script_names WHERE spell_id = 94478;' | ~/wqb.sh centurionworld; mv $B $B-undone-$(date +%H%M%S);;
*) sed -n 2,8p "$0"; exit 1;; esac
