-- CENTURION_PetGarden: battles in the Pet Garden's ring, and invitations to it.
--
-- The garden itself is played in the world, by talking to the pets
-- (scripts/Custom/pet_garden.cpp). Two things need more than a menu: calling a
-- pet's moves while the energy fills, and being asked to visit somebody.
--
--   receives  CCGAME     PETG:INVITE:<garden>^<host>
--                        PETG:RING:<stage>^<yours>^<name 1>^<name 2>^<what>^<seconds>^<energy a second 1>^<2>
--                             stage 0 nothing, 1 waiting for another pet, 2 about to start, 3 fighting, 4 over;
--                             yours 1, 2, or 0 for a spectator
--                        PETG:STAT:<near 1|0>^<health 1>^<of>^<energy 1>^<health 2>^<of>^<energy 2>
--                        PETG:HIT:<who struck 1|2>^<move>^<damage, 0 dodged, -1 a step>
--                        PETG:END:<winner 1|2>
--   sends     CCGAMEREQ  PETG:MOVE:<1 quick|2 strong|3 closer or further> | PETG:ACCEPT:<garden>

local REQUEST_PREFIX = "CCGAME" .. "REQ"

local WAITING, READY, FIGHT, OVER = 1, 2, 3, 4

-- As in pet_garden.cpp: [near 0|1][move] = name, energy, icon, what it does.
local MOVES = {
	[0] = {
		{ "Gust", 20, "Spell_Nature_Cyclone", "A quick strike from afar. Fly makes it stronger." },
		{ "Dive", 45, "Ability_Druid_FlightForm", "A strong strike that lands close by. Fly makes it stronger." },
		{ "Step in", 10, "Ability_Rogue_Sprint", "Close the distance. Close by, Power counts." },
	},
	[1] = {
		{ "Pounce", 20, "Ability_Druid_SupriseAttack", "A quick strike from close by. Power makes it stronger." },
		{ "Slam", 45, "Ability_Druid_Bash", "A strong strike that throws both apart. Power makes it stronger." },
		{ "Step back", 10, "Ability_Rogue_Feint", "Get away. From afar, Fly counts." },
	},
}

local function Send(request)
	local me = UnitName("player")
	if me then
		SendAddonMessage(REQUEST_PREFIX, "PETG:" .. request, "WHISPER", me)
	end
end

------------------------------------------------------------------
-- invitations
------------------------------------------------------------------
StaticPopupDialogs["CENTURION_PETGARDEN_INVITE"] = {
	text = "%s invites you to their Pet Garden. Do you want to go there now?",
	button1 = ACCEPT,
	button2 = DECLINE,
	OnAccept = function(self, garden) Send("ACCEPT:" .. garden) end,
	timeout = 110,
	whileDead = 1,
	hideOnEscape = 1,
}

------------------------------------------------------------------
-- the battle window
------------------------------------------------------------------
local bout = { stage = 0, yours = 0, near = 0, rate = { 0, 0 }, energy = { 0, 0 }, ends = 0 }

local window = CreateFrame("Frame", "CenturionPetBattle", UIParent)
window:SetWidth(470)
window:SetHeight(154)
window:SetPoint("BOTTOM", UIParent, "BOTTOM", 0, 190)
window:SetFrameStrata("MEDIUM")
window:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
	edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border", tile = true, tileSize = 16, edgeSize = 14,
	insets = { left = 4, right = 4, top = 4, bottom = 4 } })
window:SetBackdropColor(0, 0, 0, 0.72)
window:SetBackdropBorderColor(0.6, 0.5, 0.3, 1)
window:SetClampedToScreen(true)
window:SetMovable(true)
window:EnableMouse(true)
window:RegisterForDrag("LeftButton")
window:SetScript("OnDragStart", window.StartMoving)
window:SetScript("OnDragStop", window.StopMovingOrSizing)
window:Hide()

local title = window:CreateFontString(nil, "OVERLAY", "GameFontNormal")
title:SetPoint("TOP", window, "TOP", 0, -10)
local middle = window:CreateFontString(nil, "OVERLAY", "GameFontHighlightLarge")
middle:SetPoint("TOP", window, "TOP", 0, -36)
local under = window:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
under:SetPoint("TOP", middle, "BOTTOM", 0, -4)

local function Bar(side, y, height, r, g, b)
	local bar = CreateFrame("StatusBar", nil, window)
	bar:SetWidth(172)
	bar:SetHeight(height)
	bar:SetPoint(side == 1 and "TOPLEFT" or "TOPRIGHT", window, side == 1 and "TOPLEFT" or "TOPRIGHT", side == 1 and 14 or -14, y)
	bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
	bar:SetStatusBarColor(r, g, b)
	bar:SetMinMaxValues(0, 100)
	local back = bar:CreateTexture(nil, "BACKGROUND")
	back:SetAllPoints()
	back:SetTexture(0, 0, 0, 0.6)
	return bar
end

local sides = {}
for side = 1, 2 do
	local s = {}
	s.name = window:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
	s.name:SetWidth(172)
	s.name:SetHeight(14)
	s.name:SetJustifyH(side == 1 and "LEFT" or "RIGHT")
	s.name:SetPoint(side == 1 and "TOPLEFT" or "TOPRIGHT", window, side == 1 and "TOPLEFT" or "TOPRIGHT", side == 1 and 14 or -14, -28)
	s.health = Bar(side, -45, 16, 0.2, 0.75, 0.2)
	s.healthText = s.health:CreateFontString(nil, "OVERLAY", "TextStatusBarText")
	s.healthText:SetPoint("CENTER")
	s.energy = Bar(side, -64, 9, 0.95, 0.8, 0.2)
	-- What it was just hit for, rising out of its health bar.
	s.hit = window:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
	s.hit:Hide()
	sides[side] = s
end

local buttons = {}
for number = 1, 3 do
	local b = CreateFrame("Button", "CenturionPetBattleMove" .. number, window)
	b:SetWidth(40)
	b:SetHeight(40)
	b:SetPoint("BOTTOM", window, "BOTTOM", (number - 2) * 110, 26)
	b.icon = b:CreateTexture(nil, "ARTWORK")
	b.icon:SetAllPoints()
	b:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
	b.chosen = b:CreateTexture(nil, "OVERLAY")
	b.chosen:SetTexture("Interface\\Buttons\\CheckButtonHilight")
	b.chosen:SetBlendMode("ADD")
	b.chosen:SetAllPoints()
	b.chosen:Hide()
	b.key = b:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall")
	b.key:SetPoint("TOPRIGHT", b, "TOPRIGHT", -2, -2)
	b.key:SetText(number)
	b.label = b:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
	b.label:SetPoint("TOP", b, "BOTTOM", 0, -3)
	b:SetScript("OnClick", function()
		if bout.stage == FIGHT and bout.yours > 0 then
			bout.order = number
			Send("MOVE:" .. number)
			for i, other in ipairs(buttons) do
				if i == number then other.chosen:Show() else other.chosen:Hide() end
			end
		end
	end)
	b:SetScript("OnEnter", function(self)
		local move = MOVES[bout.near][number]
		GameTooltip:SetOwner(self, "ANCHOR_TOP")
		GameTooltip:AddLine(move[1], 1, 0.82, 0)
		GameTooltip:AddLine(move[2] .. " energy", 1, 1, 1)
		GameTooltip:AddLine(move[4], 1, 1, 1, true)
		GameTooltip:Show()
	end)
	b:SetScript("OnLeave", function() GameTooltip:Hide() end)
	buttons[number] = b
end

-- The keys 1, 2 and 3 call the moves for as long as the fight lasts.
local function HoldKeys(hold)
	if InCombatLockdown() or bout.held == hold then
		return
	end
	bout.held = hold
	ClearOverrideBindings(window)
	if hold then
		for number = 1, 3 do
			SetOverrideBindingClick(window, true, tostring(number), "CenturionPetBattleMove" .. number)
		end
	end
end

local function DrawMoves()
	for number, b in ipairs(buttons) do
		local move = MOVES[bout.near][number]
		if bout.yours > 0 and bout.stage ~= OVER then
			b.icon:SetTexture("Interface\\Icons\\" .. move[3])
			b.label:SetText(("%s |cffffd100%d|r"):format(move[1], move[2]))
			b:Show()
		else
			b:Hide()
		end
	end
	under:SetText(bout.stage == FIGHT and (bout.near == 1 and "Power counts" or "Fly counts") or "")
	if bout.stage == FIGHT then
		middle:SetText(bout.near == 1 and "Near" or "Far")
	end
end

local function DrawRing()
	if bout.stage == 0 then
		HoldKeys(false)
		window:Hide()
		return
	end
	window:SetHeight(bout.yours > 0 and bout.stage ~= OVER and 154 or 84)
	title:SetText(bout.what)
	for side, s in ipairs(sides) do
		s.name:SetText(bout.names[side] ~= "" and bout.names[side] or "...")
		if side == bout.yours then s.name:SetTextColor(0.4, 1, 0.4) else s.name:SetTextColor(1, 1, 1) end
	end
	if bout.stage < FIGHT then
		for side, s in ipairs(sides) do
			s.health:SetValue(100)
			s.healthText:SetText("")
			s.energy:SetValue(30)
		end
	end
	DrawMoves()
	HoldKeys(bout.stage == FIGHT and bout.yours > 0)
	window:Show()
end

local handlers = {}

function handlers.INVITE(payload)
	local garden, host = payload:match("^(%d+)%^(.+)$")
	if garden then
		local dialog = StaticPopup_Show("CENTURION_PETGARDEN_INVITE", host)
		if dialog then
			dialog.data = garden
		end
	end
end

function handlers.RING(payload)
	local stage, yours, first, second, what, seconds, rate1, rate2 = payload:match("^(%d)%^(%d)%^([^^]*)%^([^^]*)%^([^^]*)%^(%d+)%^([%d.]+)%^([%d.]+)$")
	if not stage then
		return
	end
	bout.stage, bout.yours, bout.names, bout.what = tonumber(stage), tonumber(yours), { first, second }, what
	bout.rate[1], bout.rate[2] = tonumber(rate1), tonumber(rate2)
	bout.ends = GetTime() + tonumber(seconds)
	if bout.stage < FIGHT then
		bout.near, bout.order = 0, nil
		for _, b in ipairs(buttons) do b.chosen:Hide() end
	end
	DrawRing()
end

function handlers.STAT(payload)
	local near, h1, m1, e1, h2, m2, e2 = payload:match("^(%d)%^(%d+)%^(%d+)%^(%d+)%^(%d+)%^(%d+)%^(%d+)$")
	if not near or bout.stage == 0 then
		return
	end
	bout.near = tonumber(near)
	for side, v in ipairs({ { h1, m1, e1 }, { h2, m2, e2 } }) do
		local health, most = tonumber(v[1]), tonumber(v[2])
		local s, share = sides[side], health / math.max(1, most)
		s.health:SetMinMaxValues(0, most)
		s.health:SetValue(health)
		s.health:SetStatusBarColor(share > 0.5 and 2 * (1 - share) or 1, share > 0.5 and 0.8 or 1.6 * share, 0.1)
		s.healthText:SetText(health .. " / " .. most)
		bout.energy[side] = tonumber(v[3])
	end
	DrawMoves()
end

function handlers.HIT(payload)
	local striker, move, damage = payload:match("^(%d)%^([^^]+)%^(%-?%d+)$")
	striker, damage = tonumber(striker), tonumber(damage)
	if not striker or bout.stage == 0 then
		return
	end
	-- Our own order is done when the pet has made that very move.
	if striker == bout.yours then
		bout.order = nil
		for _, b in ipairs(buttons) do b.chosen:Hide() end
	end
	if damage < 0 then
		return
	end
	local s = sides[3 - striker]
	s.hit:SetText(damage > 0 and ("%s -%d"):format(move, damage) or "Dodged!")
	if damage > 0 then s.hit:SetTextColor(1, 0.35, 0.25) else s.hit:SetTextColor(0.6, 0.85, 1) end
	s.hitAt = GetTime()
	s.hit:Show()
end

function handlers.END(payload)
	local winner = tonumber(payload)
	bout.stage = OVER
	DrawRing()
	middle:SetText(bout.yours == 0 and "Over!" or winner == bout.yours and "|cff40ff40You win!|r" or "|cffff8040You lose|r")
	under:SetText("")
end

window:SetScript("OnUpdate", function(self, elapsed)
	local now = GetTime()
	if bout.stage == WAITING or bout.stage == READY then
		local left = math.max(0, math.ceil(bout.ends - now))
		middle:SetText(left > 0 and left or "...")
		under:SetText(bout.stage == WAITING and "Waiting for another pet" or "Get ready")
	end
	for side, s in ipairs(sides) do
		-- The energy runs on between two reports.
		if bout.stage == FIGHT then
			bout.energy[side] = math.min(100, bout.energy[side] + bout.rate[side] * elapsed)
			s.energy:SetValue(bout.energy[side])
		end
		if s.hitAt then
			local age = now - s.hitAt
			if age > 1.4 then
				s.hitAt = nil
				s.hit:Hide()
			else
				s.hit:ClearAllPoints()
				s.hit:SetPoint("BOTTOM", s.health, "TOP", 0, 18 + 26 * age)
				s.hit:SetAlpha(math.min(1, 2 * (1.4 - age)))
			end
		end
	end
	if bout.stage == FIGHT and bout.yours > 0 then
		for number, b in ipairs(buttons) do
			local enough = bout.energy[bout.yours] >= MOVES[bout.near][number][2]
			b.icon:SetVertexColor(enough and 1 or 0.4, enough and 1 or 0.4, enough and 1 or 0.4)
		end
	end
end)

local driver = CreateFrame("Frame")
driver:RegisterEvent("CHAT_MSG_ADDON")
driver:RegisterEvent("PLAYER_ENTERING_WORLD")
driver:RegisterEvent("GOSSIP_SHOW")
driver:SetScript("OnEvent", function(self, event, prefix, message)
	if event == "PLAYER_ENTERING_WORLD" then
		-- Whatever was going on, it was in the garden that has just been left.
		bout.stage = 0
		DrawRing()
	elseif event == "GOSSIP_SHOW" then
		-- The box for a name says "Enter Code" everywhere else.
		StaticPopupDialogs["GOSSIP_ENTER_CODE"].text = GetRealZoneText() == "Pet Garden" and "Who may come and visit?" or ENTER_CODE
	elseif prefix == "CCGAME" and type(message) == "string" then
		local tag, payload = message:match("^PETG:(%u+):(.*)$")
		if tag and handlers[tag] then
			handlers[tag](payload)
		end
	end
end)
