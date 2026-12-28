-- The second moon, the Blue Child, which the original client draws fully transparent. Run with
--   -Map 1 -Place '-1777.2,-198.8,-9.0,2.41'     (Mulgore, below Thunder Bluff, looking north-west)
-- It goes round in 1.7 days and stands 2 to 55 degrees high in the north-west for eight hours of them. The realm's
-- date counts and the hour is the client's own (hdTime), so the scenario looks for the hour of this date's night at
-- which it stands highest, and stops when there is none: try the next day.
-- (Not in Ulduar, whose clock stands at midnight: its star dome hides both moons.)
-- The pictures are the verdict: looking higher and higher in first person.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f MOON %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

-- DayNight.cpp, s_moon2Theta: part of its round -> degrees above the horizon
local PATH = { { 0, 55 }, { 0.0034722, 55 }, { 0.1666667, -10 }, { 0.9166667, -10 }, { 0.9965278, 55 }, { 1, 55 } }
local function Height(day, hour)
    local round = ((day + hour / 24) / 1.7) % 1
    for i = 2, #PATH do
        local a, b = PATH[i - 1], PATH[i]
        if round <= b[1] then return a[2] + (b[2] - a[2]) * (round - a[1]) / (b[1] - a[1]) end
    end
end

function MoonPick()
    local _, month, dayOfMonth, year = CalendarGetDate()
    local day = math.floor(time({ year = year, month = month, day = dayOfMonth, hour = 0 }) / 86400)
    local best, height = nil, 5
    for _, hour in ipairs({ 20, 21, 22, 23, 0, 1, 2, 3, 4, 5 }) do
        if Height(day, hour) > height then best, height = hour, Height(day, hour) end
    end
    Log(("realm date %d-%02d-%02d: %s"):format(year, month, dayOfMonth, best and ("%d:00, %.0f degrees high"):format(best, height) or "not up at night"))
    if not best then
        ForceQuit()
        return
    end
    SetCVar("hdTime", best)
    SetCVar("hdDayNightSnap", (tonumber(GetCVar("hdDayNightSnap")) or 0) + 1)
end

MadosSelfTestScenario = { {"wait", 6}, {"run", "MoonPick()"}, {"hideui"}, {"zoom", -50}, {"wait", 4}, {"shot", "level"} }
local function Add(step) table.insert(MadosSelfTestScenario, step) end
-- The camera's moves count from the last key or mouse event, of which there is none here: the speed is tiny and the
-- time since then long, so every step is some 5 to 10 degrees.
for i = 1, 10 do
    Add({"run", "MoveViewDownStart(0.0015)"}) Add({"wait", 0.3}) Add({"run", "MoveViewDownStop()"}) Add({"wait", 0.2})
    Add({"shot", "up " .. i})
end
Add({"cvar", "hdTime", "-1"}) Add({"quit"})
