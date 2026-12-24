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
