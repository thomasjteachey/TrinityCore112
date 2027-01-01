-- The Monitor drop-down of Video > Resolution (gxMonitor), on a machine with two monitors. watch_window.ps1 beside it
-- records where the window really is. Windowed first, then windowed fullscreen on the second monitor, back to the
-- primary one, and off with the second monitor saved, for monitor_select_login.lua.
local P = "VideoOptionsResolutionPanel"
function MadosQAMonitor(tag)
    table.insert(MadosSelfTestLog, string.format("%.1f MONITOR %s: gxMonitor %s, gxResolution %s, gxRefresh %s, window %s/%s, menu '%s', resolution '%s'",
        GetTime(), tag, GetCVar("gxMonitor"), GetCVar("gxResolution"), GetCVar("gxRefresh"), GetCVar("gxWindow"), GetCVar("gxMaximize"),
        tostring(_G[P.."MonitorDropDownText"]:GetText()), tostring(_G[P.."ResolutionDropDownText"]:GetText())))
end
-- Every control of the page inside it, and none over another.
function MadosQAMonitorLayout()
    local page, bad = _G[P], 0
    local function Box(frame) return frame:GetLeft(), frame:GetBottom(), frame:GetRight(), frame:GetTop() end
    local l, b, r, t = Box(page)
    local seen = {}
    for _, name in ipairs({"Title", "MonitorDropDownLabel", "MonitorDropDownMiddle", "ResolutionDropDownLabel", "MultiSampleDropDownLabel"}) do
        local x1, y1, x2, y2 = Box(_G[P..name])
        if name:find("Middle") then y1, y2 = y1 + 20, y2 - 20 end       -- the texture is 64 high, the box it draws 24
        if x1 < l or x2 > r or y1 < b or y2 > t then bad = bad + 1; table.insert(MadosSelfTestLog, "MONITOR LAYOUT outside: "..name) end
        for other, o in pairs(seen) do
            if x1 < o[3] - 1 and x2 > o[1] + 1 and y1 < o[4] - 1 and y2 > o[2] + 1 then
                bad = bad + 1; table.insert(MadosSelfTestLog, "MONITOR LAYOUT "..name.." over "..other)
            end
        end
        seen[name] = {x1, y1, x2, y2}
    end
    table.insert(MadosSelfTestLog, "MONITOR LAYOUT "..bad.." problem(s)")
end
local function secure(code) return {"run", "MadosQASecure([[" .. code .. "]])"} end
local function choose(line)
    return secure("ToggleDropDownMenu(nil, nil, " .. P .. "MonitorDropDown)"), {"wait", 1},
        {"shot", "the list"}, secure("DropDownList1Button" .. line .. ":Click()"), {"wait", 1}
end
local steps = {}
local function add(...) for i = 1, select("#", ...) do steps[#steps + 1] = (select(i, ...)) end end
add({"wait", 12}, {"run", "VideoOptionsFrame:Show() OptionsFrame_OpenToCategory(VideoOptionsFrame, " .. P .. ".name)"}, {"wait", 1})
add({"run", "MadosQAMonitor('start')"}, {"run", "MadosQAMonitorLayout()"}, {"shot", "the page"})
add(choose(3)) add({"run", "MadosQAMonitor('picked 2, not applied')"}, {"shot", "picked"})
add(secure("VideoOptionsFrameApply:Click()"), {"wait", 4}, {"run", "MadosQAMonitor('on 2')"}, {"shot", "on 2"})
add(secure(P .. "Maximized:Click()"), secure("VideoOptionsFrameApply:Click()"), {"wait", 4}, {"run", "MadosQAMonitor('on 2, windowed fullscreen')"}, {"shot", "windowed fullscreen"})
add(secure(P .. "Maximized:Click()")) add(choose(1)) add(secure("VideoOptionsFrameApply:Click()"), {"wait", 4}, {"run", "MadosQAMonitor('primary again')"}, {"shot", "primary"})
add(choose(3)) add(secure("VideoOptionsFrameOkay:Click()"), {"wait", 4}, {"run", "MadosQAMonitor('on 2 with Okay')"}, {"quit"})
MadosSelfTestScenario = steps
