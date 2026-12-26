-- A glue script (run_qa.ps1 -GlueScript) after appearance_barber.sql: a woman whose hair is the barber's (a style the
-- creation screen does not have) goes through Customize with it. The server refused her until 2026-12-26.
local NAME = "Madosshape"

local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local function wait(seconds)
    coroutine.yield(seconds)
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
    CharacterSelect_SelectCharacter(index, 1)
    wait(4)
    local button = Button(index)
    Check(button, "she has the Customize button")
    button:Click()
    wait(5)
    local _, before = GetCharBodyShape()
    CharacterCustomizationButtonFrame6LeftButton:Click()
    local _, after = GetCharBodyShape()
    Check(after == before - 1, ("one size down: %s -> %s"):format(tostring(before), tostring(after)))
    Screenshot()
    wait(1)
    CharacterCreate_Okay()
    wait(2)
    GlueDialogButton1:Click()
    wait(8)
    Check(not GlueDialog:IsShown(), "no error: " .. tostring(GlueDialog:IsShown() and GlueDialogText:GetText()))
    Check(CharacterSelect:IsShown(), "back on the list")
    index = Find()
    Check(CharacterSelect:IsShown() and index and not Button(index), "the button is used up")
    Screenshot()
    wait(1)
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
