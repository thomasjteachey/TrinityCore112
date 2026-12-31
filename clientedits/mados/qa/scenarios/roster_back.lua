-- A glue script for after the world (MADOS_DEV_GLUE_AFTER_WORLD): the character has logged out, and the group is back.
local now, pauseLeft = 0, 0
local script = coroutine.create(function()
    local function wait(seconds) coroutine.yield(seconds) end
    local want = math.min(10, GetNumCharacters())
    while select(3, GetCharacterGroup()) < want and now < 15 do wait(0) end
    local standing = select(3, GetCharacterGroup())
    DevGlueReport(("CHECK %s back from the world: %d of %d stand there after %.1f s"):format(standing == want and "ok" or "FAIL", standing, want, now))
    wait(1)
    Screenshot()
    wait(0.5)
    CharacterSelect_SelectCharacter(CharacterSelect.selectedIndex % GetNumCharacters() + 1)
    wait(2.5)
    Screenshot()
    wait(0.5)
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now = now + elapsed
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
