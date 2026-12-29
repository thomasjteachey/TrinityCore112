-- Eternity only. Both characters see a single quartermaster beside the outfitter.
-- Use the existing tournament twins where available. High Warlord items have
-- one shared entry, like the Greater Insignias. No new item IDs or DBC changes.
START TRANSACTION;
SELECT IF(DATABASE()='eternityworld', 1, (SELECT 1 UNION SELECT 2)) AS eternity_only;

INSERT INTO creature_template
    (entry,modelid1,name,subname,minlevel,maxlevel,faction,npcflag,unit_flags,unit_class,type)
VALUES
    (920216,1287,'Rika Steelhand','Premier Rank 14 Weapons',60,60,35,128,512,1,7),
    (921216,1287,'Rika Steelhand','Premier Rank 14 Weapons',60,60,35,128,512,1,7);
INSERT INTO creature
    (guid,id,map,spawnMask,phaseMask,position_x,position_y,position_z,orientation,spawntimesecs,curhealth)
VALUES
    (920216,920216,0,1,65536,-13239.0,216.3,31.55,4.95,300,4497),
    (921216,921216,0,1,131072,-13239.0,216.3,31.55,4.95,300,4497);

INSERT INTO npc_vendor (entry,slot,item,maxcount,incrtime,ExtendedCost,VerifiedBuild)
SELECT t.entry, 0, i.entry, 0, 0, 0, 0
FROM creature_template t
JOIN item_template w ON (w.name LIKE 'Premier Grand Marshal''s %' OR w.name LIKE 'Premier High Warlord''s %')
LEFT JOIN item_tournament_link l ON l.world_entry=w.entry
LEFT JOIN item_tournament_link twin ON twin.tournament_entry=w.entry
JOIN item_template i ON i.entry=IF(t.entry=920216,COALESCE(l.tournament_entry,w.entry),w.entry)
WHERE t.entry IN (920216,921216) AND twin.tournament_entry IS NULL
    AND w.ItemLevel=68 AND (w.class=2 OR w.InventoryType IN (14,23))
    AND i.BuyPrice=0 AND i.RequiredLevel<=60 AND i.RequiredHonorRank=0 AND i.RequiredReputationFaction=0
    AND i.RequiredSkill=0 AND i.RequiredSpell=0 AND i.AllowableRace=-1 AND (i.FlagsExtra & 3)=0;

SELECT IF(ROW_COUNT()=88, 1, (SELECT 1 UNION SELECT 2)) AS both_arsenals;
COMMIT;
