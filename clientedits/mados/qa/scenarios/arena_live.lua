-- The live fights on the screen over the Gurubashi Arena, which are on while nobody has a video: run with arena_live_drive.sh,
-- which makes bots fight somewhere on the test realm. Photographs from right in front of a side and from the stands, and what
-- it costs in frames. Five minutes at most.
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
local function Frames(seconds)
    local from, count = GetTime(), 0
    while GetTime() - from < seconds do
        wait(0)
        count = count + 1
    end
    return count / (GetTime() - from)
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    -- In front of the side that faces east, at the height of its middle.
    GM(".go xyz -13168 271.8 44 0 3.1416", 3)
    CameraZoomIn(50)
    Check(Until(120, Live), "a fight is on")
    local seen, kinds, last, since = 0, {}, nil, 0
    local stop = GetTime() + 120
    while GetTime() < stop and seen < 12 do
        local title = Live()
        if title then
            if title ~= last then
                Log("live: " .. title)
                last, since = title, 0
                kinds[title:match("^Duel") or title:match("^Mok") or title:match(" in ") and "fight" or "match"] = true
                wait(2.5)
            end
            since = since + 1
            seen = seen + 1
            Shot(title)
            if since >= 4 then GM(".arenascreen next", 1) last = nil end
        end
        wait(7)
    end
    for kind in pairs(kinds) do Log("seen: " .. kind) end
    Check(Until(40, Live), "one is on for the frames")
    for round = 1, 2 do
        SetCVar("arenaScreen", "0") wait(1)
        local off = Frames(5)
        SetCVar("arenaScreen", "1") wait(1)
        local on = Frames(5)
        Log(("frames a second: %.1f without, %.1f with, live %s"):format(off, on, tostring(Live())))
    end
    GM(".go xyz -13249 238 33.5 0 0.665", 3)
    Shot("the mailbox")
    GM(".go xyz -13178 326 38.5 0 4.24", 3)
    Shot("the north stand")
    -- A video comes first, and the fights come back after it.
    GM(".modify money 1000000")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    CenturionArenaScreen_Add("aqz-KE-bpKQ", 200, 99999999, "Big Buck Bunny")
    Check(Until(6, function() return select(2, Look()) == 1 and not Live() end), "a video takes the screen")
    Check(Until(15, function() return select(4, Look()) == "playing" end), "it plays")
    GM(".arenascreen remove 1", 0.5)
    Check(Until(20, Live), "and the fights come back")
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
