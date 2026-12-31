"""python join_scenarios.py <out.lua> --exe <WowClient64.exe> <part> ... : several scenarios one after the other in one client, one login for all.

A part is a scenario file, or Lua:  lua:<code>  runs before the next file (a setting such as FLOP_ONLY);  at:<x y z map o>  goes there first.
Every part's own steps (MadosSelfTestScenario: cvar, wait, run, hideui ...) are played as in a run of its own, and it ends itself as
ever, with {"quit"} or ForceQuit(): here that starts the next one, and only the last ends the client. A part that has not ended after
PART_SECONDS is given up, with a CHECK FAIL.

Afterwards  split_run.py <run folder>  gives every part a folder with its own pictures and log, as from a run of its own.

Before a client is started for it, this looks for what would only show there after ten minutes, and writes nothing if it finds some:
a part that does not compile, one that calls a function of ours that this client does not have, one without steps, and a match that
is not the first part (after five minutes without a key the client says it is away, and a battleground throws it out).
"""

from pathlib import Path
import re
import sys

import lupa.lua51

PART_SECONDS = 330

HEAD = """-- made by join_scenarios.py
local quit, parts, now, over, since = ForceQuit, {}, 0, true, 0
local steps, index, delay = {}, 1, 0
local function Say(text) table.insert(MadosSelfTestLog, ("%%.2f JOIN %%s"):format(GetTime(), text)) end
-- Every part has a ForceQuit of its own: one that says it again a minute later must not end the part that plays then.
local function World(part)
    return setmetatable({ ForceQuit = function() if now == part and not over then over, since = true, GetTime() end end }, { __index = _G, __newindex = _G })
end
local take, taken = Screenshot, 0
function Screenshot() taken = taken + 1 Say("picture " .. taken) take() end
"""
TAIL = """
local plays = {
    wait = function(step) delay = step[2] end,
    cvar = function(step) SetCVar(step[2], step[3]) end,
    console = function(step) ConsoleExec(step[2]) end,
    shot = function(step) Screenshot() Say("shot " .. tostring(step[2])) delay = 2 end,
    zoom = function(step) if step[2] < 0 then CameraZoomIn(-step[2]) else CameraZoomOut(step[2]) end end,
    run = function(step) setfenv(assert(loadstring(step[2])), World(now))() end,
    hideui = function() UIParent:Hide() end,
    quit = function() over, since = true, GetTime() end,
}
since = GetTime() + 3
CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed)
    if not over and GetTime() - since > %d then Say("CHECK FAIL not over in time: " .. parts[now][1]) over = true end
    if not over then
        delay = delay - elapsed
        local step = steps[index]
        if delay > 0 or not step then return end
        index = index + 1
        local fine, message = pcall(plays[step[1]], step)
        if not fine then Say("CHECK FAIL LUA ERROR in a step: " .. tostring(message)) end
        return
    end
    if GetTime() - since < 1.5 then return end
    now = now + 1
    if not parts[now] then Say("done") quit() return end
    Say("part " .. now .. " " .. parts[now][1])
    over, since, MadosSelfTestScenario = false, GetTime(), nil
    UIParent:Show()
    if CenturionFlop_IsDown and CenturionFlop_IsDown() then Say("CHECK FAIL the part before left him lying there") CenturionFlop() end
    if IsMounted and IsMounted() then Dismount() end
    for _, tip in ipairs({ "GameTooltip", "ShoppingTooltip1", "ShoppingTooltip2", "ItemRefTooltip" }) do if _G[tip] then _G[tip]:Hide() end end    -- of the part before
    local fine, message = pcall(setfenv(parts[now][2], World(now)))
    if not fine then Say("CHECK FAIL LUA ERROR " .. tostring(message)) over = true end
    steps, index, delay = MadosSelfTestScenario or {}, 1, 0
end)
MadosSelfTestScenario = { { "wait", %d }, { "quit" } }
"""


def faults(code, client):
    lua = lupa.lua51.LuaRuntime()
    compiles = lua.eval("function(text, name) local good, why = loadstring(text, name) return why end")
    for number, (name, first, body) in enumerate(code, 1):
        text = "\n".join(first) + "\n" + body
        if why := compiles(text, "=" + name):
            yield f"{name}: does not compile: {why}"
            continue
        plain = re.sub(r"--\[\[.*?\]\]|--[^\n]*", "", text, flags=re.S)
        for call in sorted(set(re.findall(r"\b((?:MadosQA|Centurion)\w*)\s*\(", plain))):
            asked = re.search(r"\b%s\s+(?:then|and|~=|==)" % call, plain)        # it looks first whether it is there
            if not asked and f"function {call}" not in plain and call.encode() not in client:
                yield f"{name}: calls {call}, which this client does not have"
        if "MadosSelfTestScenario" not in plain:
            yield f"{name}: has no steps"
        for step in set(re.findall(r'\{\s*"(\w+)"', plain.split("MadosSelfTestScenario")[-1])) - {"wait", "cvar", "console", "shot", "zoom", "run", "hideui", "quit"}:
            yield f'{name}: no such step: {step}'
        for start in re.findall(r'\{\s*"run",\s*"(\w+)\(', plain):
            if not re.search(r"function\s+%s\b|\b%s\s*=" % (start, start), plain):
                yield f"{name}: its steps run {start}, which it does not have"
        if number > 1 and re.search(r"JoinBattlefield|AcceptBattlefieldPort", plain):
            yield f"{name}: plays a match, so it has to be the first part"


def main():
    out, rest, code, before, client = Path(sys.argv[1]), sys.argv[2:], [], [], None
    while rest:
        part = rest.pop(0)
        if part == "--exe":
            client = Path(rest.pop(0)).read_bytes()
        elif part.startswith("lua:"):
            before.append(part[4:])
        elif part.startswith("at:"):
            before.append('SendChatMessage(".go xyz %s", "SAY")' % part[3:])
        else:
            path = Path(part)
            code.append((path.stem, before, path.read_text(encoding="utf-8")))
            before = []
    if client is None:
        sys.exit("--exe <WowClient64.exe>: the client it is for")
    if wrong := list(faults(code, client)):
        sys.exit("NOT WRITTEN\n" + "\n".join(wrong))
    text = HEAD.replace("%%", "%")
    for name, first, body in code:
        text += "\nparts[#parts + 1] = { %r, function()\n%s\n%s\nend }\n" % (name, "\n".join(first), body)
    text += TAIL % (PART_SECONDS, len(code) * PART_SECONDS + 30)
    if why := lupa.lua51.LuaRuntime().eval("function(text) local good, why = loadstring(text) return why end")(text):
        sys.exit("NOT WRITTEN\nthe joined file does not compile: " + why)
    out.write_text(text, encoding="utf-8")
    print(f"{out}: {', '.join(name for name, _, _ in code)}")


if __name__ == "__main__":
    main()
