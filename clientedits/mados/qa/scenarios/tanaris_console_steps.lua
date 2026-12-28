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
-- Hiring: only inside a workshop. The state's 6th field is what is in training, the 13th whether we stand in one.
function Hire(...) told = nil; for _, kind in ipairs({...}) do Press(kind, 3) end end
function Hired(what, inside, training)
    local at, _, x, y, z = field[13], MadosQAPadState(); GameTooltip:Hide(); Press(1, 3, "enter")
    local tip = {}; for i = 1, GameTooltip:NumLines() do tip[i] = _G["GameTooltipTextLeft" .. i]:GetText() end
    local asks = table.concat(tip, " "):find("Go inside one of your workshops", 1, true) ~= nil
    Log(("CHECK %s %s (inside %s, in training %s, tooltip says go inside %s, told %s, at %s %s %s)"):format(
        at == inside and tonumber(field[6]) == training and asks == (inside == "0") and "ok" or "FAIL", what, tostring(at), tostring(field[6]), tostring(asks), tostring(told), tostring(x), tostring(y), tostring(z)))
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
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "ConWait()"}, {"wait", 3}, {"run", "Con('start')"}, {"shot", "start"},
    {"zoom", 20}, {"wait", 2}, {"run", "PetMoveTo('aim')"}, {"run", "PetMoveTo('ahead', 22)"}, {"run", "PetMoveTo('aim', 90216)"}, {"wait", 2}, {"run", "Aimed('hillside by the Core', 'The ground there is too steep.')"}, {"shot", "hillside"}, {"run", "PetMoveTo('aim')"},
    {"run", "OnFlat()"}, {"wait", 4},
    {"run", "Aim(-8337, -3010, 8.7)"}, {"wait", 2}, {"run", "Aimed('level sand', nil)"}, {"shot", "level sand"},
    {"run", "PetMoveTo('hover', -8365, -3038, 9.4)"}, {"wait", 1}, {"run", "Aimed('slope', 'The ground there is too steep.')"}, {"shot", "slope"},
    {"run", "PetMoveTo('hover', -8285, -2990, 8.7)"}, {"wait", 1}, {"run", "Aimed('far', 'Out of range.')"}, {"shot", "far"},
    {"run", "PetMoveTo('hover', -8337, -3010, 8.7)"}, {"wait", 1}, {"run", "Aimed('level sand again', nil)"}, {"run", "PetMoveTo('aim')"}, {"run", "PetMoveTo('hover')"},
    {"run", "Built()"}, {"wait", 3}, {"run", "Hire(1)"}, {"wait", 3}, {"run", "Hired('outside the workshop', '0', 0)"}, {"shot", "outside"},
    {"run", "GameTooltip:Hide() MadosQASecure('MoveForwardStart()')"}, {"wait", 6}, {"run", "MadosQASecure('MoveForwardStop()')"}, {"wait", 2},
    {"run", "Hire(1, 1, 2, 3)"}, {"wait", 2}, {"run", "Hired('inside the workshop', '1', 4)"}, {"shot", "inside"},
    {"wait", 25}, {"run", "Press(1, 3, 'enter')"}, {"shot", "army, tooltip"},
    {"run", "GameTooltip:Hide()"}, {"run", "Press(2, 1)"}, {"run", "Press(3, 2)"}, {"wait", 1}, {"shot", "attack: choose"},
    {"run", "CenturionTanarisWarFrame.marks[3]:Click()"}, {"wait", 8}, {"run", "Press(4, 1)"}, {"wait", 1}, {"shot", "sent"},
    {"wait", 14}, {"run", "Con('gadgetzan')"}, {"shot", "gadgetzan"},
    {"run", "SendAddonMessage('CCGAME', 'RTS:ON:1:90216:200:150:60:60:60', 'WHISPER', UnitName('player'))"}, {"wait", 2}, {"shot", "horde"}, {"quit"},
}
