#!/bin/bash
# qa_farm.sh <log>   for rts-qa.ps1 -Drive: the pets of the test character are well trained, so that they help in the field, but for Stamina, which wheat raises.
"$(dirname "$0")/../tanaris/realm/rts.sh" sql characters > "$1" 2>&1 <<< "REPLACE INTO pet_garden_pet (guid, pet, run, swim, fly, power, stamina, races, wins, wish, race_rank, battle_rank) SELECT c.guid, s.entry, 100, 100, 100, 100, 0, 0, 0, 0, 0, 0 FROM characters c JOIN rtstest_world.pet_garden_species s WHERE c.name = 'Madosprobe';"
