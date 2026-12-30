-- The victory podium at the end of a real match on CenturionDev. Run it through victory_podium_run.sh, which puts a line
--   PODIUM = { matches = { "arena", "ab" }, expect = 0 with the server's half off, else nil }
-- before this file and plays the server's part over the realm's console (start and end of the match).
--   ab      queues for Arathi Basin from the PvP window and stays at its own base, so the winners are far away
--   arena   asks the arena battlemaster in Orgrimmar for a 3v3 skirmish, which the bots play to its end nearby
-- It logs how long after the end the podium stood there, who stands on it and whether this client can see them, checks
-- that it covers neither the scores nor the leave button, that the option, the scoreboard's toggle and a second opening
-- work, and leaves with the scoreboard's own button. The hard control column is looked at during the match and after it,
-- and in Arathi Basin also early on, while the driver still has the conf key off.
-- "CHECK ok/FAIL" lines are the verdict.
PODIUM = PODIUM or { matches = { "ab" } }
local BURST = { ab = 12, arena = 5 }            -- seconds of screenshots, 12 of them a second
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

-- When the match ended and when the podium and each winner came up, frame by frame.
local playing, ended, shown
local watch = CreateFrame("Frame")
watch:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
    if playing and not ended and GetBattlefieldWinner() then
        ended = now
        L("the match is over")
        Burst(BURST[where])
    end
    if ended and not shown and CenturionVictoryPodium and CenturionVictoryPodium:IsVisible() then
        shown = now
        L(("the podium shows %.2f s after the end, %.2f s after the scoreboard"):format(now - ended, now - (watch.scores or now)))
    end
    if ended and not watch.scores and WorldStateScoreFrame:IsShown() then watch.scores = now end
end)

local function Rect(frame, left, top, right)
    local scale = frame:GetEffectiveScale()
    return (frame:GetLeft() + (left or 0)) * scale, (frame:GetBottom()) * scale, (frame:GetRight() - (right or 0)) * scale, (frame:GetTop() - (top or 0)) * scale
end
local function Apart(a, b)
    return a[3] <= b[1] + 0.5 or b[3] <= a[1] + 0.5 or a[4] <= b[2] + 0.5 or b[4] <= a[2] + 0.5
end

local function Seen(name)
    if UnitName("player") == name then return "is the player" end
    for index = 1, 40 do
        local unit = "raid" .. index
        if UnitName(unit) == name then
            local x, y = GetPlayerMapPosition(unit)
            return ("%s to this client, map %.2f %.2f"):format(UnitIsVisible(unit) and "visible" or "NOT visible", x or 0, y or 0)
        end
    end
    return "not in the raid"
end

-- The column behind the battleground's own ones: there, filled, sorted by a click on it, and beside the others.
local function LookAtColumn(when, off)
    local columns = GetNumBattlefieldStats()
    local title = columns > 0 and GetBattlefieldStatInfo(columns) or nil
    L(("%s: %d columns of its own, the last is %s"):format(when, columns, tostring(title)))
    if off or PODIUM.expect == 0 then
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

local function LookAtPodium()
    local count = CenturionPodium_GetNumPlaces and CenturionPodium_GetNumPlaces() or -1
    local taken = 0
    for index = 1, 3 do
        local name, class, reason, value = CenturionPodium_GetPlace(index)
        if reason then
            taken = taken + 1
            L(("place %d: %s, %s, reason %d, value %s, %s"):format(index, tostring(name), tostring(class), reason, tostring(value), Seen(name)))
        else
            L("place " .. index .. ": empty")
        end
    end
    L(("%d places sent, %d taken, own spot %.2f %.2f"):format(count, taken, GetPlayerMapPosition("player")))
    if PODIUM.expect == 0 then
        Check(count <= 0 and not shown, "no podium without the server's half")
        return false
    end
    Check(taken > 0, taken .. " winners are named")
    Check(shown and shown - ended <= 1, ("the podium is there within a second (%.2f s)"):format(shown and shown - ended or -1))
    if not shown then return false end
    local panel = { Rect(CenturionVictoryPodium) }
    local scores = { Rect(WorldStateScoreFrame, 13, 18, 117) }
    local leave = { Rect(WorldStateScoreFrameLeaveButton) }
    L(("panel %d %d %d %d, scores %d %d %d %d, screen %d x %d"):format(panel[1], panel[2], panel[3], panel[4], scores[1], scores[2], scores[3], scores[4], GetScreenWidth() * UIParent:GetEffectiveScale(), GetScreenHeight() * UIParent:GetEffectiveScale()))
    Check(Apart(panel, scores), "it does not cover the scores")
    Check(Apart(panel, leave) and WorldStateScoreFrameLeaveButton:IsVisible() and WorldStateScoreFrameLeaveButton:IsEnabled() == 1, "the leave button is free")
    Check(panel[1] >= 0 and scores[1] >= 0 and panel[3] <= GetScreenWidth() * UIParent:GetEffectiveScale() + 1, "both are on the screen")
    return true
end

local function JoinArathi()
    local index
    for n = 1, 40 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name:find("Arathi") then index = n end
    end
    if not index then return Quit("Arathi Basin is not in the list") end
    ShowUIPanel(PVPParentFrame)
    PVPParentFrameTab2:Click()
    Sleep(1)
    RequestBattlegroundInstanceInfo(index)
    Sleep(2)
    MadosQASecure("JoinBattlefield(0)")
    Sleep(1)
    HideUIPanel(PVPParentFrame)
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
        if #options > 0 and not ArenaFrame:IsShown() then
            L("gossip: " .. table.concat({ tostringall(unpack(options)) }, "; "))
            SelectGossipOption(1)
            Sleep(2)
        end
        if ArenaFrame:IsShown() then break end
    end
    L("arena window " .. tostring(ArenaFrame:IsShown()))
    Shot("battlemaster")
    MadosQASecure("JoinBattlefield(2)")             -- the second practice row: a 3v3 skirmish
    HideUIPanel(ArenaFrame)
end

local function Match()
    playing, ended, shown, watch.scores = false, nil, nil, nil
    L("where " .. where .. ", podium functions " .. tostring(CenturionPodium_GetNumPlaces ~= nil) .. ", option " .. tostring(GetCVar("victoryPodium")))
    if where == "arena" then JoinArena() else JoinArathi() end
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
    CameraZoomOut(6)
    L(("in %s, %s"):format(tostring((GetInstanceInfo())), tostring(select(2, IsInInstance()))))
    Check(not GetBattlefieldWinner() and not (CenturionVictoryPodium and CenturionVictoryPodium:IsVisible()), "nothing is left of the match before")
    playing = true
    local deadline = GetTime() + 160
    local look = GetTime() + (where == "ab" and 55 or 30)
    local early = where == "ab" and GetTime() + 10
    while not ended and GetTime() < deadline do
        Sleep(0.2)
        if early and GetTime() > early then
            early = nil
            RequestBattlefieldScoreData()
            Sleep(1)
            LookAtColumn("with the conf key off", true)
        end
        if look and GetTime() > look and not ended then
            look = nil
            RequestBattlefieldScoreData()
            Sleep(1)
            LookAtColumn("during the match")
        end
    end
    if not ended then return Check(false, "the match in " .. where .. " ended") end
    L(("winner %s, own side %s, %d players in the scores"):format(tostring(GetBattlefieldWinner()), tostring(UnitFactionGroup("player")), GetNumBattlefieldScores()))
    Sleep(BURST[where] + 1)
    L(("burst ended at shot %d, %.0f frames a second"):format(shotCount, GetFramerate()))
    local podium = LookAtPodium()
    Shot("end of the match")
    LookAtColumn("after the match")
    Shot("sorted by hard control")
    if podium and where == "ab" then
        L("winners shown: " .. tostring(CenturionVictoryPodium:IsShown()))
        SetCVar("victoryPodium", "0")
        WorldStateScoreFrame_Update()
        Sleep(0.3)
        Check(not CenturionVictoryPodium:IsShown(), "off in the options takes it away")
        Shot("option off")
        SetCVar("victoryPodium", "1")
        WorldStateScoreFrame_Update()
        Sleep(0.3)
        Check(CenturionVictoryPodium:IsVisible(), "on again brings it back")
        HideUIPanel(WorldStateScoreFrame)
        WorldStateScoreFrame:Hide()
        Sleep(0.5)
        Check(not CenturionVictoryPodium:IsVisible(), "it closes with the scoreboard")
        ShowUIPanel(WorldStateScoreFrame)
        WorldStateScoreFrame:Show()
        WorldStateScoreFrame_Update()
        Sleep(1.5)
        Check(CenturionVictoryPodium:IsVisible(), "and opens with it")
        Shot("opened again")
    end
    for tab = 1, 3 do
        if _G["WorldStateScoreFrameTab" .. tab] and _G["WorldStateScoreFrameTab" .. tab]:IsVisible() then
            _G["WorldStateScoreFrameTab" .. tab]:Click()
            Sleep(0.5)
            L(("tab %d: %d rows"):format(tab, GetNumBattlefieldScores()))
        end
    end
    WorldStateScoreFrameLeaveButton:Click()
    local left = GetTime()
    while select(2, IsInInstance()) ~= "none" and GetTime() < left + 20 do Sleep(0.2) end
    Check(select(2, IsInInstance()) == "none", ("Leave Battleground left the match (%.1f s)"):format(GetTime() - left))
    Sleep(3)
    Check(not WorldStateScoreFrame:IsShown() and not (CenturionVictoryPodium and CenturionVictoryPodium:IsVisible()), "nothing of it stays on the screen outside")
    Shot("outside")
end
local function Run()
    for _, name in ipairs(PODIUM.matches) do
        where = name
        Match()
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
