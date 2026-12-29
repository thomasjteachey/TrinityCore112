-- Retire the outfitter independently of vendor stock and player inventories.
START TRANSACTION;
DELETE c FROM creature c JOIN creature_template t ON t.entry=c.id
WHERE DATABASE()='eternityworld' AND c.guid=920215 AND c.id=920215 AND t.ScriptName='npc_ety_outfitter';
DELETE FROM creature_template WHERE DATABASE()='eternityworld' AND entry=920215 AND ScriptName='npc_ety_outfitter'
    AND NOT EXISTS (SELECT 1 FROM creature WHERE id=920215);
COMMIT;
