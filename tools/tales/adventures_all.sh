#!/bin/bash
# all.sh: everything there is to see of the adventures in one start of the realm (adv.sh runs it)
cd "$HOME/wow/tools/adventures"
echo "--- at war"; ADV_OUT=_war AT_ONCE=10 python3 -u adventures_drive.py
echo "--- gear"; python3 -u odd_gear.py 3
echo "--- at peace"; ADV_OUT=_peace PEACE=1 AT_ONCE=10 python3 -u adventures_drive.py
echo "--- as slow as it is"; ADV_OUT=_slow AT_ONCE=4 python3 -u adventures_drive.py slow hunt.mud family.word machine.early witness.right
