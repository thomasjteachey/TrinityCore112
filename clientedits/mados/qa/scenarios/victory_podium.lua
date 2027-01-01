-- The victory podium at the end of real matches on CenturionDev. Run it through victory_podium_run.sh, which puts a line
--   PODIUM = { matches = { "Arathi Basin", "arena" }, side = "horde", full = false }
-- before this file. A battleground is queued for from the PvP window, "arena" is a 3v3 skirmish from the battlemaster in
-- Orgrimmar. The test account is a GM: the scenario starts and ends each match itself, so the pictures begin before the end.
--
-- Of every match: how long after the end the picture is black and when the podium is seen, that the three winners are in
-- the picture, that Show Scoreboard and Leave Battleground are there from the first moment on and in nobody's way, that
-- the scores open to the left of the podium, that nobody can be targeted and nobody can walk away, and that nothing of it is
-- left outside. The hard control column is looked at during the match and after it.
-- A full run begins with a short match on the same map while the driver has the server's conf key off: its end has to be the
-- stock one, without the column. Its next match also turns the option off and on again, uses Show Podium, and closes and
-- opens the scores.
-- PODIUM.form (the run script's "form", with "arena"): the player wears a helm and a breastplate and ends the match in the look
-- of a cat, on the side that wins; of three winners each has a place. Look at the last pictures: no cube, no bare chest.
-- "CHECK ok/FAIL" lines are the verdict.
PODIUM = PODIUM or { matches = { "Arathi Basin" }, side = "horde", full = true }
local WHO = UnitName("player")
local where
local shotCount = 0
local function L(text) table.insert(MadosSelfTestLog, ("%.2f POD %s"):format(GetTime(), text)) end
local function Check(good, text) L(("CHECK %s %s"):format(good and "ok" or "FAIL", text)) end
seterrorhandler(function(message) L("LUA ERROR " .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Shot(label)
    shotCount = shotCount + 1
    L(("shot %d %s"):format(shotCount, label))
    Screenshot()
    Sleep(1)
end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local events = CreateFrame("Frame")
events:RegisterEvent("UI_ERROR_MESSAGE")
events:RegisterEvent("CHAT_MSG_SYSTEM")
events:SetScript("OnEvent", function(_, event, message) L(event .. " " .. tostring(message)) end)

local function Say(text) SendChatMessage(text, "SAY") end
local function Quit(why)
    L("quit: " .. why)
    Sleep(1)
    ForceQuit()
    Sleep(60)
end

-- Screenshots at 12 a second, for the GIF.
local burstUntil, burstNext = 0, 0
local function Burst(seconds)
    L(("burst from shot %d"):format(shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

-- When the match ended, when the picture went black and when the podium was there, frame by frame.
-- The Play of the Game, where the realm has that on, comes first: everything counts from its end then.
local playing, ended, played, begun, shown, buttonless
local animations            -- of each winner, frame by frame (Types.h in the client: 0 stands, 193 hovers)
local watch = CreateFrame("Frame")
watch:SetScript("OnUpdate", function()
    local now = GetTime()
    for place = 1, shown and MadosQAPodiumAnimation and 3 or 0 do
        local animation = MadosQAPodiumAnimation(place)
        if animation then animations[place] = animations[place] or {} animations[place][animation] = true end
    end
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
    if playing and not ended and GetBattlefieldWinner() then
        ended = now
        L("the match is over")
    end
    if ended and not begun and CenturionPlayOfTheGame and CenturionPlayOfTheGame("state") == "playing" then
        if not played then L("the Play of the Game first") end
        played, burstUntil = now, math.max(burstUntil, now + 4)
    end
    local frame = CenturionVictoryPodium
    if not ended or shown or not frame or not frame:IsVisible() then return end
    if not begun then begun = now end
    if not (frame.scores:IsVisible() and frame.leave:IsVisible()) then buttonless = true end
    if CenturionPodium_IsReady() then
        shown, burstUntil = now, math.max(burstUntil, now + 13.5)
        L(("the podium shows %.2f s after the end, black %.2f s after it"):format(now - (played or ended), begun - (played or ended)))
    end
end)

local function Rect(frame, left, top, right)
    local scale = frame:GetEffectiveScale()
    return (frame:GetLeft() + (left or 0)) * scale, (frame:GetBottom()) * scale, (frame:GetRight() - (right or 0)) * scale, (frame:GetTop() - (top or 0)) * scale
end

-- Where the edge of each winner's step is on the screen, in parts of it.
local function Anchors(when)
    local anchors = {}
    for index = 1, CenturionPodium_GetNumPlaces() do
        local x, y = CenturionPodium_GetAnchor(index)
        L(("%s: step %d at %s"):format(when, index, x and ("%.3f %.3f"):format(x, y) or "nowhere"))
        if x then table.insert(anchors, { x, y }) end
    end
    return anchors
end
local function Between(anchors, left, right)
    for _, anchor in ipairs(anchors) do
        if anchor[1] < left or anchor[1] > right or anchor[2] < 0.12 or anchor[2] > 0.8 then return false end
    end
    return #anchors > 0
end
-- The right edge of the scoreboard's art, in parts of the screen.
local function ScoresEdge() return select(3, Rect(WorldStateScoreFrame, 13, 18, 117)) / (UIParent:GetWidth() * UIParent:GetEffectiveScale()) end

-- The column behind the battleground's own ones: there, filled, sorted by a click on it, and beside the others.
local function LookAtColumn(when, off)
    local columns = GetNumBattlefieldStats()
    local title = columns > 0 and GetBattlefieldStatInfo(columns) or nil
    L(("%s: %d columns of its own, the last is %s"):format(when, columns, tostring(title)))
    if off then
        return Check(title ~= "Hard CC", when .. ": no hard control column without the server's half")
    end
    Check(title == "Hard CC", when .. ": the hard control column is there")
    if title ~= "Hard CC" then return end
    SortBattlefieldScoreData("stat" .. columns)
    Sleep(0.3)
    local total, sorted, down, up, last = 0, {}, true, true, nil
    for row = 1, GetNumBattlefieldScores() do
        local name, killingBlows, kills, deaths, _, faction, _, race, class, _, damage, healing = GetBattlefieldScore(row)
        local seconds = GetBattlefieldStatData(row, columns)
        L(("  %s side %s, %s %s: %d KB, %d HK, %d deaths, %d damage, %d healing, %d s of control"):format(tostring(name), tostring(faction), tostring(race), tostring(class), killingBlows or 0, kills or 0, deaths or 0, damage or 0, healing or 0, seconds))
        if last then down, up = down and seconds <= last, up and seconds >= last end
        last, total = seconds, total + seconds
    end
    L(("%s: %d s of control in all"):format(when, total))
    Check(down or up, when .. ": a click on the column sorts by it")
    if WorldStateScoreFrame:IsShown() then
        local header = _G["WorldStateScoreColumn" .. columns]
        Check(header:IsVisible() and _G["WorldStateScoreColumn" .. columns .. "Text"]:GetText() == "Hard CC", "its header is on the scoreboard")
        Check(not WorldStateScoreFrameHonorGained:IsVisible() or header:GetRight() <= WorldStateScoreFrameHonorGained:GetRight(), "it stands before the last column")
        Check(header:GetRight() * header:GetEffectiveScale() <= select(3, Rect(WorldStateScoreFrame, 13, 18, 117)), "it is inside the scoreboard")
    end
    return total
end

-- From the end on: the podium alone, then the scores beside it.
local function LookAtPodium()
    while not shown and GetTime() < (played or ended) + 8 do Sleep(0.1) end
    local free = played or ended        -- since when the screen is the podium's
    local until_
    local count = CenturionPodium_GetNumPlaces()
    for index = 1, count do L(("place %d: %s, %s, reason %d, value %d"):format(index, CenturionPodium_GetPlace(index))) end
    Check(count == 3, count .. " winners are named")
    Check(begun and begun - free < 0.5, ("it begins at once (%.2f s)"):format(begun and begun - free or -1))
    Check(shown and shown - free < 4, ("it is seen after %.2f s"):format(shown and shown - free or -1))
    if not shown then return false end
    Sleep(2)
    Check(not UIParent:IsShown() and not buttonless and CenturionVictoryPodiumLeave:IsEnabled() == 1, "alone on the screen, with both buttons from the start")
    local anchors = Anchors("alone")
    Check(#anchors == count and Between(anchors, 0.1, 0.9), "all of them are in the picture")
    Check(#anchors == 3 and anchors[2][1] < anchors[1][1] and anchors[1][1] < anchors[3][1] and anchors[1][2] > anchors[2][2] and anchors[2][2] > anchors[3][2], "2nd, 1st and 3rd from the left, the 1st highest")
    local x, y = GetPlayerMapPosition("player")
    MadosQASecure("TargetNearestFriend()")
    MadosQASecure("MoveForwardStart()")
    Sleep(1)
    MadosQASecure("MoveForwardStop()")
    local toX, toY = GetPlayerMapPosition("player")
    Check(not UnitExists("target"), "nobody is targeted")
    Check(math.abs(toX - x) + math.abs(toY - y) < 0.0005, "nobody walks away")
    until_ = shown + 12
    while not UIParent:IsShown() and GetTime() < until_ do Sleep(0.1) end
    Sleep(2.5)
    Check(WorldStateScoreFrame:IsVisible() and WorldStateScoreFrameLeaveButton:IsVisible() and WorldStateScoreFrameLeaveButton:IsEnabled() == 1, "the scores open by themselves, with their leave button")
    L(("the scores end at %.3f of the screen"):format(ScoresEdge()))
    Check(select(1, Rect(WorldStateScoreFrame, 13)) >= 0 and Between(Anchors("beside the scores"), ScoresEdge(), 1), "the podium is right of them")
    for place = 1, MadosQAPodiumAnimation and count or 0 do
        Check(animations[place] and animations[place][0] and not animations[place][193], ("winner %d stands, and does not hover"):format(place))
    end
    return true
end

local function JoinBattleground(wanted)
    local index
    for n = 1, 40 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name:find(wanted, 1, true) then index = n end
    end
    if not index then return L(wanted .. " is not in the list") end
    ShowUIPanel(PVPParentFrame)
    PVPParentFrameTab2:Click()
    Sleep(1)
    RequestBattlegroundInstanceInfo(index)
    Sleep(2)
    MadosQASecure("JoinBattlefield(0)")
    Sleep(1)
    HideUIPanel(PVPParentFrame)
end

-- The arena battlemaster's window: the Arena Master's (CENTURION_ArenaMaster.lua), which puts the stock one away, or that one.
local function ArenaWindow() return ArenaFrame:IsShown() or CenturionArenaMaster ~= nil and CenturionArenaMaster:IsShown() end
local function JoinSkirmish()
    if CenturionArenaMaster and CenturionArenaMaster:IsShown() then
        SendAddonMessage("CCGAMEREQ", "ARENAMASTER:JOIN:S:3:0", "WHISPER", UnitName("player"))      -- as its Join button does: 3v3, alone
        CenturionArenaMaster:Hide()
    else
        MadosQASecure("JoinBattlefield(2)")         -- the second practice row: a 3v3 skirmish
        HideUIPanel(ArenaFrame)
    end
end

-- The battlemaster opens the arena window by gossip or at once; three ways to talk to him, one after the other.
local function JoinArena()
    SetCVar("autointeract", "1")
    SetCVar("softTargetInteract", "3")
    SetCVar("SoftTargetInteractArc", "2")
    SetCVar("SoftTargetInteractRange", "10")
    Sleep(1)
    for _, way in ipairs({ "RunBinding('INTERACTTARGET')", 'TargetUnit("Zeggon Botsnap") InteractUnit("target")', "RunBinding('INTERACTTARGET')" }) do
        L(("talk: %s; in reach %s, target %s, near %s, zone %s"):format(way, tostring(UnitName("softinteract")), tostring(UnitName("target")), tostring(CheckInteractDistance("target", 3)), tostring(GetSubZoneText())))
        MadosQASecure(way)
        Sleep(2)
        local options = { GetGossipOptions() }
        if #options > 0 and not ArenaWindow() then
            L("gossip: " .. table.concat({ tostringall(unpack(options)) }, "; "))
            SelectGossipOption(1)
            Sleep(2)
        end
        if ArenaWindow() then break end
    end
    L("arena window " .. tostring(ArenaWindow()))
    Shot("battlemaster")
    JoinSkirmish()
end

local function Outside()
    WorldStateScoreFrameLeaveButton:Click()
    local left = GetTime()
    while select(2, IsInInstance()) ~= "none" and GetTime() < left + 20 do Sleep(0.2) end
    Check(select(2, IsInInstance()) == "none", ("Leave Battleground left the match (%.1f s)"):format(GetTime() - left))
    Sleep(3)
    Check(UIParent:IsShown() and not WorldStateScoreFrame:IsShown() and not (CenturionVictoryPodium and CenturionVictoryPodium:IsVisible()) and CenturionPodium_GetNumPlaces() == 0, "nothing of it is left outside")
end

-- The realms the feature is not switched on for: everything as it always was.
local function KeyOff()
    Sleep(12)
    RequestBattlefieldScoreData()
    Sleep(1)
    LookAtColumn("with the conf key off", true)
    Say((".bgend %s %s"):format(WHO, PODIUM.side))
    local over = GetTime() + 10
    while not ended and GetTime() < over do Sleep(0.1) end
    if not ended then return Check(false, "the match with the conf key off ended") end
    while played and GetTime() < played + 2 do Sleep(0.1) end
    Sleep(3)
    Check(CenturionPodium_GetNumPlaces() == 0 and not begun and not CenturionVictoryPodium and not CenturionVictoryPodiumAgain, "with the conf key off there is no podium and no button for one")
    Check(UIParent:IsShown() and WorldStateScoreFrame:IsVisible() and WorldStateScoreFrameLeaveButton:IsVisible() and GetNumBattlefieldScores() > 1, "with the conf key off the scores open as ever, with everybody in them")
    LookAtColumn("the end with the conf key off", true)
    Shot("the end with the conf key off")
    Outside()
end

local function Match(full, off)
    playing, ended, played, begun, shown, buttonless, animations = false, nil, nil, nil, nil, nil, {}
    L("where " .. where .. ", podium functions " .. tostring(CenturionPodium_Show ~= nil) .. ", option " .. tostring(GetCVar("victoryPodium")))
    if where == "arena" then JoinArena() else JoinBattleground(where) end
    local invited
    for _ = 1, 45 do
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then
                MadosQASecure(("AcceptBattlefieldPort(%d, 1)"):format(queue))
                invited = true
            end
        end
        if invited then break end
        Sleep(1)
    end
    if not invited then return Check(false, "invited to " .. where) end
    StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
    for _ = 1, 30 do
        if select(2, IsInInstance()) ~= "none" then break end
        Sleep(1)
    end
    Sleep(4)
    L(("in %s, %s"):format(tostring((GetInstanceInfo())), tostring(select(2, IsInInstance()))))
    Check(not GetBattlefieldWinner() and not (CenturionVictoryPodium and CenturionVictoryPodium:IsVisible()), "nothing is left of the match before")
    playing = true
    Say(".bgstart " .. WHO)
    if off then return KeyOff() end
    if PODIUM.form then
        for _, item in ipairs({ 16866, 16865 }) do Say(".additem " .. item) end      -- Helm and Breastplate of Might
        Sleep(2)
        for _, item in ipairs({ 16866, 16865 }) do MadosQASecure(("EquipItemByName(%d)"):format(item)) Sleep(1) end
        L(("wears %s and %s"):format(tostring(GetInventoryItemID("player", 1)), tostring(GetInventoryItemID("player", 5))))
        PODIUM.side = GetBattlefieldArenaFaction() == 0 and "horde" or "alliance"
    end
    Sleep(42)           -- until the bots have met and done something worth a place
    RequestBattlefieldScoreData()
    Sleep(1)
    LookAtColumn("during the match")
    if PODIUM.form then
        Say(".cheat god on")
        MadosQASecure("TargetNearestEnemy()")
        Sleep(0.5)
        L("hurts " .. tostring(UnitName("target")))
        Say(".damage 700")
        Sleep(1)
        MadosQASecure("TargetUnit('player')")
        Sleep(0.5)
        Say(".morph 892")
        Sleep(1)
    end
    Burst(17)
    Sleep(1.5)
    if not ended then Say((".bgend %s %s"):format(WHO, PODIUM.side)) end
    local over = GetTime() + 10
    while not ended and GetTime() < over do Sleep(0.1) end
    if not ended then return Check(false, "the match in " .. where .. " ended") end
    L(("winner %s, own side %s"):format(tostring(GetBattlefieldWinner()), tostring(UnitFactionGroup("player"))))
    local podium = LookAtPodium()
    while GetTime() < burstUntil do Sleep(0.1) end
    L(("burst ended at shot %d, %.0f frames a second"):format(shotCount, GetFramerate()))
    Shot("the end of " .. where)
    LookAtColumn("after the match")
    if podium and full then
        SetCVar("victoryPodium", "0")
        Sleep(0.6)
        Check(not CenturionVictoryPodium:IsShown() and not CenturionPodium_GetAnchor(1) and WorldStateScoreFrame:IsVisible(), "off in the options takes it away and leaves the scores")
        Shot("option off")
        SetCVar("victoryPodium", "1")
        WorldStateScoreFrame_Update()
        Sleep(1)
        local again = CenturionVictoryPodiumAgain
        Check(again and again:IsVisible() and not CenturionVictoryPodium:IsVisible(), "on again only brings its button back")
        Shot("option on again")
        if not again then return Outside() end
        Check(select(3, Rect(again)) <= select(3, Rect(WorldStateScoreFrame, 13, 18, 117)) and again:GetLeft() >= WorldStateScoreFrameLeaveButton:GetRight(), "the button is on the scoreboard, beside Leave Battleground")
        again:Click()
        Sleep(3)
        Check(not UIParent:IsShown() and CenturionVictoryPodium:IsVisible() and CenturionPodium_GetAnchor(1), "Show Podium brings the podium")
        CenturionVictoryPodiumScores:Click()
        Sleep(2)
        Check(UIParent:IsShown() and WorldStateScoreFrame:IsVisible(), "Show Scoreboard shows it")
        HideUIPanel(WorldStateScoreFrame)
        WorldStateScoreFrame:Hide()
        Sleep(2)
        local first = CenturionPodium_GetAnchor(1)
        Check(first and math.abs(first - 0.5) < 0.05, "without the scores it is in the middle again")
        Shot("scores closed")
        ShowUIPanel(WorldStateScoreFrame)
        WorldStateScoreFrame_Update()
        Sleep(2)
        Check(WorldStateScoreFrame:IsVisible() and Between(Anchors("scores open again"), ScoresEdge(), 1), "and moves over when they open again")
    end
    if PODIUM.form then Say(".cheat god off") Say(".demorph") end
    Outside()
    Shot("outside")
end
local function Run()
    L("run starts")
    if PODIUM.full then
        where = PODIUM.matches[1]
        Match(false, true)
    end
    for index, name in ipairs(PODIUM.matches) do
        where = name
        Match(PODIUM.full and index == 1)
    end
    Quit("done")
end

local due, driver = 0, nil
local pump = CreateFrame("Frame")
function PodiumRun()
    driver = coroutine.create(Run)
    pump:SetScript("OnUpdate", function()
        if GetTime() < due then return end
        local ok, wait = coroutine.resume(driver)
        if not ok then L("LUA ERROR in the scenario: " .. tostring(wait)) end
        if not ok or coroutine.status(driver) == "dead" then
            pump:SetScript("OnUpdate", nil)
            ForceQuit()
            return
        end
        due = GetTime() + (wait or 0)
    end)
end
MadosSelfTestScenario = {
    { "cvar", "screenshotFormat", "jpeg" }, { "cvar", "screenshotQuality", "9" }, { "cvar", "cameraSmoothStyle", "0" },
    { "wait", 8 }, { "run", "PodiumRun()" },
}
