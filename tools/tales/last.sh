#!/bin/bash
# last.sh <kept build>: the last round. Stops the realm whatever happens.
S=$HOME/wow/tools/tales-setup; K=$HOME/wow/tools/tanaris-setup/build/kept; B=$HOME/wow/servers/tc-talestest/bin; R=$S/testrealm.sh
until [ -f $K/$1 ]; do sleep 2; done
cp $K/$1 $B/worldserver.new && mv -f $B/worldserver.new $B/worldserver && cp $K/$1.commit $B/commit || exit 1
echo "REPLACE INTO character_tales_chapter SELECT * FROM (SELECT c.guid,'gentleman' t,(SELECT b.guid FROM characters b WHERE b.online=1 AND b.guid<>c.guid AND b.class<>11 AND (b.race IN (1,3,4,7,11))=(c.race IN (1,3,4,7,11)) AND b.level BETWEEN c.level-2 AND c.level+4 ORDER BY RAND() LIMIT 1) b,2 n,UNIX_TIMESTAMP() at FROM characters c WHERE c.online=1 AND c.level BETWEEN 18 AND 55) x WHERE b IS NOT NULL" | $R sql characters
$R start 3300 2>&1 | tail -2; trap '$R stop' EXIT; sleep 22
timeout 240 python3 $S/drive.py gentleman.last; cp $S/result.txt $S/last-gentleman.txt
timeout 240 python3 $S/aside.py near 'bows!' 'puddle!' 'eulogy!' 'droids!' 'sneak!'; cp $S/asides-result.txt $S/asides-struck.txt
