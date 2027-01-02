-- For part 12 of the client scenario (qa_run.ps1 -Chars): a garden of before 2027-01-02, and in it a cat that has learned enough to grow three times.
CREATE TABLE pet_garden_pet (guid INT UNSIGNED NOT NULL, pet INT UNSIGNED NOT NULL, run TINYINT UNSIGNED NOT NULL, swim TINYINT UNSIGNED NOT NULL, fly TINYINT UNSIGNED NOT NULL,
    power TINYINT UNSIGNED NOT NULL, stamina TINYINT UNSIGNED NOT NULL, races SMALLINT UNSIGNED NOT NULL, wins SMALLINT UNSIGNED NOT NULL, wish TINYINT UNSIGNED NOT NULL,
    race_rank TINYINT UNSIGNED NOT NULL, battle_rank TINYINT UNSIGNED NOT NULL, PRIMARY KEY (guid, pet)) ENGINE=InnoDB;
INSERT INTO pet_garden_pet SELECT guid, 7385, 100, 100, 100, 100, 0, 0, 0, 0, 0, 0 FROM characters WHERE account = 440;
