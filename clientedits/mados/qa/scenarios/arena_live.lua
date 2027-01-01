-- The live fights on the screen over the Gurubashi Arena, which are on while nobody has a video: run with arena_live_drive.sh,
-- which makes bots fight somewhere on the test realm. Photographs from right in front of a side, of a corner and from the
-- stands, and what each picture costs. Four minutes at most.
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

local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    -- In front of the side that faces the Warchief, at the height of its middle.
    GM(".go xyz -13219.5 245.1 43 0 1.0974", 3)
    CameraZoomIn(50)
    Check(Until(120, Live), "a fight is on")
    wait(3)
    local seen, last, since = 0, nil, 0
    local stop = GetTime() + 100
    while GetTime() < stop and seen < 20 do
        local title, cost = Live()
        if title then
            if title ~= last then
                Log("live: " .. title)
                last, since = title, 0
                wait(3)
            end
            since, seen = since + 1, seen + 1
            title, cost = Live()
            Log("takes " .. tostring(cost))
            Shot(tostring(title))
            if since >= 5 then GM(".arenascreen next", 1) end
        end
        wait(2)
    end
    Check(seen >= 5, "there was something to see")
    Check(Until(40, Live), "one is on for the other places")
    GM(".go xyz -13249 238 33.5 0 0.665", 3)
    Shot("the mailbox")
    Log("takes " .. tostring(select(2, Live())))
    GM(".go xyz -13196 250 45 0 1.99", 3)       -- at a corner
    Shot("a corner")
    GM(".go xyz -13178 326 38.5 0 4.24", 3)
    Shot("the north stand")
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
MadosSelfTestScenario = { {"wait", 290}, {"quit"} }
