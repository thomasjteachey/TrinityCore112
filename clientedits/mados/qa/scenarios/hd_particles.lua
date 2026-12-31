-- Particle quality (client: hdParticles 0..3): the same objects at every level, one picture each, then what it costs.
-- Madosprobe on the floor of the Gurubashi arena, at whatever hour the realm has:
--   -Map 0 -Place '-13207,275,22.2,0.6' -TimeoutSeconds 200
-- The objects are temporary (.gobject add temp) and gone after three minutes. With the test pack of qa\make_particle_pack.py
-- in the profile's Data, some of them wear Forever models with three-texture particles; without it they are the client's own.
-- PARTICLES_ONLY (a pattern) picks scenes by name, PARTICLES_COST = false leaves the measuring out.
local C = { -13207, 275, 22.2 }
local SCENES = {   -- name, yards away, yards between, objects by entry, measured too, three textures in the test pack
    { "smoke", 8, 1.6, { 1798, 965, 3832 }, true },
    { "fires", 6, 3, { 1798, 191184, 3832 } },
    { "portals", 9, 5, { 176499, 191164, 184070 } },
    { "layered_a", 7, 3.4, { 22234, 176497, 175944 }, false, true },
    { "layered_b", 13, 12, { 176498, 176500 }, false, true },
    { "spells", 7, 4, { 189294, 191332, 1831 }, true, true },
}
-- Classic comes again at the end: smoke goes on changing, and the last picture tells that apart from what a level does.
local LEVELS = { "0", "1", "2", "3", "0" }
local function L(text) table.insert(MadosSelfTestLog, ("%.2f PARTICLES %s"):format(GetTime(), text)) end
seterrorhandler(function(message) L("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local function Cmd(text) SendChatMessage(text, "SAY") end
local function Sleep(seconds) coroutine.yield(seconds) end
local shots = 0
local function Shot(name) shots = shots + 1 L(("SHOT %02d %s"):format(shots, name)) Screenshot() Sleep(0.7) end
local function Go(x, y, o) Cmd((".go xyz %.2f %.2f %.2f 0 %.3f"):format(x, y, C[3], o)) Sleep(0.7) end
local times = {}
CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed) times[#times + 1] = elapsed end)
local system = CreateFrame("Frame") system:RegisterEvent("CHAT_MSG_SYSTEM")
system:SetScript("OnEvent", function(_, _, text) L("SERVER " .. tostring(text)) end)

local function Cost(name)
    local all = { ["0"] = {}, ["3"] = {} }
    for _ = 1, 6 do
        for _, level in ipairs({ "0", "3", "3", "0" }) do
            SetCVar("hdParticles", level) Sleep(0.25)
            times = {} Sleep(0.6)
            for _, t in ipairs(times) do table.insert(all[level], t) end
        end
    end
    local mid = {}
    for level, list in pairs(all) do
        table.sort(list)
        local sum = 0
        for _, t in ipairs(list) do sum = sum + t end
        mid[level] = 1000 * list[math.floor(#list / 2) + 1]
        L(("COST %s level %s: %.3f ms a frame, middle %.3f, slowest of 20 %.3f, %d frames"):format(name, level, 1000 * sum / #list,
            mid[level], 1000 * list[math.floor(#list * 0.95) + 1], #list))
    end
    L(("COST %s: %+.3f ms in the middle"):format(name, mid["3"] - mid["0"]))
end

local script, wake
function ParticlesRun()
    script, wake = coroutine.create(function()
        L(("CHECK %s default is 3, not %s"):format(GetCVarDefault("hdParticles") == "3" and "ok" or "FAIL", tostring(GetCVarDefault("hdParticles"))))
        Cmd(".gm on") Sleep(0.4) Cmd(".gm visible off") Sleep(0.4)
        local place = 0
        for _, s in ipairs(SCENES) do
            if not PARTICLES_ONLY or s[1]:find(PARTICLES_ONLY) then
                -- each scene its own patch of floor, so the last one's objects are out of the picture
                local o = 0.6 + place * 1.05 place = place + 1
                local dx, dy = math.cos(o), math.sin(o)
                for i, entry in ipairs(s[4]) do
                    local side = (i - (#s[4] + 1) / 2) * s[3]
                    Go(C[1] + dx * s[2] - dy * side, C[2] + dy * s[2] + dx * side, o + math.pi)
                    Cmd((".gobject add temp %d 180"):format(entry)) Sleep(0.3)
                end
                Go(C[1], C[2], o)
                CameraZoomIn(50) Sleep(8)     -- first person; the smoke fills up
                for _, level in ipairs(LEVELS) do
                    SetCVar("hdParticles", level) Sleep(1)
                    local info = GetCVar("hdParticlesInfo") or ""
                    L(("CHECK %s hdParticles is %s"):format(GetCVar("hdParticles") == level and "ok" or "FAIL", level))
                    L(("INFO %s %s"):format(s[1], info))
                    if level ~= "0" then
                        local soft, layered = tonumber(info:match("soft (%d+)")) or 0, tonumber(info:match("layered (%d+)")) or 0
                        L(("CHECK %s %s: soft edges at level %s"):format(soft > 0 and "ok" or "FAIL", s[1], level))
                        if s[6] then L(("CHECK %s %s: three textures at level %s"):format(layered > 0 and "ok" or "NOPACK", s[1], level)) end
                    end
                    Shot(s[1] .. " level " .. level)
                end
                if PARTICLES_COST ~= false and s[5] then Cost(s[1]) end
            end
        end
        SetCVar("hdParticles", "3")
        Cmd(".gm visible on") Sleep(0.3) Cmd(".gm off") Sleep(0.5)
        L("done") ForceQuit()
    end), 0
end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, pause = coroutine.resume(script)
        if not fine then L("CHECK FAIL LUA ERROR " .. tostring(pause)) ForceQuit() script = nil return end
        if coroutine.status(script) == "dead" then script = nil else wake = GetTime() + pause end
    end
end)
MadosSelfTestScenario = {
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "UnitNameOwn", "0"}, {"cvar", "maxFPS", "0"}, {"cvar", "maxfpsbk", "0"},
    {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 6}, {"run", "ParticlesRun()"},
}
