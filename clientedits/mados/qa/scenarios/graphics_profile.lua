-- Raid and battleground graphics settings (WoW Forever parity, centurion-mados branch forever/graphics-profile).
--
-- The client keeps a second copy "RAIDx" of every graphics setting "x" it can change while it runs, and puts
-- that copy in force in raids and battlegrounds while RAIDsettingsEnabled is 1. This scenario gives the copies
-- low values, then runs the rule a map load runs with MadosQAGraphicsProfile(type) (automation builds only: it
-- stands in for the map's instance type; 2 = raid, 3 = battleground) and logs, for each setting:
--   GetCVar          what the player set for the open world (must never change),
--   GetCVarInUse     what the engine draws with,
--   GetCVar("RAID.") the copy.
-- It ends with screenshots of the options screen: Base tab, Raid and Battleground tab, the Advanced page.
-- It leaves the second set ticked with its low values, for graphics_profile_raid.lua (the real map load).
local names = "farclip extShadowQuality groundEffectDensity particleDensity ffxGlow hdCataViewDistance hdAO"
    .. " hdSunShadows hdBloom hdRays hdFogDensity hdLvQuality"
function MadosQAProfile(tag)
    local set, kind, map = GetGraphicsProfile()
    table.insert(MadosSelfTestLog, tag .. " profile = " .. tostring(set) .. ", instance type " .. tostring(kind)
        .. ", map " .. tostring(map) .. ", RAIDsettingsEnabled " .. tostring(GetCVar("RAIDsettingsEnabled")))
    for name in names:gmatch("%S+") do
        table.insert(MadosSelfTestLog, tag .. " " .. name .. ": set " .. tostring(GetCVar(name)) .. ", in use "
            .. tostring(GetCVarInUse(name)) .. ", raid copy " .. tostring(GetCVar("RAID" .. name)))
    end
end
function MadosQAPage(panel)
    OptionsFrame_OpenToCategory(VideoOptionsFrame, panel.name)  -- the stock function takes a name only
end
MadosSelfTestScenario = {
    {"wait", 20}, {"run", "MadosQAProfile('login')"},
    -- A known start, whatever an earlier run left in Config.wtf.
    {"cvar", "RAIDsettingsEnabled", "0"}, {"run", "MadosQAGraphicsProfile()"},
    {"cvar", "farclip", "1277"}, {"cvar", "extShadowQuality", "4"}, {"cvar", "groundEffectDensity", "64"},
    {"cvar", "particleDensity", "1"}, {"cvar", "ffxGlow", "1"}, {"cvar", "hdCataViewDistance", "1"},
    {"cvar", "hdAO", "1"}, {"cvar", "hdSunShadows", "1"}, {"cvar", "hdBloom", "1"}, {"cvar", "hdRays", "1"},
    {"cvar", "hdFogDensity", "1"}, {"cvar", "hdLvQuality", "1"},
    {"cvar", "RAIDfarclip", "177"}, {"cvar", "RAIDextShadowQuality", "0"}, {"cvar", "RAIDgroundEffectDensity", "16"},
    {"cvar", "RAIDparticleDensity", "0.1"}, {"cvar", "RAIDffxGlow", "0"}, {"cvar", "RAIDhdCataViewDistance", "0"},
    {"cvar", "RAIDhdAO", "0"}, {"cvar", "RAIDhdSunShadows", "0"}, {"cvar", "RAIDhdBloom", "0"},
    {"cvar", "RAIDhdRays", "0"}, {"cvar", "RAIDhdFogDensity", "0"}, {"cvar", "RAIDhdLvQuality", "3"},
    {"run", "MadosQAGraphicsProfile(3)"}, {"wait", 1}, {"run", "MadosQAProfile('off, battleground')"},
    {"run", "MadosQAGraphicsProfile()"}, {"wait", 1},

    -- Ticked, in the open world: still the base set.
    {"cvar", "RAIDsettingsEnabled", "1"}, {"wait", 1}, {"run", "MadosQAProfile('on, open world')"},
    {"shot", "base set in the open world"},

    -- The same switch a battleground's map load makes.
    {"run", "MadosQAGraphicsProfile(3)"}, {"wait", 4}, {"run", "MadosQAProfile('on, battleground')"},
    {"shot", "raid and battleground set in force"},

    -- A change to a copy while it is in force applies at once; a change to the base setting waits.
    {"cvar", "RAIDfarclip", "397"}, {"cvar", "farclip", "947"}, {"wait", 1},
    {"run", "MadosQAProfile('edited while in force')"},

    -- Raid: the second set. Dungeon and arena: the base set.
    {"run", "MadosQAGraphicsProfile(2)"}, {"wait", 1}, {"run", "MadosQAProfile('on, raid')"},
    {"run", "MadosQAGraphicsProfile(1)"}, {"wait", 1}, {"run", "MadosQAProfile('on, dungeon')"},
    {"run", "MadosQAGraphicsProfile(4)"}, {"wait", 1}, {"run", "MadosQAProfile('on, arena')"},

    -- Unticked inside a battleground: back to the base set at once.
    {"run", "MadosQAGraphicsProfile(3)"}, {"wait", 1}, {"cvar", "RAIDsettingsEnabled", "0"}, {"wait", 1},
    {"run", "MadosQAProfile('unticked in a battleground')"},
    {"cvar", "RAIDsettingsEnabled", "1"}, {"wait", 1},
    -- Leaving the battleground (the map's own type counts again).
    {"run", "MadosQAGraphicsProfile()"}, {"wait", 3}, {"run", "MadosQAProfile('left the battleground')"},
    {"shot", "base set again"},

    -- The options screen.
    {"run", "VideoOptionsFrame:Show()"}, {"wait", 1},
    {"run", "MadosQAPage(VideoOptionsEffectsPanel)"}, {"wait", 1}, {"shot", "Effects, Base tab"},
    {"run", "VideoOptionsEffectsPanelRaidTab:Click()"}, {"wait", 1}, {"shot", "Effects, Raid and Battleground tab"},
    {"run", "VideoOptionsEffectsPanelRaidEnabled:Click()"}, {"wait", 1}, {"shot", "Effects, second set switched off"},
    {"run", "VideoOptionsEffectsPanelRaidEnabled:Click()"}, {"wait", 1},
    {"run", "MadosQAPage(VideoOptionsMadosPanel)"}, {"wait", 1}, {"shot", "Lighting and Distance, Raid and Battleground tab"},
    {"run", "VideoOptionsMadosPanelBaseTab:Click()"}, {"wait", 1}, {"shot", "Lighting and Distance, Base tab"},
    {"run", "MadosQAPage(VideoOptionsAdvancedPanel)"}, {"wait", 1}, {"shot", "Frame Rate page"},
    {"run", "VideoOptionsFrameCancel:Click()"}, {"wait", 1},
    {"run", "MadosQAProfile('after Cancel')"},
    {"quit"},
}
