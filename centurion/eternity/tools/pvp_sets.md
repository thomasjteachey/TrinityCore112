# Eternity PvP sets

The 15 Premier armor families each have rare and epic versions. Within a tier,
the two faction appearances use the same six bonus slots. The Alliance ID is the
shared item_template.itemset key. Both original ItemSet.dbc rows keep their six
representative items so the outfit tool can still select the original looks.
Mados matches other items with that key by equipment slot and displays the
equipped name. Listing all 12 appearances in one DBC row would show 6/12.

## Staging and verification

Run from the Eternity tools directory on the realm host. Keep one_time_pvp_gear.py
beside stage_pvp_sets.py for its catalog. Do not run the one-time outfit change.
Extract Item.dbc and ItemSet.dbc from the current published eternity.zip inner
MPQ into a scratch directory. Record the package checksum and confirm that
eternity-world.MPQ does not override either table.

```sh
python3 stage_pvp_sets.py "$extracted" "$stage"
python3 qa/check_pvp_sets.py "$extracted" "$stage"
```

Use a new output directory. The scripts read Eternity's server DBCs and rehearse
on session-local MySQL tables. The output includes a guarded SQL transaction,
server DBCs and client DBCs. Each Item.dbc retains its own unrelated rows.
The 920xxx tournament and 921xxx world vendors keep their separate prices.
Existing items retain their IDs. Only missing tournament copies get new IDs.

## Release checks

Deployment requires explicit approval. Check the integrated revision and repeat
staging if the source tables, vendor inventory or published packages changed.
Back up the world item_template, item_tournament_link, npc_vendor and version
tables, both server DBCs and the published client package. Update a private copy
of eternity.MPQ with client/DBFilesClient, extract both files again and compare
bytes. Run publish-mados-patch.py with --check-only before publishing.

Coordinate the server data change and package update in the same offline window.
With Eternity stopped, run eternity.sql once against eternityworld using mysql
in batch mode without --force. Check all nine guards. Install the two server
files from server/ and publish only the validated Eternity package after
rechecking the source checksum. The SQL increments the item cache version.
Restore the matching backups together if rollback is needed.

After restart and launcher sync, check both boot options at Slahtz. Five epic
Marshal pieces plus Centurion's Shadowhide Treads should show 6/6 and grant
spell 14049. Swap to the Knight-Champion boots and confirm the bonus stays.
Remove one piece and confirm the bonus drops. A rare piece must not complete
the epic set.
