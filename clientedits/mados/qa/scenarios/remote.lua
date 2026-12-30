-- Does what the realm's console tells it, so a driver script sets the pace instead of the clock:
--   .send message Madosprobe QA shot <label>      QA zoom <yards>      QA yaw <degrees>
--   .send message Madosprobe QA run <lua code>    QA tally    QA quit
-- It quits by itself after REMOTE_LIMIT seconds. balin_drive.sh is a driver.
REMOTE_LIMIT = REMOTE_LIMIT or 1500
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.1f REMOTE %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message) .. " " .. debugstack(2, 4, 0)) end)
RemoteLog = Log

MadosSelfTestScenario = { {"wait", 1} }
local steps = MadosSelfTestScenario
local last

local frame = CreateFrame("Frame")
frame:RegisterEvent("UI_INFO_MESSAGE")           -- how .send message arrives
frame:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
local tally = {}
frame:SetScript("OnEvent", function(self, event, ...)
    if event == "COMBAT_LOG_EVENT_UNFILTERED" then
        local _, what, _, source, _, _, dest, _, _, spell = ...
        if what:find("^SPELL") then
            local key = ("%s: %s %s -> %s"):format(tostring(source), tostring(spell), what, dest == source and "self" or tostring(dest))
            tally[key] = (tally[key] or 0) + 1
        end
        return
    end
    local op, rest = tostring((...)):match("QA (%a+)%s*(.*)$")
    if not op then return end
    Log("asked " .. op .. " " .. rest)
    if op == "shot" then
        -- the message itself fades first
        table.insert(steps, {"run", "UIErrorsFrame:Clear() DEFAULT_CHAT_FRAME:Clear() if RaidNotice_Clear then RaidNotice_Clear(RaidWarningFrame) end"})
        table.insert(steps, {"wait", 0.3})
        table.insert(steps, {"shot", rest})
    elseif op == "zoom" then
        table.insert(steps, {"zoom", tonumber(rest)})
    elseif op == "yaw" then
        table.insert(steps, {"run", ("FlipCameraYaw(%s)"):format(rest)})
    elseif op == "run" then
        table.insert(steps, {"run", rest})
    elseif op == "tally" then                       -- every spell the combat log named since the last tally
        for key, count in pairs(tally) do Log(("  %dx %s"):format(count, key)) end
        tally = {}
    elseif op == "quit" then
        table.insert(steps, {"quit"})
    end
end)
local left = REMOTE_LIMIT
frame:SetScript("OnUpdate", function(self, elapsed)
    left = left - elapsed
    if left < 0 then
        left = 1e9
        table.insert(steps, {"quit"})
    end
end)
