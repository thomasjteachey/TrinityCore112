-- The screen over the Gurubashi Arena at three heights, one after the other, from where people stand, and the cable it hangs on
-- up to the sky. Run with -Drive arena_hang_drive.sh, a minute. The longest queue, 11 to 13, tells
-- which height is on.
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
-- The last number: how long the camera is tipped to look up. The sand last: who leaves it by teleport dies.
local PLACES = {
    { "the arena master", -13226.2, 228.6, 33.3, 0.07 }, { "the west stand", -13255.4, 306, 38.2, 0 }, { "the sand", -13206, 236, 23, 0 },
}
local script = coroutine.create(function()
    wait(4)
    Log("START")
    GM(".revive", 0.3)
    GM(".gm off", 0.3)
    for height = 1, 3 do
        Check(Until(60, function() return Look() and select(2, CenturionArenaScreen_GetRules()) == 10 + height end), "height " .. height .. " is told")
        GM(".revive", 1)
        for _, place in ipairs(PLACES) do
            local name, x, y, z, up = unpack(place)
            ResetView(2)
            SetView(2)
            GM((".go xyz %.1f %.1f %.1f 0 %.3f"):format(x, y, z, math.atan2(C.y - y, C.x - x) % (2 * math.pi)), 2)
            if up > 0 then
                MoveViewDownStart(0.12)
                wait(up)
                MoveViewDownStop()
                wait(0.4)
            end
            Shot(height .. " " .. name)
        end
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
