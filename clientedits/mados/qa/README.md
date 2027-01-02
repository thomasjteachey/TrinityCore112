# Mados self-test harness

Runs a Mados client (WowClient64.exe) unattended on CenturionDev, plays a scripted scenario in the
world, takes screenshots and quits, so a rendering bug can be reproduced and a fix checked
without anyone playing.

## Pieces

- **Client build**: the exe must be built with `-DMADOS_DEV_CLIENT_AUTOMATION=ON` (centurion-mados,
  `WoW/Source/Glue/DevClientAutomation.h`). It logs a `MADOSQA*` account into CenturionDev, creates
  or picks the character `Madosprobe` and enters the world. Release builds leave it OFF.
- **`make_qa_profile.ps1`**: builds the profile `C:\Projects\Gamedev\wow\clients\centurion-qa`. It
  links the game data (Data, HD, maps and so on) from the installed client and gives the profile
  its own WTF, Logs, Screenshots and AddOns. The window is 1600x900, screenshots are TGA, and
  baseMip is 0.
- **`addon/MadosSelfTest`**: runs `Scenario.lua` once the character is in the world. Steps:
  `wait`, `cvar`, `console`, `shot`, `zoom` (a negative value zooms in to first person), `run`,
  `hideui` and `quit`. It logs to chat and to SavedVariables `MadosSelfTestLog`.
- **`run_qa.ps1 -Exe <exe> -Scenario <scenarios\x.lua> [-Place 'x,y,z,o'] [-KeepConfig]`**:
  - Waits until Madosprobe is offline; the dev server keeps a character that quit online for
    about a minute.
  - Optionally moves the character (map 0) through `~/wq.sh` on the game box. This needs the
    Pageant key.
  - Starts the client through `Start-MadosDevBenchmark.ps1`, which pipes the DPAPI-stored
    password over stdin, so it is never printed.
  - Collects screenshots `01.tga…` and the logs into `<profile>\qa-runs\<time>-<scenario>\`.
- **`analyze_dark.py <run> <base a> <base b> <after…>`**:
  - Cuts the frame into 32 px tiles. Tiles that move between the two baseline shots (idle
    animation) are left out.
  - A tile went dark when its mean luma fell below 45% of the baseline.
  - The verdict is `DARKENED` when 3 or more tiles went dark. The script also writes
    `compare-*.png` images.

## Scenes

- Gurubashi tunnel facing the Tunnel Watcher (an NPC whose body the baseMip bug blackened):
  `-Place '-13235,201.5,31,0.23'`.

## baseMip black models (2026-12-23)

| Scenario | What it does | Verdict |
| --- | --- | --- |
| `basemip_live.lua` | `hdBaseMipLive 1`, the old live drop | DARKENED, 13 tiles |
| `basemip_fixed.lua` | the fix: kept for the next start | OK |
| `basemip_restart.lua` with `-KeepConfig` | saved baseMip 1 applied at startup, compared with a baseMip 0 baseline | OK |

## Swing timer and Auto Shot (2026-12-24)

`-Character Madoshunt` logs in an orc hunter (the client makes it on its first run:
`make_character.lua`); `-Map` goes with `-Place`; `-Sql <file>` runs a setup script on the dev
databases first. `MadosQASecure("lua")` (automation builds only) runs protected calls such as
`TargetUnit`, `InteractUnit` (a right-click) and the movement starts and stops.

The scene is the Expert's Training Dummy in the Undercity War Quarter (map 0, 1784.1 343.9 -62.3):
`-Place '1781.2,344.5,-62.2,6.09'` stands 3 yd in front of it, `'1770.4,346.6,-62.2,6.09'` 14 yd.
The platform ends in a canal some 20 yd to either side. The art comes from the Mados patch-R, so
the profile needs a `Data\patch-R.MPQ` that has `Interface\Centurion\SwingTimer\SwingTimer.tga`.

| Scenario | Character | What it checks |
| --- | --- | --- |
| `swing_timer.lua` | Madosprobe, 3 yd | swing events and the Main Hand bar, Edit Mode, the option boxes |
| `auto_shot.lua` | Madoshunt, 14 yd | right-click Auto Shot, the switch to Auto Attack in melee range and back, each option off |
| `auto_shot_clip.lua` with `-Sql scenarios\auto_shot_clip_setup.sql` | Madoshunt, 14 yd | measures how late a Multi-Shot, an Arcane Shot or a step makes the next Auto Shot |
| `shot_lines.lua` | Madoshunt, 14 yd | the Auto Shot and Multi-Shot lines on the Ranged bar |
| `shot_hold.lua` | Madoshunt, 14 yd | the Ranged bar waits at the Auto Shot line while moving and with Auto Shot off |

Measured on CenturionDev (weapon speed 2.5, swing 2.27): the next Auto Shot comes about 0.45 to
0.55 s after a step ends (the aim, 0.5 s scaled by ranged haste, plus the server's tick);
Multi-Shot's hidden cast takes 0.50 s. Before ffccf6228f a shot also held Auto Shot back until its
arrow landed (Multi-Shot started less than 1.42 s before the shot at 14 yd made it late, Arcane
Shot 0.8 s). With that fix a Multi-Shot is late only inside 0.97 s (its cast plus the aim, the
gold line) and an Arcane Shot only inside the aim itself, 0.5 s (any cast restarts the aim).

## Pet Move To order (2026-12-24)

`pet_move_to.lua` on the hunter: `-Character Madoshunt -Place '1768.9,343.5,-62.3,0' -Sql scenarios\pet_move_to_setup.sql`,
then run `scenarios\pet_move_to_cleanup.sql` through `~/wq.sh` so Madoshunt has no pet in the other scenarios.
It checks the bar (Attack, Follow, Move To, converted from a saved bar with Stay), the reticle, a refused
click past 100 yd, and that the pet walks to the spot and stays. The QA build's `PetMoveTo` takes arguments
for this: `true` starts the reticle as secure code, `'cancel'` drops it, `'hover', x, y, z` holds it on a
spot for a screenshot, and `x, y, z` also clicks that spot.

## Favorite mounts (2026-12-30)

`mount_favorites.lua` on Madosprobe: `-Map 1 -Place '-603,-4250,39,0' -Sql scenarios\mount_favorites_setup.sql`, then
`mount_favorites_relog.lua` with `-KeepConfig`, then run `scenarios\mount_favorites_cleanup.sql` through `~/wq.sh` once
Madosprobe is offline. The first run checks the right-click menu, the star, the favorites-first order and the Summon
Random Favorite Mount button in the stock and the Forever Pets & Mounts window, and the button dragged to an action bar.
The second checks that the favorite was saved and that `/randommount` uses it.

## Acrobatics on a mount (2026-12-31)

`mount_flip.lua` on Madosprobe, `-Place '-13204,275,21.9,0'`, about 80 s, no setup script (the test account is a GM on the
dev realm). It jumps on a wolf without the aura (no flips), then with it on a wolf, a kodo and a gryphon, always
running (a standing mount rears up instead of jumping), and checks that one jump in 256 (`MadosQAMountFlipOdds(n)` makes it one in n) turns the mount over, that each flip is finished on landing, and that
dismounting in the middle of one leaves the character upright. `MadosQAAnimation("player")` gives the turn (0 to 1) as
its fourth value. Pictures: the first flip on each mount.

## The world map in combat (2026-12-31)

`worldmap_combat.lua` on Madosprobe, `-Map 1 -Place '-7215.96,455.47,13.8,1.5'` (Southwind Village, Silithus), about 40 s, no
setup script (the test account is a GM on the dev realm). It taints the map's settings as any addon can, gets into a fight, opens
the map and changes between the quest list and the full map, and measures where the player and every graveyard stand on the map
art. On a client before centurion-mados 963a6a294 the art keeps its size while the markers change theirs, and the checks fail.

## Gamepad on a possessed unit (2026-12-27)

`pad_possessed.lua` on the hunter: `-Character Madoshunt -Map 1 -Place '-5588.8,-3752.2,-58.0,4.2' -Sql scenarios\pad_possessed_setup.sql`,
then run `scenarios\pad_possessed_cleanup.sql` through `~/wq.sh` once Madoshunt is offline. It checks that the left stick
steers Shadow Wraith and Eye of Kilrogg by the camera, that the wraith takes over a held stick, and that a vehicle
keeps the stock controls. The QA build's `MadosQAPad(leftX, leftY, rightX, rightY)` stands in for a pad (no window focus
needed), `MadosQAPad()` unplugs it, and `MadosQAPadState()` tells which unit is moved, its facing and the camera's.
With a pet out, Wraith Possession (89786) takes the pet instead of the wraith, so the scenario dismisses it first.

## The Goblin Workshop is solid (2026-12-27)

`tanaris_workshop.lua` on Madosprobe with `tanaris_workshop_drive.sh`: `-Map 1 -Place '-7100,-3770,9,0'
-Sql scenarios\tanaris_workshop_setup.sql -TimeoutSeconds 100`, then run `scenarios\tanaris_workshop_cleanup.sql`
through `~/wq.sh`. It builds a workshop on flat sand in a War for Tanaris, runs at its front wall, in through the gate
and sideways inside, and checks where the character stops. About 80 s. Without the shell's row in patch-W the character
comes out behind the building.

## Centurion options (2026-12-24)

`centurion_options.lua`, any character and place. It opens every page under Interface > Game >
Centurion and takes a screenshot of each. On each page it checks that the rows under Centurion are
in the list in order, that every control and text sits inside the 413 x 428 panel and none overlaps
another, and that each box, slider and drop-down shows its setting, changes it and puts it back (one
graphics pack is switched off and on again; the two Presets buttons are not pressed). It also checks
that the stock Interface > Combat box still drives `autoRangedCombat` and that the Edit Mode button
closes the options and opens Edit Mode. Pass: `OPT RESULT ... 0 failed` in `MadosSelfTestLog`; read the
`OPT WARN` lines (text that may be cut off) against the screenshots.

The headless half is `..\test_centurion_options.py <centurion-mados checkout> C:/Projects/Gamedev/wow`:
the real `Options.lua` against the stock `InterfaceOptionsFrame.lua`.

## Click Cast Bindings (2026-12-24)

Two runs on the hunter, one after the other: `click_cast.lua`, then `click_cast_relog.lua`, both with
`-Character Madoshunt -Place '1770.4,346.6,-62.2,6.09' -Sql scenarios\click_cast_setup.sql`; then run
`scenarios\click_cast_teardown.sql` through `~/wq.sh` so Madoshunt has no pet in the other scenarios.
The first fills the window from the spellbook, the macro window, the pet book and the cursor, and saves.
The second checks that the bindings came back with the login, clicks each kind of unit frame, and resets
them. The harness has no mouse: clicks are the frames' own click handlers run as secure code
(`MadosQASecure`), with `MakeModifiers` standing in for Shift, Ctrl and Alt. No second character is
online, so the party frame is pointed at the player. The art must be in the profile's
`Interface\Centurion\ClickCast\` until a published patch carries it.

## Kill announcer (2026-12-31)

`scenarios/kill_announcer_run.sh <exe> <voice folder>` while holding the queue, about three minutes. It joins Warsong Gulch,
kills bots of our own side with `.die` (the server reports it as any killing blow of ours) and checks which lines are played:
none while the setting is off, then the multi-kills, the streaks, a pause and our own death. The client's sound is recorded and
`kill_announcer_report.py` looks for each line in it. The voice comes from `..\build_kill_announcer_voice.py <out> --check`; the
headless half is `..\test_kill_announcer.py <centurion-mados checkout> <voice folder>`.

## Cloth and hair (2026-12-24)

`cloth.lua` on Madosprobe, `-Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -Sql scenarios\cloth_setup.sql`, then
`scenarios\cloth_cleanup.sql` through `~/wq.sh` once the character is offline (the setup changes its body,
hair and bags). It wears a cape, a tabard and a robe in turn and runs, turns and jumps through the same
course with the `clothPhysics` setting at 0, 0.5 and 1, taking a burst of screenshots each time, then rides
a wolf at full. It checks that off takes effect at once. `make_cloth_gifs.py <run folder> <out folder>`
turns the bursts into GIFs with the three settings side by side.

`cloth_cost.lua`, any character, `-Place '1629.4,-4373.4,31.5,3.5' -Map 1` (the Orgrimmar crowd): off and
full in turn, four rounds, logging the microseconds per character and the frame rates.

The offline half is `..\test_cloth.py <centurion-mados checkout>`: the client's own simulation built on its
own, at 10 to 300 frames a second and through hitches, teleports and a storm. `--models <folder>` runs it
on extracted character models, and `--preview` draws one as a GIF.

## Body shape (2026-12-25)

A character's own, picked on the creation screen in steps of 0 to 4: a woman's chest, a man's bulge, nothing for gnomes.
The server keeps it in `character_body_shape` (`Miscellaneous/BodyShape.h` says how it travels). In the client each part is a
matrix behind the model's bones that holds what is ADDED to a vertex's place, all zeros at size 0
(`Engine/Source/Model2/M2Soft.h`). A robe or a tabard hides the bulge. `bodyJiggle` (0..1, Video > Centurion Graphics)
is the viewer's own: how much the parts move.

- Look at a shape with `--stand` too: some races stand with the chest tipped up, which the modelled pose does not show.
- Offline: `python test_body_shape.py <Mados source> --models <folder of extracted models>`; `--picture` draws one as a
  plain dummy. A stock model whose first skin profile holds 256 bones is loaded by the game from its second (`01.skin`).
- In game: `run_batch.ps1 -Exe <exe> -Only body_shape_create,body_shape_female,body_shape_male`, in that order: the first
  makes the character of the second on the creation screen. The batch's `glue` runs drive those screens
  (`run_qa.ps1 -GlueScript`).
- Changing it later, at Mirri Twiceborn (100 gold): `-Only appearance_npc,appearance_change`, in that order, after
  `body_shape_create`. The first buys, calls off and buys again; the second makes the change on the character screen.
  `appearance_barber` (after `body_shape_create`): the same with hair the creation screen does not have.

## A stun or a root in mid-air (2026-12-30)

On Eternity, as in Forever, it takes the momentum out of a jump and the character drops straight down; on Centurion the
jump goes on and the character is held when it lands (`CMovement_C::Root` in the client, nothing on the server).
`midair_root.lua` on Madosprobe, `-Place '-13204,275,21.9,0' -Sql scenarios\midair_root_setup.sql -TimeoutSeconds 120`,
then `scenarios\midair_root_cleanup.sql` through `~/wq.sh` once the character is offline. It measures jumps and
knock-backs with a stun or a root in them and logs `MID|PASS` or `MID|FAIL` with the numbers.

- The client's own data decides the rule. For Eternity's on CenturionDev use a profile whose `Data\patch-{.MPQ` is a
  pack that holds only `CenturionBuild.txt` with `12343`; the first log line says which rule was played.
- Put `MIDAIR_DEATH = true` in front of the scenario for the death trial alone (a body keeps the jump it died in). It
  leaves the character dead: always run the cleanup.
- `MIDAIR_REPEAT = 24` in the same place, with `-TimeoutSeconds 360`, tests the held key instead: 24 stuns on the way up, eight
  knockdowns, a turn key held through one and a key let go during one (the character must stay put). The Knockdown animation
  (2 s) lets no movement key through and can outlast its stun. A client without `claude/held-key-after-stun` then stands until
  the key is pressed anew: `then moves on` fails at every knockdown and at a few of the 24. With it nothing fails, on both rules
  (2026-12-30); the character sets off when the animation ends.
- `MIDAIR_REPEAT, MIDAIR_ALL = 24, true` plays the usual trials after that, all in one run of about 2.5 minutes.
- `CastSpellByID` does nothing at all, without an error, for a spell with the attribute 0x80 (hidden), even when
  `character_spell` has it: the client gives it no place in the spellbook. Pick another spell for a test.
- It needs an exe with `MadosQAMovement` (automation builds since `claude/eternity-midair-root`).

## Battle wear (2026-12-30)

Blood, mud and snow on characters (`battleWear`, 0 to 1, Interface > Centurion > Graphics). In the client the tracker is
`WoW/Source/Object/ObjectClient/UnitBattleWear.cpp` and the drawing `.../wxl/src/vulkan/BattleWear.hpp`: worn characters are
drawn through a second copy of the stock pixel shader with the wear spliced in, everybody else through the stock one.
The pattern itself is `..\battle_wear_pattern.py`; after changing it run `python build_battle_wear_shader.py <centurion-mados
checkout>`, which writes `BattleWearTable.inc`, and `python test_battle_wear.py <checkout> <client folder>`, which patches every
character shader of the client offline and checks where the blood, mud and snow land.

All on Madosprobe; add `-Sql scenarios\battle_wear_life_setup.sql` (alive, no corpse, some health). The places are at the top
of each scenario.

- `battle_wear_look.lua`: each kind and all of them, front, back and face, the camera very close, the slider at 0.
- `battle_wear_life.lua`: where it comes from and what takes it off, for real, in three places: snowfall, a fight, death and
  the way back in Winterspring; mud on Durotar's dirt in the rain, melting and fading; the sea.
- `battle_wear_crowd.lua`: every citizen in sight worn, six directions: many races at once.
- `battle_wear_match_run.sh <exe> <profile>` (hold the Queue lock): Madoshunt logs in stealthed, and nothing may show; then Alterac
  Valley with 39 bots beside it, clean and worn, who pick up snow by themselves once the match starts.
- `battle_wear_cost.lua`: the frame time with a crowd that stands still, and blood on others by their own fighting.
  `battle_wear_cost.py <run folder>` works the cost out, with a control beside it. Off and on alternate every 0.7 s: this computer is
  busy, and two 5 s stretches of the same state were up to 3 ms a frame apart.

`MadosQAWear(unit|"all", blood, mud, snow, held)` sets it, `MadosQAWearInfo(unit)` tells it, `MadosQAWearEverybody(true)` gives it to
citizens as well (automation builds only). Original models: take `hd-creatures` and `hd-players` out of the profile's
`CenturionOptions\ActiveTestPacks.txt` for the run.

## Crunch (2026-12-30)

The `crunch` setting (0..1, Interface > Centurion > Combat): a critical melee hit holds the drawn poses of the two units
in it for a moment, a big hit the player deals or takes kicks the camera, and metal on metal sparks. The pose is drawn a
little late (`Engine/Source/Model2/M2PoseHold.h`); animation events, swings, movement and everything sent run on.

`run_crunch.ps1 -Exe <exe>` (through `mf-lock.ps1 -Locks Queue`) does it all in one login of Madosprobe, about 4 minutes:
it sets the character up, runs `crunch.lua`, puts him back as he was, prints the verdict and makes the GIFs with
`make_crunch_gifs.py`. The scenario swings at a training dummy at 0, 40 and 100% (the time between swings, the moment they
land, the swing timer, an ability and a step pressed in the middle of a freeze have to match 0%), swings on while he strafes,
as himself and as a cat (`-Only moving` plays that alone, 1 minute), tries the options slider,
films the same made-up crit, block and parry at each setting in a Scarlet camp (`MadosQACrunchRound`), and then lets the
camp attack for real blocks and parries.

## Dropped weapons (2026-12-30)

`dropped_weapons.lua` on Madosprobe: `-Place '-13204.6,276.6,22.2,0.6' -Sql scenarios\dropped_weapons_setup.sql`,
about 140 s. It summons a fighter with a two-handed sword and one with sword and shield in the empty Gurubashi Arena
(the account is a GM on CenturionDev), kills them, and checks that what they held lies still on the ground within reach
of the corpse; that a Goblin Sapper Charge and a Thunder Clap move bodies and weapons, which come to rest again; that
sheathed weapons stay; that all is back in the hands on standing up; and that dropped things go with their corpse. Then
the same on a building's floor (a Scarlet camp in a tower, back some 5 minutes after a run), and nothing may be left
after a journey in the middle of a fall or with `ragdollDeaths` off. Last, the Death Physics slider (the same CVar, 0 to
1) at 5 %: of two killed by one blast one goes limp, the other plays the animation, and both lie where the server has
them. Pass: `DROP RESULT 0 failed` in `MadosSelfTestLog`.

The QA build's `MadosQALoose(unit)` tells what each held item is doing, `MadosQALooseCounts()` how many there are,
`MadosQALooseGround(unit)` which ground they go by and where they are drawn, `MadosQABodyPlace(unit)` the unit's place, its model's
and whether it is limp, and `MadosQAShove(unit, dx, dy, radius)` is an explosion beside a unit (`UnitLoose.cpp`).
`make_burst_gif.py <run folder> <out.gif> taskmaster praetorian sapper` turns bursts of screenshots into one GIF.

The offline half is `..\test_loose_items.py <centurion-mados checkout>`: the client's own simulation of the item built
on its own, dropped on flat ground, slopes, stairs, bumps and ledges and beside walls, at 15 to 240 frames a second.
`..\test_ragdoll.py` also shoves its bodies once they lie still.

## The /fart emote (2026-12-31)

`scenarios/fart.lua` (`-Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -TimeoutSeconds 180`) films the pose from the side, from behind and
while walking off, and checks that the cloud comes at the right moment and stays where the character stood. `MadosQAFart([true])`
(automation builds) returns clouds, poses, cut, the last cloud's x, y, z and whether the player is posed now; `true` performs the emote
first. `make_fart_gif.py <run folder> <out.gif> [film ...]` makes the GIF.

The offline half is `..\test_gesture.py <centurion-mados checkout> --models <folder of player .M2 files>`: the client's own pose code
(`M2Gesture.cpp`) on every player model: feet stay planted, no bone is stretched, nothing jumps, hands reach the knees, the start and
end fit the stand animation, stopping early is smooth. `--sheet x.png` and `--gif x.gif` draw it (these need the `.skin` files too).

## Victory podium (2026-12-30)

`scenarios/victory_podium_run.sh <exe> "Arathi Basin, arena" [alliance|horde] [full|short]` plays real matches on CenturionDev
in one login and looks at their end: the podium in the world, the scores beside it, Show Podium, the Hard CC column. The scenario
starts and ends each match itself (`.bgstart`, `.bgend`, said by the GM test account), so the pictures begin before the end. It
needs those commands of `cs_bgqueue.cpp`. `full` first ends a short match with `Centurion.VictoryPodium.Enable = 0`, which has to
look as ever, and does the longer checks in the next. Exit code 0 = all passed. `../test_victory_podium_ui.py <Mados source root>`
checks without a client when the podium comes and when it does not.
`MadosQAPodiumAnimation(place)` (automation builds) tells which animation a winner plays: the winners are sent without gravity, which
the client shows as hovering (193) wherever it does not ask whether they are the podium's. They have to stand (0) between two emotes.
`make_podium_gif.py <run folder> <out.gif> [crop] [width] [seconds]` turns the pictures around the last match's end into a GIF.

The podium stands at one spot of each map, `SpotOf()` in the server's `BattlegroundPodium.cpp`. `podium_spots.py <mmaps folder> <map> <x>
<y>` finds level and open ground around a place; look at it in a run before it stays. A map without a spot has no ceremony.
`scenarios/podium_spots_run.sh <exe> <list of places>` photographs such places on many maps in one login, through the podium's own
camera (`MadosQAVictoryPodium`, test builds only), and puts them on one sheet, `places.jpg` in the run folder.

## Play of the Game (2026-12-30)

`scenarios/play_of_the_game_run.sh <exe> ["keyoff watch escape off cancel empty"] ["75 75 75 15 0 0"]` plays six real matches on
CenturionDev in one login of Madosprobe, about ten minutes, and looks at the end of each: the realm's key off, a play far away seen to
its end (filmed), Escape in the middle of one in an arena, the option off, an arena broken off because we leave it, and a battleground
that everybody leaves. The victory podium is on in the second, where it follows the play under the same black, and in the third, where
the skip keeps it away. In both the play is then seen once more by Replay Play of the Game on the scoreboard: the same packets, the
star in the same place, and behind it what was there before. "leave late" are two more: Leave Battleground in the middle of a play, and a card whose clip never arrives. The
matches start and end over the realm's console (`.bgstart`, `.bgend`). The script sets `Centurion.PlayOfTheGame.Enable`, `MinScore = 1`
(everybody but Madosprobe is a bot there, and bots count for less) and `Measure = 1` on the realm and puts back what was there. It prints
the verdict of the client and, from the realm's log, of `play_of_the_game_realm.py`: what recording cost, and that every recording was
thrown away. Exit code 1 if anything was wrong. `make_play_of_the_game_gif.py <run folder> <out.gif> [watch|escape]` makes the GIF.
`MadosQAPlayOfTheGame()` (automation builds) tells how a play goes: its clock, packets and stand-ins, how long after the card the clip
was whole, how long the land took, where the camera and the star are; `MadosQAPlayOfTheGame("late")` lets no clip arrive until
`("in time")`.

What recording costs the realm: `Centurion.PlayOfTheGame.Measure = 1` writes two lines to the log (`server.play`) at the end of every
match: the map's updates, the recorder's part of them in milliseconds, packets, memory, and how the clip went out. With `Enable = 0`
it still measures the map, to compare with. A third line, "all that was recorded is thrown away", comes when the recorder of a match
is gone from memory, and says how many are left; `play_of_the_game_run.sh` checks that there is one for every match and none is
left. Neither setting needs a restart; they hold for matches that begin after `.reload config`.

Without the client: `..\test_play_of_the_game.py <centurion-mados checkout>` (the server's choice and recording against the
client's reader, and how long cutting and packing a clip takes), `..\test_play_of_the_game_ui.py <centurion-mados checkout>` (card,
buttons, putting the interface back) and `..\test_play_of_the_game_scenario.py` (the scenario itself against a pretend client, good
and bad).

## Sprays (2026-12-30)

Client `WorldClient/Sprays.h` says how a spray is cut from the ground and drawn, server `Miscellaneous/Sprays.h` how one
travels. Pictures: `build_sprays_art.py` (the twelve emblems, the sprayed edge and the hiss, for patch-R) and
`build_spray_icons.py` (the list of WoW icons, for both sides).

- `scenarios/sprays_run.sh <exe>` runs `sprays.lua` in three parts, one login each: Madosprobe sprays a wall, uneven ground
  and the ground by a dead zombie, opens two boxes, sprays indoors and leaves a won icon on the wall; Madoshunt finds that
  one, watches it run out, dies, and sees sprays go when the realm switches them off; the last one logs in with the key off. Hold the DevServer
  and Queue locks around it; the script's head says what CenturionDev needs. `sprays_cleanup.sql` puts the two characters back.
- `MadosQASprayRay(yaw, yards)` turns the character and reports what is in front, `MadosQASprayInfo(n)` reads the nth
  spray (automation builds only).
- `scenarios/sprays_hidden.lua` is a half-minute login of its own: an invisible player may not spray.
- `make_sprays_gif.py <out.gif> <run folder>:<burst>[:<caption>] ...` makes the GIF from the bursts.

`battle_wear_sheet.py <run folder>` puts the pictures of a run on one labelled sheet, `make_battle_wear_gif.py` makes a GIF of the
filmed stretches. `MadosQAWear(unit|"all", blood, mud, snow, held)` sets it, `MadosQAWearInfo(unit)` tells it,
`MadosQAWearEverybody(true)` gives it to citizens as well, `MadosQAWearWeather(type, strength)` makes rain (1) or snow (2) without
GM rights (automation builds only).

**Other graphics packs, original models for one:** make a profile of its own with `make_own_packs_profile.ps1 -Profile <folder>`,
take `hd-creatures` and `hd-players` out of `<folder>\CenturionOptions\ActiveTestPacks.txt` and run with `-Profile <folder>`. In
the usual profiles `CenturionOptions` is a link into the installed client: changing the file there changes the player's own game.

## Blood spray (2026-12-30)

Client `Object/ObjectClient/UnitBloodSpray.h` says how blood flies out of whoever is hit (CVar `bloodSpray`), `UnitBattleWear.h` how
it stains, by twelve parts of the body and in more than one colour.

- `run_blood_spray.ps1 -Exe <exe> -Part look` runs `scenarios/blood_spray.lua` (3 minutes): who bleeds and in what colour, where
  the drops land, what throws none, the two settings on and off, an ability, a real fight; and films it. `-Part cost` runs
  `scenarios/blood_spray_cost.lua` (5 minutes): thirty in a close fight at the Dark Portal, always the same, with the spray off and on and
  battle wear off and on, and the longest frame at the first blood without kept pipelines. Both end with `blood_spray_report.py`.
- `make_blood_spray_gif.py <run folder> <out.gif>` makes the GIF: a hit, a crit, the crit again slowly, one column per kind of blood.
- `MadosQABloodRound(attacker, victim, part, crit)` makes one blow up, `MadosQABloodMelee(units, ms, reach)` a whole fight,
  `MadosQABloodSpray(reset)` tells what flew and where it landed, `MadosQAWearMarks(unit)` the stains, `MadosQABloodKind(unit)` the
  blood, `MadosQABloodClock(12, 0)` makes it noon on this client (automation builds only).

Without the client: `..\test_battle_wear.py <centurion-mados checkout>` (the stains in the shader) and
`..\test_blood_spray_scenario.py` (both scenarios against a pretend client, good and bad).

## Moonkins flap (2026-12-30)

`moonkin_flap.lua` on Madosprobe: `-Place '-13204,275,21.9,0'`, about 75 s. It jumps and uses Feral Charge - Moonkin in
the druid's body and in the owlkin's (Empowered Moonkin), reads the playing animation each frame with
`MadosQAAnimation()`, and logs `FLAP|PASS or FAIL|trial|numbers`. It also jumps out of a cast pose, presses keys and casts
in the air, leaps along a server parabola as playerbots do, and checks that a knock-back does not flap.
## Particle quality (2026-12-30)

Client `Engine/Source/Services/HdParticles.h` says what the levels of `hdParticles` do: 0 classic, 1 soft edges, blended flipbook frames
and the three textures of Forever's particles, 2 the lights nearby on smoke and dust, 3 hot air over fires and in portals.

- `run_particles.ps1 -Exe <exe> [-Pack <test pack>]` runs `scenarios/hd_particles.lua` (3 minutes) in a profile of its own: six scenes on the
  floor of the Gurubashi arena, each at levels 0, 1, 2, 3 and 0 again, and in two of them what a frame costs at 0 and at 3.
  `PARTICLES_ONLY = "smoke"` at the top of a copy leaves one scene.
- `hdParticlesInfo` tells how many batches were drawn soft, layered and sunlit, with how many lights, and how many columns of hot air there
  are. The scenario checks it and the runner looks for the `HdParticle` pipelines in `Vulkan.log`: a draw whose shader names the
  table does not know falls back to the engine's own shaders without a word, and the pictures look almost right.
- `make_particle_pack.py <out.MPQ>` makes the test pack: objects of the dev realm in the bodies of Forever models with
  three-texture particles. Without it the layered scenes say NOPACK. Never for players.
- To see whether the hot air does anything, compare the still wall behind a fire at levels 2 and 3: at 0 to 2 its pixels are the same.

## Arena screen (2026-12-31)

The YouTube screen over the Gurubashi Arena: client `WorldClient/ArenaScreen.cpp`, `VideoPlayer.cpp` and
`CenturionArenaScreen.lua`, server `scripts/Custom/custom_arena_screen.cpp`.

- `../test_video_player.py <client checkout> jNQXAC9IVRw` builds the hidden player on its own and runs it against YouTube (half a minute).
- `../test_arena_screen.py` compares the price the window shows with the one the realm takes.
- `scenarios/arena_screen.lua` with `-Drive scenarios/arena_screen_drive.sh` (the command is at its top, two minutes) queues, pays,
  watches, hides, leaves and removes on the private test realm. The drive script turns the screen on there and puts the settings back.
- `scenarios/arena_screen_look.lua` with the same drive script photographs it from eight places.
- The Context Window (the small bar that says what is on) is off for everybody: a scenario that reads it sets the CVar
  `contextWindow` to 1 first. `../test_context_window.py <client checkout>` tries it in Edit Mode without the game,
  `scenarios/arena_context_window.lua` with `-Drive scenarios/arena_screen_idle_drive.sh` in the game (half a minute).
- `../test_arena_ground.py <client checkout>` reads the scenery behind the live fights (client `ArenaGround.cpp`) without the game:
  eight places as pictures, and how long each took.
- `scenarios/arena_live.lua` with `-Drive scenarios/arena_live_drive.sh` shows the live fights in the game (client `ArenaLive.cpp`,
  `ArenaStage.cpp`, server `custom_arena_live.cpp`): sixty bots, eight of them put on the screen in turn with `.arenascreen show`, and what each picture costs in milliseconds.
- `scenarios/arena_replay.lua` with `-Drive scenarios/arena_replay_drive.sh` (the command is at its top, five minutes): saved arena
  matches (server `custom_arena_film.cpp`). One comes on by itself, one is queued at the goblin with a video behind it, then a live fight.

## Tavern gossip and the painter

Server `scripts/Custom/custom_gossip*.cpp`, `custom_painter.cpp` and what they share, `custom_troupe.cpp`; client `InnPictures.cpp`,
`OilPaint.cpp`. Off unless `Centurion.Gossip.Enable` and `Centurion.Painter.Enable` are 1.

- `../test_oil_paint.py` paints two pictures without a game and says how long it took.
- `scenarios/gossip_painter.lua` with `-Drive scenarios/gossip_painter_drive.sh -Map 0 -Place '-9462.66,13.2,57.05,1.57'`: two bots
  talk in Goldshire's inn, one paints a fight in a field, the picture hangs in that inn, a fall is remembered. About five minutes.
- `.gossip sample <story> all` on the realm composes every way a story can be told; read those after you touched a line.
- `.painter walls <part of the innkeeper's name>` prints candidates for `custom_painter_walls.inl`. It only knows what collides, so
  look at each in the client. The scenario can hang a picture anywhere by itself: `MadosQAPicture("HANG:...")`.
- The bots need their accounts (76 to 78) in the realm's login database, or nobody is in the world.

## Choosing the monitor (2027-01-01)

Two runs, one after the other, on a PC with two monitors: `monitor_select.lua`, then the same with `-KeepConfig
-GlueScript scenarios\monitor_select_login.lua`. Start `watch_window.ps1` before each: it writes down where Windows has
the client's window, which the client cannot tell. The first run picks the second monitor in Video > Resolution, goes to
windowed fullscreen there, comes back to the primary one and quits with the second saved; the second run has to start on
the second monitor and uses the login screen's copy of the drop-down. Real fullscreen is not in it: it would hold the
mouse of whoever is using the PC. The headless half is `..\test_monitor_option.py <centurion-mados checkout>`: the real
script against the stock options and drop-down code, over three pretend monitors.

## HD creatures switched off (2027-01-01)

Both need `-Profile <folder>` from `make_own_packs_profile.ps1`: the usual profiles share the installed client's graphics choice.

- `hd_creatures_switch.lua` (a minute and a half): the switch off and on, without and with lasting spell effects on four creatures
  and the player. It froze for good, which shows as a TIMEOUT. In the pictures the shields have to glow as in "settled".
- `eternity_hd_off_looks.lua` with `run_eternity_qa.ps1` (40 seconds, the steps are at its top): eight looks on Eternity without
  the HD pack, which were cubes. White people in it are the preview window's: it gives no skin to NPCs made like a player.
  `-Archive` has to be the published pack; with an older one the client crashes if Madosprobe stands on a map it does not have.

## The 16-bit float world and HDR (2027-01-01)

Client settings `hdHDRWorld` (the world in 16-bit float, tone mapped), `hdHDR` (0 off, 1 on a monitor Windows runs in
HDR, 2 always) and `hdHDRShow 1` (light past white in colour: blue just above, green about 1.5, yellow 2, red 3).

| Scenario | What it shows |
| --- | --- |
| `hdr_world.lua`, `-Map 1 -Place '1629.4,-4373.4,31.5,3.5'` | 8-bit, float, past white, forced HDR, frame rates, the HDR options page |
| `hdr_scenes.lua`, `-Place '-7524,-1228,285.7,2.1'` | the sunset coast, Orgrimmar and three bright spells, each 8-bit, float and past white |
| `hdr_upscale.lua`, `-Map 1 -Place '1572,-4395,16,0.4'` | the float world through FSR and DLSS, and HDR standing back for frame generation |

A screenshot is always a plain picture. To read the real HDR picture in nits, capture the window with
Windows.Graphics.Capture in R16G16B16A16Float (1 = 80 nits): with `hdHDR 2` that works on a monitor without HDR too.

## Auto Auction (2027-01-02)

`auto_auction.lua` on Madosprobe: `-Map 1 -Place '1667.2,-4460.8,20.4,4.85'` (Auctioneer Wabang, Orgrimmar), no setup script.
It sells a bag of gear by deposit and again undercutting, and logs how long each took (`TIME` lines). The same without a
client, with refusals, deposits and an early stop: `python test_auto_auction.py <Mados source root>`.

## Flags and buffs that are not drawn (2027-01-02)

`undrawn.lua` on Madosprobe, `-Map 1 -Place '-5588.8,-3752.2,-58,0' -TimeoutSeconds 220`. It puts a flag and a buff on the
salt flats and breaks them in eight ways with the QA build's `MadosQAUndrawn(entry, "how")`. The client has to name each
reason in `Logs\UndrawnObjects.log`, load the object anew and draw it again. Pass: no `CHECK FAIL` in `MadosSelfTestLog`.
About 3 minutes.

## Spell scars

- `scenarios/spell_scars.lua` (80 s, `-Map 1 -Place '-1777.2,-198.8,-9.0,0.8' -TimeoutSeconds 240`): Frost Nova, Blast Wave, Flamestrike and
  Fireball cast through the realm and the marks they leave (`SpellScars.cpp`), the grass, the switch, night, 64 marks and their cost, and
  the healing with the clock sped up. The warrior is given mana first: a realm that refuses the spell leaves no mark to look at.
- `make_spell_scars_gif.py <run folder> <out.gif>` makes the GIF of the three films; with `heal` after it, the one of a burn healing.
