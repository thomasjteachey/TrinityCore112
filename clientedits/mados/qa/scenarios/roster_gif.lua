-- A glue script (roster.ps1 -Script roster_gif.lua): ten characters change places, one after another, in as many
-- pictures as the client can take. make_roster_gif.py makes a GIF of them.
local now, pauseLeft = 0, 0
local function wait(seconds)
    coroutine.yield(seconds)
end
local function Film(seconds)
    local from = now
    while now - from < seconds do
        DevGlueReport(("FRAME %.3f"):format(now))
        Screenshot()
        wait(0.03)
    end
end

local script = coroutine.create(function()
    -- the window may be behind others, where 30 frames a second is the most otherwise
    for _, limit in ipairs({"useMaxFPS", "useMaxFPSBk", "useTargetFPS"}) do SetCVar(limit, 0) end
    wait(4)
    DevGlueReport("WANT ten")
    for _ = 1, 20 do
        wait(1.5)
        GetCharacterListUpdate()
        wait(1.5)
        if GetNumCharacters() == 10 then break end
    end
    local from = now
    while select(3, GetCharacterGroup()) < 10 and now - from < 15 do wait(0) end
    wait(3)
    Film(0.8)
    for _, index in ipairs({7, 3, 10, 8, 4, 1}) do
        CharacterSelect_SelectCharacter(index)
        Film(2.4)
    end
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
