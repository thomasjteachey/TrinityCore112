-- Saved arena matches on the screen over the Gurubashi Arena (server: custom_arena_film.cpp): one comes on by itself, one is
-- queued for gold at the goblin and stays on while a video is queued behind it, the video follows, and then a live fight, which
-- arena_replay_drive.sh makes. The test realm's table character_arena_replays needs at least two matches of over a minute
-- (copy rows of a real realm's). Six minutes at most:
--   pwsh -NoProfile -File tools\tanaris\realm\rts-qa.ps1 -Exe <exe> -Server <commit> -Map 0 -Place '-13226.2,220.6,33.3,1.137'
--        -Scenario clientedits\mados\qa\scenarios\arena_replay.lua -Drive clientedits\mados\qa\scenarios\arena_replay_drive.sh
--        -Sql clientedits\mados\qa\scenarios\arena_screen_npc.sql -TimeoutSeconds 480
local SHORT = "jNQXAC9IVRw"     -- 19 seconds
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

local said
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:RegisterEvent("CHAT_MSG_SYSTEM")
listener:SetScript("OnEvent", function(_, event, prefix, message)
    if event == "CHAT_MSG_SYSTEM" then
        Log("system: " .. prefix)
    elseif prefix == "CCGAME" and message:find("^SCREEN:") then
        said = message:match("^SCREEN:(.*)$")
        Log("realm: " .. message)
    end
end)
local function Refused(why, ...)
    said = nil
    CenturionArenaScreen_AddReplay(...)
    Until(3, function() return said end)
    Check(said == "NO:" .. why, ("refused as %s: %s"):format(why, tostring(said)))
end
local function Photos(label, count, apart)
    for n = 1, count do
        Log("takes " .. tostring((select(2, Live()))))
        Shot(label .. " " .. n)
        wait(apart)
    end
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    SetCVar("contextWindow", 1)             -- off for everybody until it is turned on
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".modify money 1000000")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    GM(".arenascreen replay")
    Front()
    CameraZoomIn(50)
    local from = GetTime()
    Check(Until(60, Saved), ("nobody fights: a saved match comes on by itself, after %.0f s: %s"):format(GetTime() - from, tostring(Live())))
    wait(4)
    Check(CenturionContextWindow.title:GetText():find("^Replay: "), "the bar says so: " .. tostring(CenturionContextWindow.title:GetText()))
    Photos("by itself", 3, 5)

    GM(".gm fly off")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    MadosQASecure([[TargetUnit("Flicks Reelspinner")]])
    wait(0.5)
    MadosQASecure([[InteractUnit("target")]])
    Check(Until(4, function() return CenturionArenaScreenFrame and CenturionArenaScreenFrame:IsShown() end), "talking to the goblin opens the window")
    local window, cost = CenturionArenaScreenFrame, CenturionArenaScreenFrameCost
    wait(0.5)
    Check(window.address:IsShown() and not window.pick:IsShown() and window.video:GetChecked(), "first it asks for a video")
    Shot("the window, a video")
    window.match:Click()
    Check(Until(4, function() return window.rows[2]:IsShown() and window.rows[2].match end), "it lists the saved matches")
    wait(0.3)
    for _, row in ipairs(window.rows) do
        if row:IsShown() and row.match then Log(("match: %s | %s | %s"):format(row.name:GetText(), row.who:GetText(), row.length:GetText())) end
    end
    Check(not window.address:IsShown() and window.pick:IsShown() and window.queue:IsEnabled() ~= 1, "nothing is picked yet")
    local match = window.rows[1].match
    window.rows[1]:Click()
    wait(0.4)
    local price = 20000 + math.floor(20000 * match.seconds / 60)
    Check(cost:IsShown() and cost.staticMoney == price and window.queue:IsEnabled() == 1, ("costs %s, should be %d"):format(tostring(cost.staticMoney), price))
    Shot("the window, a match")
    Refused("price", match.replay, price - 1)
    Refused("replay", 4000000, 99999999)
    window.rows[1]:Click()
    wait(0.3)
    local gold = GetMoney()
    window.queue:Click()
    Check(Until(4, function() return GetMoney() ~= gold end) and gold - GetMoney() == price, "paid " .. gold - GetMoney())
    Check(Until(4, function() return select(2, Look()) == 1 end), "it is in the queue")
    local seconds, title, who, mine, replay = CenturionArenaScreen_GetItem(1)
    Check(seconds == match.seconds and title == match.who and mine and replay, ("as picked: %s, %s, from %s"):format(tostring(seconds), tostring(title), tostring(who)))
    from = GetTime()
    Check(Until(15, function() local _, _, elapsed = Look() return elapsed > 0 and Saved() end), ("it is on after %.1f s: %s"):format(GetTime() - from, tostring(Live())))
    wait(2)
    CenturionArenaScreen_Add(SHORT, 19, 99999999, "a video behind it")
    Check(Until(4, function() return select(2, Look()) == 2 end), "a video is queued behind it")
    local stayed = true
    for _ = 1, 20 do stayed = stayed and Saved() wait(0.1) end
    Check(stayed and select(4, Look()) == "idle", "the match stays on, and no video plays")
    Shot("the window, the queue hidden behind the list")
    window.video:Click()
    wait(0.4)
    Shot("the window, the queue")
    window:Hide()
    GM(".gm fly on")
    Front()
    Photos("queued", 4, 7)

    GM(".arenascreen remove 1")
    Check(Until(15, function() return select(4, Look()) == "playing" end) and not Live(), "the video follows and plays")
    wait(2)
    Shot("the video")
    Check(Until(30, function() return select(2, Look()) == 0 end), "it is over")
    Check(Until(120, function() return Live() and not Saved() end), "a live fight: " .. tostring(Live()))
    wait(4)
    Check(Live() and CenturionContextWindow.title:GetText():find(Saved() and "^Replay: " or "^Live: "), "the bar says so: " .. tostring(CenturionContextWindow.title:GetText()))
    Photos("live", 3, 4)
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
