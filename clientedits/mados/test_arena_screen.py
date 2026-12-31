"""The arena screen's prices: what the window says and what the realm takes must be the same copper.

    python test_arena_screen.py <centurion-mados checkout>

Runs Price() of CenturionArenaScreen.lua beside Price() of custom_arena_screen.cpp, read out of the two files.
"""
from pathlib import Path
import re
import sys

import lupa

root = Path(sys.argv[1])
lua_text = (root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionArenaScreen.lua").read_text(encoding="utf-8")
cpp_text = (Path(__file__).parents[2] / "src/server/scripts/Custom/custom_arena_screen.cpp").read_text(encoding="utf-8")

lua = lupa.LuaRuntime()
lua.execute("local r\nfunction Rules(...) r = {...} end\nfunction CenturionArenaScreen_GetRules() return unpack(r) end\nunpack = unpack or table.unpack")
lua_price = lua.execute(re.search(r"local function Price\(.*?\nend\n", lua_text, re.S)[0] + "return Price")

line = re.search(r"uint64 const price = (.*);", cpp_text)[1]
python = line.replace("uint64(PriceBase())", "base").replace("uint64(PriceMinute())", "minute").replace("uint64(PriceQueue())", "percent")
assert python == "(base + minute * seconds / 60) * (100 + percent * inFront) / 100", python
python = python.replace("/", "//")

defaults = [int(re.search(rf'"Centurion.ArenaScreen.Price.{key}", (\d+)', cpp_text)[1]) for key in ("Base", "PerMinute", "QueuePercent")]
checked = 0
for base, minute, percent in (defaults, (0, 0, 0), (12345, 6789, 33), (10000000, 10000000, 1000), (1, 1, 1)):
    lua.globals().Rules(300, 20, base, minute, percent)
    last = -1
    for in_front in range(20):
        for seconds in range(1, 301):
            realm = eval(python, {}, dict(base=base, minute=minute, percent=percent, seconds=seconds, inFront=in_front))
            assert lua_price(seconds, in_front) == realm, (base, minute, percent, seconds, in_front)
            checked += 1
base, minute, percent = defaults
lua.globals().Rules(300, 20, base, minute, percent)
assert all(lua_price(s + 1, 0) >= lua_price(s, 0) for s in range(1, 300)) and lua_price(300, 0) > lua_price(60, 0)
assert all(lua_price(60, n + 1) > lua_price(60, n) for n in range(19))
print(checked, "prices alike; 3 minutes:", [lua_price(180, n) / 10000 for n in (0, 1, 3, 10)], "gold behind 0, 1, 3, 10")
