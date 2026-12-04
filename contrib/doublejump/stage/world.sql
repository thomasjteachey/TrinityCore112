-- Wyvern's Leap: the passive talent aura carries the hidden marker the client DLL looks for.
DELETE FROM spell_linked_spell WHERE spell_trigger = 81540 AND spell_effect = 81541;
INSERT INTO spell_linked_spell (spell_trigger, spell_effect, type, comment)
VALUES (81540, 81541, 2, 'Wyvern''s Leap - double jump marker (client-tweaks DoubleJump)');
