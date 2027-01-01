# The server's half of release_realm.sh: try | install | undo, and for a garden that is there already: try-update | update | undo-update
# world.sql creates a table and commits, so it can NOT be tried in a transaction on the live database (12-31: it stayed there). "try" installs
# and undoes everything on copies: the tables in the database zz_petgarden_try, the realm's folder in ~/petgarden-release/realm/try.
set -e
R=~/petgarden-release/realm; cd $R
tables='creature_template creature_model_info item_template item_loot_template npc_vendor instance_template creature gameobject_template gameobject npc_text'
db() { ~/wqb.sh -N "$DB"; }
sums() { for t in $tables; do echo "CHECKSUM TABLE $t;"; done | db | cut -f2; }
same() { (cd $T/data/dbc; md5sum -c --quiet $R/base.md5) || { echo "the realm's tables changed since ours were built: build again"; exit 1; }; echo "tables are those we built from"; }
free() { grep -oE '^DELETE FROM [^;]+' world.sql | sed 's/^DELETE FROM \([a-z_]*\) \(.*\)/SELECT "\1", COUNT(*) FROM \1 \2 HAVING COUNT(*) > 0;/' | db | grep . && { echo 'these ids are taken'; exit 1; }; echo 'our ids are free'; }
install() {
  [ ! -e $B ] || { echo "$B exists: installed already"; exit 1; }; same; free; mkdir -p $B/dbc; cp -p $C $B/
  for f in $(ls dbc); do cp -p $T/data/dbc/$f $B/dbc/; done; : > $B/added
  # undo: our rows out, the old companions' items as they were
  items=$(grep -E '^UPDATE item_template' world.sql | grep -oE '(entry = [0-9]+;|entry IN \([0-9,]+\))' | grep -oE '[0-9]+' | sort -un | paste -sd,)
  echo "DROP TABLE IF EXISTS zz_petgarden_items; CREATE TABLE zz_petgarden_items LIKE item_template; INSERT INTO zz_petgarden_items SELECT * FROM item_template WHERE entry IN ($items); SELECT 'items kept', COUNT(*) FROM zz_petgarden_items;" | db
  { grep -oE '^DELETE FROM [^;]+;' world.sql; echo 'REPLACE INTO item_template SELECT * FROM zz_petgarden_items; DROP TABLE zz_petgarden_items; DROP TABLE IF EXISTS pet_garden_species, pet_garden_legend;'; } > $B/undo.sql
  db < world.sql > install.out 2>&1 || { echo 'SQL FAILED, taking it back:'; tail -3 install.out; db < $B/undo.sql; mv $B $B-failed-$(date +%H%M%S); exit 1; }
  for f in $(ls dbc); do cp dbc/$f $T/data/dbc/$f.new; mv $T/data/dbc/$f.new $T/data/dbc/$f; done      # never written into: could be a hard link
  (cd data; find . -type f) | while IFS= read -r f; do [ -e "$T/data/$f" ] || { cp "data/$f" "$T/data/$f"; echo "$f" >> $B/added; }; done
  sed -i -E '/^Centurion.PetGarden.Enable/d; /925700/! s/^(Centurion.Tournament.AllowedCreatures = ".*)"/\1,925700"/; /1700/! s/^(Centurion.Tournament.OpenDungeons = ".*)"/\1,1700"/' $C
  echo 'Centurion.PetGarden.Enable = 1' >> $C
  (cd dbc; md5sum *) > $B/ours.md5; (cd $T/data/dbc; md5sum -c --quiet $B/ours.md5); echo "DBCs in place, $(wc -l < $B/added) of $(find data -type f | wc -l) data files added"
  echo "conf lines (3 expected): $(grep -cE '^Centurion.PetGarden.Enable = 1|^Centurion.Tournament.AllowedCreatures.*925700|^Centurion.Tournament.OpenDungeons.*1700' $C)"
  echo "SELECT 'box, vendor, keeper, fruit, kinds', (SELECT COUNT(*) FROM item_loot_template WHERE Entry = 204200), (SELECT COUNT(*) FROM npc_vendor WHERE item = 204200), (SELECT COUNT(*) FROM creature WHERE id = 925700), (SELECT COUNT(*) FROM gameobject WHERE map = 1700), (SELECT COUNT(*) FROM pet_garden_species);" | db
}
undo() {
  [ -e $B ] || { echo 'nothing installed'; exit 1; }
  (cd $T/data/dbc; md5sum -c --quiet $B/ours.md5) || { echo "a table changed since: put the DBCs back by hand from $B"; exit 1; }
  sed -i -E '/^Centurion.PetGarden.Enable/d; s/^(Centurion.Tournament.AllowedCreatures = ".*),925700"/\1"/; s/^(Centurion.Tournament.OpenDungeons = ".*),1700"/\1"/' $C   # others may have changed the rest
  for f in $(ls $B/dbc); do cp -p $B/dbc/$f $T/data/dbc/$f.new; mv $T/data/dbc/$f.new $T/data/dbc/$f; done
  (cd $T/data; while IFS= read -r f; do rm -f "$f"; done < $B/added); db < $B/undo.sql; mv $B $B-undone-$(date +%H%M%S); echo undone
}
# What came after the first release: the tables that differ now, and the rows of update.sql (all of them ours, each deleted and written anew).
ROWS="creature_template:entry = 925711 OR entry BETWEEN 925800 AND 926299 gameobject_template:entry BETWEEN 925701 AND 925721 gameobject:id BETWEEN 925701 AND 925721 npc_text:ID BETWEEN 925700 AND 925711"
rows() { echo "$ROWS" | sed 's/ \([a-z_]*:\)/\n\1/g'; }
old_rows() { rows | while IFS=: read -r t where; do echo "DROP TABLE IF EXISTS zz_petgarden_old_$t; CREATE TABLE zz_petgarden_old_$t LIKE $t; INSERT INTO zz_petgarden_old_$t SELECT * FROM $t WHERE $where;"; done; }
back_rows() { rows | while IFS=: read -r t where; do echo "DELETE FROM $t WHERE $where; INSERT INTO $t SELECT * FROM zz_petgarden_old_$t; DROP TABLE zz_petgarden_old_$t;"; done; }
update() {
  [ -e $B/ours.md5 ] || { echo 'there is no garden yet: install'; exit 1; }; [ ! -e $B/update ] || { echo "$B/update exists: updated already"; exit 1; }
  same; mkdir -p $B/update/dbc; cp -p $B/ours.md5 $B/update/; { back_rows; echo 'DROP TABLE IF EXISTS pet_garden_legend;'; } > $B/update/undo.sql; old_rows | db
  db < update.sql > update.out 2>&1 || { echo 'SQL FAILED, taking it back:'; tail -3 update.out; db < $B/update/undo.sql; rm -r $B/update; exit 1; }
  (cd dbc; md5sum *) > $B/ours.md5; for f in $(ls dbc); do cmp -s dbc/$f $T/data/dbc/$f && continue; cp -p $T/data/dbc/$f $B/update/dbc/; cp dbc/$f $T/data/dbc/$f.new; mv $T/data/dbc/$f.new $T/data/dbc/$f; done
  (cd $T/data/dbc; md5sum -c --quiet $B/ours.md5); echo "tables replaced: $(ls $B/update/dbc | tr '\n' ' ')"
  : > $B/update/added; (cd data; find . -type f) | while IFS= read -r f; do cmp -s "data/$f" "$T/data/$f" && continue      # the ground, trees and rocks
    if [ -e "$T/data/$f" ]; then mkdir -p "$B/update/data/$(dirname "$f")"; cp -p "$T/data/$f" "$B/update/data/$f"; else echo "$f" >> $B/update/added; fi
    cp "data/$f" "$T/data/$f.new"; mv "$T/data/$f.new" "$T/data/$f"; echo "map data: $f"; done
  echo "SELECT 'barrel, legends, objects, stands, texts', (SELECT COUNT(*) FROM creature_template WHERE entry = 925711), (SELECT COUNT(*) FROM creature_template c JOIN pet_garden_legend l ON l.entry = c.entry), (SELECT COUNT(*) FROM gameobject_template WHERE entry BETWEEN 925706 AND 925721), (SELECT COUNT(*) FROM gameobject WHERE id = 925706), (SELECT COUNT(*) FROM npc_text WHERE ID BETWEEN 925700 AND 925711);" | db
}
undo_update() {
  [ -e $B/update ] || { echo 'nothing to undo'; exit 1; }; (cd $T/data/dbc; md5sum -c --quiet $B/ours.md5) || { echo "a table changed since: put the DBCs back by hand from $B/update"; exit 1; }
  for f in $(ls $B/update/dbc); do cp -p $B/update/dbc/$f $T/data/dbc/$f.new; mv $T/data/dbc/$f.new $T/data/dbc/$f; done
  [ ! -e $B/update/data ] || (cd $B/update/data; find . -type f) | while IFS= read -r f; do cp -p "$B/update/data/$f" "$T/data/$f.new"; mv "$T/data/$f.new" "$T/data/$f"; done
  while IFS= read -r f; do rm -f "$T/data/$f"; done < $B/update/added
  db < $B/update/undo.sql; cp -p $B/update/ours.md5 $B/; mv $B/update $B/update-undone-$(date +%H%M%S); echo undone
}
LIVE=~/wow/servers/tc-centurion; T=$LIVE; DB=centurionworld; B=~/patch-backups/petgarden
case $1 in
try)
  X=$R/try; rm -rf $X; mkdir -p $X/data/{dbc,maps,vmaps,mmaps} $X/etc; for f in $(ls dbc); do cp $LIVE/data/dbc/$f $X/data/dbc/; done; cp $LIVE/etc/worldserver.conf $X/etc/
  DB=''; { echo 'DROP DATABASE IF EXISTS zz_petgarden_try; CREATE DATABASE zz_petgarden_try;'; for t in $tables; do echo "CREATE TABLE zz_petgarden_try.$t LIKE centurionworld.$t; INSERT INTO zz_petgarden_try.$t SELECT * FROM centurionworld.$t;"; done; } | ~/wqb.sh
  DB=zz_petgarden_try; T=$X; C=$X/etc/worldserver.conf; B=$X/backup; sums > $X/sums0; md5sum $C $X/data/dbc/* > $X/md50
  install; diff $B/worldserver.conf $C | grep -c '^>' | sed 's/$/ conf lines changed or new/'; undo; sums > $X/sums1
  cmp $X/sums0 $X/sums1 && md5sum -c --quiet $X/md50 && [ -z "$(find $X/data/maps $X/data/vmaps $X/data/mmaps -type f)" ] && echo 'TRY ok: installed and undone without a trace'
  echo 'DROP DATABASE zz_petgarden_try;' | ~/wqb.sh; rm -rf $X;;
try-update)
  X=$R/try; rm -rf $X; mkdir -p $X/data/{dbc,maps,vmaps,mmaps} $X/backup; for f in $(ls dbc); do cp $LIVE/data/dbc/$f $X/data/dbc/; done; cp $B/ours.md5 $X/backup/
  (cd data; find . -type f) | while IFS= read -r f; do [ ! -e "$LIVE/data/$f" ] || cp "$LIVE/data/$f" "$X/data/$f"; done
  DB=''; { echo 'DROP DATABASE IF EXISTS zz_petgarden_try; CREATE DATABASE zz_petgarden_try;'; for t in $tables; do echo "CREATE TABLE zz_petgarden_try.$t LIKE centurionworld.$t; INSERT INTO zz_petgarden_try.$t SELECT * FROM centurionworld.$t;"; done; } | ~/wqb.sh
  DB=zz_petgarden_try; T=$X; B=$X/backup; sums > $X/sums0; md5sum $(find $X/data -type f) $B/ours.md5 > $X/md50
  update; undo_update; sums > $X/sums1; cmp $X/sums0 $X/sums1 && md5sum -c --quiet $X/md50 && echo 'TRY ok: updated and undone without a trace'
  echo 'DROP DATABASE zz_petgarden_try;' | ~/wqb.sh; rm -rf $X;;
install|undo) C=$T/etc/worldserver.conf; $1;;
update) update;;
undo-update) undo_update;;
esac
