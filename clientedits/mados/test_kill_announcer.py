"""Run with python test_kill_announcer.py <Mados source root> [folder with the voice's .wav files].

The kill announcer (CenturionKillAnnouncer.lua) without a client: loads the module into Lua 5.1 (lupa), feeds it made-up
kills and checks what it says and when. With the voice's folder it also checks that every line has its file, and that the
lengths in the module are the files' own.
"""

from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
strsub, min = string.sub, math.min
NOW, MAP, SAID, CVARS = 1000, 489, {}, { killAnnouncer = "0" }
ME, PET = "0x0000000000000A01", "0xF140000000000B02"
function GetTime() return NOW end
function GetCVarBool(name) return CVARS[name] == "1" and 1 or nil end
function UnitGUID() return ME end
function CenturionMatchMusic_GetMap() return MAP end
function PlaySoundFile(path) SAID[#SAID + 1] = { at = NOW, line = path:match("^Interface\\Centurion\\KillAnnouncer\\([%a_]+)%.wav$") or path } end
local frame = { scripts = {}, events = {} }
function frame:SetScript(name, fn) self.scripts[name] = fn end
function frame:RegisterEvent(name) self.events[name] = true end
function frame:UnregisterEvent(name) self.events[name] = nil end
function frame:Show() self.shown = true end
function frame:Hide() self.shown = false end
function CreateFrame() return frame end
FRAME = frame
CenturionMatchOptionsPanel = {}
CenturionOptions = { Section = function(page, key, heading)
    SLOT = { page = page, key = key, heading = heading }
    return { CVarCheck = function(_, name, cvar, label, tooltip, onChange) BOX = { name = name, cvar = cvar, onChange = onChange } end }
end }
"""

CHECKS = r"""
local failures, count = {}, 0
local function check(what, got, want)
    count = count + 1
    if got ~= want then failures[#failures + 1] = ("%s: got %s, want %s"):format(what, tostring(got), tostring(want)) end
end
local function Fire(event, ...) if FRAME.events[event] then FRAME.scripts.OnEvent(FRAME, event, ...) end end
local function Log(what, source, victim) Fire("COMBAT_LOG_EVENT_UNFILTERED", NOW, what, source, "Me", 0x511, victim, "Them", 0x548) end
local victims = 0
local function Kill(source, victim)
    victims = victims + 1
    Log("PARTY_KILL", source or ME, victim or ("0x%016X"):format(0xC00 + victims))
end
local function Run(seconds)
    for _ = 1, seconds * 20 do
        NOW = NOW + 0.05
        if FRAME.shown then FRAME.scripts.OnUpdate(FRAME, 0.05) end
    end
end
local function Said()
    local out = {}
    for i, said in ipairs(SAID) do out[i] = said.line end
    SAID = {}
    return table.concat(out, " ")
end
local function Start(on)
    CVARS.killAnnouncer, MAP = on == false and "0" or "1", 489
    Fire("PLAYER_ENTERING_WORLD") Run(20) Said()
end

-- off: hears nothing, says nothing
Start(false)
check("off: no combat log", FRAME.events.COMBAT_LOG_EVENT_UNFILTERED, nil)
Kill() Kill() Kill() Run(5) check("off: silent", Said(), "")

-- the box
check("the box is on the PvP page", SLOT.page == CenturionMatchOptionsPanel and SLOT.key, "kills")
check("the box's setting", BOX.cvar, "killAnnouncer")
CVARS.killAnnouncer = "1" BOX.onChange(true) check("switched on: a sample", Said(), "double_kill")
Run(5) Kill() Run(2) check("the sample is no kill", Said(), "")
Kill() Run(2) check("on at once", Said(), "double_kill")
CVARS.killAnnouncer = "0" BOX.onChange(false) Kill() Kill() Run(5) check("switched off: silent at once", Said(), "")

-- in quick succession, two seconds apart
Start()
Kill() Run(2) check("one kill", Said(), "")
Kill() Run(2) check("two", Said(), "double_kill")
Kill() Run(2) check("three: both lines, the multi-kill first", Said(), "triple_kill killing_spree")
Kill() Run(2) check("four", Said(), "multi_kill")
Kill() Run(2) check("five", Said(), "mega_kill dominating")
Kill() Run(2) check("six", Said(), "ultra_kill")
Kill() Run(2) check("seven", Said(), "monster_kill rampage")
Kill() Run(2) check("eight", Said(), "monster_kill")

-- the window
Start()
Kill() Run(9.9) Kill() Run(1) check("9.9 s apart", Said(), "double_kill")
Run(8.9) Kill() Run(2.5) check("each kill opens it again", Said(), "triple_kill killing_spree")
Start()
Kill() Run(10.2) Kill() Run(2) check("10.2 s apart", Said(), "")

-- one by one: only the streak
Start()
local streak = {}
for kill = 1, 26 do Kill() Run(11) local said = Said() if said ~= "" then streak[#streak + 1] = kill .. " " .. said end end
check("a long streak", table.concat(streak, ", "),
    "3 killing_spree, 5 dominating, 7 rampage, 10 unstoppable, 15 godlike, 20 godlike, 25 godlike")

-- five at one blow: never one over another, and no old news
Start()
for _ = 1, 5 do Kill() end
Run(6)
local spoken = {}
for i, said in ipairs(SAID) do
    spoken[i] = said.line
    if i > 1 then check("line " .. i .. " waits for the one before", said.at - SAID[i - 1].at >= LINES[SAID[i - 1].line] - 0.001, true) end
end
check("five at one blow", table.concat(spoken, " "), "double_kill mega_kill dominating") SAID = {}
check("asleep when all is said", FRAME.shown, false)

-- death, and another place
Start()
Kill() Kill() Run(3) Said() Fire("PLAYER_DEAD") Kill() Run(3) check("a death starts over", Said(), "")
Kill() Run(3) check("and counts again", Said(), "double_kill")
Start() Kill() Kill() Kill() Fire("PLAYER_DEAD") Run(5) check("dying cuts off what was waiting", Said(), "double_kill")
Start() Kill() Fire("PLAYER_ENTERING_WORLD") Kill() Run(3) check("another place starts over", Said(), "")

-- whose kills, and of whom
Start()
for _ = 1, 3 do Kill("0x0000000000000A99") end Run(3) check("a party member's kills", Said(), "")
for _ = 1, 3 do Kill(ME, "0xF130001234000B02") end Run(3) check("creatures", Said(), "")
for _ = 1, 3 do Kill(ME, PET) end Run(3) check("pets", Said(), "")
for _ = 1, 3 do Kill(ME, ME) end Run(3) check("yourself", Said(), "")
for _ = 1, 3 do Log("UNIT_DIED", ME, "0x0000000000000C01") end Run(3) check("other events", Said(), "")
for _, map in ipairs({ 1690, 1620 }) do
    Start() MAP = map
    for _ = 1, 3 do Kill() end Run(3) check("silent on map " .. map, Said(), "")
end
return failures, count
"""


def main(source, voice=None):
    ui = source / "WoW/Source/Ui"
    module = ui / "Centurion/Gameplay/Realm/Modules/CenturionKillAnnouncer.lua"
    code = module.read_text(encoding="utf-8-sig")
    lines = {k: float(v) for k, v in re.findall(r"^\t(\w+)\s*= ([\d.]+),$", code, re.M)}
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    lua.globals().LINES = lua.table_from(lines)
    lua.execute(code)
    failures, count = lua.execute(CHECKS)
    failures = list(failures.values())

    order = (ui / "Centurion/Gameplay/LoadOrder.txt").read_text(encoding="utf-8-sig").split()
    cvars = (ui / "GameUI_CVar.cpp").read_text(encoding="utf-8-sig")
    named = set(re.findall(r'"(\w+)"', re.search(r"local MULTI = .*?local STREAK_TOP", code, re.S)[0]))
    for what, good in (
            ("the module is in LoadOrder.txt", "Realm/Modules/CenturionKillAnnouncer.lua" in order),
            ("the setting is off by default", re.search(r'Register\("killAnnouncer", "[^"]*", 0x10, "0"', cvars)),
            ("every line has its length", named == set(lines) and all(v > 0 for v in lines.values()))):
        count += 1
        if not good:
            failures.append("not so: " + what)
    if voice:
        import soundfile
        for key, seconds in lines.items():
            count += 1
            path = voice / (key + ".wav")
            if not path.exists() or abs(soundfile.info(str(path)).duration - seconds) > 0.011:
                failures.append(f"{path}: missing, or not {seconds} s long")
    for failure in failures:
        print("FAIL", failure)
    print(f"{count - len(failures)} of {count} checks passed")
    return not failures


if __name__ == "__main__":
    sys.exit(0 if main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else None) else 1)
