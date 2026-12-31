-- Violet Hold's Firewall as a client shows it: tooltip, the wall in front of the mage, and the floor after it.
-- On a private test realm with the spell's rows (tools/dbc/violet_hold_firewall.py) in the realm's and the client's tables; needs a GM who has mana.
local function say(text) return {"run", ("SendChatMessage(%q, 'SAY')"):format(text)} end
local tip = [[GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:SetPoint("CENTER") GameTooltip:SetHyperlink("spell:94478") GameTooltip:Show()
    table.insert(MadosSelfTestLog, "NAME " .. tostring((GetSpellInfo(94478))) .. " / " .. tostring((GetSpellInfo(94479)))) ]]
MadosSelfTestScenario = {
    {"wait", 4}, say(".vhr run " .. UnitName("player")), {"wait", 14}, say(".cheat god on"), say(".learn 94478"), {"wait", 1},
    {"run", tip}, {"wait", 1}, {"shot", "tooltip"}, {"run", "GameTooltip:Hide()"}, {"wait", 20},
    say(".go xyz 1886.3 803.1 38.5"), {"wait", 3}, {"zoom", 8}, {"wait", 1},
    say(".cooldown"), say(".cast dist 94478 10"), {"wait", 0.6}, {"shot", "wall ahead"}, {"wait", 1.5}, {"shot", "wall ahead, later"}, {"wait", 5}, {"shot", "burnt out"},
    {"wait", 1}, {"quit"},
}
