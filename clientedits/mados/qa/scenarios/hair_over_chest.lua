-- A glue script (run_qa.ps1 -GlueScript): what hangs in front of a woman's chest at the largest size, on the character
-- creation screen: every hairdo of the races whose hair comes down that far, turned a little. Makes no character. About 100
-- pictures in two minutes (-TimeoutSeconds 300). The pictures are for the eye; how much of the hair is in the chest is measured by test_body_shape.py.
local RACES = { { "TROLL", 10 }, { "NIGHTELF", 12 }, { "ORC", 13 }, { "BLOODELF", 20 }, { "HUMAN", 24 }, { "DWARF", 19 }, { "TAUREN", 5, true } }
local right = CharacterCustomizationButtonFrame6RightButton

local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local function wait(seconds)
    coroutine.yield(seconds)
end
local shots = 0
local function Shoot(label)
    wait(0.35)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.35)
end
local function Race(token)
    local races = { GetAvailableRaces() }
    for index = 1, #races / 3 do
        if races[index * 3 - 1]:upper() == token then
            _G["CharacterCreateRaceButton" .. index]:Click()
            wait(2)
            return true
        end
    end
    Check(false, "no race " .. token)
end

local script = coroutine.create(function()
    wait(3)
    SetGlueScreen("charcreate")
    wait(5)
    for _, race in ipairs(RACES) do
        local token, styles = race[1], race[2]
        if Race(token) then
            CharacterCreateGenderButtonFemale:Click()
            wait(2)
            for _ = 1, 4 do right:Click() end
            local kind, size = GetCharBodyShape()
            Check(kind == "CHEST" and size == 4, ("%s: %s %s"):format(token, tostring(kind), tostring(size)))
            -- Braids and horns of the row for facial features hang there too.
            local button = race[3] and CharacterCustomizationButtonFrame5RightButton or CharacterCustomizationButtonFrame3RightButton
            for style = 1, styles do
                button:Click()
                SetCharacterCreateFacing(35)
                Shoot(("%s %d"):format(token, style))
            end
        end
    end
    DevGlueReport("done")
    QuitGame()
end)

local pauseLeft = 0
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        Check(false, "LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
