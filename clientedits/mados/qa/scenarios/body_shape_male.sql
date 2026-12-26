-- Madosprobe as he always is, an orc man: for body_shape.lua's second run, and the cleanup after its first.
USE centuriondevcharacters;
UPDATE characters SET gender = 0, hairStyle = 0, hairColor = 0, health = 99999 WHERE name = 'Madosprobe' AND online = 0;
SELECT gender, online FROM characters WHERE name = 'Madosprobe';
