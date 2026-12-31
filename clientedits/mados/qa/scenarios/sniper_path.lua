-- The Sniper Shot arrow flies the way the realm walks it (SMSG_SPELL_GO, MissilePath.h in the client). Run with
--   -Character Madoshunt -Place '-9102.6,-2287.0,150.8,1.31' -TimeoutSeconds 200
-- Eight shots over hills, dips, slopes and off ledges in the Redridge Mountains and Loch Modan (spots taken from the
-- realm's terrain files). For each: how high the drawn arrow was above the ground on its way, and where the old straight
-- flight would have been. About 80 seconds. "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local SHOT = 81542
local SPOTS = {     -- x, y, z, facing, and how far the straight line is off the ground's shape there
    { "hump 1", -9102.6, -2287.0, 150.8, 1.31 }, { "hump 2", -9497.4, -2037.6, 95.2, 5.37 },
    { "dip 1", -9348.9, -2397.4, 44.9, 3.12 }, { "dip 2", -9366.1, -2592.0, 35.5, 5.31 },
    { "climb 1", -5510.9, -3391.8, 269.7, 4.76 }, { "climb 2", -9447.6, -2044.1, 72.4, 2.13 },
    { "ledge 1", -9124.9, -2088.1, 124.0, 3.08 }, { "ledge 2", -9134.9, -2054.0, 128.8, 3.95 },
}

local function Log(text) table.insert(MadosSelfTestLog, "PATH " .. text) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
local function Check(what, ok, detail) Log(("CHECK %s %s: %s"):format(ok and "ok" or "FAIL", what, detail)) end
function PathSay(command) SendChatMessage(command, "SAY") end

local errors = CreateFrame("Frame")
errors:RegisterEvent("UI_ERROR_MESSAGE")
errors:SetScript("OnEvent", function(_, _, text) Log("error: " .. tostring(text)) end)

function PathGo(index)
    local spot = SPOTS[index]
    PathSay((".go xyz %.1f %.1f %.1f 0 %.2f"):format(spot[2], spot[3], spot[4], spot[5]))
end

function PathReport(index)
    local name, points = SPOTS[index][1], {}
    for x, y, z, ground, straight in MadosQAMissilePath():gmatch("(%S+) (%S+) (%S+) (%S+) (%S+);") do
        points[#points + 1] = { x = tonumber(x), y = tonumber(y), z = tonumber(z), ground = tonumber(ground), straight = tonumber(straight) }
    end
    if #points < 5 then return Check(name, false, #points .. " frames of an arrow with a path") end

    local first, shape = points[1], {}
    local low, high, buried, off, steepest, length = 1e9, -1e9, 1e9, 0, 0, 0
    for i, p in ipairs(points) do
        local along = math.sqrt((p.x - first.x) ^ 2 + (p.y - first.y) ^ 2)
        shape[#shape + 1] = ("%.0f:%+.1f/%.1f"):format(along, p.z - first.z, p.z - p.ground)
        if along >= 3 then      -- the first yards lead from the bow to the way
            low, high = math.min(low, p.z - p.ground), math.max(high, p.z - p.ground)
            buried, off = math.min(buried, p.straight - p.ground), math.max(off, math.abs(p.z - p.straight))
            local before = points[i - 1]
            if along - length > 0.05 then steepest = math.min(steepest, (p.z - before.z) / (along - length)) end
        end
        length = along
    end
    Log(name .. " way, yards:height/above ground: " .. table.concat(shape, " "))
    local ledge = name:find("ledge")
    Check(name, low > 0.3 and (ledge or high < 2.5) and steepest > -1.1 and length > 5,
        ("%.0f yd in %d frames, %.1f to %.1f yd above the ground, steepest fall %.2f; a straight arrow: %.1f yd away at most, %.1f above the ground at worst"):format(
            length, #points, low, high, steepest, off, buried))
end

MadosSelfTestScenario = {
    {"wait", 6}, {"run", "PathSay('.gm on')"}, {"run", "PathSay('.cheat cooldown on')"}, {"run", "PathSay('.cheat power on')"},
    {"wait", 1}, {"zoom", 6},
}
local function Add(step) table.insert(MadosSelfTestScenario, step) end
for index, spot in ipairs(SPOTS) do
    Add{"run", "PathGo(" .. index .. ")"} Add{"wait", spot[1] == "climb 1" and 9 or index == 6 and 9 or 3.5}
    Add{"run", "MadosQAMissilePath() PathSay('.cast dist " .. SHOT .. " 35')"} Add{"wait", 3.6}
    Add{"run", "PathReport(" .. index .. ")"}
    if index == 1 or index == 7 then    -- once more for a picture of the arrow on its way
        Add{"run", "PathSay('.cast dist " .. SHOT .. " 35')"}
        Add{"run", [[PathEye = PathEye or CreateFrame("Frame") PathEye.shots = 0 PathEye:SetScript("OnUpdate", function(self)
            if MadosQAMissilePath() ~= "" and self.shots < 4 then self.shots = self.shots + 1 Screenshot() end end)]]}
        Add{"wait", 4} Add{"run", "PathEye:SetScript('OnUpdate', nil)"}
    end
end
for _, step in ipairs({ {"run", "PathSay('.cheat cooldown off')"}, {"run", "PathSay('.cheat power off')"}, {"run", "PathSay('.gm off')"},
    {"wait", 1.5}, {"quit"} }) do Add(step) end
