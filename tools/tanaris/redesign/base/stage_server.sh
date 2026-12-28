#!/bin/bash
# stage_server.sh <staging folder> <realm folder, e.g. tc-rtstest>   our rows and solid shells in that realm's own data files; stop the realm first
set -e
H=$(cd "$(dirname "$0")" && pwd); S=plink; command -v plink > /dev/null || S="/c/Program Files/PuTTY/plink.exe"
[ "$2" ] || { sed -n 2p "$0"; exit 1; }
{ cd "$H"; T=$(mktemp -d); cp buildings.py add_rows.py models.json soldiers.json auras.json ../../garrison/garrison_rows.py ../../build_go_vmo.py "$1"/World/TanarisBG/War*Col.m2 "$T"; tar czf - -C "$T" .; rm -rf "$T"; } | "$S" -agent -batch brokilodeluxe@192.168.1.226 "D=~/rts-check/base-data; rm -rf \$D; mkdir -p \$D; cd \$D; tar xzf -; R=~/wow/servers/$2/data; python3 add_rows.py dbc \$R/dbc; python3 add_rows.py vmaps \$R/vmaps .; rm -rf \$D"
