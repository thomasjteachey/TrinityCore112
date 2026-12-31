#!/bin/bash
# release.sh stage | check | realm | packs | undo     from the PC; what each does is in release_server.sh
set -e; cd "$(dirname "$0")/../.."; P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
tar cf - tools/violethold/release_server.sh tools/dbc/violet_hold_firewall.py tools/blood_beneath_arena/dbcrow.py | "$P" -agent -batch $H 'mkdir -p ~/firewall-release && cd ~/firewall-release && tar xf -'
"$P" -agent -batch $H "bash ~/firewall-release/tools/violethold/release_server.sh $1"
