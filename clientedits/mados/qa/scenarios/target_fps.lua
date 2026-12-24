-- Target FPS (WoW Forever parity, centurion-mados branch forever/graphics-profile).
--
-- With "useTargetFPS" on, the client draws the world at a lower resolution when the frame rate is under
-- "targetFPS" and the GPU is the limit, and goes back up when there is room. The test machine's GPU is mostly
-- idle, so the scenario loads it: MadosQAGpuLoad(n) (automation builds only) makes the GPU copy the world image
-- n more times a frame, work that shrinks with the render size just as real drawing does.
--
-- Each "watch" line: seconds since the watch began, frames per second, render scale (1 = full), whether
-- Target FPS is steering, the GPU's time for a frame and the time from frame to frame (ms), scale changes so far.
-- Vulkan.log has one "fsr: render size WxH for WxH (Target FPS, N% of the height)" line per change.
local watch = CreateFrame("Frame")
local function Line(tag, at)
    local scale, steering, gpu, frame, changes = GetDynamicRenderScale()
    table.insert(MadosSelfTestLog, string.format("%s t=%02d fps %.1f scale %.3f steering %s gpu %.2f ms frame %.2f ms changes %d load %d",
        tag, at, GetFramerate(), scale, tostring(steering), gpu, frame, changes, MadosQALoad or 0))
end
-- One line a second for `seconds` seconds.
function MadosQAWatch(tag, seconds)
    local elapsed, at = 0, 0
    Line(tag, 0)
    watch:SetScript("OnUpdate", function(self, dt)
        elapsed = elapsed + dt
        if elapsed < 1 then return end
        elapsed, at = elapsed - 1, at + 1
        Line(tag, at)
        if at >= seconds then self:SetScript("OnUpdate", nil) end
    end)
end
function MadosQASetLoad(passes)
    MadosQALoad = passes
    MadosQAGpuLoad(passes)
end
-- The GPU's time for a frame with no load and with 400 passes gives the cost of a pass; the load is then set
-- so that a frame at full resolution takes about `ms` on the GPU.
function MadosQANote(key)
    local _, _, gpu = GetDynamicRenderScale()
    MadosQAGpu = MadosQAGpu or {}
    MadosQAGpu[key] = gpu
end
function MadosQALoadFor(ms)
    local idle, loaded = MadosQAGpu.idle or 0, MadosQAGpu.loaded or 0
    local pass = (loaded - idle) / 400
    local passes = pass > 0 and math.floor((ms - idle) / pass) or 4000
    passes = math.max(50, math.min(8000, passes))
    table.insert(MadosSelfTestLog, string.format("calibration: idle %.2f ms, 400 passes %.2f ms, %.4f ms a pass, %d passes for %.0f ms",
        idle, loaded, pass, passes, ms))
    MadosQASetLoad(passes)
end
MadosSelfTestScenario = {
    {"wait", 20},
    {"cvar", "useTargetFPS", "0"}, {"cvar", "targetFPS", "60"}, {"cvar", "useMaxFPS", "0"},
    {"run", "MadosQASetLoad(0)"}, {"wait", 3},
    {"run", "MadosQAWatch('idle, Target FPS off', 3)"}, {"wait", 4}, {"run", "MadosQANote('idle')"},
    {"shot", "full resolution"},

    -- Not GPU bound: a target the CPU cannot reach must not cost resolution.
    {"cvar", "targetFPS", "200"}, {"cvar", "useTargetFPS", "1"},
    {"run", "MadosQAWatch('target 200, no load', 5)"}, {"wait", 6},
    {"cvar", "useTargetFPS", "0"}, {"cvar", "targetFPS", "60"},

    -- Calibrate the load, Target FPS still off: the frame rate just falls.
    {"run", "MadosQASetLoad(400)"}, {"wait", 3}, {"run", "MadosQANote('loaded')"},
    {"run", "MadosQALoadFor(33)"}, {"wait", 2},
    {"run", "MadosQAWatch('loaded, Target FPS off', 4)"}, {"wait", 5},
    {"shot", "loaded, full resolution"},

    -- Target FPS on: the render scale falls until 60 FPS holds.
    {"cvar", "useTargetFPS", "1"},
    {"run", "MadosQAWatch('loaded, target 60', 12)"}, {"wait", 13},
    {"shot", "loaded, lowered render scale"},

    -- The load goes away: the render scale climbs back, a step at a time.
    {"run", "MadosQASetLoad(0)"},
    {"run", "MadosQAWatch('load gone, target 60', 22)"}, {"wait", 23},
    {"shot", "recovered"},

    -- The floor: a load no resolution can absorb stops at DynamicRenderScaleMin.
    {"run", "MadosQALoadFor(200)"},
    {"run", "MadosQAWatch('heavy load, target 60', 10)"}, {"wait", 11},
    {"shot", "at the floor"},
    {"run", "MadosQASetLoad(0)"},

    -- Unticked: full resolution at once.
    {"cvar", "useTargetFPS", "0"},
    {"run", "MadosQAWatch('Target FPS off again', 3)"}, {"wait", 4},
    {"cvar", "useMaxFPS", "1"},
    {"quit"},
}
