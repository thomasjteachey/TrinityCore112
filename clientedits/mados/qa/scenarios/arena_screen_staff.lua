-- Staff with .gm on at the screen over the Gurubashi Arena: free, of any length, without the goblin, the order of the queue,
-- and the gold that goes back for what they take out. On the
-- private test realm, where the test character is staff; it plays real videos from YouTube, about a minute:
--   pwsh -NoProfile -File tools\tanaris\realm\rts-qa.ps1 -Exe <exe> -Server <commit> -Map 0 -Place '-13249,238,33.5,0.665'
--        -Scenario clientedits\mados\qa\scenarios\arena_screen_staff.lua -Drive clientedits\mados\qa\scenarios\arena_screen_staff_drive.sh
--        -Sql clientedits\mados\qa\scenarios\arena_screen_npc.sql
-- "CHECK ok" and "CHECK FAIL" lines are the result. What a player gets: arena_screen.lua.
local SHORT, LONG = "jNQXAC9IVRw", "aqz-KE-bpKQ"        -- 19 seconds; over 10 minutes
local Look, Item = CenturionArenaScreen_GetState, CenturionArenaScreen_GetItem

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
local function Titles()
    local all = {}
    for n = 1, select(2, Look()) do all[n] = select(2, Item(n)) end
    return table.concat(all, ", ")
end
local function Order(want, text)
    local fine = Until(4, function() return Titles() == want end)
    Check(fine, ("%s: %s"):format(text, Titles()))
    wait(0.3)               -- the window looks five times a second
end
local function Add(seconds, title)
    local count = select(2, Look())
    CenturionArenaScreen_Add(SHORT, seconds, 0, title)
    Check(Until(4, function() return select(2, Look()) == count + 1 end), title .. " is in the queue")
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off", 1.5)
    CenturionArenaScreen_Toggle()
    wait(0.5)
    local window = CenturionArenaScreenFrame
    Check(not CenturionArenaScreen_IsStaff() and CenturionArenaScreen_GetRules() == 300 and not window.address:IsShown(), "with .gm off: a player's rules, and the goblin is needed")
    said = nil
    CenturionArenaScreen_Add(SHORT, 19, 99999999, "From afar")
    Check(Until(3, function() return said end) and said == "NO:npc", "with .gm off the realm wants the goblin too: " .. tostring(said))
    GM(".gm on")
    Check(Until(3, function() return CenturionArenaScreen_IsStaff() end), ".gm on is noticed")
    local longest, most, base, minute, percent = CenturionArenaScreen_GetRules()
    Check(longest == 86400 and most == 90 and base == 0 and minute == 0 and percent == 0, "a day long, 90 of them, free")
    while select(2, Look()) > 0 do                  -- left by another test
        local count = select(2, Look())
        CenturionArenaScreen_Remove(select(6, Item(1)))
        if not Until(4, function() return select(2, Look()) < count end) then break end
    end
    -- a player's video, paid for at the goblin: staff take it out, and the gold comes back. One whose owner is away was there
    -- from the start (arena_screen_staff_drive.sh); its gold goes by mail.
    GM(".gm off")
    GM(".modify money 1000000")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 3)
    Check(Until(12, function() return (Look()) and not CenturionArenaScreen_IsStaff() end), "a player beside the goblin")
    local rich = GetMoney()
    CenturionArenaScreen_Add(SHORT, 60, 99999999, "Paid")
    Check(Until(4, function() return GetMoney() == rich - 40000 end), "a player pays: " .. rich - GetMoney())
    GM(".gm on")
    Until(3, function() return CenturionArenaScreen_IsStaff() and select(2, Look()) == 1 end)
    CenturionArenaScreen_Remove(select(6, Item(1)))
    Check(Until(4, function() return GetMoney() == rich end), "the gold is back: " .. GetMoney() - rich)
    Check(Until(4, function() return select(2, Look()) == 0 end), "and the video gone")
    GM(".go xyz -13249 238 33.5 0 0.665", 3)
    Until(12, function() return CenturionArenaScreen_IsStaff() end)
    if not window:IsShown() then CenturionArenaScreen_Toggle() end
    local gold = GetMoney()

    wait(0.5)
    Check(window.address:IsShown() and not window.where:IsShown(), "no goblin needed")
    window.address:SetText("https://www.youtube.com/watch?v=" .. LONG)
    Check(Until(18, function() return window.queue:IsEnabled() == 1 end), "a long one may be queued: " .. tostring(window.result:GetText()))
    Check(window.note:GetText() == "Nothing in front of it. Free in GM mode." and not window.cost:IsShown(), "the window says: " .. tostring(window.note:GetText()))
    Shot("a long one, free")
    window.queue:Click()
    Check(Until(4, function() return select(2, Look()) == 1 end) and Item(1) > 600, "it is in the queue with all its seconds: " .. tostring(Item(1)))
    local movie = select(2, Item(1))
    Add(19, "Two")
    Add(36000, "Three")                             -- ten hours
    Order(movie .. ", Two, Three", "the queue")
    Check(Until(15, function() return select(4, Look()) == "playing" end), "the long one plays")
    wait(1)
    Shot("the buttons on the rows")

    local rows = window.rows
    Check(rows[1].staff[1]:IsEnabled() ~= 1 and rows[1].staff[2]:IsEnabled() == 1 and rows[3].staff[2]:IsEnabled() ~= 1, "the first cannot go up, the last not down")
    local id, _, elapsed = select(6, Item(1)), Look(), select(3, Look())
    rows[2].staff[2]:Click()
    Order(movie .. ", Three, Two", "the second one later")
    Check(select(6, Item(1)) == id and select(3, Look()) >= elapsed and select(4, Look()) == "playing", "the one on the screen went on")
    rows[3].staff[1]:Click()
    Order(movie .. ", Two, Three", "the last one earlier")
    rows[2].staff[1]:Click()
    Order("Two, " .. movie .. ", Three", "the second one to the screen")
    Check(Until(14, function() local _, _, at, state = Look() return at > 0 and at < 15 and state == "playing" end), "it plays from its beginning")
    Shot("the second one came first")
    wait(3)                                         -- arena_screen_staff_drive.sh compares the table with the queue

    rows[1].staff[3]:Click()                        -- his own: at once
    Order(movie .. ", Three", "taken off the screen")
    CenturionArenaScreen_GetItem = function(n)      -- as if somebody had paid for it
        local seconds, title, who, _, replay, number = Item(n)
        return seconds, title, who, false, replay, number
    end
    wait(0.5)
    rows[2].staff[3]:Click()
    wait(0.3)
    local popup = StaticPopup_Visible("CENTURION_ARENA_SCREEN_REMOVE")
    Check(popup and select(2, Look()) == 2, "another's: asks first")
    Shot("asks first")
    if popup then _G[popup .. "Button1"]:Click() end
    Order(movie, "yes takes it out")
    CenturionArenaScreen_GetItem = Item

    said = nil
    CenturionArenaScreen_Add(SHORT, 86401, 0, "Longer than a day")
    Check(Until(3, function() return said end) and said == "NO:long", "longer than a day: " .. tostring(said))
    window.match:Click()
    Check(Until(4, function() return rows[1].match end), "the saved matches are listed")
    Check(not rows[1].staff[1]:IsShown(), "no buttons on them")
    wait(0.3)
    Shot("the saved matches")
    if rows[1].match then
        rows[1]:Click()
        window.queue:Click()
        Check(Until(4, function() return select(2, Look()) == 2 end) and select(5, Item(2)), "a saved match is free too")
    end
    window.video:Click()
    wait(0.3)
    Check(rows[1].staff[1]:IsShown(), "the buttons are back")
    Check(GetMoney() == gold, "nothing was paid")
    while select(2, Look()) > 0 do
        local count = select(2, Look())
        CenturionArenaScreen_Remove(select(6, Item(1)))
        if not Check(Until(4, function() return select(2, Look()) == count - 1 end), "one less") then break end
    end
    Add(19, "Left alone")
    GM(".gm off")                                   -- it is saved with the character: never leave it on
    Check(Until(3, function() return not CenturionArenaScreen_IsStaff() end) and CenturionArenaScreen_GetRules() == 300, ".gm off is noticed")
    wait(0.5)
    Check(not rows[1].staff[1]:IsShown() and not window.address:IsShown(), "the buttons and the address are gone")
    CenturionArenaScreen_Remove(select(6, Item(1)))
    wait(1)
    Check(select(2, Look()) == 1, "and the realm lets nobody remove anything")
    GM(".arenascreen remove 1")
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
