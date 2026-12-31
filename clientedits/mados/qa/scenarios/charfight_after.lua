-- After charfight_world.lua has logged out: the fight runs behind the character screen, and Enter World works from it.
local now, pauseLeft = 0, 0
local script = coroutine.create(function()
    while (CharacterFight() or 1) > 0 and now < 40 do coroutine.yield(0) end
    DevGlueReport(("CHECK %s after the world: the fight is on after %.1f s, %d stand there"):format(CharacterFight() == 0 and "ok" or "FAIL", now, DevCharacterScreen()))
    coroutine.yield(4)
    Screenshot()
    coroutine.yield(0.5)
    DevGlueReport("FIGHT " .. DevCharacterFight())
    SetCVar("characterPlace", "4")
    DevGlueReport("done")
    CharacterSelect_EnterWorld()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
