-- What battle wear costs (client: battleWear) with a crowd on screen: Orgrimmar's Valley of Strength.
--   -Place '1629.4,-4373.4,31.5,3.5' -Map 1 -TimeoutSeconds 240
-- MadosQAWearEverybody makes every citizen with a character model take wear (the "worn" line counts them).
-- Off, and full with all three kinds on everybody, in turn, four rounds; the frame time of each.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local frames, since, times = 0, 0, {}
local total = { ["0"] = { 0, 0 }, ["1"] = { 0, 0 } }
local state = "0"
-- A client from before battle wear runs this too, for the comparison: both states are then the same.
function WearState(value)
    state = value
    if MadosQAWearEverybody then
        MadosQAWearEverybody(true)
        SetCVar("battleWear", value)
    end
end
function WearSet()
    if state ~= "0" and MadosQAWear then
        Log(("worn: %d characters"):format(MadosQAWear("all", 1, 1, 1, true)))
    end
end
function WearCount()
    frames, since, times = 0, GetTime(), {}
end
function WearTold()
    local seconds = GetTime() - since
    table.sort(times)
    local value = state
    local sum = total[value]
    sum[1], sum[2] = sum[1] + seconds, sum[2] + frames
    Log(("%s battleWear %s: %.3f ms a frame, middle %.3f, slowest of 100 %.3f, %d frames"):format(MadosQAWear and "" or "(old client)", value, 1000 * seconds / frames,
        1000 * times[math.floor(#times / 2) + 1], 1000 * times[math.floor(#times * 0.99) + 1], frames))
end
function WearTotal()
    local off, on = 1000 * total["0"][1] / total["0"][2], 1000 * total["1"][1] / total["1"][2]
    Log(("all rounds: off %.3f ms, on %.3f ms, %+.3f ms"):format(off, on, on - off))
end
local shots = 0
function WearShot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
end
CreateFrame("Frame"):SetScript("OnUpdate", function(_, elapsed)
    frames = frames + 1
    times[#times + 1] = elapsed
end)

local S = { {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "maxFPS", "0"},
    {"cvar", "maxfpsbk", "0"}, {"cvar", "gxVSync", "0"}, {"hideui"}, {"wait", 10}, {"run", "WearState('0')"}, {"wait", 1}, {"run", "WearShot('crowd off')"} }
for round = 1, 4 do
    for _, value in ipairs({ "0", "1" }) do
        table.insert(S, {"run", ("WearState('%s')"):format(value)})
        table.insert(S, {"wait", 1})
        table.insert(S, {"run", "WearSet()"})
        table.insert(S, {"wait", round == 1 and value == "1" and 8 or 2})
        table.insert(S, {"run", "WearCount()"})
        table.insert(S, {"wait", 5})
        table.insert(S, {"run", "WearTold()"})
        if round == 1 and value == "1" then
            table.insert(S, {"run", "WearShot('crowd worn')"})
        end
    end
end
table.insert(S, {"run", "WearTotal()"})
-- Then the crowd in six directions, clean and worn, for battle_wear_sheet.py.
function WearAll(amount) if MadosQAWear then MadosQAWear("all", amount, amount, amount, true) end end
table.insert(S, {"run", "WearState('1')"})
for side = 1, MadosQAWear and 6 or 0 do
    for _, step in ipairs({ {"run", "WearAll(0)"}, {"wait", 0.6}, {"run", ("WearShot('%d clean')"):format(side)}, {"wait", 0.4}, {"run", "WearAll(0.8)"},
        {"wait", side == 1 and 4 or 1.5}, {"run", ("WearShot('%d worn')"):format(side)}, {"wait", 0.5}, {"run", "FlipCameraYaw(60)"}, {"wait", 0.4} }) do
        table.insert(S, step)
    end
end
table.insert(S, {"quit"})
MadosSelfTestScenario = S
