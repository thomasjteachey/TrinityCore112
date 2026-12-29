-- The hero strip, the four powers and the neutral camps in the War for Tanaris, with rts-qa.ps1 and tanaris_hero_drive.sh, which gives the
-- experience and stands the player and seven soldiers beside their own small camp. -Pack needs the hero's spells: tools/tanaris/redesign/field/stage_client.sh.
-- Needs an automation build with PetMoveTo('click', x, y, z).
-- Every line "CHECK ok|FAIL" in MadosSelfTestLog is one of the checks.
local function Log(text) table.insert(MadosSelfTestLog, "HERO " .. text) end
seterrorhandler(function(message) if #MadosSelfTestLog < 400 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local last = {}
local lines = CreateFrame("Frame")
lines:RegisterEvent("CHAT_MSG_ADDON"); lines:RegisterEvent("UI_ERROR_MESSAGE"); lines:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED")
lines:SetScript("OnEvent", function(_, event, prefix, message)
    if event == "UI_ERROR_MESSAGE" then return Log("error: " .. tostring(prefix)) end
    if event == "UNIT_SPELLCAST_SUCCEEDED" then if prefix == "player" then Log("cast " .. tostring(message)) end return end
    local what, rest = nil, nil
    if prefix == "CCGAME" then what, rest = message:match("^RTS:(%u+):?(.*)$") end
    if what then last[what] = rest; if what == "X" or what == "N" then Log(message) end end
end)
local War, strip = CenturionTanarisWar, CenturionTanarisWar.heroStrip
local function Check(what, ok, got) Log(("CHECK %s %s (%s) at %.1f"):format(ok and "ok" or "FAIL", what, tostring(got), GetTime())) end
local waits = {}
local function Until(what, condition, most)
    if condition() then return true end
    waits[what] = (waits[what] or 0) + 1
    for index, step in ipairs(MadosSelfTestScenario) do if step[2] == what then
        if waits[what] < (most or 40) then table.insert(MadosSelfTestScenario, index + 1, {"wait", 1}); table.insert(MadosSelfTestScenario, index + 2, {"run", what})
        else Check(what, false, "gave up") end
        return
    end end
end
local function Army() local n = 0; for _ in pairs(War.soldiers) do n = n + 1 end return n end
function Started() Until("Started()", function() return CenturionTanarisWarFrame:IsShown() and Army() >= 7 end, 90) end
function Camps() Check("seven camps on the map", #War.camps == 7, #War.camps); for i, m in pairs(strip.camps) do Log(("camp %d %s at %.0f %.0f shown %s"):format(i, War.camps[i].size, m:GetLeft() or 0, m:GetTop() or 0, tostring(m:IsShown()))) end end
function Level(n) if Until("Level(" .. n .. ")", function() return last.X and tonumber(last.X:match("^%d+")) >= n end, 60) then Check("level " .. n, true, last.X) end end
function Lit(index) Check("power " .. index .. " waits for the point", strip.powers[index].lit:IsShown(), "") end
function Press(index) strip.powers[index]:Click() end
function Tip(index) strip.powers[index]:GetScript("OnEnter")(strip.powers[index]); local text = {}; for i = 1, GameTooltip:NumLines() do table.insert(text, _G["GameTooltipTextLeft" .. i]:GetText() or "") end Log("tooltip: " .. table.concat(text, " | ")) end
function Untip() GameTooltip:Hide() end
function Known(index) Check("power " .. index .. " is learned", IsSpellKnown(95549 + index), GetSpellInfo(95549 + index)) end
function Cast(index) MadosQASecure("CastSpellByID(" .. (95549 + index) .. ")") end
function Cooling(index) local start, length = GetSpellCooldown(GetSpellInfo(95549 + index)); Check("power " .. index .. " cools down on the strip", start > 0 and length > 2 and strip.powers[index].cooldown:IsShown(), length) end
function Buff(name) local has = UnitBuff("player", name); Check("you have " .. name, has ~= nil, has) end
function Health() Log(("health %d of %d, army %d"):format(UnitHealth("player"), UnitHealthMax("player"), Army())) end
function Attack() local camp = War.camps[1]; War.Command("A", camp.x, camp.y); Log(("sent at the camp at %d %d"):format(camp.x, camp.y)) end
function Target() MadosQASecure("TargetNearestEnemy()"); Log("target " .. tostring(UnitName("target")) .. " level " .. tostring(UnitLevel("target")) .. " health " .. tostring(UnitHealthMax("target"))) end
function Aim(x, y, z) PetMoveTo("hover", x, y, z); Log("targeting " .. tostring(SpellIsTargeting())) end
function Fire(x, y, z) PetMoveTo('click', x, y, z); PetMoveTo('hover') end
function Cleared() if Until("Cleared()", function() return #War.camps == 6 end, 60) then Check("the camp fell and left the map", true, last.X) end end
local from
function Where(tag) SetMapToCurrentZone(); local x, y = GetPlayerMapPosition("player"); Log(("%s at %.3f %.3f"):format(tag, x, y)); if tag == "before" then from = { x, y } else Check("Recall moved you", math.abs(x - from[1]) + math.abs(y - from[2]) > 0.02, "") end end
function More(index) Check("a second rank for power " .. index, strip.powers[index].more:IsShown(), ""); strip.powers[index].more:Click() end
function Ranked(index) Check("power " .. index .. " has its second rank", last.X and last.X:match("^%d+:%d+:%d+:%d+:(%d+)"):sub(index, index) == "2", last.X) end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 2}, {"run", "Camps()"}, {"run", "Tip(4)"}, {"shot", "level 1"}, {"run", "Untip()"}, {"run", "Health()"},
    {"run", "Lit(1)"}, {"run", "Tip(1)"}, {"shot", "a point"}, {"run", "Untip()"}, {"run", "Press(1)"}, {"wait", 1.5}, {"run", "Known(1)"},
    {"run", "Target()"}, {"shot", "the camp"}, {"run", "Attack()"}, {"wait", 4}, {"run", "Cast(1)"}, {"wait", 0.8}, {"shot", "Battle Cry"}, {"run", "Buff('Battle Cry')"}, {"run", "Cooling(1)"},
    {"run", "Cleared()"}, {"shot", "camp cleared"}, {"run", "Health()"},
    {"run", "Level(2)"}, {"wait", 1}, {"run", "Press(2)"}, {"wait", 1.5}, {"run", "Known(2)"}, {"run", "Cast(2)"}, {"wait", 1.5}, {"shot", "War Banner"}, {"run", "Buff('War Banner')"}, {"run", "Cooling(2)"},
    {"run", "Level(3)"}, {"wait", 1}, {"run", "Press(3)"}, {"wait", 1.5}, {"run", "Known(3)"}, {"run", "Tip(3)"}, {"shot", "all three"}, {"run", "Untip()"},
    {"run", "Cast(3)"}, {"wait", 0.5}, {"run", "Aim(-9225, -3330, 19)"}, {"wait", 0.5}, {"shot", "aiming"}, {"run", "Fire(-9225, -3330, 19)"}, {"wait", 1}, {"shot", "the warning"}, {"wait", 1.4}, {"shot", "shells"}, {"wait", 0.5}, {"shot", "more shells"}, {"run", "Cooling(3)"},
    {"run", "Level(4)"}, {"wait", 1}, {"shot", "a second rank"}, {"run", "More(1)"}, {"wait", 1.5}, {"run", "Ranked(1)"},
    {"run", "Level(5)"}, {"wait", 1}, {"shot", "level 5"}, {"run", "Known(4)"}, {"run", "Where('before')"}, {"run", "Cast(4)"}, {"wait", 3}, {"shot", "Recall"}, {"wait", 5}, {"run", "Where('after')"}, {"shot", "at the Core"}, {"wait", 16}, {"shot", "they stay"}, {"run", "Health()"},
    {"quit"},
}
