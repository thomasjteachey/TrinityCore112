-- After charscreens_option.lua: the character has logged out, and the choice made in the game is on the screen.
local now, pauseLeft = 0, 0
local script = coroutine.create(function()
    local want = math.min(10, GetNumCharacters())
    while DevCharacterScreen() < want and now < 20 do coroutine.yield(0) end
    DevGlueReport(("CHECK %s after the world: %d of %d stand there after %.1f s"):format(DevCharacterScreen() == want and "ok" or "FAIL", DevCharacterScreen(), want, now))
    DevGlueReport(("CHECK %s the place is Arathi Basin: %s, %s"):format(GetCVar("characterPlace") == "2" and "ok" or "FAIL", GetCVar("characterGroup"), GetCVar("characterPlace")))
    coroutine.yield(1.5)
    Screenshot()
    coroutine.yield(0.5)
    SetCVar("characterPlace", "0")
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
