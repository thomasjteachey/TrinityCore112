-- For charfight_shots.ps1, in the world first: hot air (hdParticles 3) rises over fire spells only. A campfire, a brazier
-- and a portal make none, a fire spell does. Then out again; charfight_shots.lua goes on from the character list.
local function L(text) table.insert(MadosSelfTestLog, ("%.2f HAZE %s"):format(GetTime(), text)) end
local function Cmd(text) SendChatMessage(text, "SAY") end
local function Air() return tonumber((GetCVar("hdParticlesInfo") or ""):match("hot air (%d+)")) end
local most = 0
local watch = CreateFrame("Frame")
watch:SetScript("OnUpdate", function() most = math.max(most, Air() or 0) end)
function HazeBegin() most = 0 end
function HazeEnd(name, wanted)
    L(("CHECK %s %s: hot air %d (%s)"):format((most > 0) == wanted and "ok" or "FAIL", name, most, tostring(GetCVar("hdParticlesInfo"))))
    Screenshot()
end
function HazeCmd(text) Cmd(text) end
MadosSelfTestScenario = {
    {"cvar", "hdParticles", "3"}, {"wait", 5}, {"run", "HazeCmd('.gm on') HazeCmd('.dismount')"}, {"wait", 1},
    {"run", "HazeCmd('.go xyz -13200.5 276.3 22.2 0 0.6')"}, {"wait", 1}, {"run", "HazeCmd('.gobject add temp 1798 60')"}, {"wait", 1},
    {"run", "HazeCmd('.go xyz -13203.9 281.3 22.2 0 0.6')"}, {"wait", 1}, {"run", "HazeCmd('.gobject add temp 191164 60')"}, {"wait", 1},
    {"run", "HazeCmd('.go xyz -13207 275 22.2 0 0.6') CameraZoomOut(9)"}, {"wait", 5},
    {"run", "HazeBegin()"}, {"wait", 3}, {"run", "HazeEnd('a campfire and a portal', false)"}, {"wait", 1},
    {"run", "HazeBegin() HazeCmd('.cast self 11113')"}, {"wait", 1}, {"run", "HazeCmd('.aura 348')"}, {"wait", 3},
    {"run", "HazeEnd('fire spells', true)"}, {"wait", 1}, {"run", "HazeCmd('.unaura 348')"}, {"wait", 1},
    {"run", "HazeCmd('.gm off') Logout()"}, {"wait", 60}, {"quit"},
}
