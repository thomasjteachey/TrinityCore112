#!/bin/bash
# Wyvern's Leap go-live for Centurion (2026-12-04). Needs the worldserver BUILD that carries
# DoubleJump.cpp, and stage.sh run against the current state.
#   golive.sh check  - live files are still what stage.sh built on (or already the output)
#   golive.sh dbc    - install Spell/Talent.dbc + doublejump/489.djs into Centurion data (next restart)
#   golive.sh patch  - publish Spell/Talent.dbc into patch-enUS-A (+ .version bump, HTTP readback)
#   golive.sh world  - spell_linked_spell 81540 -> 81541 in centurionworld (loaded at startup)
#   golive.sh web    - load the new dbc.talent_lplus, sync talent spells, notes page row
# Order (one restart): [Manhandle's golive dbc+patch first if stage said stacked-on-manhandle],
# then jenkinsbuild --build-only, dbc + patch + world, jenkinsbuild --deploy-only, web.
# The client half (client-tweaks DLL + doublejump\489.djs) is published separately.
set -euo pipefail
S=/home/brokilodeluxe/doublejump-20261204
P=/var/www/html/downloads/patches
DATA=/home/brokilodeluxe/wow/servers/tc-centurion/data
D=$DATA/dbc
C="--defaults-file=/home/brokilodeluxe/itemforge/my.cnf"
TAG=wyvernsleap-20261204
FILES="Spell Talent"
md5() { md5sum "$1" | cut -d' ' -f1; }
die() { echo "ABORT: $*" >&2; exit 1; }
src() { grep "^$1 $2 " $S/sources | cut -d' ' -f3; }

check_srv() {
    for f in $FILES; do
        m=$(md5 $D/$f.dbc)
        [ "$m" = "$(src srv $f)" ] || [ "$m" = "$(md5 $S/out_srv/$f.dbc)" ] || die "server $f.dbc is neither the staging source ($(head -1 $S/sources)) nor the output - rerun stage.sh"
    done
}
check_a() {
    rm -rf $S/chk; mkdir -p $S/chk; cd $S/chk; unzip -q $P/patch-enUS-A.zip
    for f in $FILES; do
        smpq -x patch-enUS-A.MPQ DBFilesClient/$f.dbc >/dev/null
        [ "$(md5 DBFilesClient/$f.dbc)" = "$(src a $f)" ] || die "patch-enUS-A $f.dbc is not the staging source - rerun stage.sh"
    done
    cd $S; rm -rf $S/chk
}

case "${1:-}" in
check)
    check_srv; echo "server data/dbc ok"
    check_a; echo "patch-enUS-A ok ($(cat $P/patch-enUS-A.version))"
    [ -f $S/out/489.djs ] && echo "489.djs staged ($(stat -c %s $S/out/489.djs) bytes)"
    ;;
dbc)
    check_srv
    for f in $FILES; do
        [ "$(md5 $D/$f.dbc)" = "$(md5 $S/out_srv/$f.dbc)" ] && continue
        cp -p $D/$f.dbc $D/$f.dbc.bak-$TAG
        cp $S/out_srv/$f.dbc $D/$f.dbc.new && mv $D/$f.dbc.new $D/$f.dbc
    done
    for f in $FILES; do [ "$(md5 $D/$f.dbc)" = "$(md5 $S/out_srv/$f.dbc)" ] || die "install $f"; done
    mkdir -p $DATA/doublejump
    cp $S/out/489.djs $DATA/doublejump/489.djs.new && mv $DATA/doublejump/489.djs.new $DATA/doublejump/489.djs
    echo "Centurion data/dbc + doublejump/489.djs installed (takes effect at the next worldserver restart)"
    ;;
patch)
    check_a
    W=$S/pack; rm -rf $W; mkdir -p $W/stage/DBFilesClient $W/verify; cd $W
    unzip -q $P/patch-enUS-A.zip
    M=patch-enUS-A.MPQ
    for f in $FILES; do
        smpq -d $M DBFilesClient/$f.dbc >/dev/null 2>&1 || true
        cp $S/out_a/$f.dbc stage/DBFilesClient/$f.dbc
    done
    (cd stage && smpq -a -f ../$M DBFilesClient/Spell.dbc DBFilesClient/Talent.dbc)
    [ "$(od -An -tu2 -j12 -N2 $M | tr -d ' ')" = "0" ] || die "formatVersion changed"
    for f in $FILES; do
        (cd verify && smpq -x ../$M DBFilesClient/$f.dbc >/dev/null)
        [ "$(md5 verify/DBFilesClient/$f.dbc)" = "$(md5 $S/out_a/$f.dbc)" ] || die "readback $f"
    done
    zip -q patch-enUS-A.zip.new $M
    old=$(cat $P/patch-enUS-A.version)
    new=$(python3 -c "import sys; a,b=sys.argv[1].split('.'); print('%s.%05d' % (a, int(b)+1))" "$old")
    cp -p $P/patch-enUS-A.zip $P/patch-enUS-A.zip.bak-$TAG-$old
    cp -p $P/patch-enUS-A.version $P/patch-enUS-A.version.bak-$TAG-$old
    cp patch-enUS-A.zip.new $P/patch-enUS-A.zip.tmp && mv $P/patch-enUS-A.zip.tmp $P/patch-enUS-A.zip
    printf '%s' "$new" > $P/patch-enUS-A.version
    rm -rf $W/http; mkdir $W/http; cd $W/http
    curl -s -o a.zip http://127.0.0.1/downloads/patches/patch-enUS-A.zip; unzip -q a.zip
    for f in $FILES; do
        smpq -x $M DBFilesClient/$f.dbc >/dev/null
        [ "$(md5 DBFilesClient/$f.dbc)" = "$(md5 $S/out_a/$f.dbc)" ] || die "HTTP readback $f"
    done
    cd $S; rm -rf $W
    echo "patch-enUS-A $old -> $new published, HTTP readback ok"
    ;;
world)
    mysql $C centurionworld < $S/world.sql
    mysql $C -N -B -e "SELECT * FROM centurionworld.spell_linked_spell WHERE spell_trigger = 81540"
    ;;
web)
    mysql $C dbc < $S/talent_lplus_new.sql
    echo "talent_lplus rows: $(mysql $C -N -B -e 'SELECT COUNT(*) FROM dbc.talent_lplus')"
    cd /home/brokilodeluxe/talentsync && python3 talent_spell_sync.py --apply | tail -5
    cd $S && python3 notes.py apply live
    ;;
*)
    sed -n 2,12p "$0"; exit 1 ;;
esac
