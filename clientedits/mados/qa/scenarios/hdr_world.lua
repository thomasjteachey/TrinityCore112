-- The world in 16-bit float with tone mapping, and the HDR picture (client: hdHDRWorld, hdHDR).
--   run_qa.ps1 -Exe <QA exe> -Scenario scenarios\hdr_world.lua -Place '1629.4,-4373.4,31.5,3.5' -Map 1
-- Shots in order: 8-bit world, float world, what is past white in colour, the HDR picture (shown to the screenshot as
-- plain), 8-bit again, and the HDR page of the video options. The log says what the picture was at each ("HDR status"),
-- and frame rates for the 8-bit and the float world in turn. WXL_VK_FRAME_LOG=1 adds the graphics card's times.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f HDR %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local since, frames = 0, 0
CreateFrame("Frame"):SetScript("OnUpdate", function() frames = frames + 1 end)
function HdrCount() since, frames = GetTime(), 0 end
function HdrTold(what)
    local seconds = GetTime() - since
    Log(("%s: %.1f frames a second, %.2f ms a frame"):format(what, frames / seconds, 1000 * seconds / frames))
end
function HdrStatus(what)
    local text, on, can = GetHDRStatus()
    Log(("status %s: %s (on %s, monitor can %s)"):format(what, text, tostring(on), tostring(can)))
end
function HdrPage()
    UIParent:Show()
    VideoOptionsFrame:Show()
    OptionsFrame_OpenToCategory(VideoOptionsFrame, "HDR")
    Log("page shown: " .. tostring(VideoOptionsHDRPanel and VideoOptionsHDRPanel:IsVisible()))
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "maxFPS", "0"}, {"cvar", "maxfpsbk", "0"}, {"cvar", "gxVSync", "0"},
    {"cvar", "hdHDR", "0"}, {"cvar", "hdHDRWorld", "0"}, {"hideui"}, {"wait", 10},
    {"shot", "8-bit world"},
    {"cvar", "hdHDRWorld", "1"}, {"wait", 3}, {"shot", "float world"}, {"run", "HdrStatus('off')"},
    {"cvar", "hdHDRShow", "1"}, {"wait", 1}, {"shot", "past white"}, {"cvar", "hdHDRShow", "0"},
    {"cvar", "hdHDR", "2"}, {"wait", 5}, {"run", "HdrStatus('forced')"}, {"shot", "HDR picture"},
    {"cvar", "hdHDR", "0"}, {"wait", 3}, {"run", "HdrStatus('off again')"},
}
for round = 1, 3 do
    for _, value in ipairs({ "0", "1" }) do
        for _, step in ipairs({ {"cvar", "hdHDRWorld", value}, {"wait", 1.5}, {"run", "HdrCount()"}, {"wait", 3},
                                {"run", "HdrTold('hdHDRWorld " .. value .. "')"} }) do
            table.insert(MadosSelfTestScenario, step)
        end
    end
end
for _, step in ipairs({ {"cvar", "hdHDRWorld", "0"}, {"wait", 2}, {"shot", "8-bit again"}, {"cvar", "hdHDRWorld", "1"},
                        {"cvar", "hdHDR", "1"}, {"run", "HdrPage()"}, {"wait", 2}, {"run", "HdrStatus('page')"}, {"shot", "page"}, {"quit"} }) do
    table.insert(MadosSelfTestScenario, step)
end
