-- Eternity's world Arthas accepts the last quest but lacks its starter row.
-- Apply once before startup or use .reload creature_queststarter afterwards.
-- Keep normal quest progression available with either FreeGear setting.
INSERT INTO creature_queststarter (id, quest)
SELECT e.id, e.quest
FROM creature_questender e
JOIN quest_template q ON q.ID = e.quest
JOIN creature_template c ON c.entry = e.id
LEFT JOIN creature_queststarter s ON s.id = e.id AND s.quest = e.quest
WHERE DATABASE() = 'eternityworld' AND e.id = 921168 AND e.quest = 60006
  AND q.RequiredItemId1 = 40752 AND (c.npcflag & 2) <> 0
  AND s.id IS NULL;
