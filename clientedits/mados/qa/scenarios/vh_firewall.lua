-- Violet Hold's Firewall as a client shows it: tooltip, the wall from in front and from the side, an enemy running through it.
-- On a private test realm with the spell's rows (tools/dbc/violet_hold_firewall.py) in the realm's and the client's tables; needs a GM.
local function say(text) return {"run", ("SendChatMessage(%q, 'SAY')"):format(text)} end
local tip = [[GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:SetPoint("CENTER") GameTooltip:SetHyperlink("spell:94478") GameTooltip:Show()
    table.insert(MadosSelfTestLog, "NAME " .. tostring((GetSpellInfo(94478))) .. " / " .. tostring((GetSpellInfo(94479)))) ]]
MadosSelfTestScenario = {
    {"wait", 4}, say(".vhr run " .. UnitName("player")), {"wait", 14}, say(".cheat god on"), say(".learn 94478"), {"wait", 1},
    {"run", tip}, {"wait", 1}, {"shot", "tooltip"}, {"run", "GameTooltip:Hide()"}, {"wait", 20},
    say(".go xyz 1886.3 803.1 38.5"), {"wait", 3}, {"zoom", 8}, {"wait", 1},
    say(".cooldown"), say(".cast dist 94478 10"), {"wait", 1}, {"shot", "wall ahead"}, {"wait", 1}, {"shot", "wall ahead, later"}, {"wait", 5}, {"shot", "burnt out"},
    say(".npc add temp 10811"), {"wait", 0.5}, say(".cooldown"), say(".cast dist 94478 2"), {"wait", 1}, {"shot", "enemy in it"}, {"wait", 1}, {"shot", "enemy in it, later"},
    {"run", "for i = 1, 40 do local n, _, _, _, _, _, _, _, _, _, id = UnitDebuff('target', i) if id == 94479 then table.insert(MadosSelfTestLog, 'DEBUFF ' .. n) end end"},
    {"wait", 1}, {"quit"},
}
