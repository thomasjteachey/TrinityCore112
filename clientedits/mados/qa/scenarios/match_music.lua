-- Match music on CenturionDev: a whole battleground or arena, with every change of level and of the track the sound
-- engine is really playing written down beside the score and the flags. Run through match_music_run.sh,
-- which puts the battleground's name in and moves the character over the realm's console (the test
-- account has no commands); this script queues, picks up any flag in reach and keeps the log.
--
-- Log lines start with MM|<seconds since the login>|. LEVEL = what the module asked for, MUSIC = what plays.
local NAME = "@BATTLEGROUND@"
local STATES = {
    ["Warsong Gulch"] = { 1581, 1582, 1601, 2339, 2338 },   -- Alliance, Horde, goal, Alliance / Horde carries
    ["Scarlet Chapel"] = { 9000, 9001, 9002 },
    ["Blackrock Throne"] = { 9100, 9101, 9102 },
    ["Arathi Basin"] = { 1776, 1777, 1780 },
    ["3v3 arena"] = { 3600, 3601 },                         -- players left; from the battlemaster beside us
}
local W = CenturionMatchMusic_GetWorldState
local began = GetTime()
local function L(what) table.insert(MadosSelfTestLog, ("MM|%.1f|%s"):format(GetTime() - began, what)) end
seterrorhandler(function(message) L("LUAERR|" .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Shot(what) L("SHOT|" .. what) Screenshot() Sleep(1.2) end
local function Quit(why) L("QUIT|" .. why) Sleep(1) ForceQuit() Sleep(30) end

local function Score()
    local out, ids = {}, STATES[NAME]
    for i = 1, #ids do out[i] = W(ids[i]) end
    return ("%s:%s"):format(out[1], out[2]) .. (out[3] and " of " .. out[3] or "") .. (out[4] and (", flags %s/%s"):format(out[4], out[5]) or "")
end
local level = "calm"
local play = CenturionMatchMusic_Play
function CenturionMatchMusic_Play(kit, why) level = why L(("LEVEL|%s|kit %d|%s"):format(why, kit, Score())) play(kit, why) end

local function Carrying()
    for _, filter in ipairs({ "HELPFUL", "HARMFUL" }) do
        for i = 1, 40 do
            local name, _, _, _, _, _, _, _, _, _, id = UnitAura("player", i, filter)
            if not name then break end
            if id == 23333 or id == 23335 then return name end
        end
    end
end

-- Always on: the score and the track, whenever one changes.
local function Watch()
    local score, music
    while true do
        local kit, name, file = MadosQAMusic()
        local now = kit == 0 and "nothing" or ("kit %d %s, %s"):format(kit, name, file:match("[^\\]+$") or file)
        if now ~= music then music = now L("MUSIC|" .. now) end
        now = Score()
        if now ~= score then score = now L("SCORE|" .. now) end
        Sleep(0.5)
    end
end

-- Once, while a flag is carried: the Music box and the Match music box, off and on again.
local function Boxes()
    while not (level ~= "calm" and Carrying()) do Sleep(1) end
    Sleep(6)
    for _, box in ipairs({ "Sound_EnableMusic", "matchMusic" }) do
        SetCVar(box, "0") L("BOX|" .. box .. " off") Sleep(6)
        SetCVar(box, "1") L("BOX|" .. box .. " on") Sleep(12)
    end
end

local function Pick()
    local index
    for n = 1, 60 do
        local name, can, _, _, id = GetBattlegroundInfo(n)
        if not name then break end
        L(("LIST|%d|%s|%s|%s"):format(n, name, tostring(can), tostring(id)))
        if name == NAME then index = n end
    end
    if not index then return end
    ShowUIPanel(PVPParentFrame) if PVPParentFrameTab2 then PVPParentFrameTab2:Click() end Sleep(1)
    RequestBattlegroundInstanceInfo(index) Sleep(2)
    MadosQASecure("JoinBattlefield(0)") Sleep(2) HideUIPanel(PVPParentFrame)
    return true
end

-- The second practice row of an arena battlemaster is the 3v3 skirmish, filled with bots.
local function Arena()
    local open
    local ear = CreateFrame("Frame") ear:RegisterEvent("BATTLEFIELDS_SHOW") ear:SetScript("OnEvent", function() open = true end)
    for _ = 1, 8 do
        L("BATTLEMASTER|" .. tostring(UnitName("softinteract")))
        MadosQASecure("RunBinding('INTERACTTARGET')") Sleep(2)
        if open then MadosQASecure("JoinBattlefield(2)") Sleep(1) CloseAllWindows() return true end
    end
end

local function Match()
    L("SOUND|music " .. GetCVar("Sound_EnableMusic") .. ", volume " .. GetCVar("Sound_MusicVolume") .. ", box " .. GetCVar("matchMusic"))
    InterfaceOptionsFrame_Show() CenturionOptions.Open(CenturionOptions.home) Sleep(1) Shot("options page")
    HideUIPanel(InterfaceOptionsFrame) if InterfaceOptionsFrame:IsShown() then InterfaceOptionsFrame:Hide() end Sleep(1)

    SetCVar("softTargetInteract", "3") SetCVar("SoftTargetInteractArc", "2") SetCVar("SoftTargetInteractRange", "10") Sleep(1)
    if not (NAME == "3v3 arena" and Arena or Pick)() then return Quit("no way into the queue") end
    for n = 1, 60 do
        local status, name = GetBattlefieldStatus(1)
        if n == 1 or status == "confirm" then L("STATUS|" .. tostring(status) .. "|" .. tostring(name)) end
        if status == "confirm" then MadosQASecure("AcceptBattlefieldPort(1, 1)") break end
        if n == 60 then return Quit("never invited") end
        Sleep(2)
    end
    local kind
    for n = 1, 40 do kind = select(2, IsInInstance()) if kind == "pvp" or kind == "arena" then break end Sleep(1) end
    Sleep(5)
    L(("IN|%s|map %d|side %s"):format(tostring((GetInstanceInfo())), CenturionMatchMusic_GetMap(), GetBattlefieldArenaFaction() and "Alliance" or "Horde"))
    local held, x, y = nil, 0, 0
    while not GetBattlefieldWinner() and GetTime() - began < 1300 do
        if select(2, IsInInstance()) ~= kind then return Quit("no longer in the battleground") end
        SetMapToCurrentZone()
        local nowX, nowY = GetPlayerMapPosition("player")
        if kind == "pvp" and abs(nowX - x) + abs(nowY - y) > 0.1 then   -- the driver moved us: a step, so the client looks round
            MadosQASecure("MoveForwardStart()") Sleep(0.3) MadosQASecure("MoveForwardStop()") Sleep(0.5)
        end
        x, y = nowX, nowY
        local flag = Carrying()
        if flag ~= held then held = flag L("CARRY|" .. tostring(flag)) if flag then Shot("carrying") end end
        if STATES[NAME][4] and not flag and not UnitIsDeadOrGhost("player") then MadosQASecure("RunBinding('INTERACTTARGET')") end
        Sleep(1.5)
    end
    L("WINNER|" .. tostring(GetBattlefieldWinner())) Sleep(2) Shot("the end") Sleep(8)
    LeaveBattlefield() Sleep(15)
    L("OUT|" .. tostring(GetRealZoneText()))
    Quit("done")
end

local threads = {}
local pump = CreateFrame("Frame")
function MatchMusicRun()
    for _, body in ipairs({ Match, Watch, Boxes }) do threads[#threads + 1] = { co = coroutine.create(body), due = 0 } end
    pump:SetScript("OnUpdate", function()
        for _, thread in ipairs(threads) do
            if coroutine.status(thread.co) ~= "dead" and GetTime() >= thread.due then
                local ok, wait = coroutine.resume(thread.co)
                if not ok then L("LUAERR|" .. tostring(wait)) if thread == threads[1] then ForceQuit() end end
                thread.due = GetTime() + (tonumber(wait) or 0)
            end
        end
    end)
end
MadosSelfTestScenario = { { "cvar", "Sound_MasterVolume", "0" }, { "cvar", "Sound_EnableSoundWhenGameIsInBG", "1" }, { "wait", 10 }, { "run", "MatchMusicRun()" } }
