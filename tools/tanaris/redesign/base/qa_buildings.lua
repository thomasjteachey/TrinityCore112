-- The War for Tanaris' buildings and the tech tree's console, with rts-qa.ps1, qa_setup.sql and qa_buildings_drive.sh.
-- "CHECK ok|FAIL" lines in MadosSelfTestLog are the verdict; the pictures show how each building looks going up, done and from its door.
local function Log(text)
    table.insert(MadosSelfTestLog, "BLD " .. text)
    if text:find("^CHECK") or text:find("^LUA") then DEFAULT_CHAT_FRAME:AddMessage(text, 1, 0.8, 0.2) end
end
seterrorhandler(function(message) if #MadosSelfTestLog < 500 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local function Check(what, ok, got) Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(got))) end
local steps
local War, last, seen = CenturionTanarisWar, {}, {}
local lines = CreateFrame("Frame"); lines:RegisterEvent("CHAT_MSG_ADDON"); lines:RegisterEvent("CHAT_MSG_SYSTEM"); lines:RegisterEvent("UI_ERROR_MESSAGE")
lines:SetScript("OnEvent", function(_, event, prefix, message)
    if event ~= "CHAT_MSG_ADDON" then return Log(event .. " " .. tostring(prefix)) end
    local what = prefix == "CCGAME" and message:match("^RTS:(%u+)")
    if what then last[what] = message; seen[what] = (seen[what] or 0) + 1; if seen[what] <= 9 and what ~= "D" and what ~= "P" then Log(message) end end
end)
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
function Started() Until("Started()", function() return CenturionTanarisWarFrame:IsShown() end, 100) end
function Press(column, row, how)
    for _, b in ipairs({CenturionTanarisWarFrame.card:GetChildren()}) do for _, c in ipairs({b:GetChildren()}) do
        if c.rim and c:IsVisible() then local x, y = select(4, c:GetPoint(1)); if math.floor((x - 4) / 48 + 1.5) == column and math.floor((-y - 4) / 48 + 1.5) == row then
            if how == "enter" then c:GetScript("OnEnter")(c) else c:Click() end; return end end
    end end
    Check("a button at " .. column .. "," .. row, false)
end
function Tip(what, wanted)
    local said = {}
    for line = 1, GameTooltip:NumLines() do table.insert(said, _G["GameTooltipTextLeft" .. line]:GetText() or "") end
    said = table.concat(said, " / "):gsub("\n", " "); Check(what, said:find(wanted, 1, true), said)
end
local function At() local _, facing, _, x, y = MadosQAPadState(); return x, y, facing end
function OnFlat() Until("OnFlat()", function() local x = At(); return x and x > -8450 and x < -8250 end) end
function Aim(spell, x, y, z) PetMoveTo('aim'); PetMoveTo('hover', x, y, z); PetMoveTo('aim', spell) end
function Aimed(what, wanted)
    local why = CenturionTanarisWarFrame.why
    local said = why:IsVisible() and why:GetText() or nil
    local spell, x, y, inRange = CenturionPlacement()
    Check(what, x and said == wanted, ("spell %s at %s %s, in range %s, says %s"):format(tostring(spell), tostring(x), tostring(y), tostring(inRange), tostring(said)))
end
-- The server's lines say when the next building stands there; the picture is taken of whatever the player was turned to.
local count = 0
local function Buildings() local _, n = (last.B or ""):gsub("%u,", ""); return n end
function Next(n) if Until("Next(" .. n .. ")", function() return Buildings() > count end, 60) then count = Buildings() end end
local from
function Run() from = { At() }; MadosQASecure("MoveForwardStart()") end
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
    for _, step in ipairs({ {"run", "Next(" .. index .. ")"}, {"wait", 2.5}, {"shot", name .. " going up"}, {"wait", 4}, {"shot", name}, {"run", "Run()"}, {"wait", 7},
        {"run", "Stop('" .. name .. "')"}, {"shot", name .. " door"} }) do table.insert(S, step) end
end
for _, step in ipairs({ {"wait", 6}, {"run", "OnFlat()"}, {"wait", 3}, {"run", "MadosQASecure('TargetUnit(\"Barracks\")')"}, {"wait", 1}, {"shot", "Barracks page"},
    {"wait", 12}, {"shot", "soldiers"}, {"wait", 10}, {"run", "OnCore()"}, {"wait", 3}, {"run", "MadosQASecure('TargetUnit(\"Alliance Core\")')"}, {"wait", 1}, {"shot", "Core, tier 2"}, {"wait", 10}, {"shot", "Core, tier 3"}, {"quit"} }) do table.insert(S, step) end
MadosSelfTestScenario = S
