-- Uldaman, Altar of Archaedas (133234): using it is what wakes him, and only this script
-- does that. The row had none, so the last boss stayed asleep and could not be attacked.
UPDATE `gameobject_template` SET `ScriptName` = 'go_altar_of_archaedas' WHERE `entry` = 133234;
