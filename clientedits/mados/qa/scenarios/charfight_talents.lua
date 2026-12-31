-- A glue script for charfight_talents.ps1: the first character of the list, a warrior with a shield, has the talents of an Arms
-- warrior at the realm. Guessed from its weapons it would be a Protection one.
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local script = coroutine.create(function()
    wait(1)
    -- the answer has come by now; the fight at another place begins with it
    DevCharacterScreen("2", "0", "13")
    wait(0.3)
    while (CharacterFight() or 0) > 0 and now < 40 do wait(0) end
    wait(2)
    local report = DevCharacterFight()
    local slot, entry = report:match("camera on (%d+) %((%d+) in the list%)")
    local tree = slot and report:match(" | " .. slot .. " (%a+)")
    Check(entry == "1" and tree == "Arms", ("character %s in the list plays %s: %s"):format(tostring(entry), tostring(tree), report))
    Screenshot()
    wait(0.3)
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
