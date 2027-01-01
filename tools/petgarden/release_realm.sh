#!/bin/bash
# release_realm.sh stage <build_pets.py's --out> <map data> <its --server folder>   everything the live realm needs, to ~/petgarden-release/realm; changes nothing
# release_realm.sh try                                        install and undo on copies of the tables and settings; live is only read
# release_realm.sh install                                    backup, then DBCs, map data, SQL and conf. Read by the realm at its next start.
# release_realm.sh undo                                       everything back, for the start after that
# release_realm.sh try-update | update | undo-update          the same three for a realm that has the garden: only what is new since then
set -e
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
cd_here=$(cd "$(dirname "$0")" && pwd)
case $1 in
stage)
  S=$(mktemp -d); mkdir -p $S/dbc $S/data; cp "$2"/server-dbc/*.dbc $S/dbc/; cp "$2/world.sql" $S/; sed -n '/^DELETE FROM gameobject_template WHERE entry BETWEEN 925701/,/^-- what each kind/p' "$2/world.sql" > $S/update.sql; cp -r "$3"/{maps,vmaps,mmaps} $S/data/
  if [ -e "$4/live.md5" ]; then cp "$4/live.md5" $S/base.md5; else (cd "$4"; md5sum $(cd $S/dbc; ls)) > $S/base.md5; fi      # live.md5: from unmix.py, whose own tables lack our rows
  tar czf - -C $S . | "$P" -agent -batch $H 'mkdir -p ~/petgarden-release; rm -rf ~/petgarden-release/realm; mkdir ~/petgarden-release/realm; tar xzf - -C ~/petgarden-release/realm; cd ~/petgarden-release/realm; ls dbc; find data -type f | wc -l; wc -l world.sql'
  rm -rf $S;;
try|install|undo|try-update|update|undo-update) "$P" -agent -batch $H "bash -s $1" < "$cd_here/release_realm_server.sh";;
*) sed -n 2,6p "$0"; exit 1;;
esac
