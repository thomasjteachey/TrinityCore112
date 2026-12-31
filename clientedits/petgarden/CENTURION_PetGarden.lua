-- CENTURION_PetGarden: the Pet Garden's windows: battles in the ring, invitations, the
-- addon shrine and what a pet brings from an expedition.
--
-- The garden itself is played in the world, by talking to the pets
-- (scripts/Custom/pet_garden.cpp). These need more than a menu.
--
--   receives  CCGAME     PETG:INVITE:<garden>^<host>
--                        PETG:RING:<stage>^<yours>^<name 1>^<name 2>^<what>^<seconds>^<energy a second 1>^<2>
--                             stage 0 nothing, 1 waiting for another pet, 2 about to start, 3 fighting, 4 over;
--                             yours 1, 2, or 0 for a spectator
--                        PETG:STAT:<near 1|0>^<health 1>^<of>^<energy 1>^<health 2>^<of>^<energy 2>
--                        PETG:HIT:<who struck 1|2>^<move>^<damage, 0 dodged, -1 a step>
--                        PETG:END:<winner 1|2>
--                        PETG:WOKE:<addon>^<name>^<kind>^<creature>^<rarity 0-2>    a pet of the shrine that is mine already
--                        PETG:SHRINE:<how many it wakes today>         shows the shrine's window, after the WOKE lines
--                        PETG:WAKES:<addon>^<name>^<kind>^<creature>^<rarity>^<glow>^<first woken by, empty: me>^<how many more today>
--                        PETG:CARD:<name>^<creature>^<place>^<day 1-3>^<story>^<what it brings>
--   sends     CCGAMEREQ  PETG:MOVE:<1 quick|2 strong|3 closer or further> | PETG:ACCEPT:<garden> | PETG:WAKE:<addon>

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

------------------------------------------------------------------
-- windows of the garden
------------------------------------------------------------------
local garden = CreateFrame("Frame")	-- what the garden's other module (the games) shares with this one
CenturionPetGarden = garden
garden.Send, garden.handlers = Send, handlers

function garden.Window(name, width, height, caption)
	local w = CreateFrame("Frame", name, UIParent)
	w:SetWidth(width)
	w:SetHeight(height)
	w:SetPoint("CENTER", UIParent, "CENTER", 0, 40)
	w:SetFrameStrata("HIGH")
	w:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
		edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border", tile = true, tileSize = 16, edgeSize = 16,
		insets = { left = 4, right = 4, top = 4, bottom = 4 } })
	w:SetBackdropColor(0.05, 0.07, 0.05, 0.94)
	w:SetBackdropBorderColor(0.6, 0.5, 0.3, 1)
	-- The tooltip's ground lets half of the world through.
	local solid = w:CreateTexture(nil, "BACKGROUND")
	solid:SetPoint("TOPLEFT", w, "TOPLEFT", 4, -4)
	solid:SetPoint("BOTTOMRIGHT", w, "BOTTOMRIGHT", -4, 4)
	solid:SetTexture(0.03, 0.05, 0.03, 0.7)
	w:SetClampedToScreen(true)
	w:SetMovable(true)
	w:EnableMouse(true)
	w:RegisterForDrag("LeftButton")
	w:SetScript("OnDragStart", w.StartMoving)
	w:SetScript("OnDragStop", w.StopMovingOrSizing)
	w.caption = w:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
	w.caption:SetPoint("TOP", w, "TOP", 0, -12)
	-- Never into the button beside it.
	function w:SetCaption(text)
		self.caption:SetFontObject(GameFontNormalLarge)
		self.caption:SetText(text)
		if self.caption:GetStringWidth() > width - 70 then self.caption:SetFontObject(GameFontNormal) end
	end
	w:SetCaption(caption)
	w.close = CreateFrame("Button", nil, w, "UIPanelCloseButton")
	w.close:SetPoint("TOPRIGHT", w, "TOPRIGHT", 2, 2)
	w:Hide()
	tinsert(UISpecialFrames, name)
	return w
end

-- A pet to look at. The client may have to ask for the creature first, so it is set a few times.
function garden.Picture(parent, width, height)
	local model = CreateFrame("PlayerModel", nil, parent)
	model:SetWidth(width)
	model:SetHeight(height)
	model.turn = 0.5
	function model:ShowPet(creature)
		self.creature, self.tries, self.wait = tonumber(creature), 4, 0
		self:Show()
	end
	model:SetScript("OnUpdate", function(self, elapsed)
		if self.tries and self.tries > 0 and self.creature then
			self.wait = self.wait - elapsed
			if self.wait <= 0 then
				self.tries, self.wait = self.tries - 1, 0.4
				self:SetCreature(self.creature)
			end
		end
		self.turn = self.turn + 0.5 * elapsed
		self:SetFacing(self.turn)
	end)
	model:Hide()
	return model
end

------------------------------------------------------------------
-- the addon shrine
------------------------------------------------------------------
local ROWS, ROW_HEIGHT = 11, 22

-- Those that are part of the game: everybody can wake these.
local PARTS = {
	{ "Blizzard_AuctionUI", "Auction House" }, { "Blizzard_BarbershopUI", "Barbershop" }, { "Blizzard_BattlefieldMinimap", "Zone Map" },
	{ "Blizzard_Calendar", "Calendar" }, { "Blizzard_CombatLog", "Combat Log" }, { "Blizzard_CombatText", "Floating Combat Text" },
	{ "Blizzard_GlyphUI", "Glyphs" }, { "Blizzard_GuildBankUI", "Guild Bank" }, { "Blizzard_InspectUI", "Inspect" },
	{ "Blizzard_ItemSocketingUI", "Gem Sockets" }, { "Blizzard_MacroUI", "Macros" }, { "Blizzard_RaidUI", "Raid" },
	{ "Blizzard_TalentUI", "Talents" }, { "Blizzard_TimeManager", "Clock" }, { "Blizzard_TradeSkillUI", "Professions" }, { "Blizzard_TrainerUI", "Trainers" },
}

local shrine = garden.Window("CenturionAddonShrine", 420, 430, "Addon Shrine")
shrine.woke, shrine.left, shrine.list = {}, 0, {}

local about = shrine:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
about:SetPoint("TOP", shrine, "TOP", 0, -34)
about:SetWidth(380)
about:SetText("In every addon sleeps a pet that is found nowhere else: rare, epic or legendary. Click one to wake it. Everybody who has the addon has the same pet.")

local scroll = CreateFrame("ScrollFrame", "CenturionAddonShrineScroll", shrine, "FauxScrollFrameTemplate")
scroll:SetPoint("TOPLEFT", shrine, "TOPLEFT", 14, -66)
scroll:SetWidth(368)
scroll:SetHeight(ROWS * ROW_HEIGHT)

local picture = garden.Picture(shrine, 84, 84)
picture:SetPoint("BOTTOMLEFT", shrine, "BOTTOMLEFT", 14, 14)
local news = shrine:CreateFontString(nil, "OVERLAY", "GameFontNormal")
news:SetPoint("TOPLEFT", shrine, "BOTTOMLEFT", 108, 96)
news:SetWidth(298)
news:SetHeight(50)
news:SetJustifyH("LEFT")
news:SetJustifyV("TOP")
local left = shrine:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
left:SetPoint("BOTTOMLEFT", shrine, "BOTTOMLEFT", 108, 18)

local rows = {}

local function Article(word)
	return (word:find("^[AEIOUaeiou]") and "an " or "a ") .. word
end

-- Each addon has a pet of its own that nothing else gives out.
local RARITIES = { [0] = { "rare", 0.25, 0.65, 1 }, { "epic", 0.75, 0.4, 1 }, { "legendary", 1, 0.55, 0.1 } }

local function Colored(pet)
	local rarity = RARITIES[pet.rarity]
	return ("|cff%02x%02x%02x%s|r"):format(rarity[2] * 255, rarity[3] * 255, rarity[4] * 255, pet.kind)
end

local function DrawShrine()
	local first = FauxScrollFrame_GetOffset(scroll)
	FauxScrollFrame_Update(scroll, #shrine.list, ROWS, ROW_HEIGHT)
	for i, row in ipairs(rows) do
		local entry = shrine.list[first + i]
		row.entry = entry
		if not entry then
			row:Hide()
		elseif not entry.addon then
			row.name:SetWidth(350)
			row.name:SetText(entry.title)
			row.name:SetTextColor(1, 0.82, 0)
			row.state:SetText("")
			row:EnableMouse(false)
			row:Show()
		else
			local pet = shrine.woke[entry.addon:lower()]
			row.name:SetWidth(200)
			row.name:SetText("   " .. entry.title)
			if pet then
				row.name:SetTextColor(0.6, 1, 0.6)
				row.state:SetText(Colored(pet))
			else
				row.name:SetTextColor(1, 1, 1)
				row.state:SetText(shrine.asked == entry.addon and "wakes..." or "asleep")
				row.state:SetTextColor(0.6, 0.6, 0.6)
			end
			row:EnableMouse(true)
			row:Show()
		end
	end
	left:SetText(shrine.left == 1 and "You can wake one addon today." or shrine.left > 0 and ("You can wake %d addons today."):format(shrine.left) or "The shrine is quiet for today. Come again tomorrow.")
end

for i = 1, ROWS do
	local row = CreateFrame("Button", "CenturionAddonShrineRow" .. i, shrine)
	row:SetWidth(368)
	row:SetHeight(ROW_HEIGHT)
	row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(i - 1) * ROW_HEIGHT)
	row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
	row.name = row:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
	row.name:SetPoint("LEFT", row, "LEFT", 4, 0)
	row.name:SetWidth(180)
	row.name:SetHeight(ROW_HEIGHT)
	row.name:SetJustifyH("LEFT")
	row.state = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
	row.state:SetPoint("RIGHT", row, "RIGHT", -6, 0)
	row.state:SetWidth(156)
	row.state:SetHeight(ROW_HEIGHT)
	row.state:SetJustifyH("RIGHT")
	row:SetScript("OnClick", function(self)
		local entry = self.entry
		local pet = shrine.woke[entry.addon:lower()]
		if pet then
			picture:ShowPet(pet.creature)
			news:SetText(("|cffffffff%s|r is %s, %s pet, awake and yours."):format(pet.name, Colored(pet), Article(RARITIES[pet.rarity][1])))
		elseif shrine.left > 0 and not shrine.asked then
			shrine.asked = entry.addon
			PlaySound("igMainMenuOptionCheckBoxOn")
			Send("WAKE:" .. entry.addon)
		end
		DrawShrine()
	end)
	rows[i] = row
end
scroll:SetScript("OnVerticalScroll", function(self, offset) FauxScrollFrame_OnVerticalScroll(self, offset, ROW_HEIGHT, DrawShrine) end)

local function Plain(text)
	return (text:gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", ""):gsub("|T.-|t", ""):gsub("^%s+", ""))
end

local function ListAddons()
	local mine = {}
	for i = 1, GetNumAddOns() do
		local name, label = GetAddOnInfo(i)
		if name and not name:find("^Blizzard_") and #name <= 64 and not name:find("[|%^]") then
			label = label and Plain(label) or name
			mine[#mine + 1] = { addon = name, title = label ~= "" and label or name }
		end
	end
	table.sort(mine, function(a, b) return a.title:lower() < b.title:lower() end)
	local list = {}
	if #mine > 0 then
		list[1] = { title = "Your addons" }
		for _, entry in ipairs(mine) do list[#list + 1] = entry end
	end
	list[#list + 1] = { title = "Parts of the game, which everybody has" }
	for _, part in ipairs(PARTS) do list[#list + 1] = { addon = part[1], title = part[2] } end
	shrine.list = list
end

function handlers.WOKE(payload)
	local addon, name, kind, creature, rarity = payload:match("^([^^]+)%^([^^]+)%^([^^]+)%^(%d+)%^([012])$")
	if addon then
		shrine.woke[addon:lower()] = { name = name, kind = kind, creature = creature, rarity = tonumber(rarity) }
	end
end

function handlers.SHRINE(payload)
	shrine.left, shrine.asked = tonumber(payload) or 0, nil
	ListAddons()
	if not shrine:IsShown() then
		news:SetText("")
		picture:Hide()
		PlaySound("igQuestLogOpen")
		shrine:Show()
	end
	DrawShrine()
end

function handlers.WAKES(payload)
	local addon, name, kind, creature, rarity, glow, finder, more = payload:match("^([^^]+)%^([^^]+)%^([^^]+)%^(%d+)%^([012])%^([^^]*)%^([^^]*)%^(%d+)$")
	if not addon then
		return
	end
	local pet = { name = name, kind = kind, creature = creature, rarity = tonumber(rarity) }
	shrine.woke[addon:lower()] = pet
	shrine.left, shrine.asked = tonumber(more), nil
	picture:ShowPet(creature)
	news:SetText(("|cffffffff%s|r wakes! It is %s, %s pet%s.\n%s"):format(name, Colored(pet), Article(RARITIES[pet.rarity][1]), glow ~= "" and " with " .. Article(glow) .. " glow" or "",
		finder == "" and "|cff40ff40You are the first one ever to wake it.|r" or finder .. " was the first one to wake it."))
	PlaySound("LEVELUPSOUND")
	DrawShrine()
end

------------------------------------------------------------------
-- back from an expedition
------------------------------------------------------------------
-- A piece of a map to each place: file, and how it is coloured.
local PLACES = {
	{ "the coral shore", "Interface\\WorldMap\\Tanaris\\Tanaris7" },
	{ "the jungle hills", "Interface\\WorldMap\\Stranglethorn\\Stranglethorn6" },
	{ "the cloud isles", "Interface\\WorldMap\\Netherstorm\\Netherstorm6" },
}
local DAYS = { "It was not its best day.", "It had a good time.", "What a day!" }

local card = garden.Window("CenturionPetCard", 380, 210, "")
card:SetPoint("CENTER", UIParent, "CENTER", 0, 120)
card.queue = {}
local ground = card:CreateTexture(nil, "BORDER")
ground:SetPoint("TOPLEFT", card, "TOPLEFT", 5, -5)
ground:SetPoint("BOTTOMRIGHT", card, "BOTTOMRIGHT", -5, 5)
ground:SetTexCoord(0, 1, 0.2, 0.75)
ground:SetVertexColor(0.55, 0.55, 0.55)
local traveller = garden.Picture(card, 120, 130)
traveller:SetPoint("LEFT", card, "LEFT", 10, -4)
local tale = card:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
tale:SetPoint("TOPLEFT", card, "TOPLEFT", 136, -42)
tale:SetWidth(230)
tale:SetHeight(66)
tale:SetJustifyH("LEFT")
tale:SetJustifyV("TOP")
local brings = card:CreateFontString(nil, "OVERLAY", "GameFontNormal")
brings:SetPoint("TOPLEFT", tale, "BOTTOMLEFT", 0, -4)
brings:SetWidth(230)
brings:SetHeight(48)
brings:SetJustifyH("LEFT")
brings:SetJustifyV("TOP")
local welcome = CreateFrame("Button", "CenturionPetCardWelcome", card, "UIPanelButtonTemplate")
welcome:SetWidth(130)
welcome:SetHeight(22)
welcome:SetPoint("BOTTOM", card, "BOTTOM", 60, 12)
welcome:SetText("Welcome back!")
welcome:SetScript("OnClick", function() card:Hide() end)

local function NextCard()
	local c = not card:IsShown() and table.remove(card.queue, 1)
	if not c then
		return
	end
	local place = PLACES[c.place] or PLACES[1]
	card:SetCaption(("%s is back from %s"):format(c.name, place[1]))
	ground:SetTexture(place[2])
	tale:SetText(c.story .. " " .. (DAYS[c.day] or ""))
	brings:SetText("It brings you " .. c.brings .. ".")
	traveller:ShowPet(c.creature)
	PlaySound("igQuestListComplete")
	card:Show()
end
card:SetScript("OnHide", function() garden.later = GetTime() + 0.3 end)

function handlers.CARD(payload)
	local name, creature, place, day, story, list = payload:match("^([^^]+)%^(%d+)%^(%d+)%^(%d+)%^([^^]+)%^([^^]+)$")
	if name then
		tinsert(card.queue, { name = name, creature = creature, place = tonumber(place), day = tonumber(day), story = story, brings = list })
		garden.later = garden.later or GetTime()
	end
end

garden:SetScript("OnUpdate", function(self)
	if self.later and GetTime() >= self.later then
		self.later = nil
		NextCard()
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
		shrine:Hide()
		wipe(shrine.woke)
	elseif event == "GOSSIP_SHOW" then
		-- The box for a name says "Enter Code" everywhere else.
		StaticPopupDialogs["GOSSIP_ENTER_CODE"].text = GetRealZoneText() ~= "Pet Garden" and ENTER_CODE or
			UnitName("npc") == "Poppy Thistlewick" and "Who may come and visit?" or "What shall its name be?\n|cffb0b0b0Leave it empty to take the name away.|r"
	elseif prefix == "CCGAME" and type(message) == "string" then
		local tag, payload = message:match("^PETG:(%u+):(.*)$")
		if tag and handlers[tag] then
			handlers[tag](payload)
		end
	end
end)
