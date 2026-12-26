-- Madosprobe for body_shape.lua: an orc woman. body_shape_male.sql makes him the orc man again.
USE centuriondevcharacters;
UPDATE characters SET gender = 1, hairStyle = 0, hairColor = 2, health = 99999 WHERE name = 'Madosprobe' AND online = 0;
SELECT gender, online FROM characters WHERE name = 'Madosprobe';
