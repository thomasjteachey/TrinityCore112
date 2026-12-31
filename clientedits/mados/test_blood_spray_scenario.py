"""python test_blood_spray_scenario.py

qa/scenarios/blood_spray.lua and blood_spray_cost.lua against a pretend client that does what the real one should: they have to
run to their end without a Lua error, with every check passed, GM mode off and every temporary creature gone. A second time
with a client whose spray does nothing: the checks have to notice."""
import re
import sys
from pathlib import Path

from lupa.lua51 import LuaRuntime

QA = Path(__file__).parent / 'qa'
WORLD = r"""
NOW, FRAME, LOG = 1000, 1 / 60, {}
WORKS = %s
MadosSelfTestLog = {}
local cvars, defaults = { bloodSpray = %s, battleWear = %s, screenshotFormat = "tga" }, { bloodSpray = "1", battleWear = "0.5" }
function GetTime() return NOW end
function GetCVar(n) return cvars[n] end
function GetCVarDefault(n) return defaults[n] end
function SetCVar(n, v) cvars[n] = tostring(v) if n == "battleWear" and tonumber(v) == 0 then MARKS = {} end end
local errors = function(m) error(m) end
function seterrorhandler(f) errors = f end
local frames, clock = {}, 0
function CreateFrame() local f = { scripts = {} } function f:SetScript(k, v) self.scripts[k] = v end function f:RegisterEvent() end table.insert(frames, f) return f end
local function widget() return { UnregisterAllEvents = function() end, Hide = function() end, Show = function() end } end
ActionStatus, UIParent, GameMenuFrame = widget(), widget(), widget()
function HideUIPanel() end
CenturionOptions = { Open = function() end, Close = function() end }
CenturionBloodSprayCheck = { IsVisible = function() return true end, GetChecked = function() return cvars.bloodSpray == "1" end,
    Click = function() cvars.bloodSpray = cvars.bloodSpray == "1" and "0" or "1" end }
function CameraZoomIn() end CameraZoomOut, FlipCameraYaw = CameraZoomIn, CameraZoomIn
function Screenshot() SHOTS = (SHOTS or 0) + 1 end
function debugprofilestart() clock = NOW end
function debugprofilestop() return 1000 * (NOW - clock) end
QUIT = false
function ForceQuit() QUIT = true end

UNITS = { player = { name = "Madosprobe", kind = 1, health = 1700 } }
MADE = {}
local entries = { [1423] = { "Stormwind Guard", 1 }, [5595] = { "Ironforge Guard", 1 }, [16733] = { "Exodar Peacekeeper", 4 }, [1652] = { "Deathguard Burgess", 2 },
    [1520] = { "Rattlecage Soldier", 0 }, [36] = { "Harvest Golem", 0 }, [18103] = { "Arcane Guardian", 0 }, [4493] = { "Scarlet Avenger", 1 } }
GM = false
function UnitName(u) return UNITS[u] and UNITS[u].name end
function UnitHealthMax(u) return UNITS[u] and UNITS[u].health or 0 end
function UnitIsDead(u) return UNITS[u] and UNITS[u].dead end
function UnitReaction() return 5 end

local later = {}
local function After(seconds, what) table.insert(later, { NOW + seconds, what }) end
MARKS, HELD = {}, false
local tints = { [2] = { 0.085, 0.15, 0.018 }, [4] = { 0.02, 0.05, 0.165 } }
local function Mark(u, amount, kind, even)
    if tonumber(cvars.battleWear) <= 0 or not u or HELD then return end
    local m = MARKS[u] or { front = 0, behind = 0, kind = kind }
    m.front, m.behind, m.even, m.kind = math.min(m.front + amount, 1), math.min(m.behind + (even and amount or amount / 5), 1), even, kind
    MARKS[u] = m
end
T = {}
local function Reset() T = { sprays = 0, own = 0, crits = 0, refused = 0, thrown = 0, air = 0, most = 0, player = 0, victim = 0, others = 0, ground = 0, last = 0, blood = 0 } end
Reset()
local function Blow(attacker, victim, damage, crit, delay)
    if cvars.bloodSpray ~= "1" then
        if damage > 0 and victim.kind %% 2 == 1 then Mark(victim, 0.1, 1, true) Mark(attacker, 0.05, 1, true) end
        return
    end
    if damage <= 0 or victim.kind == 0 or not WORKS then return end
    After(delay, function()
        local drops = crit and 52 or 17
        T.sprays, T.own, T.crits, T.thrown, T.last, T.air, T.blood = T.sprays + 1, T.own + 1, T.crits + (crit and 1 or 0), T.thrown + drops, drops, T.air + drops, victim.kind
        T.most = math.max(T.most, T.air)
        Mark(victim, 0.36, victim.kind)
        After(0.25, function()
            T.player, T.victim, T.others, T.ground, T.air = T.player + 5, T.victim + 10, T.others + 5, T.ground + drops - 20, T.air - drops
            Mark(attacker, 0.36, victim.kind)
            for _, u in ipairs(MADE) do if u.name == "Ironforge Guard" then Mark(u, 0.36, victim.kind) end end
        end)
    end)
end
function MadosQABloodSpray(reset)
    local t = T
    if reset then Reset() end
    return cvars.bloodSpray == "1" and 1 or 0, t.sprays, t.own, t.crits, t.refused, t.thrown, t.air, t.most, t.player, t.victim, t.others, t.ground, t.last, t.blood, 20, 80
end
function MadosQABloodRound(a, v, part, crit) a, v = UNITS[a], UNITS[v] if a and v then Blow(a, v, part, crit, 0.5) end return (a and v) and true or false end
function MadosQACrunchRound() end
function MadosQABloodKind(u) u = UNITS[u] return u and u.kind or -1, 1 end
function MadosQABloodClock() end
function MadosQAWearEverybody() end
function MadosQAWear(_, blood, _, _, held) MARKS, HELD = {}, held return 32 end
function MadosQAWearMarks(u)
    local m, t = MARKS[UNITS[u] or 0], nil
    if not m then return nil end
    t = tints[m.kind] or { 0, 0, 0 }
    local v = {}
    for h = 0, 2 do v[4 * h + 1], v[4 * h + 2], v[4 * h + 3], v[4 * h + 4] = m.front, m.even and m.front or 0, m.even and m.front or m.behind, m.even and m.front or 0 end
    return v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], tints[m.kind] and 1 or 0, t[1], t[2], t[3]
end
local melee = 0
function MadosQABloodMelee(count) melee = math.min(count, 28) return melee end
local fighting
function MadosQASecure(code)
    local name = code:match('^TargetUnit%%("(.-)"%%)')
    if name then for _, u in ipairs(MADE) do if u.name == name then UNITS.target = u end end end
    if code:find("FocusUnit") then UNITS.focus = UNITS.target end
    if code:find("ClearTarget") then UNITS.target = nil end
    if code:find("AttackTarget") then fighting = UNITS.target end
    if code:find("StopAttack") then fighting = nil end
end
function SendChatMessage(text)
    if text == ".gm on" then GM = true elseif text == ".gm off" then GM = false
    elseif text == ".die" then UNITS.target.dead = true
    elseif text:find("^.npc add temp") then
        local e = entries[tonumber(text:match("(%%d+)$"))]
        table.insert(MADE, { name = e[1], kind = e[2], health = 700 })
    elseif text:find("^.cast 7384") then Blow(UNITS.player, UNITS.target, 0.1, false, 0.2)
    elseif not text:find("^.go xyz") and not text:find("^.cast 8407") then error("what is " .. text) end
end
function Step()
    NOW = NOW + FRAME
    for i = #later, 1, -1 do if NOW >= later[i][1] then local what = table.remove(later, i)[2] what() end end
    if fighting and math.floor(NOW / 1.2) ~= math.floor((NOW - FRAME) / 1.2) then Blow(UNITS.player, fighting, 0.2, false, 0.4) fighting.hits = (fighting.hits or 0) + 1 fighting.dead = fighting.hits > 6 end
    if melee > 0 and math.random() < 0.33 then Blow({ name = "x" }, { name = "y", kind = 1 }, 0.1, false, 0.4) end
    for _, f in ipairs(frames) do
        local run = f.scripts.OnUpdate
        if run then run(f, FRAME) end
    end
end
"""


def play(name, works, spray, wear):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(WORLD % ('true' if works else 'false', f'"{spray}"', f'"{wear}"'), name='@world')
    lua.execute((QA / 'scenarios' / name).read_text(encoding='utf-8'), name='@' + name)
    g = lua.globals()
    for step in g.MadosSelfTestScenario.values():
        if step[1] == 'cvar': g.SetCVar(step[2], step[3])
        if step[1] == 'run': lua.execute(step[2])
    n = 0
    while not g.QUIT and n < 60 * 600:
        g.Step(); n += 1
    log = list(g.MadosSelfTestLog.values())
    left = [u.name for u in g.MADE.values() if not u.dead]
    return log, n / 60, bool(g.QUIT), bool(g.GM), left


def main():
    failed = 0
    for name, spray, wear in (('blood_spray.lua', '1', '0.5'), ('blood_spray_cost.lua', '0', '0')):
        log, seconds, quit, gm, left = play(name, True, spray, wear)
        bad = [line for line in log if 'CHECK FAIL' in line]
        good = sum('CHECK ok' in line for line in log)
        fine = quit and not bad and not gm and not left and good >= (5 if 'cost' in name else 30)
        print(f'{"ok  " if fine else "FAIL"} {name}: {good} checks passed, {len(bad)} failed, {seconds:.0f} s, ended {quit}, GM mode {gm}, left behind {left}')
        print('\n'.join('     ' + line for line in bad))
        dead, _, quit, gm, left = play(name, False, spray, wear)
        noticed = [line for line in dead if 'CHECK FAIL' in line and 'LUA ERROR' not in line]
        errors = [line for line in dead if 'LUA ERROR' in line]
        fine2 = quit and len(noticed) >= (2 if 'cost' in name else 6) and not gm and not left and not errors
        print(f'{"ok  " if fine2 else "FAIL"} {name}, a spray that does nothing: {len(noticed)} checks notice')
        print('\n'.join('     ' + line for line in errors))
        failed += (not fine) + (not fine2)
        if '-v' in sys.argv: print('\n'.join(line for line in log if not re.search('SPRAY shot', line)))
    return failed


if __name__ == '__main__':
    sys.exit(int(main() > 0))
