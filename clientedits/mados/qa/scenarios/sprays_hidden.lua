-- An invisible player may not spray (server: Refusal() in Miscellaneous/Sprays.cpp). Madosprobe sprays the ground, drinks
-- an Invisibility Potion and asks for the very same spot again. Half a minute, one login:
--   run_qa.ps1 -Exe <exe> -Profile <a profile whose Data has the art> -Scenario sprays_hidden.lua -Character Madosprobe
--     -Map 0 -Place 1774.2,238.1,61,0 -Sql sprays_hidden_setup.sql
-- CenturionDev needs Centurion.Sprays.Enable = 1. "CHECK ok" and "CHECK FAIL" lines are the result.
local POTION = 9172
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SPR %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end

local heard, again = ""
local ear = CreateFrame("Frame")
ear:RegisterEvent("CHAT_MSG_ADDON")
ear:SetScript("OnEvent", function(_, _, prefix, message)
    if prefix == "CCGAME" and message:find("^SPRAY:[AN]") then
        heard = message
        Log("realm: " .. message)
    end
end)

function SprayHiddenPaint()
    Log("START hidden")
    Log("spray: " .. tostring(CenturionSprays_Spray()))
end
function SprayHiddenDrink()
    local x, y, z, nx, ny, nz = heard:match("^SPRAY:ADD:%d+:1:%d+:([^:]+):([^:]+):([^:]+):([^:]+):([^:]+):([^:]+)")
    Check(x, "a player who can be seen may spray here")
    if x then again = ("PUT:1:%s:%s:%s:%s:%s:%s:0"):format(x, y, z, nx, ny, nz) end
    local slot
    for i = 1, GetContainerNumSlots(0) do
        if GetContainerItemID(0, i) == POTION then slot = i end
    end
    Check(slot, "there is a potion in the bag")
    if slot then MadosQASecure(("UseContainerItem(0, %d)"):format(slot)) end
end
function SprayHiddenAsk()       -- six seconds on: the cooldown is not what refuses it
    local buffs = {}
    for i = 1, 40 do table.insert(buffs, (UnitBuff("player", i))) end
    Log("buffs: " .. table.concat(buffs, ", "))
    Check(table.concat(buffs):find("Invisibility"), "the player is invisible")
    heard = ""
    if again then MadosQASpraySend(again) end
end
function SprayHiddenResult()
    Check(heard == "SPRAY:NO:hidden", "an invisible player may not: " .. heard)
    Screenshot()
    Log("RESULT hidden done")
end

MadosSelfTestScenario = {
    { "wait", 8 }, { "run", "SprayHiddenPaint()" },
    { "wait", 2 }, { "run", "SprayHiddenDrink()" },
    { "wait", 6 }, { "run", "SprayHiddenAsk()" },
    { "wait", 1.5 }, { "run", "SprayHiddenResult()" }, { "wait", 1 }, { "quit" },
}
