-- A glue script for charfight_fields.ps1: the character screen's fight at every place it can be at (CharacterFightFields.h),
-- one after another. Each has to have ground to fight on where the table says it is, and blows have to land there.
local FIRST, LAST = 0, 24
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local script = coroutine.create(function()
    wait(1)
    for field = FIRST, LAST do
        local began = now
        DevCharacterScreen("2", "0", tostring(10 + field))
        wait(0)
        while (CharacterFight() or 0) > 0 and now - began < 25 do wait(0) end
        local on, loaded = CharacterFight() == 0, now - began
        wait(3.5)
        local report = DevCharacterFight()
        local at, ground = report:match("at [^,]*%((%d+)%)"), tonumber(report:match("ground (%d+)"))
        Check(on and tonumber(at) == field and (ground or 0) > 600 and not report:find("blows 0, spells 0", 1, true),
            ("field %d after %.1f s: %s"):format(field, loaded, report))
        DevGlueReport("shot field " .. field)
        Screenshot()
        wait(0.3)
    end
    -- left to itself it is somewhere else every time, and every kind has its turn
    local seen, last = {}, nil
    for i = 1, 12 do
        DevCharacterScreen("2", "0", "0")
        local at = tonumber(DevCharacterFight():match("at [^,]*%((%d+)%)"))
        Check(at ~= last, ("by chance: field %s"):format(tostring(at)))
        last = at
        seen[at == 0 and "arathi" or at == 1 and "warsong" or "arena"] = true
    end
    Check(seen.arathi and seen.warsong and seen.arena, "Arathi, Warsong and an arena all came up")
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
