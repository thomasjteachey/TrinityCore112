-- A glue script: the login screen's flag rooms, straight after characters were on the screen. An archive that sends a flag no
-- bones of its own shows it torn here, because the characters' bones are still the last ones the card got.
-- login_flags.ps1 packs the rooms to judge under the stock names and the published ones as UI_Before...
local FOLDER = "Interface\\Glues\\Models\\UI_MainMenu_Northrend\\"
local ROOMS = { "UI_Before_Horde", "UI_Before_Alliance", "UI_MainMenu_Northrend", "UI_MainMenu_Northrend_Alliance" }
local pauseLeft = 0
local function wait(seconds) coroutine.yield(seconds) end
local script = coroutine.create(function()
    for _, room in ipairs(ROOMS) do
        SetGlueScreen("charselect")
        DevCharacterScreen("1", "2")
        wait(3)
        DevGlueReport(("CHECK %s %d characters stand before %s"):format(DevCharacterScreen() > 0 and "ok" or "FAIL", DevCharacterScreen(), room))
        SetGlueScreen("login")
        AccountLogin:SetModel(FOLDER .. room .. ".m2")
        AccountLogin:SetCamera(0)
        AccountLogin:SetSequence(0)
        wait(1.5)
        for part = 1, 2 do
            DevGlueReport(("shot %s %d"):format(room, part))
            Screenshot()
            wait(1.1)
        end
    end
    DevGlueReport("done")
    QuitGame()
end)

CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
