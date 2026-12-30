-- With the fight chosen (run_qa.ps1 -KeepConfig after charfight.lua, -GlueScript charfight_after.lua,
-- MADOS_DEV_GLUE_AFTER_WORLD): the first login goes into the world while the battleground is still being read, the
-- character logs out to a running fight, and the glue script goes back into the world from it, where this file sees its mark.
local function Check(ok, text) table.insert(MadosSelfTestLog, ("FIGHT CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
function FightWorld(when)
    local zone = GetRealZoneText()
    Check(zone and zone ~= "" and UnitName("player"), ("%s: %s stands in %s"):format(when, tostring(UnitName("player")), tostring(zone)))
end
function FightOption()
    InterfaceOptionsFrame_OpenToCategory(CenturionCharacterScreenOptionsPanel)
    Check(UIDropDownMenu_GetText(CenturionCharacterScreenDropDown) == "Battleground fight", "the option says: " .. tostring(UIDropDownMenu_GetText(CenturionCharacterScreenDropDown)))
end
if GetCVar("characterPlace") == "4" then
    MadosSelfTestScenario = {
        {"wait", 8}, {"run", "FightWorld('from the running fight')"}, {"shot", "in the world from the running fight"},
        {"run", "SetCVar('characterPlace', '0')"}, {"wait", 0.5}, {"quit"},
    }
else
    MadosSelfTestScenario = {
        {"wait", 8}, {"run", "FightWorld('while it was being read')"}, {"shot", "in the world"},
        {"run", "FightOption()"}, {"wait", 1}, {"shot", "the option"}, {"run", "InterfaceOptionsFrameOkay:Click()"}, {"wait", 0.5},
        -- Another test may have left the character beside somebody hostile, and nobody logs out of a fight.
        {"run", "SendChatMessage('.gm on', 'SAY')"}, {"wait", 2}, {"run", "SendChatMessage('.gm off', 'SAY') Logout()"}, {"wait", 60}, {"quit"},
    }
end
