# Time slips

Somebody crosses a stretch of road, the sky changes color, and for two minutes it is decades earlier there. Code:
`src/server/scripts/Custom/custom_timeslip.cpp` (how it runs), `custom_timeslip_scenes.inl` (what happens), `custom_atmosphere.*`
(the sky, music and looks any event may put over somebody).

**To have it on a realm**: load `world.sql` into its world database, restart, `Centurion.Timeslip.Enable = 1`. Everything in
`Centurion.Timeslip.*` and `Centurion.Atmosphere.Enable` is read on `.reload config`. It needs no bots, and uses only models, lights and
sounds the game always had. The sky over a whole map needs a Mados client with the light change (centurion-mados `claude/timeslip`);
an older one shows everything else.

**A new scene**: a namespace in `custom_timeslip_scenes.inl` with `Write()` (place, sky, people, things), `Play` and, if something
stays behind, `After`; a line in `Scenes()`; its creatures (`ScriptName = npc_timeslip`) and objects in `world.sql`, entries 927000-927099.

**Commands** (GM): `.timeslip start <scene> <person>`, `.timeslip answer <person> <words>`, `strike`, `stop`, `status`, and `forget <person>`
to be let in again. `.mood show <person> <light> [music]` looks at a Light.dbc row, `.mood off`, `.mood list`.

**Tests**: `slip.py` and `tools/tales/sky.py` play it and the tales' skies to stand-ins on the private tales realm (`tools/tales/skies.sh`);
`clientedits/mados/qa/scenarios/timeslip_*.lua` show it in the self-test client (`tools/tanaris/realm/rts-qa.ps1`).
