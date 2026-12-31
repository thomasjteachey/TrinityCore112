-- Battle wear (client: battleWear) on other players, with bots on CenturionDev; run it through battle_wear_match_run.sh, which
-- puts WEAR_PARTS before this file and plays the server's part.
--   stealth   (Madoshunt, battle_wear_match_setup.sql) logs in stealthed: nothing may show, and it does once the stealth is off
--   valley    Alterac Valley before the start: the whole side stands where it arrived, clean and worn. The picture "go" lets the
--             driver start the match, and the others have to pick up snow by themselves. The picture "end" lets it end the match.
-- For the frame time use battle_wear_cost.lua: here the side walks off to the gate after a while, though it still counts as near.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
local told = CreateFrame("Frame")
told:RegisterEvent("UI_ERROR_MESSAGE")
told:RegisterEvent("CHAT_MSG_SYSTEM")
told:SetScript("OnEvent", function(_, event, message) Log(event .. " " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQARagdollSecure or MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.4)
end
local function Shown(unit) return select(4, MadosQAWearInfo(unit)) end

local function Stealth()
    local name = GetSpellInfo(1784)
    Check(UnitBuff("player", name) ~= nil, "logged in stealthed")
    MadosQAWear("player", 1, 1, 1, true)
    wait(3)
    Check(Shown("player") == 0, "nothing shows in stealth")
    Shot("stealth")
    Secure(("CancelUnitBuff('player', '%s')"):format(name))
    wait(3)
    Check(UnitBuff("player", name) == nil and Shown("player") == 1, "it shows out of stealth")
    Shot("out of stealth")
    MadosQAWear("all", 0, 0, 0, false)
end

local function Enter(what)
    for _ = 1, 60 do
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then Secure(("AcceptBattlefieldPort(%d, 1)"):format(queue)) end
        end
        if select(2, IsInInstance()) ~= "none" then break end
        wait(1)
    end
    StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
    local inside = select(2, IsInInstance()) ~= "none"
    Check(inside, "came into " .. what)
    wait(4)
    return inside
end

local function Leave(seconds)
    local late = GetTime() + seconds
    while not GetBattlefieldWinner() and GetTime() < late do wait(0.5) end
    Check(GetBattlefieldWinner() ~= nil, "the match ended")
    wait(1)
    Secure("LeaveBattlefield()")
    late = GetTime() + 25
    while select(2, IsInInstance()) ~= "none" and GetTime() < late do wait(0.5) end
    wait(6)
end

local function JoinValley()
    local index
    for n = 1, 40 do
        local name = GetBattlegroundInfo(n)
        if name and name:find("Alterac") then index = n end
    end
    ShowUIPanel(PVPParentFrame)
    PVPParentFrameTab2:Click()
    wait(1)
    if index then RequestBattlegroundInstanceInfo(index) end
    wait(2)
    Secure("JoinBattlefield(0)")
    wait(1)
    HideUIPanel(PVPParentFrame)
end

local function Near()
    local count = 0
    for n = 1, 40 do if UnitIsVisible("raid" .. n) then count = count + 1 end end
    return count
end
local function Valley()
    JoinValley()
    if not Enter("Alterac Valley") then return end
    UIParent:Hide()
    CameraZoomOut(50)
    wait(1)
    CameraZoomIn(3)
    local late = GetTime() + 40
    while Near() < 39 and GetTime() < late do wait(1) end
    Log(("%d of the own side are near"):format(Near()))
    for side = 1, 4 do
        MadosQAWear("all", 0, 0, 0, true)
        wait(0.5)
        Shot(("valley %d clean"):format(side))
        MadosQAWear("all", 0.8, 0.8, 0.8, true)
        wait(1)
        Shot(("valley %d worn"):format(side))
        FlipCameraYaw(90)
    end
    -- From here on by themselves.
    MadosQAWear("all", 0, 0, 0, false)
    Shot("valley, go")
    local best, bestMud, snowy = 0, 0, {}
    late = GetTime() + 60
    while GetTime() < late do
        for n = 1, 40 do
            local unit = "raid" .. n
            local _, mud, snow = MadosQAWearInfo(unit)
            if snow and not UnitIsUnit(unit, "player") then
                if snow > 0.05 then snowy[UnitName(unit) or unit] = true end
                best, bestMud = math.max(best, snow), math.max(bestMud, mud)
            end
        end
        local count = 0
        for _ in pairs(snowy) do count = count + 1 end
        if count >= 10 and best > 0.2 then break end
        wait(0.5)
    end
    local count = 0
    for _ in pairs(snowy) do count = count + 1 end
    Log(("most snow on another %.2f, most mud %.2f"):format(best, bestMud))
    Check(count > 0, count .. " others picked up snow by themselves")
    Shot("valley, end")
    UIParent:Show()
    Leave(30)
end

local script, wake = nil, 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
function WearMatch()
    script = coroutine.create(function()
        SetCVar("battleWear", "1")
        CameraZoomIn(50)
        wait(1)
        CameraZoomOut(5)
        for _, part in ipairs(WEAR_PARTS or { "stealth", "valley" }) do
            if part == "stealth" then Stealth() else Valley() end
        end
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "UnitNameNPC", "0"}, {"wait", 5}, {"run", "WearMatch()"},
}
