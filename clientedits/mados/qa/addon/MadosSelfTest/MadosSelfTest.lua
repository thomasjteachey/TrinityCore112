-- QA profile only. Runs MadosSelfTestScenario (Scenario.lua, written by run_qa.ps1) once the
-- player is in the world. Steps:
--   {"wait", seconds}            {"cvar", name, value}       {"console", "command line"}
--   {"shot", label}              {"zoom", yards} (< 0 zooms in)             {"run", "lua code"}
--   {"hideui"}                   {"quit"}
-- no scenario means Scenario.lua failed to load (see Logs\FrameXML.log): quit instead of idling
local steps = MadosSelfTestScenario or { {"wait", 5}, {"quit"} }
local index, delay, started = 1, 0, false

MadosSelfTestLog = {}

local function Log(message)
    local line = string.format("%.1f %s", GetTime(), message)
    table.insert(MadosSelfTestLog, line)
    DEFAULT_CHAT_FRAME:AddMessage("|cff88ff88SelfTest|r " .. message)
end

local function Step(self, elapsed)
    delay = delay - elapsed
    if delay > 0 then return end
    local step = steps[index]
    if not step then return end
    index = index + 1
    local op = step[1]
    if op == "wait" then
        delay = step[2]
    elseif op == "cvar" then
        SetCVar(step[2], step[3])
        Log("cvar " .. step[2] .. " = " .. tostring(GetCVar(step[2])))
    elseif op == "console" then
        ConsoleExec(step[2])
        Log("console " .. step[2])
    elseif op == "shot" then
        Screenshot()
        Log("shot " .. tostring(step[2]))
        delay = 2
    elseif op == "zoom" then
        if step[2] < 0 then CameraZoomIn(-step[2]) else CameraZoomOut(step[2]) end
        Log("zoom " .. step[2])
    elseif op == "run" then
        RunScript(step[2])
        Log("run " .. step[2])
    elseif op == "hideui" then
        UIParent:Hide()
    elseif op == "quit" then
        Log("quit")
        ForceQuit()
    end
end

local frame = CreateFrame("Frame")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:SetScript("OnEvent", function()
    if started then return end
    started = true
    Log("in world, " .. #steps .. " step(s)")
    frame:SetScript("OnUpdate", Step)
end)

-- Which head the client loaded for the player; run_qa.ps1 compares it with the packs that are switched on.
local head = CreateFrame("PlayerModel", nil, UIParent)
head:SetWidth(1) head:SetHeight(1) head:SetPoint("TOPLEFT") head:SetAlpha(0)
local headWait = 0
head:SetScript("OnUpdate", function(self, elapsed)
    if not started then return end
    headWait = headWait + elapsed
    if headWait < 2 then return end
    -- While the model still loads there is no path yet, only the widget itself.
    if not self.asked then self.asked = true self:SetUnit("player") end
    local model = self:GetModel()
    if type(model) ~= "string" then
        if headWait < 30 then return end
        model = "not loaded"
    end
    table.insert(MadosSelfTestLog, ("%.1f HEAD %s"):format(GetTime(), (model:gsub("\\", "/"))))
    self:SetScript("OnUpdate", nil)
    self:Hide()
end)

-- A server command that this account may not use comes out as plain talk and does nothing. Checks that count on it can
-- still pass, so the run fails by name (2026-12-30: nine "races" that were all the same orc).
local spoken = CreateFrame("Frame")
spoken:RegisterEvent("CHAT_MSG_SAY")
spoken:SetScript("OnEvent", function(_, _, text, who)
    if who == UnitName("player") and text:find("^%.%a") then
        table.insert(MadosSelfTestLog, ("%.2f CHECK FAIL not a command for this account, said aloud: %s"):format(GetTime(), text))
    end
end)
