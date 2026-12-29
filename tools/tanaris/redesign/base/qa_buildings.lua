-- Every building of the tech tree: previews, one built by a click, each going up and finished, its door, the Core's tiers.
-- qa_run.sh buildings: qa_common.lua, qa_setup.sql and qa_buildings_drive.sh.
function OnFlat() Until("OnFlat()", function() local x = At(); return x and x > -8450 and x < -8250 end) end
-- The server's lines say when the next building stands there; the picture is taken of whatever the player was turned to.
local count = 0
local function Buildings() local n = 0; for letter in (last.B or ""):gmatch("(%u),") do if letter ~= "K" then n = n + 1 end end return n end
function NextOne(n) if Until("NextOne(" .. n .. ")", function() return Buildings() > count end, 60) then count = Buildings() end end
local from
function RunOn() from = { At() }; MadosQASecure("MoveForwardStart()") end
function Stop(name)
    MadosQASecure("MoveForwardStop()"); local x, y = At()
    local went = math.sqrt((x - from[1]) ^ 2 + (y - from[2]) ^ 2)
    Log(("ran %.1f yards at the %s from %.1f %.1f, now %.1f %.1f"):format(went, name, from[1], from[2], x, y))
end
function OnCore() Until("OnCore()", function() local x = At(); return x and x < -9200 end, 60) end
function Clicked() count = Buildings(); Check("the click built it", count == 1, last.B); PetMoveTo('aim'); PetMoveTo('hover') end
local S = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 6}, {"shot", "main page"}, {"run", "OnFlat()"}, {"wait", 2}, {"zoom", 20}, {"wait", 1},
    {"run", "Aim(95500, -8330, -3010, 8.7)"}, {"wait", 1.5}, {"run", "Aimed('Barracks on sand', nil)"}, {"shot", "Barracks preview"},
    {"run", "PetMoveTo('hover', -8365, -3052, 11)"}, {"wait", 1}, {"run", "Aimed('Barracks on the slope', 'The ground there is too steep.')"}, {"shot", "slope"},
    {"run", "PetMoveTo('hover', -8310, -3010, 8.6)"}, {"wait", 1}, {"run", "Aimed('55 yards off is in reach', nil)"},
    {"run", "Aim(95500, -8330, -3010, 8.7)"}, {"wait", 0.5}, {"run", "PetMoveTo('click', -8330, -3010, 8.7)"}, {"wait", 2}, {"run", "Clicked()"}, {"shot", "built by a click"},
    {"run", "Aim(95504, -8330, -3010, 8.7)"}, {"wait", 1.5}, {"run", "Aimed('Sanctum before the second tier', 'Your Core must reach its second tier first.')"},
    {"run", "Aim(90216, -8330, -3010, 8.7)"}, {"wait", 1.5}, {"run", "Aimed('no workshop in the tree', 'That can\\'t be built here.')"}, {"run", "PetMoveTo('aim')"}, {"run", "PetMoveTo('hover')"},
}
local names = { "Barracks", "Lodge", "Sanctum", "Temple", "Forge" }
for index, name in ipairs(names) do
    for _, step in ipairs({ {"run", "NextOne(" .. index .. ")"}, {"wait", 2.5}, {"shot", name .. " going up"}, {"wait", 4}, {"shot", name}, {"run", "RunOn()"}, {"wait", 7},
        {"run", "Stop('" .. name .. "')"}, {"shot", name .. " door"} }) do table.insert(S, step) end
end
for _, step in ipairs({ {"wait", 6}, {"run", "OnFlat()"}, {"wait", 3}, {"run", "MadosQASecure('TargetUnit(\"Barracks\")')"}, {"wait", 1}, {"shot", "Barracks page"},
    {"wait", 12}, {"shot", "soldiers"}, {"wait", 10}, {"run", "OnCore()"}, {"wait", 3}, {"run", "MadosQASecure('TargetUnit(\"Alliance Core\")')"}, {"wait", 1}, {"shot", "Core, tier 2"}, {"wait", 10}, {"shot", "Core, tier 3"}, {"quit"} }) do table.insert(S, step) end
MadosSelfTestScenario = S
