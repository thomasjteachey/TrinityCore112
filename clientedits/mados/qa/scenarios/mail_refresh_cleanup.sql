-- After mail_refresh.lua (once the character is offline).
DELETE m FROM centuriondevcharacters.mail m
JOIN centuriondevcharacters.characters c ON c.guid = m.receiver
WHERE c.name = 'Madosprobe' AND m.subject = 'QA mail refresh';
