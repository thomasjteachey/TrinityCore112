-- mail_refresh.lua: Madosprobe has no mail, but for one letter that is delivered in 110 seconds.
-- The id lies well above the running server's own next ones.
DELETE m FROM centuriondevcharacters.mail m
JOIN centuriondevcharacters.characters c ON c.guid = m.receiver
WHERE c.name = 'Madosprobe' AND m.subject = 'QA mail refresh';
INSERT INTO centuriondevcharacters.mail (id, messageType, stationery, mailTemplateId, sender, receiver, subject, body, has_items, expire_time, deliver_time, money, cod, checked)
SELECT (SELECT MAX(id) FROM centuriondevcharacters.mail) + 5000, 0, 41, 0, s.guid, c.guid, 'QA mail refresh', 'Delivered while the mailbox stood open.', 0,
    UNIX_TIMESTAMP() + 3 * 86400, UNIX_TIMESTAMP() + 110, 0, 0, 0
FROM centuriondevcharacters.characters c JOIN centuriondevcharacters.characters s ON s.name = 'Madoshunt'
WHERE c.name = 'Madosprobe' AND c.online = 0;
