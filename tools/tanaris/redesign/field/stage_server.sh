#!/bin/bash
# stage_server.sh <realm folder, e.g. tc-rtstest>   the hero's spells in that realm's own Spell.dbc; stop the realm first. The rest is field_world.sql.
set -e
H=$(cd "$(dirname "$0")" && pwd); S=plink; command -v plink > /dev/null || S="/c/Program Files/PuTTY/plink.exe"
[ "$1" ] || { sed -n 2p "$0"; exit 1; }
{ T=$(mktemp -d); cp "$H/hero_rows.py" "$H/../../garrison/garrison_rows.py" "$T"; tar czf - -C "$T" .; rm -rf "$T"; } | "$S" -agent -batch brokilodeluxe@192.168.1.226 "D=~/rts-check/field-data; rm -rf \$D; mkdir -p \$D; cd \$D; tar xzf -; python3 hero_rows.py ~/wow/servers/$1/data/dbc; rm -rf \$D"
