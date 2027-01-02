-- CENTURION_PetGardenControl: mind control in the Pet Garden. Pick a pet, several or a
-- group of one's own, and send them somewhere with a click on the ground, or have them
-- follow, stay, or do as they like again.
--
-- Who can be led, and where to, is the server's business (scripts/Custom/pet_garden.cpp).
--
--   receives  CCGAME     PETG:CONTROL:<pet, or 0>      open the window, with this one picked
--                        PETG:PETS:0                   the list begins
--                        PETG:MY:<pet>^<spawn number>^<creature>^<stage 0-3>^<name>^<kind>
--                        PETG:SET:<group>^<1 first line|0 more>^<name>^<pet>,<pet>..
--                        PETG:LISTED:0                 and is complete
--   sends     CCGAMEREQ  PETG:MINE:<1 open|0 closed>
--                        PETG:PICK:<1 these only|0 these too>^<pet>,<pet>..    before an order, if others are picked than before
--                        PETG:SEND:<x>^<y> | PETG:FOLLOW:0 | PETG:STAY:0 | PETG:FREE:0
--                        PETG:GROUP:<number>^<name>    those picked are a group from now on
--                        PETG:UNGROUP:<number>

local garden = CenturionPetGarden
local Send, handlers = garden.Send, garden.handlers

local ROWS, ROW_HEIGHT, GROUPS, GROUP_ROWS, A_LINE = 13, 20, 12, 12, 20
local STAGES = { [0] = "", "big", "huge", "giant" }

-- pets and groups are what the server told; picked is pet = true; told is what it knows of that.
local control = { pets = {}, byKey = {}, bySpawn = {}, groups = {}, picked = {}, told = nil, shown = {} }
garden.control = control

local window = garden.Window("CenturionPetControl", 470, 436, "Mind Control")
window:ClearAllPoints()
window:SetPoint("LEFT", UIParent, "LEFT", 30, 30)

local hint = window:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
hint:SetPoint("TOP", window, "TOP", 0, -32)
hint:SetWidth(430)

local search = CreateFrame("EditBox", "CenturionPetControlSearch", window, "InputBoxTemplate")
search:SetWidth(150)
search:SetHeight(20)
search:SetPoint("TOPLEFT", window, "TOPLEFT", 22, -62)
search:SetAutoFocus(false)
search:SetMaxLetters(24)
local empty = search:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
empty:SetPoint("LEFT", search, "LEFT", 2, 0)
empty:SetText("Search: snake, big, Rex")

local scroll = CreateFrame("ScrollFrame", "CenturionPetControlScroll", window, "FauxScrollFrameTemplate")
scroll:SetPoint("TOPLEFT", window, "TOPLEFT", 14, -88)
scroll:SetWidth(258)
scroll:SetHeight(ROWS * ROW_HEIGHT)

local count = window:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
count:SetPoint("TOPLEFT", scroll, "BOTTOMLEFT", 4, -6)
count:SetWidth(270)
count:SetJustifyH("LEFT")

local function Button(name, text, width, parent)
	local b = CreateFrame("Button", "CenturionPetControl" .. name, parent or window, "UIPanelButtonTemplate")
	b:SetWidth(width)
	b:SetHeight(22)
	b:SetText(text)
	return b
end

local function Explain(frame, head, text)
	frame:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_TOP")
		GameTooltip:AddLine(head, 1, 0.82, 0)
		GameTooltip:AddLine(text, 1, 1, 1, true)
		GameTooltip:Show()
	end)
	frame:SetScript("OnLeave", function() GameTooltip:Hide() end)
end

-- How many of those picked are out. Who was sent home stays picked, for when it is back.
local function Picked()
	local n, one = 0, nil
	for _, pet in ipairs(control.pets) do
		if control.picked[pet.key] then
			n, one = n + 1, pet
		end
	end
	return n, one
end

local rows, groupRows, orders = {}, {}, {}

local function Matches(pet, text)
	return text == "" or (pet.name .. " " .. pet.kind .. " " .. STAGES[pet.stage]):lower():find(text, 1, true) ~= nil
end

local function Filter()
	local text = search:GetText():lower():gsub("^%s+", ""):gsub("%s+$", "")
	wipe(control.shown)
	for _, pet in ipairs(control.pets) do
		if Matches(pet, text) then
			control.shown[#control.shown + 1] = pet
		end
	end
end

-- The group that has just the pets that are picked.
local function IsPicked(group)
	local n = 0
	for _ in pairs(control.picked) do n = n + 1 end
	if n ~= #group.pets or n == 0 then
		return false
	end
	for _, key in ipairs(group.pets) do
		if not control.picked[key] then return false end
	end
	return true
end

local function Draw()
	local first = FauxScrollFrame_GetOffset(scroll)
	FauxScrollFrame_Update(scroll, #control.shown, ROWS, ROW_HEIGHT)
	for i, row in ipairs(rows) do
		local pet = control.shown[first + i]
		row.pet = pet
		if pet then
			local picked = control.picked[pet.key]
			row.check:SetAlpha(picked and 1 or 0)
			row.name:SetText(pet.name)
			if picked then row.name:SetTextColor(0.5, 1, 0.5) else row.name:SetTextColor(1, 1, 1) end
			local kind = pet.kind ~= pet.name and pet.kind or ""
			row.name:SetWidth(kind == "" and pet.stage == 0 and 232 or 122)
			row.state:SetText(pet.stage > 0 and ("|cffffd100%s|r %s"):format(STAGES[pet.stage], kind) or kind)
			row:Show()
		else
			row:Hide()
		end
	end

	local n, one = Picked()
	count:SetText(#control.pets == 0 and "None of your pets is out." or n == 0 and ("%d pets, nobody picked"):format(#control.pets)
		or n == 1 and ("|cff80ff80%s|r is picked"):format(one.name) or ("|cff80ff80%d|r of %d pets are picked"):format(n, #control.pets))
	hint:SetText(control.aiming and "|cff80ff80Click the ground where they should go.|r  Escape: done"
		or "Click pets in the list or in the garden. With Shift, one more or one less.")
	for _, b in ipairs(orders) do
		if n > 0 then b:Enable() else b:Disable() end
	end
	control.send:SetText(control.aiming and "Stop sending" or "Send...")

	local free
	for number = 1, GROUPS do
		if not control.groups[number] then free = free or number end
	end
	control.free = free
	if n > 0 and free then control.save:Enable() else control.save:Disable() end

	local i = 0
	for number = 1, GROUPS do
		local group = control.groups[number]
		if group then
			i = i + 1
			local row = groupRows[i]
			row.number = number
			row.name:SetText(("%s |cffb0b0b0(%d)|r"):format(group.name, #group.pets))
			if IsPicked(group) then row.name:SetTextColor(0.5, 1, 0.5) else row.name:SetTextColor(1, 1, 1) end
			row:Show()
		end
	end
	for rest = i + 1, GROUP_ROWS do groupRows[rest]:Hide() end
	if i == 0 then control.none:Show() else control.none:Hide() end
end
control.Draw = Draw

-- The server knows who is picked from the last order on. It is told when that is different now.
local function Tell()
	local keys = {}
	for key in pairs(control.picked) do keys[#keys + 1] = key end
	table.sort(keys)
	local all = table.concat(keys, ",")
	if all == control.told then
		return
	end
	control.told = all
	for from = 1, math.max(1, #keys), A_LINE do
		Send(("PICK:%d^%s"):format(from == 1 and 1 or 0, table.concat(keys, ",", from, math.min(#keys, from + A_LINE - 1))))
	end
end

local function Aim(on)
	on = on and CenturionGroundOrder ~= nil and Picked() > 0
	if control.aiming or on then
		CenturionGroundOrder(on and true or false)
	end
	control.aiming = on
	Draw()
end
control.Aim = Aim

function control.Order(what)
	if Picked() == 0 then
		return
	end
	Tell()
	Send(what)
	PlaySound("igMainMenuOptionCheckBoxOn")
end

-- keys: a list. more: with those picked already; a single one that is picked already is dropped then.
function control.Pick(keys, more)
	if not more then
		wipe(control.picked)
	end
	if more and #keys == 1 and control.picked[keys[1]] then
		control.picked[keys[1]] = nil
	else
		for _, key in ipairs(keys) do control.picked[key] = true end
	end
	if control.aiming and Picked() == 0 then
		Aim(false)
	end
	Draw()
end

for i = 1, ROWS do
	local row = CreateFrame("Button", "CenturionPetControlRow" .. i, window)
	row:SetWidth(258)
	row:SetHeight(ROW_HEIGHT)
	row:SetPoint("TOPLEFT", scroll, "TOPLEFT", 0, -(i - 1) * ROW_HEIGHT)
	row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
	row.check = row:CreateTexture(nil, "ARTWORK")
	row.check:SetTexture("Interface\\Buttons\\UI-CheckBox-Check")
	row.check:SetWidth(18)
	row.check:SetHeight(18)
	row.check:SetPoint("LEFT", row, "LEFT", 0, 0)
	row.name = row:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
	row.name:SetPoint("LEFT", row, "LEFT", 20, 0)
	row.name:SetWidth(122)
	row.name:SetHeight(ROW_HEIGHT)
	row.name:SetJustifyH("LEFT")
	row.state = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
	row.state:SetPoint("RIGHT", row, "RIGHT", -4, 0)
	row.state:SetWidth(110)
	row.state:SetHeight(ROW_HEIGHT)
	row.state:SetJustifyH("RIGHT")
	row.state:SetTextColor(0.7, 0.7, 0.7)
	row:SetScript("OnClick", function(self)
		control.Pick({ self.pet.key }, IsShiftKeyDown() or IsControlKeyDown())
		PlaySound("igMainMenuOptionCheckBoxOn")
	end)
	rows[i] = row
end
scroll:SetScript("OnVerticalScroll", function(self, offset) FauxScrollFrame_OnVerticalScroll(self, offset, ROW_HEIGHT, Draw) end)

search:SetScript("OnTextChanged", function(self)
	if self:GetText() == "" then empty:Show() else empty:Hide() end
	scroll:SetVerticalScroll(0)
	FauxScrollFrame_SetOffset(scroll, 0)
	Filter()
	Draw()
end)
search:SetScript("OnEscapePressed", function(self) self:SetText("") self:ClearFocus() end)
search:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)

local all = Button("All", "All of these", 92)
all:SetPoint("LEFT", search, "RIGHT", 8, 0)
all:SetScript("OnClick", function()
	local keys = {}
	for _, pet in ipairs(control.shown) do keys[#keys + 1] = pet.key end
	control.Pick(keys, IsShiftKeyDown() and #keys > 1)
	PlaySound("igMainMenuOptionCheckBoxOn")
end)
Explain(all, "All of these", "Picks every pet that the search finds. Without a search: all that are out.")

-- orders
control.send = Button("Send", "Send...", 104)
control.send:SetPoint("BOTTOMLEFT", window, "BOTTOMLEFT", 14, 14)
control.send:SetScript("OnClick", function() Aim(not control.aiming) end)
Explain(control.send, "Send", "Click the ground where they should go, as often as you like. They go in ranks, arrive together and wait there.")
local follow = Button("Follow", "Follow me", 104)
follow:SetPoint("LEFT", control.send, "RIGHT", 6, 0)
follow:SetScript("OnClick", function() Aim(false) control.Order("FOLLOW:0") end)
Explain(follow, "Follow me", "They march behind you wherever you go in the garden.")
local stay = Button("Stay", "Stay", 104)
stay:SetPoint("LEFT", follow, "RIGHT", 6, 0)
stay:SetScript("OnClick", function() Aim(false) control.Order("STAY:0") end)
Explain(stay, "Stay", "They stop where they are and wait.")
local roam = Button("Free", "Set free", 104)
roam:SetPoint("LEFT", stay, "RIGHT", 6, 0)
roam:SetScript("OnClick", function() Aim(false) control.Order("FREE:0") end)
Explain(roam, "Set free", "They do as they like again.")
orders[1], orders[2], orders[3], orders[4] = control.send, follow, stay, roam

-- groups
local heading = window:CreateFontString(nil, "OVERLAY", "GameFontNormal")
heading:SetPoint("TOPLEFT", window, "TOPLEFT", 306, -66)
heading:SetText("Your groups")
control.none = window:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
control.none:SetPoint("TOPLEFT", heading, "BOTTOMLEFT", 0, -8)
control.none:SetWidth(145)
control.none:SetJustifyH("LEFT")
control.none:SetText("Pick some pets and make them a group: an army of cats, say.")

StaticPopupDialogs["CENTURION_PETGARDEN_GROUP"] = {
	text = "What is this group called?",
	button1 = ACCEPT,
	button2 = CANCEL,
	hasEditBox = 1,
	maxLetters = 24,
	OnShow = function(self) self.editBox:SetText("") self.editBox:SetFocus() end,
	OnAccept = function(self) control.Save(self.editBox:GetText()) end,
	EditBoxOnEnterPressed = function(self)
		control.Save(self:GetText())
		self:GetParent():Hide()
	end,
	EditBoxOnEscapePressed = function(self) self:GetParent():Hide() end,
	timeout = 0,
	whileDead = 1,
	hideOnEscape = 1,
}
StaticPopupDialogs["CENTURION_PETGARDEN_UNGROUP"] = {
	text = "Break up the group %s? The pets stay.",
	button1 = YES,
	button2 = NO,
	OnAccept = function(self, number) Send("UNGROUP:" .. number) end,
	timeout = 0,
	whileDead = 1,
	hideOnEscape = 1,
}

-- A name that is there already: that group has these pets now.
function control.Save(name)
	name = name:gsub("[%^|%c]", ""):gsub("^%s+", ""):gsub("%s+$", "")
	local number = control.free
	for at, group in pairs(control.groups) do
		if group.name:lower() == name:lower() then number = at end
	end
	if name == "" or #name > 24 or not number or Picked() == 0 then
		return
	end
	Tell()
	Send(("GROUP:%d^%s"):format(number, name))
end

for i = 1, GROUP_ROWS do
	local row = CreateFrame("Button", "CenturionPetControlGroup" .. i, window)
	row:SetWidth(146)
	row:SetHeight(ROW_HEIGHT)
	row:SetPoint("TOPLEFT", window, "TOPLEFT", 304, -84 - (i - 1) * ROW_HEIGHT)
	row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
	row.name = row:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
	row.name:SetPoint("LEFT", row, "LEFT", 4, 0)
	row.name:SetWidth(122)
	row.name:SetHeight(ROW_HEIGHT)
	row.name:SetJustifyH("LEFT")
	row:SetScript("OnClick", function(self)
		control.Pick(control.groups[self.number].pets, IsShiftKeyDown() and #control.groups[self.number].pets > 1)
		PlaySound("igMainMenuOptionCheckBoxOn")
	end)
	row.away = CreateFrame("Button", nil, row, "UIPanelCloseButton")
	row.away:SetWidth(20)
	row.away:SetHeight(20)
	row.away:SetPoint("RIGHT", row, "RIGHT", 2, 0)
	row.away:SetScript("OnClick", function()
		local dialog = StaticPopup_Show("CENTURION_PETGARDEN_UNGROUP", control.groups[row.number].name)
		if dialog then dialog.data = row.number end
	end)
	row:Hide()
	groupRows[i] = row
end

control.save = Button("Save", "Make a group...", 146)
control.save:SetPoint("TOPLEFT", window, "TOPLEFT", 304, -88 - GROUP_ROWS * ROW_HEIGHT)
control.save:SetScript("OnClick", function() StaticPopup_Show("CENTURION_PETGARDEN_GROUP") end)
Explain(control.save, "Make a group", "Gives those you have picked a name, so that one click picks them all again.")

window:SetScript("OnShow", function()
	control.told = nil
	Send("MINE:1")
	Filter()
	Draw()
end)
window:SetScript("OnHide", function()
	Aim(false)
	Send("MINE:0")
end)

-- The reticle: a click sends them, and it is there again for the next one.
window:SetScript("OnUpdate", function()
	if not control.aiming then
		return
	end
	local active, x, y = CenturionGroundOrder()
	if x then
		control.Order(("SEND:%.2f^%.2f"):format(x, y))
		CenturionGroundOrder(true)
	elseif not active then
		control.aiming = false
		Draw()
	end
end)

-- A click on one of them in the garden picks it. Its number is the last part of its GUID.
local watch = CreateFrame("Frame")
watch:RegisterEvent("PLAYER_TARGET_CHANGED")
watch:RegisterEvent("PLAYER_ENTERING_WORLD")
watch:SetScript("OnEvent", function(self, event)
	if event == "PLAYER_ENTERING_WORLD" then
		window:Hide()
		wipe(control.picked)
		control.pets, control.byKey, control.bySpawn, control.groups = {}, {}, {}, {}
	elseif window:IsShown() then
		local guid = UnitGUID("target")
		local pet = guid and control.bySpawn[tonumber(guid:sub(-6), 16)]
		if pet and not (control.picked[pet.key] and IsShiftKeyDown()) then
			control.Pick({ pet.key }, IsShiftKeyDown())
		end
	end
end)

local coming

function handlers.CONTROL(key)
	if key ~= "0" then
		control.Pick({ key })
	end
	PlaySound("igQuestLogOpen")
	window:Show()
end

function handlers.PETS()
	coming = { pets = {}, byKey = {}, bySpawn = {}, groups = {} }
end

function handlers.MY(payload)
	local key, spawn, creature, stage, name, kind = payload:match("^(%x+)%^(%d+)%^(%d+)%^([0-3])%^([^^]*)%^([^^]*)$")
	if key and coming then
		local pet = { key = key, creature = tonumber(creature), stage = tonumber(stage), name = name, kind = kind }
		coming.pets[#coming.pets + 1] = pet
		coming.byKey[key] = pet
		coming.bySpawn[tonumber(spawn) % 0x1000000] = pet
	end
end

function handlers.SET(payload)
	local number, first, name, pets = payload:match("^(%d+)%^([01])%^([^^]+)%^([%x,]*)$")
	number = tonumber(number)
	if not number or not coming or number > GROUPS then
		return
	end
	if first == "1" then
		coming.groups[number] = { name = name, pets = {} }
	end
	local group = coming.groups[number]
	for key in pets:gmatch("%x+") do
		if group then group.pets[#group.pets + 1] = key end
	end
end

function handlers.LISTED()
	if not coming then
		return
	end
	table.sort(coming.pets, function(a, b)
		if a.kind ~= b.kind then return a.kind < b.kind end
		if a.name ~= b.name then return a.name < b.name end
		return tonumber(a.key, 16) < tonumber(b.key, 16)
	end)
	control.pets, control.byKey, control.bySpawn, control.groups = coming.pets, coming.byKey, coming.bySpawn, coming.groups
	coming = nil
	Filter()
	Draw()
end

SLASH_CENTURIONMINDCONTROL1 = "/mindcontrol"
SlashCmdList["CENTURIONMINDCONTROL"] = function()
	if window:IsShown() then
		window:Hide()
	elseif GetRealZoneText() == "Pet Garden" then
		handlers.CONTROL("0")
	else
		DEFAULT_CHAT_FRAME:AddMessage("You can lead your pets in the Pet Garden.", 1, 0.82, 0)
	end
end
