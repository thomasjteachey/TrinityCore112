-- The screen over the Gurubashi Arena (client: WorldClient/ArenaScreen.cpp, VideoPlayer.cpp, CenturionArenaScreen.lua;
-- server: scripts/Custom/custom_arena_screen.cpp), on the private test realm. It plays real videos from YouTube, about 2 min:
--   pwsh -NoProfile -File tools\tanaris\realm\rts-qa.ps1 -Exe <exe> -Server <commit> -Map 0 -Place '-13226.2,220.6,33.3,1.137'
--        -Scenario clientedits\mados\qa\scenarios\arena_screen.lua -Drive clientedits\mados\qa\scenarios\arena_screen_drive.sh
--        -Sql clientedits\mados\qa\scenarios\arena_screen_npc.sql
-- "CHECK ok" and "CHECK FAIL" lines are the result.
local SHORT, LONG = "jNQXAC9IVRw", "aqz-KE-bpKQ"        -- 19 seconds; over 10 minutes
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

local said
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:SetScript("OnEvent", function(_, _, prefix, message)
    if prefix == "CCGAME" and message:find("^SCREEN:") then
        said = message:match("^SCREEN:(.*)$")
        Log("realm: " .. message)
    end
end)
local function Refused(why, ...)
    said = nil
    CenturionArenaScreen_Add(...)
    Until(3, function() return said end)
    Check(said == "NO:" .. why, ("refused as %s: %s"):format(why, tostring(said)))
end
local function Frames(seconds)
    local count, from = 0, GetTime()
    while GetTime() - from < seconds do count = count + 1 wait(0) end
    return count / (GetTime() - from)
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    SetCVar("contextWindow", 1)             -- off for everybody until it is turned on
    GM(".gm off")                           -- with it on the test character gets what staff get: arena_screen_staff.lua
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    local longest, most, base, minute, percent = CenturionArenaScreen_GetRules()
    Check(longest == 300 and most == 20 and base == 20000 and minute == 20000 and percent == 50, "the prices are the default ones")
    GM(".revive")
    wait(3)
    GM(".modify money 1000000")
    GM(".go xyz -13249 238 33.5 0 0.665", 3)        -- the stands, out of the goblin's reach
    local live = Until(90, function() return CenturionArenaScreen_GetLive() end)    -- with -Drive arena_live_drive.sh
    Log("live before the videos: " .. tostring(CenturionArenaScreen_GetLive()))
    if live then wait(3) Shot("live before the videos") end
    CenturionArenaScreen_Toggle()
    wait(0.5)
    Check(not select(5, Look()) and not CenturionArenaScreenFrameAddress:IsShown(), "without the goblin nothing can be queued")
    Shot("without the goblin")
    Refused("npc", SHORT, 19, 99999999, "from afar")
    CenturionArenaScreen_Toggle()
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    MadosQASecure([[TargetUnit("Flicks Reelspinner")]])
    Check(UnitName("target") == "Flicks Reelspinner", "the goblin is there")
    wait(0.5)
    MadosQASecure([[InteractUnit("target")]])
    Check(Until(4, function() return CenturionArenaScreenFrame:IsShown() end) and select(5, Look()) and CenturionArenaScreenFrameAddress:IsShown(), "talking to him opens the window")
    local window, cost = CenturionArenaScreenFrame, CenturionArenaScreenFrameCost
    Check(window and window:IsShown() and CenturionContextWindow:IsShown(), "the bar and the window are there")
    SetView(2)
    CameraZoomOut(4)
    wait(1)
    Shot("nothing on, the window")
    window:Hide()
    Shot("nothing on")
    local before = Frames(3)
    window:Show()

    -- what the realm refuses, whatever a client says
    Refused("long", SHORT, 301, 99999999, "too long")
    Refused("price", SHORT, 60, 39999, "a copper too little")
    Refused("video", SHORT, 0, 99999999, "no length")

    -- what the window finds out
    local function Type(text)
        window.address:SetText(text)
        wait(0.8)
    end
    Type("hello")
    Check(window.note:GetText() == "That is not the address of a YouTube video.", "no address: " .. tostring(window.note:GetText()))
    Type("https://www.youtube.com/watch?v=" .. LONG)
    Check(Until(16, function() return (window.note:GetText() or ""):find("Too long", 1, true) end), "a long one: " .. tostring(window.note:GetText()))
    Check(window.queue:IsEnabled() ~= 1, "a long one cannot be queued")
    Shot("too long")
    Type("https://youtu.be/" .. SHORT .. "?t=2")
    Check(Until(16, function() return window.queue:IsEnabled() == 1 end), "a short one: " .. tostring(window.result:GetText()))
    local price = 20000 + math.floor(20000 * 19 / 60)
    Check(cost:IsShown() and cost.staticMoney == price, ("costs %s, should be %d"):format(tostring(cost.staticMoney), price))
    Shot("found")

    -- one on an empty queue, one behind it
    local gold = GetMoney()
    window.queue:Click()
    Check(Until(4, function() return GetMoney() ~= gold end) and gold - GetMoney() == price, "paid " .. gold - GetMoney())
    Check(Until(4, function() return select(2, Look()) == 1 end), "it is in the queue")
    gold = GetMoney()
    Refused("price", SHORT, 19, price, "the price of an empty queue")
    CenturionArenaScreen_Add(SHORT, 19, math.floor(price * 1.5), "Again |cffff0000red|r")
    Check(Until(4, function() return GetMoney() ~= gold end) and gold - GetMoney() == math.floor(price * 1.5), "the second costs half as much again: " .. gold - GetMoney())
    Check(Until(4, function() return select(2, Look()) == 2 end), "two in the queue")
    Check(not CenturionArenaScreen_IsStaff(), "with .gm off one is a player")
    CenturionArenaScreen_Move(select(6, CenturionArenaScreen_GetItem(2)), 1)
    CenturionArenaScreen_Remove(select(6, CenturionArenaScreen_GetItem(2)))
    wait(1)
    Check(select(2, Look()) == 2 and CenturionArenaScreen_GetItem(2) and select(2, CenturionArenaScreen_GetItem(2)):find("^Again"), "a player cannot change the queue")
    local _, title, who, mine = CenturionArenaScreen_GetItem(2)
    Check(title == "Again /cffff0000red/r" and who == UnitName("player"):match("^%S+") and mine, ("no colours in a title: %s, from %s / %s, %s"):format(tostring(title), tostring(who), tostring(UnitName("player")), tostring(mine)))

    Check(Until(15, function() return select(4, Look()) == "playing" end), "it plays")
    wait(1.5)
    Shot("playing, the window")
    window:Hide()
    Shot("playing")
    local with = Frames(3)
    SetView(4)
    wait(1)
    Shot("playing, from further back")
    SetView(2)
    SetCVar("arenaScreen", 0)
    wait(0.6)
    Check(select(4, Look()) == "idle", "hidden: nothing plays")
    Shot("hidden")
    Log(("frames a second: %.0f before, %.0f with a video, %.0f hidden"):format(before, with, Frames(3)))
    SetCVar("arenaScreen", 1)
    Check(Until(10, function() return select(4, Look()) == "playing" end), "shown again: it plays")

    Check(Until(25, function() return select(2, Look()) == 1 end), "the first is over, the second comes")
    Check(Until(12, function() local _, _, elapsed, state = Look() return elapsed > 1 and state == "playing" end), "the same video again plays")
    wait(1)
    Shot("the second")

    if live then Check(not CenturionArenaScreen_GetLive(), "a video takes the screen from the fights") end
    for _, place in ipairs({ { "a corner", "-13196 250 45 0 1.99" }, { "the north stand", "-13178 326 38.5 0 4.24" } }) do
        GM(".gm fly on")
        GM(".go xyz " .. place[2], 3)
        Shot("a video from " .. place[1])
    end
    GM(".gm fly off")
    GM(".go xyz -14300 500 10 0", 4)
    Check(not Look() and not CenturionContextWindow:IsShown() and select(4, Look()) == "idle", "in Booty Bay there is nothing of it")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 3)
    Check(Until(12, function() return (Look()) end), "back: it is there again")
    CenturionArenaScreen_Add(SHORT, 200, 99999999, "stays on")
    Check(Until(4, function() local _, count = Look() return count > 0 and CenturionArenaScreen_GetItem(count) == 200 end), "another one")
    while select(2, Look()) > 0 do
        local _, count = Look()
        GM(".arenascreen remove 1", 0.2)
        if not Check(Until(4, function() return select(2, Look()) == count - 1 end), "staff takes one out") then break end
    end
    wait(1)
    Check(select(4, Look()) == "idle", "an empty queue plays nothing")
    GM(".arenascreen", 0.5)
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
