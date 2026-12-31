-- Looks at places for the victory podium through the podium's own camera, without playing a match to its end. Run it through
-- podium_spots_run.sh, which puts a table before this file:
--   SPOTS = { { "Battleground", "Warsong Gulch", { x, y, z, facing }, ... }, { "Arena", "Nagrand Arena", ... }, ... }
-- It opens one Custom Games lobby and starts a private game on each map. A map takes about 18 s and 5 s for every place. A
-- client nobody touches is away after five minutes and thrown out, so no map begins later than four and a half minutes in.
-- The log says which picture is which place.
local LAST_START = 270
local shots = 0
local function L(text) table.insert(MadosSelfTestLog, ("%.2f SPOT %s"):format(GetTime(), text)) end
seterrorhandler(function(message) L("LUA ERROR " .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Until(seconds, test)
    local over = GetTime() + seconds
    while GetTime() < over do
        if test() then return true end
        Sleep(0.2)
    end
end
local function Quit(why)
    L("quit: " .. why)
    Sleep(1)
    ForceQuit()
    Sleep(60)
end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local events = CreateFrame("Frame")
events:RegisterEvent("UI_ERROR_MESSAGE")
events:RegisterEvent("CHAT_MSG_SYSTEM")
events:SetScript("OnEvent", function(_, event, message) L(event .. " " .. tostring(message)) end)

local function Rows()
    local options, rows = { GetGossipOptions() }, {}
    for index = 1, #options / 2 do rows[index] = options[index * 2 - 1] end
    return rows
end
-- Talks to somebody until their menu is there.
local function Talk(name)
    CloseGossip()
    for _ = 1, 8 do
        MadosQASecure('TargetUnit("' .. name .. '") InteractUnit("target")')
        if Until(2, function() return UnitName("target") == name and #Rows() > 0 end) then return true end
    end
    L("no menu from " .. name)
end
local function Pick(pattern, confirm)
    for index, text in ipairs(Rows()) do
        if text:find(pattern) then
            SelectGossipOption(index, "", confirm)
            Sleep(0.8)
            return true
        end
    end
    L("'" .. pattern .. "' is not offered: " .. table.concat(Rows(), "; "))
end
local function Inside() return select(2, IsInInstance()) == "pvp" or select(2, IsInInstance()) == "arena" end

local function Look(spot)
    MadosQAVictoryPodium(unpack(spot))
    Until(4, CenturionPodium_IsReady)
    Sleep(3.6)      -- the camera has all but arrived
    shots = shots + 1
    L(("picture %d: %.2f %.2f %.2f %.2f"):format(shots, unpack(spot)))
    Screenshot()
    Sleep(0.4)
    MadosQAVictoryPodium()
end

-- Somebody on each side: without that nothing starts.
local function Fill()
    if Talk("Blue Team Captain") then Pick("Join team Blue") end
    if Talk("Red Team Captain") then Pick("Add random PvP playerbot") end
end
local function Start(map)
    local name = "^" .. map[2]:gsub("%p", "%%%0") .. "$"
    for try = 1, 2 do
        if not (Talk("Chromie") and Pick("Select Battleground") and Pick("^" .. map[1] .. "$") and Pick(name)) then return end
        if Talk("Chromie") and Pick("START PRIVATE GAME", true) and Until(15, Inside) then return true end
        if try == 1 then Fill() end
    end
end

local function Run()
    local began = GetTime()
    L("run starts")
    if not MadosQAVictoryPodium then return Quit("this client has no MadosQAVictoryPodium") end
    SetCVar("autointeract", "1")
    Talk("Custom Games")
    Pick("Create a custom", true)
    Sleep(8)
    Fill()
    for _, map in ipairs(SPOTS) do
        if GetTime() - began > LAST_START then
            L("no time left for " .. map[2])
        elseif Start(map) then
            Sleep(2)
            L("map " .. map[2] .. ", " .. tostring((GetInstanceInfo())))
            UIParent:Hide()
            for index = 3, #map do Look(map[index]) end
            UIParent:Show()
            LeaveBattlefield()
            Until(20, function() return not Inside() end)
            Sleep(3)
        else
            L("not on " .. map[2])
        end
    end
    Quit("done")
end

local due, driver = 0, nil
local pump = CreateFrame("Frame")
function SpotsRun()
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
    { "cvar", "screenshotFormat", "jpeg" }, { "cvar", "screenshotQuality", "8" }, { "wait", 7 }, { "run", "SpotsRun()" },
}
