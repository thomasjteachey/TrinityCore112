-- Sapphiron's Icebolt (28522): the AuraScript that raises the block of ice under each
-- frozen player and removes it again. Its row went when spell_sapphiron_icebolt_40, which
-- only sets the 40-player damage, took its place, so there was nothing to hide behind and
-- the first Frost Breath killed the raid. A spell can carry both; the _40 row stays.
DELETE FROM `spell_script_names` WHERE `spell_id` = 28522 AND `ScriptName` = 'spell_sapphiron_icebolt';
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(28522, 'spell_sapphiron_icebolt');
