# Centurion UI modules (formerly addons)

Since patch-enUS-A 1.00393 / addons.zip 1.00180 (2026-12-19) every `CENTURION_*`
folder here that players get ships **inside the default UI** (FrameXML in
patch-enUS-A), not as an addon. The folders stay the source; their `.toc`
still says which files load, in what order, and which globals are saved.

To ship a change:

1. Edit the files here as before.
2. `python _tools/build_framexml.py --toc <live FrameXML.toc> --bindings <live Bindings.xml>`
   (pull both out of the live patch-enUS-A first). It writes the flat
   `Interface\FrameXML\CENTURION_*.lua` files, `CenturionSavedVariables.lua`,
   the media under `Interface\Centurion\<Name>\`, and the merged toc/bindings.
3. Publish only the files you changed into **patch-enUS-A** with
   `clientedits/framexml/staged-centurion-ui/publish_files.py` (spec: live md5 of
   each replaced file). Do **not** put them back into addons.zip.

Rules the FrameXML copy needs (the build refuses the first two):

- No file-scope `local x = ...`: FrameXML passes no addon name or namespace.
- No `Interface\\AddOns\\CENTURION_*` paths: media lives at `Interface\\Centurion\\<Name>\\`.
- No `ADDON_LOADED` for the module's own name: it never fires for FrameXML. Set up
  on `VARIABLES_LOADED` / `PLAYER_LOGIN`. `ADDON_LOADED` for Blizzard's
  load-on-demand addons (Blizzard_InspectUI, Blizzard_BattlefieldMinimap...) still works.
- Saved globals: add them to the `.toc` as before; the build registers them with
  `RegisterForSave` / `RegisterForSavePerCharacter`.
- A new module folder must be added to `MODULES` in `build_framexml.py` (and its
  files to the live FrameXML.toc block).

addons.zip now carries only empty stubs for these folders: a `.toc` with no
files and the old SavedVariables lines, so old installs stop running the code
and a player's old settings load once into the FrameXML copy. Never publish a
full `.toc` for one of these into addons.zip again: the code would run twice.

`CENTURION_BotStats` and `CENTURION_GMOnline` are GM-only addons and are not
shipped. `CENTURION_HeirloomColorFix` and `CENTURION_Scoreboard` are stubs only
(BPlusItemQualityColors.lua and WorldStateFrame.lua do their jobs).
