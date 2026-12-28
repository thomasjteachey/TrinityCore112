-- A glue script (run_qa.ps1 -GlueScript): the body shape row of the character creation screen, clicked through as a player
-- would, ending in a new orc woman, Madosshape, of size 3 of 4. She replaces the last run's. body_shape.lua takes her into
-- the world to see that the size came back from the server.
local NAME, SURNAME, SIZE = "Madosshape", "Benchmark", 3
local row = CharacterCustomizationButtonFrame6
local left, right = CharacterCustomizationButtonFrame6LeftButton, CharacterCustomizationButtonFrame6RightButton

local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local function wait(seconds)
    coroutine.yield(seconds)
end
local shots = 0
local function Shoot(label)
    wait(0.8)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.8)
end
local function Race(token)
    local races = { GetAvailableRaces() }
    for index = 1, #races / 3 do
        if races[index * 3 - 1]:upper() == token then
            _G["CharacterCreateRaceButton" .. index]:Click()
            wait(2)
            return
        end
    end
    Check(false, "no race " .. token)
end
local function Class()
    local _, _, current = GetSelectedClass()
    for index = 1, 10 do
        if index ~= current and _G["CharacterCreateClassButton" .. index]:IsShown() and IsRaceClassValid(GetSelectedRace(), index) then
            _G["CharacterCreateClassButton" .. index]:Click()
            wait(2)
            local _, _, now = GetSelectedClass()
            Check(now == index, ("class %d picked after %d"):format(now, current))
            return
        end
    end
    Check(false, "no other class")
end
local function Expect(kind, size, text)
    local k, s, most = GetCharBodyShape()
    Check(k == kind and s == size and most == 4 and row:IsShown(), ("%s: %s %s of %s, '%s'"):format(text, tostring(k), tostring(s), tostring(most), CharacterCustomizationButtonFrame6Text:GetText() or ""))
end
local function Press(button, times)
    for _ = 1, times do button:Click() end
end
-- 40 clicks miss one of the five sizes about once in 1500 runs. The row has to follow each of them.
local function Randomize(kind, label)
    local seen, sizes, wrong = {}, 0, nil
    for _ = 1, 40 do
        CharCreateRandomizeButton:Click()
        local k, s, most = GetCharBodyShape()
        if k ~= kind or s < 0 or s > most or CharacterCustomizationButtonFrame6Text:GetText() ~= label:format(s)
            or (left:IsEnabled() == 1) ~= (s > 0) or (right:IsEnabled() == 1) ~= (s < most) then
            wrong = ("%s %s, '%s'"):format(tostring(k), tostring(s), CharacterCustomizationButtonFrame6Text:GetText() or "")
        end
        if not seen[s] then seen[s], sizes = true, sizes + 1 end
        wait(0)
    end
    Check(not wrong, "the row follows Randomize " .. (wrong or ""))
    Check(sizes == 5, ("Randomize gave %d of the 5 sizes"):format(sizes))
end
local function Find()
    for index = 1, GetNumCharacters() do
        local name = GetCharacterInfo(index)
        if name and name:match("^" .. NAME) then return index end
    end
end

local script = coroutine.create(function()
    wait(3)
    local old = Find()
    if old then
        DeleteCharacter(old)
        wait(6)
        Check(not Find(), "the last run's character is deleted")
    end
    SetGlueScreen("charcreate")
    wait(5)
    Race("ORC")
    CharacterCreateGenderButtonFemale:Click()
    wait(3)
    Expect("CHEST", 0, "a woman starts at 0")
    Check(left:IsEnabled() ~= 1 and right:IsEnabled() == 1, "only up from there")
    local top, bottom = CharacterCustomizationButtonFrame1:GetTop(), row:GetBottom()
    local lowest = CharacterCreateClassButton10:GetBottom()
    Check(top < lowest + 8 and bottom >= CharCreateRandomizeButton:GetTop(), ("the rows fit: %.0f under the classes at %.0f, %.0f over the button at %.0f"):format(top, lowest, bottom, CharCreateRandomizeButton:GetTop()))
    Shoot("woman 0")
    Press(right, 2)
    Expect("CHEST", 2, "two up")
    Shoot("woman 2")
    Press(right, 5)
    Expect("CHEST", 4, "stops at the largest")
    Check(right:IsEnabled() ~= 1, "no further up")
    Shoot("woman 4")
    Randomize("CHEST", "Chest Size: %d")
    Shoot(("woman randomized, %d"):format(select(2, GetCharBodyShape())))
    Press(right, 4)
    CharacterCreateGenderButtonMale:Click()
    wait(3)
    Expect("BULGE", 0, "a man has his own")
    Shoot("man 0")
    Randomize("BULGE", "Bulge: %d")
    Shoot(("man randomized, %d"):format(select(2, GetCharBodyShape())))
    Press(right, 4)
    Expect("BULGE", 4, "up to the largest")
    Shoot("man 4")
    Class()
    Expect("BULGE", 4, "another class keeps it")
    Shoot("man 4, another class")
    CharacterCreateGenderButtonFemale:Click()
    wait(3)
    Expect("CHEST", 4, "the same race: still what she was given")
    CharacterCreateGenderButtonMale:Click()
    wait(3)
    Expect("BULGE", 4, "and he")
    Race("TROLL")
    Expect("BULGE", 0, "another race starts at 0")
    Shoot("troll man 0")
    Press(right, 3)
    Expect("BULGE", 3, "the troll's own")
    Race("ORC")
    Expect("BULGE", 0, "back to a race that had a size: 0")
    Shoot("man 0 again")
    Race("TROLL")
    Expect("BULGE", 0, "and the troll's is gone too")
    Race("GNOME")
    Check(GetCharBodyShape() == nil and not row:IsShown(), "gnomes have none")
    CharCreateRandomizeButton:Click()
    wait(1)
    Check(GetCharBodyShape() == nil and not row:IsShown(), "nor after Randomize")
    Shoot("gnome")
    Race("ORC")
    CharacterCreateGenderButtonFemale:Click()
    wait(3)
    Expect("CHEST", 0, "the woman of that race starts at 0 again")
    Shoot("woman 0 again")
    Press(right, 4)
    Press(left, 4 - SIZE)
    Expect("CHEST", SIZE, "up and one down")
    Class()
    Expect("CHEST", SIZE, "another class keeps it")
    CharacterCreateNameEdit:SetText(NAME)
    CharacterCreateSurnameEdit:SetText(SURNAME)
    CharacterCreate_Okay()
    wait(12)
    local made = Find()
    Check(made, "created and on the list")
    if made then
        CharacterSelect_SelectCharacter(made, 1)
        wait(4)
        Shoot("on the list")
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
