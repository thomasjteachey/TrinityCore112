local lines = CreateFrame("Frame"); lines:RegisterEvent("CHAT_MSG_ADDON"); local seen = 0
lines:SetScript("OnEvent", function(_, _, prefix, message)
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
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "ConWait()"}, {"wait", 3}, {"run", "Con('start')"}, {"shot", "start"},
    {"wait", 32}, {"run", "Press(1, 3, 'enter')"}, {"shot", "army, tooltip"},
    {"run", "GameTooltip:Hide()"}, {"run", "Press(2, 1)"}, {"run", "Press(3, 2)"}, {"wait", 1}, {"shot", "attack: choose"},
    {"run", "CenturionTanarisWarFrame.marks[3]:Click()"}, {"wait", 12}, {"run", "Press(4, 1)"}, {"wait", 1}, {"shot", "sent"},
    {"wait", 20}, {"run", "Con('gadgetzan')"}, {"shot", "gadgetzan"},
    {"run", "SendAddonMessage('CCGAME', 'RTS:ON:1:90216:200:150:60:60:60', 'WHISPER', UnitName('player'))"}, {"wait", 2}, {"shot", "horde"}, {"quit"},
}
