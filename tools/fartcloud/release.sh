#!/bin/bash
# release.sh stage | check | packs | realm     from the PC; what each does is in release_server.sh
set -e; cd "$(dirname "$0")/../.."; P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
tar cf - tools/fartcloud tools/blood_beneath_arena/dbcrow.py tools/dbc/violet_hold_firewall.py | "$P" -agent -batch $H 'mkdir -p ~/fart-release && cd ~/fart-release && tar xf -'
"$P" -agent -batch $H "bash ~/fart-release/tools/fartcloud/release_server.sh $1"
