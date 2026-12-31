"""python join_scenarios.py <out.lua> <part> ... : several scenarios one after the other in one client, one login for all.

A part is a scenario file, or Lua:  lua:<code>  runs before the next file (a setting such as FLOP_ONLY),  start:<function>  calls a
function of the file before it 12 seconds later, for one that its own steps would {"run"};  at:<x y z map o>  goes there first.
Each part ends itself as ever, with ForceQuit(): here that starts the next one, and only the last ends the client. A part that has
not ended after PART_SECONDS is given up, with a CHECK FAIL. Its {"cvar", ...} steps are not played: set them by lua:.
A match (victory_podium) comes first: after five minutes without a key the client says it is away, and a battleground throws it out.
"""

from pathlib import Path
import sys

PART_SECONDS = 330

HEAD = """-- made by join_scenarios.py
local quit, parts, now, over, since = ForceQuit, {}, 0, true, 0
local function Say(text) table.insert(MadosSelfTestLog, ("%%.2f JOIN %%s"):format(GetTime(), text)) end
function ForceQuit() over = true since = GetTime() end
MadosSelfTestScenario = { { "wait", %d }, { "quit" } }
"""
TAIL = """
since = GetTime() + 3
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if not over and GetTime() - since > %d then Say("CHECK FAIL not over in time: " .. parts[now][1]) over = true end
    if not over or GetTime() - since < 1.5 then return end
    now = now + 1
    if not parts[now] then Say("done") quit() return end
    Say("part " .. now .. " " .. parts[now][1])
    over, since = false, GetTime()
    local fine, message = pcall(parts[now][2])
    if not fine then Say("CHECK FAIL LUA ERROR " .. tostring(message)) over = true end
end)
""" % PART_SECONDS


START = """
do
    local at, timer = GetTime() + 12, CreateFrame("Frame")
    timer:SetScript("OnUpdate", function() if GetTime() >= at then timer:Hide() %s() end end)
end"""


def main():
    out, code, before = Path(sys.argv[1]), [], []
    for part in sys.argv[2:]:
        if part.startswith("lua:"):
            before.append(part[4:])
            continue
        if part.startswith("at:"):
            before.append('SendChatMessage(".go xyz %s", "SAY")' % part[3:])
            continue
        if part.startswith("start:"):
            name, first, body = code[-1]
            code[-1] = (name, first, body + START % part[6:])
            continue
        path = Path(part)
        code.append((path.stem, before, path.read_text(encoding="utf-8")))
        before = []
    text = HEAD % (len(code) * PART_SECONDS + 30)
    for name, first, body in code:
        text += "\nparts[#parts + 1] = { %r, function()\n%s\n%s\nend }\n" % (name, "\n".join(first), body)
    out.write_text(text + TAIL, encoding="utf-8")


if __name__ == "__main__":
    main()
