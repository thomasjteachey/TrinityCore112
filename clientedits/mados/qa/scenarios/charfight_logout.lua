-- A glue script for charfight_logout.ps1, run every time a character comes back from the world: how long the player waits for the
-- character screen's fight after a logout. Then it goes into the world again for the next place, until all have had their turn.
local LAST = 12
local now, pauseLeft = 0, 0
local place = tonumber(GetCVar("characterFight")) or 0
local function wait(seconds) coroutine.yield(seconds) end
local script = coroutine.create(function()
    while (CharacterFight() or 1) > 0 and now < 30 do wait(0) end
    local report = DevCharacterFight()
    local shown = tonumber(report:match("after the world: .-shown (%d+)")) or 1e9
    DevGlueReport(("CHECK %s place %d: the fight is there %d ms after the logout"):format(CharacterFight() == 0 and shown < 5000 and "ok" or "FAIL", place, shown))
    DevGlueReport("FIGHT " .. report)
    Screenshot()
    wait(1.2)
    report = DevCharacterFight()
    DevGlueReport("FIGHT " .. report)
    DevGlueReport(("CHECK %s everybody of the list fights"):format(tonumber(report:match("(%d+) in the list")) == GetNumCharacters() and "ok" or "FAIL"))
    DevGlueReport(("CHECK %s nothing is missing in the field"):format(report:find("missing 0", 1, true) and "ok" or "FAIL"))
    Screenshot()
    wait(0.5)
    if place >= LAST then
        DevGlueReport("done")
        QuitGame()
        return
    end
    SetCVar("characterFight", tostring(place + 1))
    CharacterSelect_EnterWorld()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
