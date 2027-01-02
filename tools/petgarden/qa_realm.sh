#!/bin/bash
# qa_realm.sh lend <build_pets.py's --out> <map data>   our tables, map data and settings on the private test realm; what they replace is kept beside
# qa_realm.sh back                                      everything as it was, and our spawns out of its database
# qa_realm.sh visit                                     visit.py on the running realm
# The realm's data files are hard links to those of the other realms, live ones too: they are moved away and back, never written into.
set -e
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
T='$HOME/wow/servers/tc-rtstest'; K='$HOME/wow/servers/tc-rtstest/before-petgarden'
case $1 in
lend)
  tar czf - -C "$2/server-dbc" . -C "$3" maps vmaps mmaps | "$P" -agent -batch $H "set -e; [ ! -e $K ] || { echo 'an earlier loan was never given back: qa_realm.sh back'; exit 1; }
    mkdir -p $K/dbc $K/new; cd $K/new; tar xzf -; cp -p $T/etc/worldserver.conf $K/; for f in *.dbc; do mv $T/data/dbc/\$f $K/dbc/; cp \$f $T/data/dbc/; done
    for d in maps vmaps mmaps; do mkdir -p $K/data/\$d; for f in \$d/*; do [ ! -e $T/data/\$f ] || cmp -s \$f $T/data/\$f || mv $T/data/\$f $K/data/\$f; [ -e $T/data/\$f ] || { cp \$f $T/data/\$f; echo \$f >> $K/added; }; done; done
    sed -i -E 's/^(Centurion.Tournament.AllowedCreatures = \".*)\"/\1,925700\"/; s/^(Centurion.Tournament.OpenDungeons = \".*)\"/\1,1700\"/; /^Centurion.PetGarden/d' $T/etc/worldserver.conf
    printf 'Centurion.PetGarden.Enable = 1\nCenturion.PetGarden.ExpeditionHour = 0\nCenturion.PetGarden.FruitMinutes = '${PETG_FRUIT:-120}'\nCenturion.PetGarden.FarmHourSeconds = '${PETG_FARM:-2}'\nCenturion.PetGarden.FarmGoldenPercent = 2500\n' >> $T/etc/worldserver.conf; grep -c . $K/added"
  echo 'DROP TABLE IF EXISTS pet_garden, pet_garden_pet, pet_garden_shrine, pet_garden_game, pet_garden_farm, pet_garden_barn, pet_garden_mark, pet_garden_group;' | "$(dirname "$0")/../tanaris/realm/rts.sh" sql characters;;   # nobody has picked or won anything yet
visit)
  tar czf - -C "$(dirname "$0")" visit.sh visit.py | "$P" -agent -batch $H 'd=$(mktemp -d); tar xzf - -C $d; WHAT='"${2:-}"' bash $d/visit.sh; r=$?; rm -r $d; exit $r';;
back)
  "$P" -agent -batch $H "[ -e $K ] || exit 0; mv -f $K/dbc/*.dbc $T/data/dbc/; cp -p $K/worldserver.conf $T/etc/; [ ! -e $K/added ] || (cd $T/data; xargs -d '\n' rm -f < $K/added); [ ! -e $K/data ] || cp -al $K/data/. $T/data/; rm -r $K; echo given back"
  echo "DELETE FROM creature WHERE id = 925700 OR id BETWEEN 925800 AND 926299; DELETE FROM gameobject WHERE id BETWEEN 925701 AND 925721; DELETE FROM instance_template WHERE map = 1700; DELETE FROM npc_vendor WHERE item = 204200;" | "$(dirname "$0")/../tanaris/realm/rts.sh" sql world;;
esac
