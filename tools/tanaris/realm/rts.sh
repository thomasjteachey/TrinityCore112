#!/bin/bash
# The War for Tanaris test realm, from the PC (Git Bash):
#   rts.sh build [branch] [threads]   compile a branch's worldserver on the server (default: your HEAD). One build at a time for all.
#   rts.sh status                     the build, the realm, what is installed
#   rts.sh install [commit]           put the finished build, or one of the last six, on the test realm (stop it first)
#   rts.sh start | stop               the realm. Always stop it when you are done: it holds over 1 GB on the players' machine
#   rts.sh cmd 'rts state Madosprobe' a console command
#   rts.sh sql world|characters < x.sql   SQL on the TEST databases
#   rts.sh world | chars              fresh databases from CenturionDev (undoes everybody's rows: ask the others first)
#   rts.sh tunnel                     holds the SSH tunnel for the client open (ports 3735 and 8103) until killed
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); H=brokilodeluxe@192.168.1.226; P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"
R() { "$P" -agent -batch $H "$@"; }
S='~/wow/tools/tanaris-setup'
push() { tar cf - -C "$HERE" testrealm.sh build.sh | R "mkdir -p $S && cd $S && tar xf - && chmod 755 *.sh"; }
case "${1:-}" in
build)
  C=$(git rev-parse --verify "${2:-HEAD}^{commit}"); push
  HAVE=$(R "git -C $S/build/src rev-parse HEAD 2>/dev/null || git -c safe.directory=* -C /var/lib/jenkins/workspace/CENTURION/CENTURIONDEV-TC/CENTURIONDEV-TC-pipeline rev-parse HEAD" | tr -d '\r')
  T=$(mktemp); if [ "$HAVE" != "$C" ]; then git branch -f rts-build-tmp "$C"; B=$(git merge-base "$HAVE" "$C" 2>/dev/null || echo ''); [ -n "$B" ] || { echo "fetch first: $HAVE is unknown here"; exit 1; }
    [ "$B" = "$C" ] || git bundle create -q "$T" "$B..rts-build-tmp"; git branch -q -D rts-build-tmp; fi
  R "$S/build.sh start $C ${3:-5}" < "$T"; rm -f "$T";;
status) R "$S/build.sh status; echo installed: \$(cat ~/wow/servers/tc-rtstest/bin/commit 2>/dev/null); $S/testrealm.sh status; free -g | sed -n 2p";;
install) C=${2:-}; [ -z "$C" ] || C=$(git rev-parse --verify "$C^{commit}"); R "$S/build.sh install $C";;
new|create|world|chars|start|stop) push; R "$S/testrealm.sh $*";;
sql) R "$S/testrealm.sh sql $2";;
cmd) shift; printf -v A '%q' "$*"; R "$S/testrealm.sh cmd $A";;
tunnel) exec "$P" -agent -batch -N -L 3735:127.0.0.1:3735 -L 8103:127.0.0.1:8103 $H;;
*) sed -n 2,11p "$0"; exit 1;;
esac
