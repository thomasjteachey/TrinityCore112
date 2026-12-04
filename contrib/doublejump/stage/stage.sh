#!/bin/bash
# Wyvern's Leap staging (Survival alternate capstone + double jump), 2026-12-04.
# Builds Spell.dbc + Talent.dbc for the Centurion server and patch-enUS-A. Changes nothing live
# except the helper.spMakeLPlusTalents proc text (one INSERT block, scratch id 2113), like the
# other alternates; dbc.talent_lplus is restored afterwards.
# Stacks on the Manhandle staging (~/manhandle-20261204) while that one is not live yet, so
# both can go live in one restart (Manhandle's golive first, then this one).
set -euo pipefail
S=~/doublejump-20261204; D=~/wow/servers/tc-centurion/data/dbc; P=/var/www/html/downloads/patches
MH=~/manhandle-20261204; C="--defaults-file=/home/brokilodeluxe/itemforge/my.cnf"; G=~/wow/tools/dbcgen
md5() { md5sum "$1" | cut -d' ' -f1; }
cd $S; rm -rf base out_srv out_a gen_before gen_after; mkdir -p base/srv base/a out_srv out_a gen_before gen_after
cp -p $D/Spell.dbc $D/Talent.dbc base/srv/
T=$(mktemp -d); (cd $T && unzip -q $P/patch-enUS-A.zip && for f in Spell Talent; do smpq -x patch-enUS-A.MPQ DBFilesClient/$f.dbc >/dev/null; done; cp DBFilesClient/Spell.dbc DBFilesClient/Talent.dbc $S/base/a/); rm -rf $T
cat $P/patch-enUS-A.version > base/a.version

SRC_SRV=$S/base/srv; SRC_A=$S/base/a; MODE=live
if [ -f $MH/out_srv/Spell.dbc ] && [ "$(md5 $D/Spell.dbc)" = "$(md5 $MH/base/srv/Spell.dbc)" ]; then
    [ "$(md5 base/a/Spell.dbc)" = "$(md5 $MH/base/a/Spell.dbc)" ] || { echo "ABORT: Manhandle is staged but patch A moved since - restage Manhandle first"; exit 1; }
    SRC_SRV=$MH/out_srv; SRC_A=$MH/out_a; MODE=stacked-on-manhandle
fi
echo "mode: $MODE"
{ echo "$MODE"; for f in Spell Talent; do echo "srv $f $(md5 $SRC_SRV/$f.dbc)"; echo "a $f $(md5 $SRC_A/$f.dbc)"; done; } > sources

python3 build.py $SRC_SRV/Spell.dbc out_srv
python3 build.py $SRC_A/Spell.dbc out_a

# Talent.dbc through the proc (never by hand: the client wants each tab contiguous).
mysqldump $C --routines --no-create-info --no-data --skip-triggers --skip-opt helper > helper_routines_bak.sql
mysqldump $C dbc talent_lplus > talent_lplus_bak.sql
mysql $C -e "CALL helper.spMakeLPlusTalents()"
(cd $G && python3 dbcgen.py --no-copy --out $S/gen_before Talent >/dev/null)
if python3 proc.py; then
    [ "$(md5 gen_before/Talent.dbc)" = "$(md5 $SRC_SRV/Talent.dbc)" ] || { mysql $C dbc < talent_lplus_bak.sql; echo "ABORT: the proc does not reproduce the source Talent.dbc"; exit 1; }
    mysql $C --comments < proc_new.sql
    mysql $C -e "CALL helper.spMakeLPlusTalents()"
else
    echo "(proc already carries Wyvern's Leap - regenerating as is)"
fi
(cd $G && python3 dbcgen.py --no-copy --out $S/gen_after Talent >/dev/null)
mysqldump $C dbc talent_lplus > talent_lplus_new.sql
mysql $C dbc < talent_lplus_bak.sql
echo "talent_lplus restored: $(mysql $C -N -B -e 'SELECT COUNT(*) FROM dbc.talent_lplus') rows"

python3 - <<'PY'
import sys
sys.path.insert(0, '/home/brokilodeluxe/caps-20261204')
from dbcread import DBC
t = DBC('gen_after/Talent.dbc')
sp = DBC('out_srv/Spell.dbc').byid
missing = sorted({r[k] for r in t.recs for k in range(4, 13) if r[k] and r[k] not in sp})
assert not missing, 'talent spells missing from the staged Spell.dbc (go live with their owner first): %s' % missing
ws = [r for r in t.recs if r[4] == 19386]
wl = [r for r in t.recs if r[4] == 81540]
assert len(ws) == 1 and len(wl) == 1, (len(ws), len(wl))
a, b = ws[0], wl[0]
assert (a[1], a[2], a[3], a[13], a[16]) == (b[1], b[2], b[3], b[13], b[16]), (a[:20], b[:20])
print('Wyvern Sting', a[:5], "Wyvern's Leap", b[:5], 'prereq', b[13], 'rank', b[16])
t.write('out_srv/Talent.dbc')
n = 0
for r in t.recs:
    for k in range(4, 13):
        if r[k] == 26573:
            r[k] = 90526; n += 1
assert n == 1, n
t.write('out_a/Talent.dbc')
print('client Talent: 26573 -> 90526 swaps', n)
PY
md5sum base/srv/* base/a/* out_srv/* out_a/* | sort -k2
