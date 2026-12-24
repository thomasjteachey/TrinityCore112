-- Furious Howl ranks 1-4 (24604, 24605, 24603, 24597): "Party members within 15 yards".
-- The stock script keeps it to the wolf and its master, which is the text of the later
-- ranks in the same chain only.
DELETE FROM `spell_script_names` WHERE `spell_id` IN (-24604, 64494, 64495) AND `ScriptName` = 'spell_hun_target_only_pet_and_owner';
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(64494, 'spell_hun_target_only_pet_and_owner'),
(64495, 'spell_hun_target_only_pet_and_owner');
