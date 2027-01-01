# The server's half of release_packs.sh build: ~/petgarden-release/in/<pack>/ goes into a copy of each live pack, new/<pack>.MPQ
L=/var/www/html/downloads/mados/patches; cd ~/petgarden-release; mkdir -p new
one() {
  set -e; n=$1; cp $L/$n.sha256 $n.live.sha256
  unzip -p $L/$n.zip > new/$n.MPQ; mkdir -p x/$n/old x/$n/new; (cd x/$n/old; smpq -x -q ../../../new/$n.MPQ > /dev/null 2>&1 || true)
  cd in/$n; find . -type f -printf '%P\n' > ../$n.files
  while IFS= read -r f; do smpq -a -f -q ../../new/$n.MPQ "$f"; done < ../$n.files 2> ../$n.err || { echo "$n: smpq failed"; head -3 ../$n.err; exit 1; }
  cd ../..; (cd x/$n/new; smpq -x -q ../../../new/$n.MPQ > /dev/null 2>&1 || true)
  # what differs between the live pack and ours must be our files and nothing else
  (cd x/$n; diff -rq old new || true) | sed -E 's/^Files old\/(.*) and .*/\1/; s/^Only in new(\/?)(.*): (.*)/\2\/\3/; s/^\///' | grep -v '^(listfile)\|^(attributes)' > in/$n.diff || true
  bad=0; while IFS= read -r f; do cmp -s "in/$n/$f" "x/$n/new/$f" || { echo "$n: not in the pack as it should be: $f"; bad=1; }; done < in/$n.files
  gone=$(grep -c '^Only in old' in/$n.diff || true)
  extra=0; while IFS= read -r f; do [ -d "x/$n/new/$f" ] || grep -qixF -- "$f" in/$n.files || { echo "$n: also changed: $f"; extra=1; }; done < in/$n.diff
  echo "$n: $(find x/$n/old -type f | wc -l) files before, $(find x/$n/new -type f | wc -l) now, $(wc -l < in/$n.files) of ours, gone $gone, bad $bad, extra $extra, $(stat -c %s new/$n.MPQ) bytes (live $(unzip -l $L/$n.zip | tail -1 | awk '{print $1}'))"
}
for n in patch-W patch-enUS-A all players stock; do ( one $n ) & done; wait
rm -rf x; ls -la new
