-- What make_items.py takes looks, speeds and prices from: mysql --batch --raw -N <world database> < stock_items.sql > stock.tsv
SELECT entry,class,subclass,InventoryType,Quality,ItemLevel,RequiredLevel,displayid,armor,block,MaxDurability,Material,sheath,SoundOverrideSubclass,dmg_min1,dmg_max1,delay,SellPrice,ammo_type,RangedModRange,REPLACE(name,'\t',' ')
FROM item_template WHERE entry<24000 AND class IN (2,4) AND Quality BETWEEN 1 AND 4 AND displayid>0 AND ItemLevel BETWEEN 1 AND 92 AND InventoryType>0 AND InventoryType NOT IN (4,19)
AND name NOT LIKE '%test%' AND name NOT LIKE '%deprecated%' AND name NOT LIKE 'Monster -%' AND name NOT LIKE '%OLD%' AND name NOT LIKE '%QA%' AND name NOT LIKE '%[PH]%' AND name NOT LIKE '%DEP %' AND name NOT LIKE '%Unused%';
