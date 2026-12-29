-- Forever 1.60.1.71619 with hotfixes. Enchanting (333), permanent enchants (53).
-- Run once on eternityworld with the matching npc_ety_landers script.
START TRANSACTION;
SELECT IF(DATABASE()='eternityworld', 1, (SELECT 1 UNION SELECT 2)) AS eternity_only;

-- Enchant 2H Weapon - Strength has a formula but no ItemSparse scroll.
-- Reserve an unused scroll record already in both copies of Item.dbc.
INSERT INTO item_template
    (entry,class,subclass,name,displayid,Quality,Flags,ItemLevel,RequiredLevel,
     stackable,delay,spellid_1,spelltrigger_1,spellcharges_1,Material)
VALUES
    (100547,0,6,'Enchant 2H Weapon - Strength',811,1,268435520,1,1,20,0,1248668,0,-1,8);

-- Keep the repair flag, existing kits and arcanums, and each mode's currency.
SELECT IF(COUNT(*)=2, 1, (SELECT 1 UNION SELECT 2)) AS both_landers
FROM creature_template
WHERE entry IN (920093,921093) AND (npcflag & 128)<>0 AND ScriptName='' AND AIName='';

UPDATE creature_template SET npcflag=npcflag | 1, ScriptName='npc_ety_landers'
WHERE entry IN (920093,921093);

-- 273603 has no Forever item. The other 177 contiguous entries plus Lotus
-- Claw and Speed are the native scrolls. Share consumables between modes.
INSERT INTO npc_vendor (entry,slot,item,maxcount,incrtime,ExtendedCost,VerifiedBuild)
SELECT t.entry, 100 + ROW_NUMBER() OVER (PARTITION BY t.entry ORDER BY i.name,i.entry),
       i.entry, 0, 0, IF(t.entry=920093,4,3004), 0
FROM creature_template t CROSS JOIN item_template i
WHERE t.entry IN (920093,921093)
  AND ((i.entry BETWEEN 273458 AND 273635 AND i.entry<>273603) OR i.entry IN (100547,274426,289559))
  AND i.class=0 AND i.subclass=6 AND i.spellid_1>0 AND i.spelltrigger_1=0 AND i.spellcharges_1=-1
  AND (i.Flags & 268435456)<>0 AND i.RequiredSkill=0 AND i.RequiredSpell=0 AND i.BuyPrice=0
  AND i.AllowableClass=-1 AND i.AllowableRace=-1 AND (i.FlagsExtra & 3)=0;
SELECT IF(ROW_COUNT()=360, 1, (SELECT 1 UNION SELECT 2)) AS all_scrolls;
COMMIT;
