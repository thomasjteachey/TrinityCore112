#!/bin/bash
# make_tanaris_console.sh <out.lua> [console.lua [map.lua ...]]   with files: test those instead of the built-in console,
# in the order given (CENTURION_TanarisWar.lua first, then CENTURION_TanarisWarMap.lua and the rest as in LoadOrder.txt)
D=$(dirname "$0"); OUT=$1; shift
{ cat $D/tanaris_console_pre.lua
  [ $# -gt 0 ] && echo 'do local old = CenturionTanarisWarFrame; old:Hide(); old.Show = function() end; CenturionTanarisWarFrame = nil end'   # a name once taken stays with its first frame
  for F in "$@"; do echo '(function()'; cat "$F"; echo 'end)();'; done
  cat $D/tanaris_console_steps.lua; } > "$OUT"
