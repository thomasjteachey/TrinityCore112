#!/bin/bash
# On the server: build.sh start <commit> [threads] | status | install      (rts.sh on the PC calls it)
# Compiles the worldserver of a branch for the private test realm, at the lowest priority: players are on this machine.
set -euo pipefail
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0="*"     # the Jenkins checkout belongs to jenkins
D=$HOME/wow/tools/tanaris-setup/build; mkdir -p "$D/obj"; cd "$D"
busy() { for p in $(pgrep -u "$USER" -x 'make|cmake' || true); do case "$(readlink /proc/$p/cwd)" in "$D"/*) return 0;; esac; done; return 1; }
case "${1:-}" in
start)
  busy && { echo "busy: compiling $(cat commit 2>/dev/null)"; exit 3; }
  cat > b.bundle     # the commits this folder does not have yet, on stdin
  [ -d src/.git ] || git clone -q --no-checkout "$(ls -d /var/lib/jenkins/workspace/CENTURION/CENTURIONDEV-TC/CENTURIONDEV-TC-pipeline)" src
  cd src; [ ! -s ../b.bundle ] || git fetch -q ../b.bundle '+refs/*:refs/bundle/*'; git checkout -q -f "$2"; git log -1 --format='%h %s' | tee ../commit; cd ../obj
  [ -f CMakeCache.txt ] || F="-DCMAKE_BUILD_TYPE=RelWithDebInfo -DPLAYERBOT=ON -DSCRIPTS=static -DSCRIPTS_PLAYERBOT=static -DTOOLS=OFF -DCMAKE_C_COMPILER=/usr/bin/cc -DCMAKE_CXX_COMPILER=/usr/bin/c++"
  cmake ${F:-} ../src > cmake.log 2>&1 || { tail -8 cmake.log; exit 1; }
  rm -f ../done; setsid nohup nice -n 19 ionice -c3 bash -c "make -j${3:-5} worldserver && touch ../done" < /dev/null > make.log 2>&1 &
  sleep 2; echo "compiling with ${3:-5} threads";;
status) echo "commit: $(cat commit 2>/dev/null)"; busy && echo "compiling" || { [ -f done ] && echo "finished" || echo "not finished, not running"; }
  grep -aE "error:|undefined reference|\*\*\*" obj/make.log | head -20; grep -ao "^\[ *[0-9]*%\].*" obj/make.log | tail -1 | cut -c1-120;;
install) busy && { echo "still compiling"; exit 3; }; [ -f done ] || { echo "the last build did not finish"; exit 1; }
  T=$HOME/wow/servers/tc-rtstest/bin; cp obj/src/server/worldserver/worldserver "$T/worldserver.new"; mv -f "$T/worldserver.new" "$T/worldserver"; cp commit "$T/commit"; echo "installed: $(cat commit)";;
*) sed -n 2,3p "$0"; exit 1;;
esac
