#!/bin/bash
# test.sh    from the PC (Git Bash): sends the test to the game box and runs it there, see test_server.sh. Build and install first:
#            tools/tanaris/realm/rts.sh build && tools/tanaris/realm/rts.sh install <commit>
set -e; cd "$(dirname "$0")/../.."; P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"
tar cf - tools/fartcloud tools/petgarden/visit.py tools/blood_beneath_arena/dbcrow.py tools/dbc/violet_hold_firewall.py |
  "$P" -agent -batch brokilodeluxe@192.168.1.226 'd=$(mktemp -d); tar xf - -C $d; bash $d/tools/fartcloud/test_server.sh; r=$?; rm -r $d; exit $r'
