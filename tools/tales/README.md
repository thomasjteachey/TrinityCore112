# Testing the tales without a client

Runs on the server, next to a private realm (`tc-talestest`, databases `talestest_*`) that players cannot see. Installed in
`~/wow/tools/tales-setup/`; the worldserver comes from `tools/tanaris/realm/rts.sh build <commit>` (kept in `tanaris-setup/build/kept`).
Only one test realm runs at a time.

- `testrealm.sh create|world|chars|start|stop|status|cmd|sql`: the realm.
- `drive.py [tale | tale.variant ...]`: plays the strangers to bot stand-ins, answers, strikes, and checks lines, costume and the clean-up.
- `aside.py near|far [name | name! ...]`: the same for the background scenes. `far` lands the cast the way live does.
- `zone_scenes.py [scene | zone ...]`: the scenes that only happen in one zone (language: `ZONES.md`), up to 24 at once, questions
  answered yes and then no. Needs `zone_scenes.json`: `zones.py --json facts.json.gz` on the PC. `zr.sh <build> <label> [scene ...]`
  waits for the test-realm slot, plays them and stops the realm.
- `zones.py facts.json.gz items.txt`: checks their text and data on the PC; `facts.py` makes the facts file on the server.
- `sky.py [tale ...]`, `skies.sh`: whether each tale's sky, music and look comes on when it should, and off again.
- `adventures.py [--check]`: writes the SQL of the four adventures and the odd gear (quests 306500-306511, what they count, what stands
  about, and the things to wear). Without it in the world database the adventures stay switched off.
- `adventures_drive.py [slow] [hunt | hunt.mud | ...]`: plays the adventures to every ending, ten stand-ins at once (`AT_ONCE`), and says
  at the end which lines nobody ever said. `PEACE=1`: with their War Mode off. Speech is three times as fast without `slow`.
- `adv.sh <build> <label> <command>`: waits for that build and for the one test-realm slot, runs the command on `tc-talestest_adv`
  (`~/wow/tools/adventures/`), and always stops the realm.
- `odd_gear.py [minutes]`: dresses world bots in the odd gear and counts what it does while they go about their day. Needs
  `Logger.scripts.oddgear = 2,Console Server`.
- `gift_fight.sh [stand-in] [tale]`: from the PC, on the War for Tanaris test realm (`tc-rtstest`): a fight won brings the keepsake, and
  money for whoever has it already. `keepsakes.py` makes the rows they come from.
- `r2.sh`, `last.sh <build>`: start the realm, play, always stop it.

Stand-ins are strong and held in place, so a fight against them may never end: not a fault of the tale.
