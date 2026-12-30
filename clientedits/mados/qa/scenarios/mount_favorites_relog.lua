-- Second login after mount_favorites.lua, with -KeepConfig: the favorite was saved and sorts first.
function MountCheck(what, got, want)
    table.insert(MadosSelfTestLog, ("MOUNT CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

MadosSelfTestScenario = {
    {"wait", 14},
    {"run", "MountCheck('favorite saved', CenturionMounts.IsFavorite(23228), true)"},
    {"run", "MountCheck('removed favorite stays removed', CenturionMounts.IsFavorite(458), false)"},
    {"run", "MountCheck('first in the list', (select(3, GetCompanionInfo('MOUNT', 1))), 23228)"},
    {"run", "SlashCmdList.CENTURIONRANDOMMOUNT('')"}, {"wait", 5},
    {"run", "MountCheck('/randommount', (select(5, GetCompanionInfo('MOUNT', 1))), 1)"},
    {"run", "SlashCmdList.CENTURIONRANDOMMOUNT('')"}, {"wait", 2},
    {"quit"},
}
