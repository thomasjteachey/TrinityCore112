-- Third talent spec: the page a player with two specs reads above the purchase row. The server
-- shows it in place of 14391, the dual spec page (NPC_TEXT_THIRD_SPEC_INFO in SharedDefines.h).
DELETE FROM `npc_text` WHERE `ID` = 914391;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(914391,
 'A Third Specialization allows you to keep three active Class Specialization, Talent, and Glyph sets and easily switch between them.\nYou also will have separate glyph panes and action bars for each set.\nSwitching between the sets cannot be done while in combat and will consume your available resources.',
 'A Third Specialization allows you to keep three active Class Specialization, Talent, and Glyph sets and easily switch between them.\nYou also will have separate glyph panes and action bars for each set.\nSwitching between the sets cannot be done while in combat and will consume your available resources.',
 0, 0, 100);
