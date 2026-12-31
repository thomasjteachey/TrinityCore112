-- Match music on CenturionDev, three matches in one login: a 3v3 skirmish, Warsong Gulch and Blackrock Throne. Every
-- change of level, and of the piece the sound engine is really playing, is written down beside the match's score.
-- Run it through match_music_run.sh, which starts and ends the matches and moves the character between the flag rooms
-- over the realm's console; this script queues, picks up any flag in reach, keeps the log and films two moments.
--
-- Lines are MM|<seconds>|...: LEVEL = what match music asked for, MUSIC = what plays, SCORE = the world states.
-- "CHECK ok/FAIL" lines are the verdict; make_match_music_film.py makes the film from the pictures and the recorded sound.
local MATCHES = { "3v3 arena", "Warsong Gulch", "Blackrock Throne" }
local STATES = {
    ["3v3 arena"] = { 3600, 3601 },                         -- players left
    ["Warsong Gulch"] = { 1581, 1582, 1601, 2339, 2338 },   -- Alliance, Horde, goal, Alliance / Horde carries
    ["Blackrock Throne"] = { 9100, 9101, 9102 },
}
local MOST = { ["3v3 arena"] = 150, ["Warsong Gulch"] = 330, ["Blackrock Throne"] = 260 }
local TENSE, CLIMAX = 14869, 17346
local FPS = 8
local W = CenturionMatchMusic_GetWorldState
local began = GetTime()
local function L(what) table.insert(MadosSelfTestLog, ("MM|%.2f|%s"):format(GetTime() - began, what)) end
local function Check(good, what) L(("CHECK %s %s"):format(good and "ok" or "FAIL", what)) return good end
seterrorhandler(function(message) L("LUA ERROR " .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Quit(why) L("QUIT|" .. why) Sleep(1) ForceQuit() Sleep(30) end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local where, kind                       -- the match we are in, "arena" or "pvp"
local function Score()
    local out = {}
    for i, id in ipairs(STATES[where]) do out[i] = W(id) end
    if out[4] then return ("%d:%d of %d, flags %d/%d"):format(unpack(out)) end
    return out[3] and ("%d:%d of %d"):format(unpack(out)) or ("%d:%d left"):format(unpack(out))
end
local function Carrying()
    for _, filter in ipairs({ "HELPFUL", "HARMFUL" }) do
        for i = 1, 40 do
            local name, _, _, _, _, _, _, _, _, _, id = UnitAura("player", i, filter)
            if not name then break end
            if id == 23333 or id == 23335 then return name end
        end
    end
end

-- ------------------------------------------------------------------ what is asked for, what plays
local level, levelAt, heard = "calm", 0, { kit = 0 }
local play = CenturionMatchMusic_Play
function CenturionMatchMusic_Play(kit, why)
    level, levelAt = why, GetTime()
    if where then L(("LEVEL|%s|kit %d|%s"):format(why, kit, Score())) end
    play(kit, why)
end
local function Watch()
    local score, music
    while true do
        local kit, name, file = MadosQAMusic()
        heard.kit = kit
        local now = kit == 0 and "nothing" or ("kit %d|%s|%s"):format(kit, name, file:match("[^\\]+$") or file)
        if now ~= music then music = now L("MUSIC|" .. now) end
        now = where and Score()
        if now and now ~= score then score = now L("SCORE|" .. now) end
        Sleep(0.25)
    end
end
-- What plays has to be what the level asks for; the zone's own music, or none, when calm. A piece with nothing after it
-- fades for four seconds and counts as playing until then.
local function Fits()
    local at = level
    for _ = 1, 24 do
        if level ~= at then return true end                 -- it moved on: the next change is looked at by itself
        if at == "tense" and heard.kit == TENSE or at == "climax" and heard.kit == CLIMAX
            or at == "calm" and heard.kit ~= TENSE and heard.kit ~= CLIMAX then return true end
        Sleep(0.25)
    end
end
local levels = {}
local function Listen()
    local seen = 0
    while true do
        if where and levelAt ~= seen and GetTime() - levelAt > 0.6 then
            seen = levelAt
            local match, at = where, level
            levels[match .. " " .. at] = true
            Check(Fits(), ("%s: %s plays the right piece (kit %d)"):format(match, at, heard.kit))
        end
        Sleep(0.25)
    end
end

-- ------------------------------------------------------------------ the film
local shots, filming, nextShot = 0, nil, 0
local film = CreateFrame("Frame")
film:SetScript("OnUpdate", function()
    local now = GetTime()
    if not filming or now < nextShot then return end
    if now > filming then filming = nil L("FILM ends|shot " .. shots) return end
    nextShot = max(nextShot + 1 / FPS, now)
    shots = shots + 1
    Screenshot()
end)
local function Film(what, seconds)
    if not filming then nextShot = GetTime() L(("FILM %s|shot %d"):format(what, shots + 1)) end
    filming = GetTime() + seconds
end

-- ------------------------------------------------------------------ the queues
local function Pick()
    local index
    for n = 1, 60 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name == where then index = n end
    end
    if not index then return Check(false, where .. " is in the PvP window's list") end
    ShowUIPanel(PVPParentFrame) PVPParentFrameTab2:Click() Sleep(1)
    RequestBattlegroundInstanceInfo(index) Sleep(2)
    MadosQASecure("JoinBattlefield(0)") Sleep(1)
    HideUIPanel(PVPParentFrame)
end
-- As the podium's test does it: three ways to talk to the arena battlemaster beside us, then his 3v3 skirmish.
local function Arena()
    for _, way in ipairs({ "RunBinding('INTERACTTARGET')", 'TargetUnit("Zeggon Botsnap") InteractUnit("target")', "RunBinding('INTERACTTARGET')" }) do
        MadosQASecure(way) Sleep(2)
        if GetNumGossipOptions() > 0 and not ArenaFrame:IsShown() then SelectGossipOption(1) Sleep(2) end
        if ArenaFrame:IsShown() then break end
    end
    MadosQASecure("JoinBattlefield(2)")
    HideUIPanel(ArenaFrame)
end
local function Enter()
    if where == "3v3 arena" then Arena() else Pick() end
    for _ = 1, 45 do
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then
                MadosQASecure(("AcceptBattlefieldPort(%d, 1)"):format(queue))
                StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
                for _ = 1, 30 do
                    kind = select(2, IsInInstance())
                    if kind ~= "none" then Sleep(3) return true end
                    Sleep(1)
                end
            end
        end
        Sleep(1)
    end
end

-- ------------------------------------------------------------------ the matches
-- With a flag in hand: the Music box and the Match music box, off and on again.
local boxes
local function Boxes()
    while not (where == "Warsong Gulch" and Carrying() and level == "tense" and GetTime() - levelAt > 10.5) do Sleep(0.5) end
    boxes = true
    SetCVar("Sound_EnableMusic", "0") Sleep(5.5)
    Check(heard.kit == 0, "Music off in the sound options: nothing plays (kit " .. heard.kit .. ")")
    SetCVar("Sound_EnableMusic", "1") Sleep(3)
    Check(Fits(), "Music on again: the level's piece is back (kit " .. heard.kit .. ")")
    SetCVar("matchMusic", "0") Sleep(3)
    Check(level == "calm" and Fits(), "Match music off: the zone's own music (kit " .. heard.kit .. ")") Sleep(3)
    SetCVar("matchMusic", "1") Sleep(3)
end

local function Play()
    local start, took, held, x, y = GetTime(), nil, nil, 0, 0
    local side = GetBattlefieldArenaFaction() and 1 or 2
    L(("IN|%s|map %d|side %s|%s"):format(tostring((GetInstanceInfo())), CenturionMatchMusic_GetMap(), side == 1 and "Alliance" or "Horde", Score()))
    Check(level == "calm" and Fits(), where .. ": it begins calm")
    while not GetBattlefieldWinner() and GetTime() - start < MOST[where] do
        if select(2, IsInInstance()) ~= kind then return Check(false, where .. ": still in the match") end
        if kind == "pvp" then
            SetMapToCurrentZone()
            local nowX, nowY = GetPlayerMapPosition("player")
            if abs(nowX - x) + abs(nowY - y) > 0.1 then      -- the driver moved us: a step, so the client looks round
                if x > 0 and where == "Warsong Gulch" and not levels.first then Film("the flag is taken", 20) end
                MadosQASecure("MoveForwardStart()") Sleep(0.3) MadosQASecure("MoveForwardStop()")
            end
            x, y = nowX, nowY
        end
        if where == "Warsong Gulch" then
            local flag = Carrying()
            if flag ~= held then
                held = flag
                L("CARRY|" .. tostring(flag))
                if flag and W(STATES[where][side]) == W(1601) - 1 then Film("the last flag and the end", 60) end
                if flag then took = GetTime() end
                if flag and not levels.first then levels.first = true Film("the flag is taken", 13) end
            end
            if took and level ~= "calm" and not levels.took then
                levels.took = true
                Check(levelAt - took > 2 and levelAt - took < 5, ("a taken flag is heard after %.1f s"):format(levelAt - took))
            end
            if not flag and not UnitIsDeadOrGhost("player") then MadosQASecure("RunBinding('INTERACTTARGET')") end
            Sleep(0.7)
        else
            -- the last match's end is the film if Warsong's did not get to one
            if where == "Blackrock Throne" and level == "climax" and not levels.filmed and not filming then Film("the end", 60) end
            Sleep(0.25)
        end
    end
    local over = GetTime()
    if not Check(GetBattlefieldWinner(), where .. ": the match ended") then return end
    if filming then levels.filmed = true filming = over + 10 end
    L("OVER|winner " .. tostring(GetBattlefieldWinner()) .. "|" .. Score())
    Sleep(1)
    Check(level == "calm" and Fits(), ("%s: over, and the zone's own music is back (kit %d)"):format(where, heard.kit))
    while filming do Sleep(0.25) end
    Sleep(1)
end
local function OptionsPage()
    InterfaceOptionsFrame_Show()
    CenturionOptions.Open(CenturionMatchOptionsPanel) Sleep(1)
    local box = CenturionMatchMusicCheck
    Check(box and box:IsVisible() and box:GetChecked() and true, "the box is on the Battlegrounds page, and on")
    shots = shots + 1 Screenshot() L("SHOT|the options page|shot " .. shots) Sleep(1)
    HideUIPanel(InterfaceOptionsFrame) Sleep(0.5)
    Check(not InterfaceOptionsFrame:IsShown() and not GameMenuFrame:IsShown(), "the options are closed again")
    InterfaceOptionsFrame:Hide() GameMenuFrame:Hide()
end
local function Run()
    L("SOUND|music " .. GetCVar("Sound_EnableMusic") .. ", box " .. GetCVar("matchMusic") .. ", master " .. GetCVar("Sound_MasterVolume"))
    local second = time()
    while time() == second do Sleep(0) end
    L("CLOCK|" .. time())                                   -- this instant on the PC's clock, for the film
    SetCVar("softTargetInteract", "3") SetCVar("SoftTargetInteractArc", "2") SetCVar("SoftTargetInteractRange", "10") Sleep(1)
    OptionsPage()
    for _, name in ipairs(MATCHES) do
        where = name
        L("MATCH|" .. name)
        if Check(Enter(), name .. ": invited and in") then
            Play()
            LeaveBattlefield()
            for _ = 1, 30 do if select(2, IsInInstance()) == "none" then break end Sleep(1) end
            Sleep(3)
            Check(level == "calm" and Fits(), ("%s: outside again, the zone's own music (kit %d)"):format(name, heard.kit))
        end
        where = nil
    end
    Check(boxes, "the two boxes were tried")
    Check(levels["Warsong Gulch tense"], "tense was heard in the flag battleground")
    for _, name in ipairs(MATCHES) do L(("HEARD|%s|calm%s%s"):format(name, levels[name .. " tense"] and ", tense" or "", levels[name .. " climax"] and ", climax" or "")) end
    Check(levels["3v3 arena climax"] or levels["Warsong Gulch climax"] or levels["Blackrock Throne climax"], "climax was heard")
    Quit("done")
end

local threads = {}
local pump = CreateFrame("Frame")
function MatchMusicRun()
    for _, body in ipairs({ Run, Watch, Listen, Boxes }) do threads[#threads + 1] = { co = coroutine.create(body), due = 0 } end
    pump:SetScript("OnUpdate", function()
        for _, thread in ipairs(threads) do
            if coroutine.status(thread.co) ~= "dead" and GetTime() >= thread.due then
                local ok, wait = coroutine.resume(thread.co)
                if not ok then L("LUA ERROR in the scenario: " .. tostring(wait)) if thread == threads[1] then ForceQuit() end end
                thread.due = GetTime() + (tonumber(wait) or 0)
            end
        end
    end)
end
-- Quiet on the speakers and loud enough for the recording, which is turned up again afterwards.
MadosSelfTestScenario = {
    { "cvar", "Sound_MasterVolume", "0.06" }, { "cvar", "Sound_MusicVolume", "1" }, { "cvar", "Sound_SFXVolume", "0.35" }, { "cvar", "Sound_AmbienceVolume", "0.35" },
    { "cvar", "Sound_EnableMusic", "1" }, { "cvar", "Sound_EnableSoundWhenGameIsInBG", "1" },
    { "cvar", "screenshotFormat", "jpeg" }, { "cvar", "screenshotQuality", "9" }, { "cvar", "cameraSmoothStyle", "0" },
    { "wait", 8 }, { "run", "MatchMusicRun()" },
}
