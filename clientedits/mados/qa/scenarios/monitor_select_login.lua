-- -GlueScript, after monitor_select.lua with -KeepConfig: the client has to start on the second monitor, and the login
-- screens have the same Monitor drop-down, in their own copy of the options window.
local P, at, step = "VideoOptionsResolutionPanel", 0, 1
local function Say(tag)
    DevGlueReport(string.format("MONITOR %s: gxMonitor %s, gxResolution %s, menu '%s', resolution '%s'", tag, GetCVar("gxMonitor"),
        GetCVar("gxResolution"), tostring(_G[P.."MonitorDropDownText"]:GetText()), tostring(_G[P.."ResolutionDropDownText"]:GetText())))
end
local function Pick(line)
    GlueDropDownMenu_Initialize(_G[P.."MonitorDropDown"], _G[P.."MonitorDropDown"].initialize)
    _G["DropDownList1Button"..line]:Click()
end
local steps = {
    {3, function() VideoOptionsFrame:Show() end},
    {1, function() Say("login, start") Screenshot() end},
    {2, function() ToggleDropDownMenu(nil, nil, nil, _G[P.."MonitorDropDown"]) end},
    {1, function() Screenshot() end},
    {2, function() Pick(1) VideoOptionsFrameApply:Click() end},
    {4, function() Say("login, primary") Screenshot() end},
    {2, function() QuitGame() end},
}
CreateFrame("Frame", nil, GlueParent):SetScript("OnUpdate", function(_, elapsed)
    at = at + elapsed
    if steps[step] and at >= steps[step][1] then
        at, step = 0, step + 1
        local ok, why = pcall(steps[step - 1][2])
        if not ok then DevGlueReport("MONITOR FAIL " .. tostring(why)) QuitGame() end
    end
end)
