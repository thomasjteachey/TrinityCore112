-- Eternity only. Run after eternity_landers.sql, then use .reload npc_vendor.
-- Limit both vendors to the best rank per effect and equipment target.
-- Compare actual bonuses, not names. Living Stats includes Greater Stats,
-- Grand Crusader supersedes Crusader, and both +9 Agility bracer scrolls
-- apply enchant 7656. Keep general weapon options usable on one-handers.
CREATE TEMPORARY TABLE landers_60 (item INT UNSIGNED PRIMARY KEY);
INSERT INTO landers_60 (item) VALUES
    -- Boots
    (273555), (273556), (273557), (289559),
    -- Bracers
    (273546), (273547), (273548), (273574), (273575), (273606), (273620), (273625), (273626),
    -- Chest
    (273559), (273560), (273591), (273593), (273635),
    -- Cloak
    (273488), (273551), (273552), (273584), (273585), (273586), (273587), (273588), (273604),
    -- Gloves
    (273495), (273524), (273527), (273543), (273544), (273578), (273579), (273580), (273581), (273582), (273583), (273594), (273595), (273619), (273623), (273624), (274426),
    -- Necklace
    (273630), (273631), (273632), (273633), (273634),
    -- Shield
    (273484), (273513), (273536), (273553), (273592), (273602), (273605),
    -- Off-hand
    (273598), (273599), (273600),
    -- Weapon
    (273506), (273507), (273531), (273533), (273561), (273563), (273564), (273565), (273570), (273571), (273572), (273573), (273576), (273577), (273590), (273607), (273609), (273627), (273628), (273629),
    -- Two-handed weapon
    (273562), (273589), (273601), (273608), (273610), (273622), (100547);

START TRANSACTION;
SELECT IF(DATABASE()='eternityworld', 1, (SELECT 1 UNION SELECT 2)) AS eternity_only;
-- Require every retained offer at the correct price before trimming stock.
SELECT IF(COUNT(*)=172 AND COUNT(DISTINCT v.entry,v.item)=172, 1, (SELECT 1 UNION SELECT 2)) AS both_menus
FROM npc_vendor v JOIN landers_60 l ON l.item=v.item
WHERE (v.entry=920093 AND v.ExtendedCost=4) OR (v.entry=921093 AND v.ExtendedCost=3004);

DELETE v FROM npc_vendor v LEFT JOIN landers_60 l ON l.item=v.item
WHERE v.entry IN (920093,921093) AND l.item IS NULL
  AND v.item BETWEEN 273458 AND 273635 AND v.item<>273603
  AND v.ExtendedCost=IF(v.entry=920093,4,3004);
SELECT ROW_COUNT() AS removed_offers;
COMMIT;
DROP TEMPORARY TABLE landers_60;
