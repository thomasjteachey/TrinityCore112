#!/bin/bash
# On the server: build.sh start <commit> [threads] | status | install [commit]      (rts.sh on the PC calls it)
# Compiles the worldserver of a branch for the private test realm, at the lowest priority: players are on this machine.
set -euo pipefail
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0="*"     # the Jenkins checkout belongs to jenkins
D=$HOME/wow/tools/tanaris-setup/build; mkdir -p "$D/obj"; cd "$D"
busy() { for p in $(pgrep -u "$USER" -x 'make|cmake' || true); do case "$(readlink /proc/$p/cwd)" in "$D"/*) return 0;; esac; done; return 1; }
# The last six finished builds stay in kept/, each with its commit, so that nobody's build is lost to the next one.
keep() { local c; c=$(cut -d" " -f1 "$D/commit"); [ -f "$D/kept/$c" ] && return 0; mkdir -p "$D/kept"
  cp "$D/obj/src/server/worldserver/worldserver" "$D/kept/$c.new"; cp "$D/commit" "$D/kept/$c.commit"; mv "$D/kept/$c.new" "$D/kept/$c"
  ls -t "$D/kept" | grep -v '\.' | tail -n +7 | while read -r o; do rm -f "$D/kept/$o" "$D/kept/$o.commit"; done; }
case "${1:-}" in
kept) keep;;
start)
  busy && { echo "busy: compiling $(cat commit 2>/dev/null)"; exit 3; }
  [ ! -f done ] || keep
  cat > b.bundle     # the commits this folder does not have yet, on stdin
  [ -d src/.git ] || git clone -q --no-checkout "$(ls -d /var/lib/jenkins/workspace/CENTURION/CENTURIONDEV-TC/CENTURIONDEV-TC-pipeline)" src
  cd src; [ ! -s ../b.bundle ] || git fetch -q ../b.bundle '+refs/*:refs/bundle/*'; git checkout -q -f "$2"; git log -1 --format='%h %s' | tee ../commit; cd ../obj
  [ -f CMakeCache.txt ] || F="-DCMAKE_BUILD_TYPE=RelWithDebInfo -DPLAYERBOT=ON -DSCRIPTS=static -DSCRIPTS_PLAYERBOT=static -DTOOLS=OFF -DCMAKE_C_COMPILER=/usr/bin/cc -DCMAKE_CXX_COMPILER=/usr/bin/c++"
  cmake ${F:-} ../src > cmake.log 2>&1 || { tail -8 cmake.log; exit 1; }
  cp "$HOME/wow/tools/tanaris-setup/build.sh" ../build.sh.run; rm -f ../done; setsid nohup nice -n 19 ionice -c3 bash -c "make -j${3:-5} worldserver && ../build.sh.run kept && touch ../done" < /dev/null > make.log 2>&1 &
  sleep 2; echo "compiling with ${3:-5} threads";;
status) echo "commit: $(cat commit 2>/dev/null)"; busy && echo "compiling" || { [ -f done ] && echo "finished" || echo "not finished, not running"; }
  grep -aE "error:|undefined reference|\*\*\*" obj/make.log | head -20; grep -ao "^\[ *[0-9]*%\].*" obj/make.log | tail -1 | cut -c1-120;;
install) if [ -n "${2:-}" ]; then C=$(ls kept 2>/dev/null | grep -v '\.' | while read -r k; do case "$2" in "$k"*) echo "$k";; esac; done | head -1); [ -n "$C" ] || { echo "no finished build of $2 is kept"; exit 1; }
  else busy && { echo "still compiling"; exit 3; }; [ -f done ] || { echo "the last build did not finish"; exit 1; }; keep; C=$(cut -d" " -f1 commit); fi
  T=$HOME/wow/servers/tc-rtstest/bin; cp "kept/$C" "$T/worldserver.new"; mv -f "$T/worldserver.new" "$T/worldserver"; cp "kept/$C.commit" "$T/commit"; echo "installed: $(cat "$T/commit")";;
*) sed -n 2,3p "$0"; exit 1;;
esac
