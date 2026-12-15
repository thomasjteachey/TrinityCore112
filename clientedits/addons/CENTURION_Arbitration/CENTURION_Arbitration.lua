local _, class = UnitClass("player")
if class ~= "PALADIN" then return end

local JUDGEMENT = 20271
local MAX_CHARGES = 2
local BUTTON_SETS = { "ActionButton", "BonusActionButton", "MultiBarBottomLeftButton",
    "MultiBarBottomRightButton", "MultiBarLeftButton", "MultiBarRightButton" }
local overlays = {}
local charges, duration, deadline = nil, 0, 0
local judgementName = GetSpellInfo(JUDGEMENT)
local events = CreateFrame("Frame")

local function IsJudgement(button)
    if not button.action then return false end
    local kind, id, _, spellId = GetActionInfo(button.action)
    if kind == "spell" then
        return spellId == JUDGEMENT or id == JUDGEMENT
    end
    if kind == "macro" and GetMacroSpell then
        local name, _, macroSpellId = GetMacroSpell(id)
        return macroSpellId == JUDGEMENT or (judgementName and name == judgementName)
    end
    return false
end

local function CreateOverlay(button)
    local overlay = CreateFrame("Frame", nil, button)
    overlay:SetAllPoints()
    overlay:SetFrameLevel(button:GetFrameLevel() + 5)

    overlay.slots = {}
    for i = 1, MAX_CHARGES do
        local track = overlay:CreateTexture(nil, "BACKGROUND")
        track:SetHeight(3)
        track:SetTexture(0.14, 0.10, 0.075, 1)

        local fill = overlay:CreateTexture(nil, "ARTWORK")
        fill:SetPoint("TOPLEFT", track)
        fill:SetHeight(3)
        fill:SetTexture(1, 1, 1, 1)
        fill:SetGradientAlpha("VERTICAL", 0.70, 0.36, 0.09, 1, 1, 0.87, 0.51, 1)
        overlay.slots[i] = { track = track, fill = fill }
    end

    local timer = overlay:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    timer:SetFont(STANDARD_TEXT_FONT, 9, "OUTLINE")
    timer:SetTextColor(1, 0.89, 0.63)
    timer:SetPoint("TOPLEFT", overlay, "TOPLEFT", 3, -4)

    local backing = overlay:CreateTexture(nil, "ARTWORK")
    backing:SetPoint("TOPLEFT", timer, "TOPLEFT", -1, 1)
    backing:SetPoint("BOTTOMRIGHT", timer, "BOTTOMRIGHT", 1, -1)
    backing:SetTexture(0.09, 0.06, 0.04, 0.78)
    overlay.timer, overlay.backing = timer, backing
    return overlay
end

local function Draw(overlay, remaining)
    for i, slot in ipairs(overlay.slots) do
        local ready = i <= charges
        local refilling = duration > 0 and i == charges + 1
        local fraction = ready and 1 or refilling and (1 - math.max(0, remaining) / duration) or 0
        if fraction > 0 then
            slot.fill:SetWidth(overlay.slotWidth * fraction)
            slot.fill:SetAlpha(ready and 1 or 0.68)
            slot.fill:Show()
        else
            slot.fill:Hide()
        end
    end

    if remaining > 0 then
        local label = remaining < 3 and string.format("%.1f", math.ceil(remaining * 10) / 10) or tostring(math.ceil(remaining))
        overlay.timer:SetText(label)
        overlay.timer:Show()
        overlay.backing:Show()
    else
        overlay.timer:Hide()
        overlay.backing:Hide()
    end
end

local function UpdateButton(button)
    local overlay = overlays[button]
    if not charges or not IsJudgement(button) then
        if overlay then overlay:Hide() end
        return
    end

    if not overlay then
        overlay = CreateOverlay(button)
        overlays[button] = overlay
    end
    local width = math.max(1, (button:GetWidth() - 10) / MAX_CHARGES)
    overlay.slotWidth = width
    for i, slot in ipairs(overlay.slots) do
        slot.track:SetPoint("BOTTOMLEFT", overlay, "BOTTOMLEFT", 4 + (i - 1) * (width + 2), -1)
        slot.track:SetWidth(width)
    end
    Draw(overlay, deadline - GetTime())
    overlay:Show()
end

local function RefreshButtons()
    for button in pairs(overlays) do UpdateButton(button) end
    if not charges then return end

    for _, prefix in ipairs(BUTTON_SETS) do
        for i = 1, 12 do
            local button = _G[prefix .. i]
            if button and not overlays[button] then UpdateButton(button) end
        end
    end
end

local nextDraw = 0
local function Animate()
    local now = GetTime()
    if now < nextDraw then return end
    nextDraw = now + 0.05
    local remaining = deadline - now
    for _, overlay in pairs(overlays) do
        if overlay:IsShown() then Draw(overlay, remaining) end
    end
    if remaining <= 0 then events:SetScript("OnUpdate", nil) end
end

local function SetState(ready, totalMs, remainingMs)
    charges = ready
    duration = totalMs / 1000
    deadline = GetTime() + remainingMs / 1000
    RefreshButtons()
    events:SetScript("OnUpdate", ready and remainingMs > 0 and Animate or nil)

    local owner = GameTooltip:GetOwner()
    if owner and overlays[owner] and GameTooltip:IsShown() then
        ActionButton_SetTooltip(owner)
    end
end

hooksecurefunc("ActionButton_Update", UpdateButton)
hooksecurefunc("ActionButton_SetTooltip", function(button)
    if charges and GameTooltip:IsOwned(button) and IsJudgement(button) then
        GameTooltip:AddDoubleLine("Arbitration", charges .. "/" .. MAX_CHARGES .. " charges", 1, 0.76, 0.36, 1, 0.89, 0.63)
        GameTooltip:Show()
    end
end)

events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("PLAYER_DEAD")
events:RegisterEvent("PLAYER_ALIVE")
events:RegisterEvent("PLAYER_UNGHOST")
events:RegisterEvent("UPDATE_MACROS")
events:SetScript("OnEvent", function(_, event, prefix, message, channel)
    if event == "CHAT_MSG_ADDON" then
        if prefix ~= "CCGAME" or channel ~= "WHISPER" or type(message) ~= "string" or UnitIsDeadOrGhost("player") then return end
        local ready, total, remaining = message:match("^ARB:(%-?%d+):(%d+):(%d+)$")
        ready, total, remaining = tonumber(ready), tonumber(total), tonumber(remaining)
        if not ready or ready < -1 or ready > MAX_CHARGES or remaining > total then return end
        SetState(ready >= 0 and ready or nil, total, remaining)
    elseif event == "UPDATE_MACROS" then
        RefreshButtons()
    else
        if event == "PLAYER_DEAD" or event == "PLAYER_ENTERING_WORLD" then SetState(nil, 0, 0) end
        if event ~= "PLAYER_DEAD" and not UnitIsDeadOrGhost("player") then
            SendAddonMessage("CCGAMEREQ", "ARBITRATION:STATE", "WHISPER", UnitName("player"))
        end
    end
end)
