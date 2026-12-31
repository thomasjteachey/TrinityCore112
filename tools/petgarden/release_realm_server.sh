# The server's half of release_realm.sh: try | install | undo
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
  { grep -oE '^DELETE FROM [^;]+;' world.sql; echo 'REPLACE INTO item_template SELECT * FROM zz_petgarden_items; DROP TABLE zz_petgarden_items; DROP TABLE IF EXISTS pet_garden_species;'; } > $B/undo.sql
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
LIVE=~/wow/servers/tc-centurion; T=$LIVE; DB=centurionworld; B=~/patch-backups/petgarden
case $1 in
try)
  X=$R/try; rm -rf $X; mkdir -p $X/data/{dbc,maps,vmaps,mmaps} $X/etc; for f in $(ls dbc); do cp $LIVE/data/dbc/$f $X/data/dbc/; done; cp $LIVE/etc/worldserver.conf $X/etc/
  DB=''; { echo 'DROP DATABASE IF EXISTS zz_petgarden_try; CREATE DATABASE zz_petgarden_try;'; for t in $tables; do echo "CREATE TABLE zz_petgarden_try.$t LIKE centurionworld.$t; INSERT INTO zz_petgarden_try.$t SELECT * FROM centurionworld.$t;"; done; } | ~/wqb.sh
  DB=zz_petgarden_try; T=$X; C=$X/etc/worldserver.conf; B=$X/backup; sums > $X/sums0; md5sum $C $X/data/dbc/* > $X/md50
  install; diff $B/worldserver.conf $C | grep -c '^>' | sed 's/$/ conf lines changed or new/'; undo; sums > $X/sums1
  cmp $X/sums0 $X/sums1 && md5sum -c --quiet $X/md50 && [ -z "$(find $X/data/maps $X/data/vmaps $X/data/mmaps -type f)" ] && echo 'TRY ok: installed and undone without a trace'
  echo 'DROP DATABASE zz_petgarden_try;' | ~/wqb.sh; rm -rf $X;;
install|undo) C=$T/etc/worldserver.conf; $1;;
esac
