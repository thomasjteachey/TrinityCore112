-- How fighters move on the screen over the Gurubashi Arena: a saved match in quick pictures, and then bots who are sent into
-- the ring under it, whose fight must take its place. Run like arena_replay.lua, with -Drive arena_motion_drive.sh and -Sql
-- arena_motion.sql, two minutes and a half.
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

local Live = CenturionArenaScreen_GetLive
local function Saved() return select(3, Live()) end
local function Front() GM(".go xyz -13219.5 245.1 43 0 1.0974", 2) end        -- of the side that faces the Warchief

local function Front() GM(".go xyz -13219.5 245.1 43 0 1.0974", 2) end        -- of the side that faces the Warchief
local function Bar() return tostring(CenturionArenaScreenBar.title:GetText()) end
local function Burst(label, count)
    Log("takes " .. tostring((select(2, Live()))))
    for n = 1, count do
        Log(("shot %s %d"):format(label, n))
        Screenshot()
        wait(0.1)
    end
    Log("takes " .. tostring((select(2, Live()))))
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    GM(".arenascreen replay")
    Front()
    CameraZoomIn(50)
    Check(Until(40, Saved), "a saved match is on: " .. Bar())
    wait(5)
    for n = 1, 4 do Burst("replay", 12) wait(3) end
    Check(Until(75, function() return Live() and not Saved() and Bar():find("Gurubashi Arena") end), "the fight under the screen takes its place: " .. Bar())
    wait(3)
    for n = 1, 2 do Burst("below", 10) wait(2) end
    local stays = true
    for _ = 1, 20 do stays = stays and not Saved() wait(0.25) end
    Check(stays, "and stays: " .. Bar())
    GM(".go xyz -13226.2 228.6 33.3 0 1.13", 2)
    CameraZoomOut(12)
    wait(1)
    Burst("from the arena master", 2)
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
MadosSelfTestScenario = { {"wait", 380}, {"quit"} }
