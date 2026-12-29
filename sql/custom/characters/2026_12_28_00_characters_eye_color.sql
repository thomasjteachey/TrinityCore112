-- Zero is implicit and follows the legacy face/skin conversion.
CREATE TABLE IF NOT EXISTS character_eye_color (
    guid INT UNSIGNED NOT NULL,
    color TINYINT UNSIGNED NOT NULL,
    PRIMARY KEY (guid)
) ENGINE=InnoDB;
