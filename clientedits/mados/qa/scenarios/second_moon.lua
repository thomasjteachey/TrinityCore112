-- The second moon, the Blue Child, which the original client draws fully transparent. Run with
--   -Map 1 -Place '-7100,-3770,9,2.41'     (Tanaris, open ground by Gadgetzan, looking north-west)
-- on a day when it is up at night: it goes round in 1.7 days and stands 2 to 55 degrees high in the north-west for
-- eight hours of them. The date counts and the hour is hdTime's, so HOUR below has to suit the day. For the unix day
-- number d of the realm's date (its midnight / 86400) and the hour h it is up while ((d + h / 24) / 1.7) % 1 is under
-- 0.14 or over 0.93, and highest at 0: 27 December 2026 at 19:00, 31 December at 5:00.
-- (Not in Ulduar, whose clock stands at midnight: its star dome hides both moons.)
-- The pictures are the verdict: looking higher and higher in first person, at night and by day.
local HOUR, DAYLIGHT = "20.5", "17"
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f MOON %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

function MoonWhere()
    local _, month, day, year = CalendarGetDate()
    Log(("%s, realm date %d-%02d-%02d, hdTime %s"):format(GetZoneText(), year, month, day, tostring(GetCVar("hdTime"))))
end

MadosSelfTestScenario = {
    {"wait", 6}, {"cvar", "hdTime", HOUR}, {"cvar", "hdDayNightSnap", "1"}, {"run", "MoonWhere()"},
    {"hideui"}, {"zoom", -50}, {"wait", 3}, {"shot", "level"},
}
local function Add(step) table.insert(MadosSelfTestScenario, step) end
for i = 1, 7 do
    Add({"run", "MoveViewDownStart(0.1)"}) Add({"wait", 0.8}) Add({"run", "MoveViewDownStop()"}) Add({"wait", 0.2})
    Add({"shot", "up " .. i})
end
Add({"cvar", "hdTime", DAYLIGHT}) Add({"cvar", "hdDayNightSnap", "2"}) Add({"wait", 2}) Add({"shot", "by day"})
for i = 1, 4 do
    Add({"run", "MoveViewUpStart(0.1)"}) Add({"wait", 0.8}) Add({"run", "MoveViewUpStop()"}) Add({"wait", 0.2})
    Add({"shot", "by day, down " .. i})
end
Add({"cvar", "hdTime", "-1"}) Add({"quit"})
