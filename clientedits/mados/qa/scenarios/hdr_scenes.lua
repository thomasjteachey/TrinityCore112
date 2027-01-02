-- Bright places and spells for the 16-bit float world and the HDR picture (client: hdHDRWorld, hdHDR).
--   run_qa.ps1 -Exe <QA exe> -Scenario scenarios\hdr_scenes.lua -Place '-7524,-1228,285.7,2.1'
-- Madosprobe is a game master on CenturionDev: it goes from place to place by itself. Three shots a place: the 8-bit
-- world, the float world, and what is past white in colour; the spells the same way. HDR_PICTURE true (hdr_picture.lua)
-- leaves the HDR picture on instead and waits at each place, for a tool that reads the monitor.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f HDR %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
function HdrSay(text) SendChatMessage(text, "SAY") end
function HdrMark(text) Log(text .. " at " .. date("%H:%M:%S") .. " - " .. (GetHDRStatus())) end

local places = {
    { "Blackrock lava", "-7524 -1228 285.7 0 2.1" },
    { "Molten Core lava", "1096 -467 -104.6 409 3.6" },
    { "Westfall coast, west", "-11100 1990 40 0 1.57" },
    { "Orgrimmar", "1572 -4395 16 1 0.4" },
}
-- Blast Wave, Holy Nova, Flamestrike, Avenging Wrath
local spells = { { 42945, .25 }, { 48078, .25 }, { 31884, .5 } }

local steps = { {"wait", 1}, {"cvar", "maxFPS", "0"}, {"cvar", "hdHDR", HDR_PICTURE and "1" or "0"}, {"run", "SetView(2) HdrSay('.cheat cooldown on')"}, {"hideui"}, {"wait", 4} }
local function Add(...) for i = 1, select("#", ...) do steps[#steps + 1] = (select(i, ...)) end end
for i, place in ipairs(places) do
    if i > 1 then Add({"run", "HdrSay('.go xyz " .. place[2] .. "')"}, {"wait", 9}) end
    if HDR_PICTURE then
        Add({"wait", 2}, {"run", "HdrMark('" .. place[1] .. "')"}, {"wait", 5}, {"shot", place[1]})
    else
        Add({"cvar", "hdHDRWorld", "0"}, {"wait", 1}, {"shot", place[1] .. " 8-bit"}, {"cvar", "hdHDRWorld", "1"}, {"wait", 1}, {"shot", place[1] .. " float"},
            {"cvar", "hdHDRShow", "1"}, {"wait", .2}, {"shot", place[1] .. " past white"}, {"cvar", "hdHDRShow", "0"})
    end
end
for _, spell in ipairs(spells) do
    local cast = {"run", "HdrSay('.cast " .. spell[1] .. " triggered')"}
    if HDR_PICTURE then
        Add({"run", "HdrMark('spell " .. spell[1] .. "')"}, cast, {"wait", 1}, cast, {"wait", 1}, cast, {"wait", 1}, cast, {"wait", 1}, cast, {"wait", 2})
    else
        Add({"cvar", "hdHDRWorld", "0"}, {"wait", .5}, cast, {"wait", spell[2]}, {"shot", spell[1] .. " 8-bit"}, {"cvar", "hdHDRWorld", "1"}, {"wait", .5}, cast,
            {"wait", spell[2]}, {"shot", spell[1] .. " float"}, {"cvar", "hdHDRShow", "1"}, cast, {"wait", spell[2]}, {"shot", spell[1] .. " past white"}, {"cvar", "hdHDRShow", "0"})
    end
end
Add({"run", "HdrSay('.go xyz 1629.4 -4373.4 31.5 1 3.5')"}, {"wait", 4}, {"quit"})
MadosSelfTestScenario = steps
