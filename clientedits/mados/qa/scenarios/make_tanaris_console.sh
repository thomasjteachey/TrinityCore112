#!/bin/bash
# make_console_scenario.sh <out.lua> [console.lua]   with a console: test that file instead of the built-in one
D=$(dirname "$0")
{ cat $D/tanaris_console_pre.lua; if [ -n "$2" ]; then echo 'do local old = CenturionTanarisWarFrame; old:Hide(); old.Show = function() end end'; echo '(function()'; cat "$2"; echo 'end)();'; fi; cat $D/tanaris_console_steps.lua; } > "$1"
