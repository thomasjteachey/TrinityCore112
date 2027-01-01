#!/bin/bash
# remake.sh <work folder> <new out>   the garden's tables and packs again, on what is live now: run it when somebody changed the live tables or packs.
# The work folder holds ours/ (the --out that is on the realm now; its from/ is what the tables were without the garden when it was made), pictures/ (client and client-art of
# garden.py, map_art.py and game_art.py) and the three lists of build_pets.py. Reads the live realm, changes nothing on it. About four minutes.
set -e
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; H=brokilodeluxe@192.168.1.226
HERE=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd); cd "$1"; O=$2
[ -d ours/from ] || { echo "ours/from is missing: rows that others added since would be taken for ours"; exit 1; }
rm -rf live now "$O"; mkdir live
"$P" -agent -batch $H 'bash -s' << 'END' | tar xzf - -C live
set -e; L=/var/www/html/downloads/mados/patches; X=$(mktemp -d); trap 'rm -rf $X' EXIT; cd $X; mkdir -p out/client out/server
for n in patch-W patch-enUS-A all players stock; do ( unzip -p $L/$n.zip > $n.MPQ; mkdir -p x/$n out/client/$n; cd x/$n; smpq -x -q ../../$n.MPQ > /dev/null 2>&1 || true; find . -ipath './DBFilesClient/*.dbc' -exec cp {} $X/out/client/$n/ \; ) & done; wait
for f in Spell CreatureDisplayInfo CreatureModelData Map AreaTable MapDifficulty SkillLineAbility Item; do cp ~/wow/servers/tc-centurion/data/dbc/$f.dbc out/server/; done
tar czf - -C out .
END
echo "live tables fetched: $(find live -name '*.dbc' | wc -l)"
python "$HERE/unmix.py" --live live --before ours/from --ours ours --out now < /dev/null | grep -v 'as we left it' || true
python "$HERE/build_pets.py" --base now/base --server now/server --items stock_items.tsv --creatures creatures.tsv --legends legends.tsv --out "$O" < /dev/null > build.log 2>&1 || { tail -5 build.log; exit 1; }
tail -1 build.log; cp -r pictures/client pictures/client-art "$O/"; cp -r now "$O/from"
python "$HERE/compare.py" live "$O" < /dev/null | grep -v ' 0 new .* 0 changed .* 0 LOST' || true
bash "$HERE/pack.sh" "$O" 2>&1 | tail -1
