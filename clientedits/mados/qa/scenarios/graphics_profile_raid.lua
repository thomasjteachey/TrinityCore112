-- Raid and battleground graphics settings: the set chosen by a real map load (no dev hook).
--
-- Run it straight after graphics_profile.lua, which leaves the second set ticked with low values, and start in a
-- raid: -KeepConfig -Map 249 -Place '29.16,-71.34,-8.18,4.58' (Onyxia's Lair). Each world entry logs the map, the
-- set in force and the view distance. The server may put a character without a raid group back outside: the next
-- entry then shows the base set again, which is the other half of the rule. Run something with
-- -Place '-13235,201.5,31,0.23' afterwards, which puts the character back.
local function Note(tag)
    local set, kind, map = GetGraphicsProfile()
    table.insert(MadosSelfTestLog, string.format("%s: zone %s, map %s, instance type %s, profile %s, enabled %s, farclip set %s in use %s, hdSunShadows set %s in use %s",
        tag, tostring(GetRealZoneText()), tostring(map), tostring(kind), tostring(set), tostring(GetCVar("RAIDsettingsEnabled")),
        tostring(GetCVar("farclip")), tostring(GetCVarInUse("farclip")),
        tostring(GetCVar("hdSunShadows")), tostring(GetCVarInUse("hdSunShadows"))))
end
MadosQANoteProfile = Note
local entries = 0
local watch = CreateFrame("Frame")
watch:RegisterEvent("PLAYER_ENTERING_WORLD")
watch:SetScript("OnEvent", function()
    entries = entries + 1
    MadosSelfTestLog = MadosSelfTestLog or {}
    Note("world entry " .. entries)
end)
MadosSelfTestScenario = {
    {"wait", 10}, {"run", "MadosQANoteProfile('settled')"}, {"shot", "after the map load"},
    {"quit"},
}
