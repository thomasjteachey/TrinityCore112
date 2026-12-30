-- The option in the game, and the character screen after it (charscreens_after.lua, MADOS_DEV_GLUE_AFTER_WORLD): the page
-- is opened, Arathi Basin is chosen the way a click does, and the character logs out.
local function Pick(drop, value)
    ToggleDropDownMenu(1, nil, drop)
    for i = 1, UIDROPDOWNMENU_MAXBUTTONS do
        local button = _G["DropDownList1Button" .. i]
        if button and button:IsShown() and button.value == value then button:Click() return true end
    end
end
local function Check(ok, text) table.insert(MadosSelfTestLog, ("SCREENS CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
function ScreensPage() InterfaceOptionsFrame_OpenToCategory(CenturionCharacterScreenOptionsPanel) end
function ScreensClassic()
    Check(Pick(CenturionCharacterScreenDropDown, "0") and GetCVar("characterGroup") == "0", "classic can be chosen: " .. tostring(GetCVar("characterGroup")))
    Check(CenturionCharacterPlaceDropDown.isDisabled or not CenturionCharacterPlaceDropDownButton:IsEnabled() or CenturionCharacterPlaceDropDownButton:IsEnabled() == 0, "the place is greyed out with classic")
end
function ScreensArathi()
    Check(Pick(CenturionCharacterScreenDropDown, "1") and GetCVar("characterGroup") == "1", "the group can be chosen: " .. tostring(GetCVar("characterGroup")))
    Check(Pick(CenturionCharacterPlaceDropDown, "2") and GetCVar("characterPlace") == "2", "Arathi Basin can be chosen: " .. tostring(GetCVar("characterPlace")))
end
MadosSelfTestScenario = {
    {"wait", 8},
    {"run", "ScreensPage()"}, {"wait", 1}, {"shot", "the page"},
    {"run", "ScreensClassic()"}, {"wait", 0.5}, {"shot", "classic chosen"},
    {"run", "ScreensArathi()"}, {"wait", 0.5}, {"shot", "Arathi Basin chosen"},
    {"run", "InterfaceOptionsFrameOkay:Click()"}, {"wait", 0.5},
    {"run", "Logout()"}, {"wait", 60}, {"quit"},
}
