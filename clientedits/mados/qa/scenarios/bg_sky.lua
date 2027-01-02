-- The sky and light of battlegrounds on CenturionDev: joins each of them as a player would, looks all round from a few open places, ends the
-- match and goes on to the next. Pictures without the interface; for a map whose light is new (tools/maplight).
--   run_qa.ps1 -Exe <exe> -Scenario bg_sky.lua -Map 1 -Place '1987.25,-4810.1,57.1,4.76' -TimeoutSeconds 420
-- "SKY shot N ..." names each picture, "SKY CHECK" lines are the verdict. The places are outdoors with the sky and the map's water in view; one
-- without a height is put on its ground or water.
local MATCHES = {
    { "Twin Peaks", 726, { { 1561.2, 212.8, 13.9 }, { 1877.2, 439.1, -4.0 }, { 1842, 245 } } },
    { "Gilneas", 761, { { 1016.8, 1324.6, 1.9 }, { 1063.6, 1313.4, 4.9 }, { 980.0, 948.7, 12.7 } } },
}
local shots, flipped = 0, 0
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SKY %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local function Wait(seconds) coroutine.yield(seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do if GetTime() > limit then return false end Wait(0.25) end
    return true
end
local function GM(command) SendChatMessage(command, "SAY") Wait(0.5) end
-- .debug bg lets a match start with one player. It is one switch for the whole realm, so it is read back and goes off again once inside.
local heard = ""
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM")
ears:SetScript("OnEvent", function(_, _, text) heard = heard .. tostring(text) .. " " end)
local function OnePlayerStart(on)
    for _ = 1, 2 do
        heard = "" GM(".debug bg")
        Until(5, function() return heard:find("1v0") or heard:find("normal") end)
        if (heard:find("1v0") ~= nil) == on then return Check(true, "a match may start with one player: " .. tostring(on)) end
    end
    return Check(false, "a match may start with one player: " .. tostring(on) .. ", heard " .. heard)
end
local function Shot(label) shots = shots + 1 Log(("shot %d %s"):format(shots, label)) Screenshot() Wait(0.4) end
local function Look(yaw, distance)
    SetView(2)
    if distance > 5.55 then CameraZoomOut(distance - 5.55) end
    FlipCameraYaw(yaw - flipped) flipped = yaw
    Wait(0.8)
end

local function Join(words)
    local index
    for n = 1, 60 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name:find(words, 1, true) then index = n end
    end
    if not Check(index ~= nil, words .. " is in the PvP window's list") then return end
    ShowUIPanel(PVPParentFrame) PVPParentFrameTab2:Click() Wait(1)
    RequestBattlegroundInstanceInfo(index) Wait(2)
    MadosQASecure("JoinBattlefield(0)") Wait(1)
    HideUIPanel(PVPParentFrame)
    local queue
    Until(60, function() for i = 1, MAX_BATTLEFIELD_QUEUES do if GetBattlefieldStatus(i) == "confirm" then queue = i return true end end end)
    if not Check(queue ~= nil, words .. ": invited") then return end
    MadosQASecure(("AcceptBattlefieldPort(%d, 1)"):format(queue))
    StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
    return Check(Until(40, function() return (select(2, IsInInstance())) == "pvp" end), words .. ": inside")
end

local function Run()
    GM(".cheat god on")
    for _, match in ipairs(MATCHES) do
        local name, map, places = unpack(match)
        GM(".deserter bg remove")
        OnePlayerStart(true)
        local inside = Join(name)
        OnePlayerStart(false)
        if inside then
            Wait(6)
            GM(".bgstart " .. UnitName("player")) Wait(1)
            UIParent:Hide()
            for i, at in ipairs(places) do
                GM(at[3] and (".go xyz %.1f %.1f %.1f %d"):format(at[1], at[2], at[3], map) or (".go xyz %.1f %.1f"):format(at[1], at[2])) Wait(4)
                for yaw = 0, 270, 90 do Look(yaw, 9) Shot(("%s, place %d, turned %d"):format(name, i, yaw)) end
            end
            UIParent:Show()
            GM(".bgend " .. UnitName("player") .. " horde") Wait(3)
            LeaveBattlefield()
            Check(Until(40, function() return (select(2, IsInInstance())) == "none" end), name .. ": outside again") Wait(5)
        end
    end
    Log("RESULT done, " .. shots .. " pictures") Wait(1)
    ForceQuit()
end

local thread, due = nil, 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if not thread or coroutine.status(thread) == "dead" or GetTime() < due then return end
    local ok, wait = coroutine.resume(thread)
    if not ok then Log("LUA ERROR " .. tostring(wait)) ForceQuit() end
    due = GetTime() + (tonumber(wait) or 0)
end)
function BgSkyStart() thread = coroutine.create(Run) end
MadosSelfTestScenario = {
    { "cvar", "screenshotFormat", "jpeg" }, { "cvar", "screenshotQuality", "9" }, { "cvar", "cameraSmoothStyle", "0" }, { "cvar", "cameraViewBlendStyle", "2" },
    { "cvar", "cameraDistanceMoveSpeed", "50" }, { "wait", 6 }, { "run", "BgSkyStart()" },
}
