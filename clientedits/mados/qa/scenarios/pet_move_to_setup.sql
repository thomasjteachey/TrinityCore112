-- Madoshunt for pet_move_to.lua: a passive spider out at login, its saved bar in the old
-- layout (Attack, Follow, Stay). pet_move_to_cleanup.sql takes the pet away again.
DELETE FROM centuriondevcharacters.character_pet WHERE id = 3999001;
INSERT INTO centuriondevcharacters.character_pet
    (id, entry, owner, modelid, CreatedBySpell, PetType, level, exp, Reactstate, name, renamed, slot,
     curhealth, curmana, curhappiness, savetime, abdata)
SELECT 3999001, 2350, guid, 1989, 13481, 1, 60, 0, 0, 'Qaspider', 1, 0,
       2000, 0, 1050000, UNIX_TIMESTAMP(), '7 2 7 1 7 0 129 17256 193 14917 1 0 1 0 6 2 6 1 6 0 '
FROM centuriondevcharacters.characters WHERE name = 'Madoshunt' AND online = 0;
