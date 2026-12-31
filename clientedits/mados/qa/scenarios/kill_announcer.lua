-- The kill announcer on CenturionDev, in one login of about two and a half minutes: its box on the PvP page, then real
-- kills in Warsong Gulch's starting room. The victims are our own side's bots, killed with .die: the server reports such
-- a kill as it does any killing blow of ours. Run it through kill_announcer_run.sh, which also records the client's sound.
-- "CHECK ok/FAIL" lines are the verdict; SAID lines are the files the client was told to play, by the PC's clock.
local WHERE = "Warsong Gulch"
local began = GetTime()
local function L(what) table.insert(MadosSelfTestLog, ("KA|%.2f|%s"):format(GetTime() - began, what)) end
local function Check(good, what) L(("CHECK %s %s"):format(good and "ok" or "FAIL", what)) return good end
seterrorhandler(function(message) L("LUA ERROR " .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Quit(why) L("QUIT|" .. why) Sleep(1) ForceQuit() Sleep(30) end
ActionStatus:UnregisterAllEvents()

local said, clock = {}, 0
local play = PlaySoundFile
function PlaySoundFile(path)
    local line = path:match("KillAnnouncer\\([%a_]+)%.wav$")
    if line then said[#said + 1] = line L(("SAID|%.2f|%s"):format(clock + GetTime(), line)) end
    return play(path)
end
local function Said(what, want)
    local got = table.concat(said, " ")
    said = {}
    return Check(got == want, ("%s: \"%s\"%s"):format(what, got, got == want and "" or ", want \"" .. want .. "\""))
end

local function Pick()
    local index
    for n = 1, 60 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name == WHERE then index = n end
    end
    if not Check(index, WHERE .. " is in the PvP window's list") then return end
    ShowUIPanel(PVPParentFrame) PVPParentFrameTab2:Click() Sleep(1)
    RequestBattlegroundInstanceInfo(index) Sleep(2)
    MadosQASecure("JoinBattlefield(0)") Sleep(1)
    HideUIPanel(PVPParentFrame)
    for _ = 1, 45 do
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then
                MadosQASecure(("AcceptBattlefieldPort(%d, 1)"):format(queue))
                StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
                for _ = 1, 30 do
                    if select(2, IsInInstance()) == "pvp" then return true end
                    Sleep(1)
                end
            end
        end
        Sleep(1)
    end
end

-- One of our side, alive and in reach, dies by our hand; true once the client was told
local kills = 0
local ears = CreateFrame("Frame")
ears:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
ears:SetScript("OnEvent", function(_, _, _, what, source, _, _, _, victim)
    if what == "PARTY_KILL" and source == UnitGUID("player") then kills = kills + 1 L("KILL|" .. kills .. "|" .. tostring(victim)) end
end)
local function Kill()
    for _ = 1, 20 do
        for n = 1, GetNumRaidMembers() do
            local unit = "raid" .. n
            if not UnitIsUnit(unit, "player") and UnitIsConnected(unit) and not UnitIsDeadOrGhost(unit) and UnitIsVisible(unit) then
                MadosQASecure(("TargetUnit(%q)"):format(unit)) Sleep(0.1)
                if UnitIsUnit("target", unit) then
                    local before = kills
                    SendChatMessage(".die", "SAY")
                    for _ = 1, 20 do if kills > before then return true end Sleep(0.1) end
                end
            end
        end
        Sleep(1)
    end
    Check(false, "somebody to kill")
end
local function Kills(count, wait) for _ = 1, count do Kill() end Sleep(wait) end

local function Run()
    local second = time()
    while time() == second do Sleep(0) end
    clock = time() - GetTime()
    SetCVar("Sound_EnableMusic", "0") SetCVar("Sound_EnableAmbience", "0")
    L(("SOUND|all %s, sfx %s, master %s"):format(GetCVar("Sound_EnableAllSound"), GetCVar("Sound_EnableSFX"), GetCVar("Sound_MasterVolume")))
    Check(GetCVarDefault("killAnnouncer") == "0" and GetCVar("killAnnouncer") == "0", "off by default")

    if not Check(Pick(), "invited and in") then return Quit("no match") end
    Sleep(6)
    Check(GetNumRaidMembers() >= 5, "bots on our side: " .. GetNumRaidMembers())
    Kills(2, 2) Said("off, two kills", "")
    Sleep(9)

    InterfaceOptionsFrame_Show() CenturionOptions.Open(CenturionMatchOptionsPanel) Sleep(1)
    local box = CenturionKillAnnouncerCheck
    Check(box and box:IsVisible() and not box:GetChecked(), "the box is on the PvP page, and off")
    box:Click() Sleep(1.5)
    Check(GetCVar("killAnnouncer") == "1", "the box switches it on") Said("a sample", "double_kill")
    Screenshot() Sleep(1) InterfaceOptionsFrame:Hide() GameMenuFrame:Hide()

    Kills(1, 2) Said("one kill", "")
    Kills(1, 2) Said("two", "double_kill")
    Kills(1, 3) Said("three", "triple_kill killing_spree")
    Kills(1, 2) Said("four", "multi_kill")
    Kills(1, 3) Said("five", "mega_kill dominating")
    -- Our side has nine bots and nobody gets up again before the gates open: two went above, five here, two are left. Without
    -- the death the next kill would be the sixth in a row, "ultra_kill". (A pause of ten seconds and the seventh kill's
    -- "double_kill rampage" passed on 2026-12-31, in the run that had no bots left for this.)
    MadosQASecure('TargetUnit("player")') Sleep(0.2) SendChatMessage(".die", "SAY") Sleep(2)
    Check(UnitIsDeadOrGhost("player"), "we are dead") Said("our own death", "")
    Kills(1, 2) Said("after a death, one", "")
    Kills(1, 2) Said("after a death, two", "double_kill")
    SetCVar("killAnnouncer", "0")
    LeaveBattlefield() Sleep(4)
    Quit("done")
end

-- A scenario of the addon is a list of steps: this one is a coroutine on its own frame, the list only waits
-- Quiet on the speakers and loud enough for the recording
MadosSelfTestScenario = {
    { "cvar", "Sound_MasterVolume", "0.1" }, { "cvar", "Sound_SFXVolume", "1" }, { "cvar", "Sound_EnableSoundWhenGameIsInBG", "1" },
    { "wait", 280 }, { "quit" },
}
local thread, wake = coroutine.create(Run), GetTime() + 8
CreateFrame("Frame"):SetScript("OnUpdate", function(self)
    if not UnitExists("player") or GetTime() < wake then return end
    if coroutine.status(thread) == "dead" then self:Hide() return end
    local ok, seconds = coroutine.resume(thread)
    if not ok then L("LUA ERROR " .. tostring(seconds)) ForceQuit() end
    wake = GetTime() + (seconds or 0)
end)
