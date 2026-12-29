#!/bin/bash
# make_tanaris_ui.sh <out.lua> <gameplay folder>   the war console's files of a client checkout (WoW/Source/Ui/Centurion/Gameplay),
# in LoadOrder.txt's order, as one Lua for rts-qa.ps1 -Lua: they take the built-in console's place in a client built without them.
OUT=$1; G=$2
{ echo 'do local old = CenturionTanarisWarFrame; if old then old:Hide(); old.Show = function() end; CenturionTanarisWarFrame = nil end end'
  grep CENTURION_TanarisWar "$G/LoadOrder.txt" | tr -d '\r' | while read -r F; do echo '(function()'; tr -d '\r' < "$G/$F"; echo 'end)();'; done; } > "$OUT"
