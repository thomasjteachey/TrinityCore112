-- A glue script: every race on the character screen together, both kinds of Skyborne (Eternity) included, five at a
-- time. DevGlueList puts them on this client's list only; nothing is made on the realm. For Eternity, run it through
-- centurion\eternity\tools\run_eternity_qa.ps1 with MADOS_DEV_GLUE_SCRIPT set to this file.
local now, pauseLeft = 0, 0
local function wait(seconds)
    coroutine.yield(seconds)
end
local shots = 0
local function Shoot(label)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local lists = {
    {"skyborne of the High Order in front", "23 0 1 Aeris", "23 1 5 Zephra", "24 0 1 Cirro", "24 1 8 Nimbis", "1 0 1 Corwin"},
    {"alliance", "1 1 2 Elsbeth", "3 0 2 Brundar", "4 0 4 Ithilas", "7 1 8 Tilly", "1 0 1 Corwin"},
    {"horde", "6 0 11 Tahuro", "2 0 1 Garrok", "5 1 8 Velmira", "8 0 3 Jinzul", "6 1 11 Winowa"},
    {"twelve taurens", "6 0 1 Aa", "6 0 1 Bb", "6 1 1 Cc", "6 0 1 Dd", "6 0 1 Ee", "6 1 1 Ff", "6 0 1 Gg", "6 0 1 Hh", "6 1 1 Ii", "6 0 1 Jj", "6 0 1 Kk", "6 0 1 Ll"},
}

local script = coroutine.create(function()
    wait(4)
    Shoot("as it is")
    for _, list in ipairs(lists) do
        DevGlueList(unpack(list, 2))
        local from, want = now, math.min(10, #list - 1)
        while select(3, GetCharacterGroup()) < want and now - from < 15 do wait(0) end
        DevGlueReport(("CHECK %s %s: %d of %d stand there"):format(select(3, GetCharacterGroup()) == want and "ok" or "FAIL", list[1], select(3, GetCharacterGroup()), want))
        wait(1)
        Shoot(list[1])
        CharacterSelect_SelectCharacter(3)
        wait(2.5)
        Shoot(list[1] .. ", the third in front")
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
