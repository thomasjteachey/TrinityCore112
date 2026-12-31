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
(`Engine/Source/Model2/M2Soft.h`). A robe or a tabard hides the bulge. `bodyJiggle` (0..1, Interface > Centurion > Graphics)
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

`battle_wear_sheet.py <run folder>` puts the pictures of a run on one labelled sheet, `make_battle_wear_gif.py` makes a GIF of the
filmed stretches. `MadosQAWear(unit|"all", blood, mud, snow, held)` sets it, `MadosQAWearInfo(unit)` tells it,
`MadosQAWearEverybody(true)` gives it to citizens as well, `MadosQAWearWeather(type, strength)` makes rain (1) or snow (2) without
GM rights (automation builds only).

**Other graphics packs, original models for one:** make a profile of its own with `make_own_packs_profile.ps1 -Profile <folder>`,
take `hd-creatures` and `hd-players` out of `<folder>\CenturionOptions\ActiveTestPacks.txt` and run with `-Profile <folder>`. In
the usual profiles `CenturionOptions` is a link into the installed client: changing the file there changes the player's own game.
