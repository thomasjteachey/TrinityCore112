-- Climbing into every building that trains and hiring from its own bar, with rts-qa.ps1, qa_setup.sql and qa_rides_drive.sh.
-- "CHECK ok|FAIL" lines in MadosSelfTestLog are the verdict.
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
local function At() local _, _, _, x, y, z = MadosQAPadState(); return x, y, z end
local function Buildings() local _, n = (last.B or ""):gsub("%u,", ""); return n end
function Next(n) Until("Next(" .. n .. ")", function() return Buildings() >= n end, 60) end
function Run() MadosQASecure("MoveForwardStart()") end
function Halt() MadosQASecure("MoveForwardStop()") end
function Target(name) MadosQASecure(("TargetUnit('%s')"):format(name)); Check("targeted the " .. name, UnitName("target") == name, UnitName("target")) end
function Board() MadosQASecure("InteractUnit('anyinteract')") end
function Bar(slot) MadosQASecure("VehicleMenuBarActionButton" .. slot .. ":Click()") end
local seat
local function Id() local guid = UnitGUID("vehicle"); return guid and tostring(tonumber(guid:sub(-6), 16)) end
local function Work(id) for each, built, queue, trained in (last.W or ""):gmatch("(%d+),(%d+),([%d.-]+),(%d+)") do if each == id then return built, queue, trained end end end
function Seated(name, spells)
    local bar = {}
    for slot = 1, 6 do local _, id = GetActionInfo(120 + slot); if id and id > 0 then table.insert(bar, id) end end
    seat = { At() }
    Check("sits in the " .. name, UnitInVehicle("player") and VehicleMenuBar:IsShown(), ("at %.1f %.1f %.1f, unit %s"):format(seat[1], seat[2], seat[3], tostring(UnitName("vehicle"))))
    Check(name .. "'s own bar", table.concat(bar, " ") == spells, table.concat(bar, " "))
end
function Hired(name, wanted) local built, queue, trained = Work(Id()); Check(name .. " has them in training", queue == wanted, ("%s built, %s waiting, first at %s"):format(tostring(built), tostring(queue), tostring(trained))) end
function Orders() Press(3, 1, "enter"); Tip("the orders stay in reach", "Healers") end
local out
function Out(name)
    out = { At() }; local far = math.sqrt((out[1] - seat[1]) ^ 2 + (out[2] - seat[2]) ^ 2)
    Check("out of the " .. name, not UnitInVehicle("player") and far > 10 and out[3] < seat[3], ("%.1f yards off, %.1f lower"):format(far, seat[3] - out[3]))
end
function Free(name) local x, y = At(); local went = math.sqrt((x - out[1]) ^ 2 + (y - out[2]) ^ 2); Check("walks away from the " .. name, went > 9, ("%.1f yards"):format(went)) end
function TipOf(slot) GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER"); GameTooltip:SetAction(120 + slot) end
local S = { {"wait", 5}, {"run", "Started()"}, {"wait", 6}, {"shot", "main page"}, {"run", "Press(1, 4, 'enter') Tip('a locked building', 'second tier')"},
    {"run", "Press(1, 3)"}, {"wait", 0.5}, {"run", "Press(2, 1, 'enter') Tip('the Core page', 'Second tier')"}, {"shot", "Core page"}, {"run", "Press(4, 4)"}, {"zoom", 20} }
for index, hall in ipairs({ { "Barracks", "95533 95534", "3.4" }, { "Lodge", "95535 95536", "5.6" }, { "Sanctum", "95537 95538", "7.8" }, { "Temple", "95539 95540 95541", "9.10.11" } }) do
    local name, bars, wanted = unpack(hall)
    for _, step in ipairs({ {"run", "Next(" .. index .. ")"}, {"wait", 5}, {"run", "Run()"}, {"wait", 5}, {"run", "Halt()"}, {"wait", 0.5}, {"run", "Target('" .. name .. "')"}, {"run", "Board()"}, {"wait", 3},
        {"run", "Seated('" .. name .. "', '" .. bars .. "')"}, {"run", "Bar(1)"}, {"wait", 1.6}, {"run", "Bar(2)"}, {"wait", 1.6}, {"run", index == 4 and "Bar(3)" or "TipOf(1)"}, {"wait", 1.6},
        {"run", "Orders()"}, {"run", "Hired('" .. name .. "', '" .. wanted .. "')"}, {"shot", "in the " .. name}, {"run", "GameTooltip:Hide()"}, {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5},
        {"run", "Out('" .. name .. "')"}, {"shot", "out of the " .. name}, {"run", "Run()"}, {"wait", 2}, {"run", "Halt()"}, {"run", "Free('" .. name .. "')"} }) do table.insert(S, step) end
end
for _, step in ipairs({ {"wait", 14}, {"shot", "soldiers"}, {"wait", 8}, {"shot", "at the Core"}, {"quit"} }) do table.insert(S, step) end
MadosSelfTestScenario = S
