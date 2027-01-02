-- Flags and buffs that are there and not drawn (UndrawnObjects.cpp): each is broken on purpose, and the client has to
-- name the reason in Logs\UndrawnObjects.log, load it anew and draw it again. On the salt flats, any character that is a GM:
--   -Map 1 -Place '-5588.8,-3752.2,-58,0' -TimeoutSeconds 220
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict. The flag is 179830 (type 24), the buff 179871 (type 6).
local FLAG, BUFF, NEW = 179830, 179871, 179905
local X, Y = -5588.8, -3752.2
local function Log(text) table.insert(MadosSelfTestLog, "UNDRAWN " .. text) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(what, ok, detail) Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(detail))) end
function UdSay(text) SendChatMessage(text, "SAY") end
-- On the ground, looking along x.
function UdGo(dx, dy) UdSay((".go xyz %.1f %.1f"):format(X + dx, Y + dy)) end

local before = 0
function UdWell(what, entry)
    local here, why, reloads, drawn = MadosQAUndrawn(entry)
    Check(what .. ": there and nothing wrong", here and why == "", why)
    Check(what .. ": passed on by the map", drawn, tostring(drawn))
    Check(what .. ": no reload", reloads == before, reloads)
end
function UdBreak(how, entry, reason)
    local here, why, reloads = MadosQAUndrawn(entry, how)
    before = reloads or before
    Check(how .. ": named", here and why and why:find(reason, 1, true), why)
end
function UdMended(how, entry)
    local here, why, reloads, drawn = MadosQAUndrawn(entry)
    Check(how .. ": nothing wrong any more", here and why == "", why)
    Check(how .. ": drawn", drawn, drawn)
    Check(how .. ": one reload", reloads == before + 1, (reloads or 0) - before)
    before = reloads or before
end
function UdGone(entry) local here = MadosQAUndrawn(entry); Check(entry .. " went away", not here, here) end

local steps = { {"wait", 6}, {"run", "UdSay('.gm on')"}, {"wait", 1} }
local function add(...) for _, step in ipairs({...}) do table.insert(steps, step) end end
add({"run", "UdGo(12, 3)"}, {"wait", 2}, {"run", "UdGo(12, 3)"}, {"wait", 2}, {"run", "UdSay('.gobject add temp 179830 112')"}, {"wait", 1},
    {"run", "UdGo(12, -3)"}, {"wait", 2}, {"run", "UdSay('.gobject add temp 179871 109')"}, {"wait", 1},
    {"run", "UdGo(0, 0)"}, {"wait", 8}, {"run", "UdWell('flag', 179830)"}, {"run", "UdWell('buff', 179871)"}, {"shot", "well"})
for _, v in ipairs({
    {"off", FLAG, "switched off"}, {"hidden", BUFF, "hidden in the map"}, {"transparent", FLAG, "transparent"},
    {"unplaced", BUFF, "not in the map"}, {"despawned", FLAG, "end of its animation"}, {"unread", BUFF, "not loaded"}, {"unread", FLAG, "not loaded"},
}) do
    -- An animation has to end first.
    local slow = v[1] == "despawned"
    if slow then add({"run", "MadosQAUndrawn(179830, 'despawned')"}, {"wait", 4}) end
    add({"run", ("UdBreak('%s', %d, '%s')"):format(slow and "despawned (ended)" or v[1], v[2], v[3])}, {"wait", 1}, {"shot", v[1] .. " " .. v[2] .. " broken"}, {"wait", 7},
        {"run", ("UdMended('%s %d', %d)"):format(v[1], v[2], v[2])}, {"shot", v[1] .. " " .. v[2] .. " mended"})
end
-- Pictures that never get their turn: a buff this client has not seen yet.
add({"run", "MadosQAUndrawn(0, 'starve')"}, {"run", "UdGo(12, 0)"}, {"wait", 1}, {"run", "UdSay('.gobject add temp 179905 20')"}, {"wait", 1},
    {"run", "UdGo(0, 0)"}, {"wait", 3}, {"run", "UdBreak('starved', 179905, 'not loaded')"}, {"shot", "starved"}, {"wait", 6},
    {"run", "UdMended('starved', 179905)"}, {"shot", "starved mended"}, {"run", "MadosQAUndrawn(0, 'feed')"},
    {"wait", 33}, {"run", "UdGone(179905)"}, {"run", "UdGone(179830)"}, {"run", "UdGone(179871)"}, {"shot", "all gone"}, {"quit"})
MadosSelfTestScenario = steps
