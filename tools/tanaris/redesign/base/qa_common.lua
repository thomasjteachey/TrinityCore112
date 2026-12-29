-- What this folder's client tests share: qa_run.sh puts it in front of each. "CHECK ok|FAIL" lines in MadosSelfTestLog are the verdict.
local function Log(text)
    table.insert(MadosSelfTestLog, "BLD " .. text)
    if text:find("^CHECK") or text:find("^LUA") then DEFAULT_CHAT_FRAME:AddMessage(text, 1, 0.8, 0.2) end
end
seterrorhandler(function(message) if #MadosSelfTestLog < 500 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local function Check(what, ok, got) Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(got))) end
local War, last, seen = CenturionTanarisWar, {}, {}
local lines = CreateFrame("Frame"); lines:RegisterEvent("CHAT_MSG_ADDON"); lines:RegisterEvent("CHAT_MSG_SYSTEM"); lines:RegisterEvent("UI_ERROR_MESSAGE")
lines:SetScript("OnEvent", function(_, event, prefix, message)
    if event == "UPDATE_BATTLEFIELD_STATUS" then return end
    if event ~= "CHAT_MSG_ADDON" then return Log(event .. " " .. tostring(prefix)) end
    local what = prefix == "CCGAME" and message:match("^RTS:(%u+)")
    if what then last[what] = message; seen[what] = (seen[what] or 0) + 1; if seen[what] <= 9 and what ~= "D" and what ~= "P" then Log(message) end end
end)
local won; lines:RegisterEvent("UPDATE_BATTLEFIELD_STATUS"); lines:HookScript("OnEvent", function() won = won or GetBattlefieldWinner() end)
function Winner() return won end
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
local function At() local _, _, _, x, y = MadosQAPadState(); return x, y end
local function Buildings() local n = 0; for letter in (last.B or ""):gmatch("(%u),") do if letter ~= "K" then n = n + 1 end end return n end
function Next(n) Until("Next(" .. n .. ")", function() return Buildings() >= n end, 60) end
function Run() MadosQASecure("MoveForwardStart()") end
function Halt() MadosQASecure("MoveForwardStop()") end
function Target(name) MadosQASecure(("TargetUnit('%s')"):format(name)); Check("targeted the " .. name, UnitName("target") == name, UnitName("target")) end
function Aboard(n) Until("Aboard(" .. n .. ")", function() return UnitInVehicle("player") and VehicleMenuBar:IsShown() end, 10) end
function Board() MadosQASecure("InteractUnit('anyinteract')") end
function Bar(slot) MadosQASecure("VehicleMenuBarActionButton" .. slot .. ":Click()") end
local seat
local function Id() local guid = UnitGUID("vehicle"); return guid and tostring(tonumber(guid:sub(-6), 16)) end
local function Work(id) for each, built, queue, trained in (last.W or ""):gmatch("(%d+),(%d+),([%d.-]+),(%d+)") do if each == id then return built, queue, trained end end end
function Seated(name, spells)
    local bar, wanted = {}, {}   -- a vehicle's buttons say what they are only in their tooltips
    for slot = 1, 6 do GameTooltip:Hide(); TipOf(slot); local text = GameTooltip:NumLines() > 0 and GameTooltipTextLeft1:GetText(); if text and HasAction(120 + slot) then table.insert(bar, text) end end
    GameTooltip:Hide(); for id in spells:gmatch("%d+") do table.insert(wanted, (GetSpellInfo(tonumber(id)))) end; bar, wanted = table.concat(bar, ", "), table.concat(wanted, ", ")
    seat = { At() }
    Check("sits in the " .. name, UnitInVehicle("player") and VehicleMenuBar:IsShown(), ("at %.1f %.1f, unit %s"):format(seat[1], seat[2], tostring(UnitName("vehicle"))))
    Check(name .. "'s own bar", bar == wanted, bar)
end
function Hired(name, wanted) local built, queue, trained = Work(Id()); Check(name .. " has them in training", queue == wanted, ("%s built, %s waiting, first at %s"):format(tostring(built), tostring(queue), tostring(trained))) end
function Orders() Press(3, 1, "enter"); Tip("the orders stay in reach", "Hold position") end
local out
function Out(name)
    out = { At() }; local far = math.sqrt((out[1] - seat[1]) ^ 2 + (out[2] - seat[2]) ^ 2)
    Check("out of the " .. name, not UnitInVehicle("player") and far > 2, ("%.1f yards off"):format(far))
end
function Free(name) local x, y = At(); local went = math.sqrt((x - out[1]) ^ 2 + (y - out[2]) ^ 2); Check("walks away from the " .. name, went > 9, ("%.1f yards"):format(went)) end
function TipOf(slot) GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER"); GameTooltip:SetAction(120 + slot) end
function Aim(spell, x, y, z) PetMoveTo('aim'); PetMoveTo('hover', x, y, z); PetMoveTo('aim', spell) end
function Aimed(what, wanted)
    local why = CenturionTanarisWarFrame.why
    local said = why:IsVisible() and why:GetText() or nil
    local spell, x, y, inRange = CenturionPlacement()
    Check(what, x and said == wanted, ("spell %s at %s %s, in range %s, says %s"):format(tostring(spell), tostring(x), tostring(y), tostring(inRange), tostring(said)))
end
