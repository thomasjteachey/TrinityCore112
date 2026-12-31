-- A glue script for charfight_ahead.ps1: how long the character screen's fight lets the player wait, and what it looks like
-- meanwhile. AHEAD: it has been made ready behind the login screen.
local AHEAD, REMEMBERED = false, false
local now, pauseLeft, frames, black = 0, 0, 0, nil
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local script = coroutine.create(function()
    Screenshot()
    while (CharacterFight() or 1) > 0 and now < 30 do wait(0) end
    Check(CharacterFight() == 0, ("the fight is in the picture %.1f s after the list"):format(now))
    local report = DevCharacterFight()
    DevGlueReport("FIGHT " .. report)
    local shown = tonumber(report:match("shown (%d+) ms")) or 1e9
    Check((report:find("made ready ahead", 1, true) ~= nil) == AHEAD, AHEAD and "it was made ready ahead" or "it was not made ready ahead")
    if REMEMBERED then Check(shown < 700, ("nobody had to wait: %d ms"):format(shown)) end
    Screenshot()
    frames = 0
    wait(3)
    DevGlueReport(("%.0f frames a second"):format(frames / 3))
    report = DevCharacterFight()
    DevGlueReport("FIGHT " .. report)
    Check(tonumber(report:match("(%d+) in the list")) == GetNumCharacters(), "everybody of the list fights")
    Check(report:find("name 1", 1, true) ~= nil, "the watched one has its name")
    Screenshot()
    wait(0.3)
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    frames = frames + 1
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
