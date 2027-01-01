-- The arena screen with nothing on: the glass with the golden triangle, from close by and from a stand. Run like
-- arena_screen.lua, but with -Drive arena_screen_idle_drive.sh, half a minute.
local Look = CenturionArenaScreen_GetState

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SCREEN %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()

local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        wait(0)
    end
    return true
end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end


local C = { x = -13205.9, y = 271.8 }
local PLACES = { { "the arena master", -13226.2, 228.6, 33.3 }, { "the west stand", -13255.4, 306, 38.2 } }
local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    ResetView(2)
    SetView(2)
    for _, place in ipairs(PLACES) do
        local name, x, y, z = unpack(place)
        GM((".go xyz %.1f %.1f %.1f 0 %.3f"):format(x, y, z, math.atan2(C.y - y, C.x - x) % (2 * math.pi)), 2.5)
        Check(not CenturionArenaScreen_GetLive() and select(4, Look()) ~= "playing", name .. ": nothing is on")
        Shot(name)
    end
    Log("DONE")
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
