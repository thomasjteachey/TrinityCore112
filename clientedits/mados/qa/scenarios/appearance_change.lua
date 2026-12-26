-- A glue script (run_qa.ps1 -GlueScript), after appearance_npc.lua: the Customize button of the character list and what is
-- behind it. The orc woman Madosshape becomes a man of size 4; race and class cannot be touched.
local NAME, SIZE = "Madosshape", 4

local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local function wait(seconds)
    coroutine.yield(seconds)
end
local function Shoot(label)
    wait(0.8)
    DevGlueReport("shot " .. label)
    Screenshot()
    wait(0.8)
end
local function Find()
    for index = 1, GetNumCharacters() do
        local name = GetCharacterInfo(index)
        if name and name:match("^" .. NAME) then return index end
    end
end
local function Button(index)
    for row = 1, 40 do
        local button = _G["CharSelectCharacterCustomize" .. row]
        if button and button:IsVisible() and button:GetID() == index then return button end
    end
end

local script = coroutine.create(function()
    wait(3)
    local index = Find()
    Check(index, "on the list")
    if not index then DevGlueReport("done") QuitGame() return end
    CharacterSelect_SelectCharacter(index, 1)
    wait(4)
    local _, race, class, _, _, sex = GetCharacterInfo(index)
    local button = Button(index)
    Check(button, "it has the Customize button")
    Shoot("list before")
    if button then
        button:Click()
        wait(5)
        local kind, size = GetCharBodyShape()
        Check(CharacterCreate:IsShown() and PAID_SERVICE_TYPE == PAID_CHARACTER_CUSTOMIZATION, "the customize screen opens")
        Check(kind == "CHEST" and size == 3, ("it starts from her own look: %s %s"):format(tostring(kind), tostring(size)))
        local races = 0
        for i = 1, 8 do races = races + (_G["CharacterCreateRaceButton" .. i]:IsEnabled() == 1 and 1 or 0) end
        Check(races <= 1, races .. " race(s) to pick from")
        CharacterCreateGenderButtonMale:Click()
        wait(3)
        for _ = 1, SIZE do CharacterCustomizationButtonFrame6RightButton:Click() end
        for _ = 1, 3 do CharacterCustomizationButtonFrame3RightButton:Click() end
        kind, size = GetCharBodyShape()
        Check(kind == "BULGE" and size == SIZE, ("now %s %s"):format(tostring(kind), tostring(size)))
        Shoot("customize screen")
        CharacterCreate_Okay()
        wait(2)
        Check(GlueDialog:IsShown() and GlueDialog.which == "CONFIRM_PAID_SERVICE", "it asks once more: " .. tostring(GlueDialog.which))
        GlueDialogButton1:Click()
        wait(10)
        if GlueDialog:IsShown() then DevGlueReport("dialog: " .. tostring(GlueDialogText:GetText())) end
        index = Find()
        Check(index and CharacterSelect:IsShown(), "back on the list under the same name")
        if index then
            CharacterSelect_SelectCharacter(index, 1)
            wait(4)
            local _, race2, class2, _, _, sex2 = GetCharacterInfo(index)
            Check(race2 == race and class2 == class and sex2 ~= sex, ("%s %s, sex %s -> %s"):format(tostring(race2), tostring(class2), tostring(sex), tostring(sex2)))
            Check(not Button(index), "the button is used up")
            Shoot("list after")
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
