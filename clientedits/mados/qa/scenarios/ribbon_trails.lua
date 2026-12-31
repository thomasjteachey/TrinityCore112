-- The ribbon behind a sprinting body, seen from the side in the normal game world: Sprint's trail is pale blue and see-through,
-- Dash's green, and with none there is none. Any place with some 40 yards of flat ground; about 45 s. Judged by
-- ribbon_trails_report.py from the pictures: 1 no trail, 2-4 Sprint, 5-7 Dash.
--   run_qa.ps1 -Scenario scenarios\ribbon_trails.lua -Map 1 -Place '-1777.2,-198.8,-9.0,0.8'
local function Say(text) return ('SendChatMessage("%s", "SAY")'):format(text) end
local function Secure(code) return ('MadosQASecure("%s")'):format(code) end
local steps = {
    {"wait", 5},
    {"run", Say(".gm on")},
    {"run", Say(".unaura 11305")}, {"run", Say(".unaura 1850")},
    {"cvar", "UnitNameOwn", "0"}, {"cvar", "cameraSmoothStyle", "0"},
    {"zoom", -50}, {"zoom", 7}, {"hideui"}, {"wait", 1.5},
}
local function add(step) steps[#steps + 1] = step end
local function Run(aura, pictures)
    if aura then add {"run", Say(".aura " .. aura)} add {"wait", 1} end
    for i = 1, pictures do
        -- there and back, so that it ends where it began
        local way = i % 2 == 1 and "StrafeRight" or "StrafeLeft"
        add {"run", Secure(way .. "Start()")} add {"wait", 0.9}
        add {"run", "Screenshot()"} add {"wait", 0.3}
        add {"run", Secure(way .. "Stop()")} add {"wait", 1.2}
    end
    if aura then add {"run", Say(".unaura " .. aura)} add {"wait", 1} end
end
Run(nil, 1)
Run(11305, 3)
Run(1850, 3)
add {"run", Say(".gm off")}
add {"wait", 1}
add {"quit"}
MadosSelfTestScenario = steps
