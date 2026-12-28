-- The War for Tanaris' console: run with tanaris_console_drive.sh. While it is being written the console comes from this
-- addon and the built-in one is kept away (WAR_LUA); see make_tanaris_console.sh.
local function Log(text) table.insert(MadosSelfTestLog, "CON " .. text) end
seterrorhandler(function(message) if #MadosSelfTestLog < 400 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local lines = CreateFrame("Frame"); local seen, rest, field, told = 0, nil, {}, nil
for _, event in ipairs({"CHAT_MSG_ADDON", "UI_INFO_MESSAGE", "UI_ERROR_MESSAGE", "CHAT_MSG_SYSTEM"}) do lines:RegisterEvent(event) end
lines:SetScript("OnEvent", function(_, event, prefix, message)
    if event ~= "CHAT_MSG_ADDON" then told = prefix; return end
    local state = prefix == "CCGAME" and message:match("^RTS:S:(.*)")
    if state then   -- not a line for every supply that comes in
        field = {strsplit(":", state)}
        local other = state:gsub("^%d+", ""); if other == rest then return end; rest = other
    end
    if prefix == "CCGAME" and message:find("^RTS:") and not message:find("^RTS:D") and seen < 60 then seen = seen + 1; Log(message) end
end)
function Con(tag)
    local f = CenturionTanarisWarFrame
    Log(("%s: shown %s, ui %.0fx%.0f, map at %.0f,%.0f, card at %.0f,%.0f, mouse over %s"):format(tag, tostring(f:IsShown()), UIParent:GetWidth(), UIParent:GetHeight(),
        f.map:GetLeft() or -1, f.map:GetBottom() or -1, f.card:GetLeft() or -1, f.card:GetBottom() or -1, tostring(GetMouseFocus() and GetMouseFocus():GetName())))
    Log(("%s: zone %s / %s, pvp %s, sanctuary %s"):format(tag, tostring(GetZoneText()), tostring(GetSubZoneText()), tostring(GetZonePVPInfo()), tostring(UnitIsPVPSanctuary("player"))))
end
function Press(column, row, how)   -- the button at that place on the card
    for _, b in ipairs({CenturionTanarisWarFrame.card:GetChildren()}) do for _, c in ipairs({b:GetChildren()}) do
        if c.rim then local x, y = select(4, c:GetPoint(1)); if math.floor((x - 4) / 48 + 1.5) == column and math.floor((-y - 4) / 48 + 1.5) == row then
            if how == "enter" then c:GetScript("OnEnter")(c) else c:Click() end; return end end
    end end
    Log("no button at " .. column .. "," .. row)
end
local tries = 0
function ConWait()
    if CenturionTanarisWarFrame:IsShown() then return end
    tries = tries + 1; local at
    for index, step in ipairs(MadosSelfTestScenario) do if step[2] == "ConWait()" then at = index end end
    if tries < 40 then table.insert(MadosSelfTestScenario, at + 1, {"wait", 3}); table.insert(MadosSelfTestScenario, at + 2, {"run", "ConWait()"})
    else Log("no match started"); table.insert(MadosSelfTestScenario, at + 1, {"quit"}) end
end
-- Waits for a condition, then goes on.
local waits = {}
function Until(what, condition)
    if condition() then return end
    waits[what] = (waits[what] or 0) + 1
    for index, step in ipairs(MadosSelfTestScenario) do if step[2] == what then
        if waits[what] < 30 then table.insert(MadosSelfTestScenario, index + 1, {"wait", 2}); table.insert(MadosSelfTestScenario, index + 2, {"run", what})
        else Log("gave up: " .. what) end
        return
    end end
end
-- The workshop is a vehicle: right-click climbs in, its own bar hires, and it cannot be turned.
function Bar(slot) MadosQASecure("VehicleMenuBarActionButton" .. slot .. ":Click()") end
function Seat(what, riding, training)
    local _, x, y, z = 0, select(2, MadosQAPadState()); local names = {}
    for slot = 1, 6 do local _, id = GetActionInfo(120 + slot); names[slot] = id and GetSpellInfo(id) or "-" end
    local is = UnitInVehicle("player") and true or false
    Log(("CHECK %s %s (in the workshop %s, vehicle bar %s, facing %.3f, in training %s, told %s, at %s %s %s, bar %s)"):format(
        is == riding and (not training or tonumber(field[6]) == training) and "ok" or "FAIL", what, tostring(is), tostring(VehicleMenuBar:IsShown()), GetPlayerFacing() or -1,
        tostring(field[6]), tostring(told), tostring(x), tostring(y), tostring(z), table.concat(names, " / ")))
end
function OnFlat() Until("OnFlat()", function() local _, _, _, x = MadosQAPadState(); return x and x > -8450 and x < -8250 end) end
function Built() Until("Built()", function() MadosQASecure("TargetUnit('Goblin Workshop')"); return UnitName("target") == "Goblin Workshop" end) end
-- Holds the workshop's preview over a spot, and says whether the reason beside it is the right one.
function Aim(x, y, z) PetMoveTo('aim'); PetMoveTo('hover', x, y, z); PetMoveTo('aim', 90216) end
function Aimed(what, wanted)
    local why = CenturionTanarisWarFrame.why
    local said = why:IsVisible() and why:GetText() or nil
    local _, x, y, inRange = CenturionPlacement()
    Log(("CHECK %s %s (at %s %s, in range %s, says %s)"):format(x and said == wanted and "ok" or "FAIL", what, tostring(x), tostring(y), tostring(inRange), tostring(said)))
end
function Cam(what) local r = {MadosQAPadState()}; r[#r + 1] = GetCVar('cameraDistanceMax'); r[#r + 1] = GetCVar('cameraDistanceMaxFactor'); for i = 1, #r do r[i] = tostring(r[i]) end; Log("CHECK cam " .. what .. " " .. table.concat(r, " ")) end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "ConWait()"}, {"wait", 3}, {"run", "Con('start')"}, {"wait", 6}, {"zoom", 20}, {"wait", 1},
    {"run", "OnFlat()"}, {"wait", 4}, {"run", "Built()"}, {"wait", 3},
    {"run", "MadosQASecure('MoveForwardStart()')"}, {"wait", 2.5}, {"run", "MadosQASecure('MoveForwardStop()')"}, {"wait", 1},
    {"run", "MadosQASecure('InteractUnit(\"anyinteract\")')"}, {"wait", 4}, {"run", "Seat('climbed in', true, 0)"},
    {"run", "ResetView(4) SetView(4)"}, {"wait", 3}, {"run", "Cam('view 4')"}, {"shot", "view 4"},
    {"run", "ResetView(5) SetView(5)"}, {"wait", 3}, {"run", "Cam('view 5')"}, {"shot", "view 5"},
    {"run", "ResetView(4) SetView(4)"}, {"wait", 2}, {"run", "CameraZoomOut(30)"}, {"wait", 3}, {"run", "Cam('view 4 far')"}, {"shot", "view 4 far"},
    {"run", "MadosQASecure('MoveViewRightStart(1)')"}, {"wait", 0.5}, {"run", "MadosQASecure('MoveViewRightStop()')"}, {"wait", 2}, {"run", "Cam('round 1')"}, {"shot", "round 1"},
    {"run", "MadosQASecure('MoveViewRightStart(1)')"}, {"wait", 0.5}, {"run", "MadosQASecure('MoveViewRightStop()')"}, {"wait", 2}, {"run", "Cam('round 2')"}, {"shot", "round 2"},
    {"run", "MadosQASecure('MoveViewRightStart(1)')"}, {"wait", 0.5}, {"run", "MadosQASecure('MoveViewRightStop()')"}, {"wait", 2}, {"run", "Cam('round 3')"}, {"shot", "round 3"},
    {"run", "Bar(3)"}, {"wait", 2}, {"run", "Seat('hired', true, 1)"}, {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 4}, {"run", "Seat('climbed out', false)"}, {"shot", "climbed out"}, {"quit"},
}
