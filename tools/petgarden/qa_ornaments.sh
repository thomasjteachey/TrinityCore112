#!/bin/bash
# qa_ornaments.sh <log>   for rts-qa.ps1 -Drive: every character of the private test realm has found everything there is, so a client can look at it.
"$(dirname "$0")/../tanaris/realm/rts.sh" sql characters > "$1" 2>&1 <<< "REPLACE INTO pet_garden (guid, fruit0, fruit1, fruit2, fruit3, fruit4, picked0, picked1, picked2, picked3, picked4, prize_day, ornaments) SELECT guid, 5, 5, 5, 5, 5, 0, 0, 0, 0, 0, 0, 4095 FROM characters;"
