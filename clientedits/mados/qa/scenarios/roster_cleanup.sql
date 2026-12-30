DELETE FROM centuriondevcharacters.character_pet WHERE owner BETWEEN 990001 AND 990014;
DELETE FROM centuriondevcharacters.character_body_shape WHERE guid BETWEEN 990001 AND 990014;
DELETE FROM centuriondevcharacters.characters WHERE guid BETWEEN 990001 AND 990014;
UPDATE centuriondevcharacters.characters SET account = 440 WHERE account = 1000440;
SELECT guid, account, name FROM centuriondevcharacters.characters WHERE account IN (440, 1000440, 1000441);
