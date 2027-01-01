#!/bin/bash
# last.sh <kept build>: the last round. Stops the realm whatever happens.
S=$HOME/wow/tools/tales-setup; K=$HOME/wow/tools/tanaris-setup/build/kept; B=$HOME/wow/servers/tc-talestest/bin; R=$S/testrealm.sh
until [ -f $K/$1 ]; do sleep 2; done
cp $K/$1 $B/worldserver.new && mv -f $B/worldserver.new $B/worldserver && cp $K/$1.commit $B/commit || exit 1
echo "REPLACE INTO character_tales_chapter SELECT c.guid,'gentleman',(SELECT MIN(guid) FROM characters),2,UNIX_TIMESTAMP() FROM characters c WHERE c.level BETWEEN 18 AND 55" | $R sql characters
$R start 3300 2>&1 | tail -2; trap '$R stop' EXIT; sleep 22
LIMIT=400
timeout $LIMIT python3 $S/aside.py near ring cult 'bows!' 'sneak!' 'puddle!' 'blade!' 'eulogy!' 'droids!' horse rabbit; cp $S/asides-result.txt $S/asides-near.txt
timeout 300 python3 $S/drive.py gentleman.last
timeout $LIMIT python3 $S/aside.py far speech ring droids search puddle dance scary coconuts; cp $S/asides-result.txt $S/asides-far.txt
