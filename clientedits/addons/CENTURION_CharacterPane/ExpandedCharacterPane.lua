-- The Forever paper doll uses the 3.3.5 equipment buttons and player model.
-- Its layout is applied only while the Character tab is visible.
if not CenturionOptionsPanel then return end;

local LEFT_WIDTH, RIGHT_WIDTH, HEIGHT = 398, 233, 488;
local ROW_WIDTH, ROW_HEIGHT = 193, 22;
local TOP_CONTROL_Y = -16;
local SIDEBAR_TAB_SIZE = 42;
local SIDEBAR_TAB_Y = -12;
local SIDEBAR_TABS = { "stats", "gear", "titles", "pet" };
local ASSETS = "Interface\\Centurion\\CharacterPane\\Forever\\";
local ART = CenturionForeverCharacterArt;
local model = CharacterModelFrame;

local window, preview, sidebar, modeTabs, stats, statContent, scrollBar, pet, controls;
local headerPortrait, headerName, levelText, closeButton, collapseButton, titlePane;
local backgrounds, statTabs, classBackground, rows, petRows, meters;
local view, collapsed, active, dirty = "stats", false, false, true;
local mode, subpanes, SetMode = "character";
local rotateDirection, dragButton, dragX, dragY;
local elapsed, zoom = 0, 1;
local panX, panY = 0, 0;
local faceHeight;
local hidden, moved, slotArt, slotQuality, nativeWidth, nativeRotation, nativeZoom;
local nativeModelPosition;

-- Portrait camera target heights from the male and female 3.3.5 player models.
local portraitHeight = {
	Human = { 1.86, 1.74 }, Orc = { 1.88, 1.82 }, Dwarf = { 1.30, 1.33 },
	NightElf = { 2.24, 2.10 }, Scourge = { 1.65, 1.65 }, Tauren = { 1.63, 1.92 },
	Gnome = { 0.80, 0.76 }, Troll = { 2.05, 2.23 }, BloodElf = { 1.93, 1.77 },
	Draenei = { 2.27, 2.20 },
};

local equipment = {
	{ "Head", "Neck", "Shoulder", "Back", "Chest", "Shirt", "Tabard", "Wrist" },
	{ "Hands", "Waist", "Legs", "Feet", "Finger0", "Finger1", "Trinket0", "Trinket1" },
	{ "MainHand", "SecondaryHand", "Ranged", "Ammo" },
};
local groups = {
	base = "PLAYERSTAT_BASE_STATS", melee = "PLAYERSTAT_MELEE_COMBAT",
	ranged = "PLAYERSTAT_RANGED_COMBAT", spell = "PLAYERSTAT_SPELL_COMBAT",
	defense = "PLAYERSTAT_DEFENSES",
};
local modeNames = {
	character = CHARACTER or "Character", reputation = REPUTATION or "Reputation",
	skills = SKILLS or "Skills", pvp = PVP or "PvP",
	currency = CURRENCY or "Currency", statistics = STATISTICS or "Statistics",
};

local function ShowWhen(frame, shown)
	if shown then frame:Show(); else frame:Hide(); end
end

local function Paint(texture, key)
	local path, left, top, right, bottom, width, height = unpack(ART[key]);
	texture:SetTexture(ASSETS..path);
	texture:SetTexCoord(left / width, right / width, top / height, bottom / height);
end

local function Size(frame, width, height)
	frame:SetWidth(width);
	frame:SetHeight(height);
end

local function Sprite(parent, key, layer, width, height, point, x, y)
	local texture = parent:CreateTexture(nil, layer);
	Paint(texture, key);
	Size(texture, width, height);
	texture:SetPoint(point, parent, point, x, y);
	return texture;
end

local function Tip(button, text)
	button:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:SetText(text);
		GameTooltip:Show();
	end);
	button:SetScript("OnLeave", GameTooltip_Hide);
end

local function ArtButton(parent, key, width, height, x, y, tooltip, click)
	local button = CreateFrame("Button", nil, parent);
	button:EnableMouse(true);
	Size(button, width, height);
	button:SetPoint("TOPLEFT", x, y);
	button.art = Sprite(button, key, "ARTWORK", width, height, "TOPLEFT", 0, 0);
	button:SetScript("OnClick", click);
	Tip(button, tooltip);
	return button;
end

local function Label(parent, font, point, x, y)
	local text = parent:CreateFontString(nil, "ARTWORK", font);
	text:SetPoint(point, parent, point, x, y);
	return text;
end

local function Remember(frame)
	local state = { frame = frame, parent = frame:GetParent(), width = frame:GetWidth(),
		height = frame:GetHeight(), level = frame:GetFrameLevel(), scale = frame:GetScale(), anchors = {} };
	for i = 1, frame:GetNumPoints() do
		state.anchors[i] = { frame:GetPoint(i) };
	end
	moved[#moved + 1] = state;
end

local function HideOriginal(region)
	if not region then return; end
	hidden[#hidden + 1] = { region, region:IsShown() };
	region:Hide();
end

local function Place(frame, parent, point, x, y, width, height)
	Remember(frame);
	frame:SetParent(parent);
	frame:SetFrameLevel(parent:GetFrameLevel() + 2);
	frame:ClearAllPoints();
	frame:SetPoint(point, parent, point, x, y);
	if width then Size(frame, width, height); end
end

local function MakeStat(parent, name)
	local row = CreateFrame("Frame", name, parent);
	Size(row, ROW_WIDTH, ROW_HEIGHT);
	row:EnableMouse(true);
	row:SetScript("OnEnter", PaperDollStatTooltip);
	row:SetScript("OnLeave", GameTooltip_Hide);
	row.stripe = Sprite(row, "StatStripe", "BACKGROUND", ROW_WIDTH, ROW_HEIGHT, "TOPLEFT", 0, 0);
	row.label = row:CreateFontString(name.."Label", "ARTWORK", "GameFontNormal");
	row.label:SetPoint("LEFT", 10, 0);
	row.value = row:CreateFontString(name.."StatText", "ARTWORK", "GameFontHighlight");
	row.value:SetPoint("RIGHT", -9, 0);
	return row;
end

local function Heading(parent, text)
	local frame = CreateFrame("Frame", nil, parent);
	Size(frame, ROW_WIDTH, 27);
	Sprite(frame, "Heading", "BACKGROUND", ROW_WIDTH, 27, "TOPLEFT", 0, 0);
	local label = Label(frame, "GameFontHighlight", "CENTER", 0, 0);
	label:SetText(text);
	return frame;
end

local function SetStat(row, label, value, detail)
	row.label:SetText(label..":");
	row.value:SetText(value);
	row.tooltip = label.." "..value;
	row.tooltip2 = detail;
end

local function SetSizeAndScroll(height)
	statContent:SetHeight(math.max(stats:GetHeight(), height));
	local limit = math.max(0, height - stats:GetHeight());
	scrollBar:SetMinMaxValues(0, limit);
	scrollBar:SetValue(math.min(scrollBar:GetValue(), limit));
	stats:SetVerticalScroll(scrollBar:GetValue());
	ShowWhen(scrollBar, limit > 0);
end

local function RefreshStats()
	for key, category in pairs(groups) do
		UpdatePaperdollStats("CenturionForever"..key, category, true);
		for _, row in ipairs(rows[key]) do row:Hide(); end
	end
	local _, class = UnitClass("player");
	local isHunter = class == "HUNTER";
	local usesRanged = isHunter or class == "ROGUE" or class == "WARRIOR";
	local hasRanged = usesRanged and GetInventoryItemLink("player", 18);
	local _, power = UnitPowerType("player");
	SetStat(meters.health, HEALTH, UnitHealthMax("player"));
	SetStat(meters.power, _G[power or "MANA"] or MANA, UnitPowerMax("player"));

	local melee, ranged, spell, defense = rows.melee, rows.ranged, rows.spell, rows.defense;
	local meleeHit, rangedHit, spellHit = melee[4].value:GetText(), ranged[4].value:GetText(), spell[3].value:GetText();
	local meleeCrit, rangedCrit, spellCrit = melee[5].value:GetText(), ranged[5].value:GetText(), spell[4].value:GetText();
	local hitDetail = "Melee  "..meleeHit.."\nSpell  "..spellHit;
	local critDetail = "Melee  "..meleeCrit.."\nSpell  "..spellCrit;
	if usesRanged then
		hitDetail = "Ranged  "..rangedHit.."\n"..hitDetail;
		critDetail = "Ranged  "..rangedCrit.."\n"..critDetail;
	end
	local isCaster = class == "MAGE" or class == "PRIEST" or class == "WARLOCK";
	local hitCap = isHunter and ranged[4].tooltip2 or isCaster and spell[3].tooltip2 or melee[4].tooltip2;
	SetStat(meters.hit, "Hit Chance", isHunter and rangedHit or isCaster and spellHit or meleeHit,
		hitDetail..(hitCap and "\n\n"..hitCap or ""));
	SetStat(meters.crit, "Critical Strike", isHunter and rangedCrit or isCaster and spellCrit or meleeCrit, critDetail);
	local haste = GetCombatRatingBonus(isHunter and CR_HASTE_RANGED or isCaster and CR_HASTE_SPELL or CR_HASTE_MELEE);
	SetStat(meters.haste, "Haste", format("%.2f%%", haste));
	PaperDollFrame_SetExpertise(meters.expertise);
	local armorPen = GetCombatRatingBonus(CR_ARMOR_PENETRATION);
	SetStat(meters.armorPen, "Armor Penetration", format("%.2f%%", armorPen));

	melee[1].label:SetText("Main Hand:");
	melee[3].label:SetText("Attack Power:");
	ranged[1].label:SetText("Ranged:");
	ranged[3].label:SetText("Ranged Attack Power:");
	spell[1].label:SetText("Spell Damage:");
	spell[2].label:SetText("Spell Healing:");
	spell[6].label:SetText("Spell Penetration:");
	local baseDefense, defenseModifier = UnitDefense("player");
	defense[2].value:SetText(format("%d / %d", baseDefense + defenseModifier, UnitLevel("player") * 5));

	local _, _, offMin, offMax = UnitDamage("player");
	local hasOffhand = offMin and offMax and offMax > 0;
	if hasOffhand then
		SetStat(meters.offhand, "Off Hand", format("%d - %d", math.floor(offMin), math.ceil(offMax)));
	end

	local y, stripe = 2, false;
	local function category(name)
		y = y + 4;
		meters[name]:SetPoint("TOP", statContent, "TOP", 0, -y);
		y, stripe = y + 30, false;
	end
	local function add(row, visible)
		if visible == false or visible == 0 then row:Hide(); return; end
		row:SetPoint("TOP", statContent, "TOP", 0, -y);
		ShowWhen(row.stripe, not stripe);
		row:Show();
		y, stripe = y + ROW_HEIGHT, not stripe;
	end
	local function positive(row)
		local value = (row.value:GetText() or ""):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", "");
		return (tonumber(value:match("[%d.]+")) or 0) > 0;
	end

	category("General");
	add(meters.health);
	add(meters.power, UnitPowerMax("player") > 0);
	add(rows.base[6]);
	category("Attributes");
	for i = 1, 5 do add(rows.base[i]); end
	category("Weapons");
	add(melee[1]);
	add(meters.offhand, hasOffhand == true);
	add(ranged[1], hasRanged ~= nil and hasRanged ~= false);
	add(melee[3], positive(melee[3]));
	add(ranged[3], hasRanged ~= nil and hasRanged ~= false);
	category("Modifiers");
	add(meters.hit, positive(meters.hit));
	add(meters.crit, positive(meters.crit));
	add(meters.haste, haste > 0);
	add(meters.expertise, positive(meters.expertise));
	add(meters.armorPen, armorPen > 0);
	add(spell[1], positive(spell[1]));
	add(spell[2], positive(spell[2]));
	add(spell[6], positive(spell[6]));
	category("Defense");
	add(defense[2]);
	add(defense[3], positive(defense[3]));
	add(defense[5], positive(defense[5]));
	add(defense[4], positive(defense[4]));
	add(defense[1]);
	SetSizeAndScroll(y + 6);
end

local function RefreshPet()
	PetPaperDollFrame_SetStats();
	pet.name:SetText(UnitName("pet"));
	PaperDollFrame_SetArmor(petRows[6], "pet");
	for i = 1, 5 do
		local source = "PetStatFrame"..i;
		local row = petRows[i];
		row.label:SetText(_G[source.."Label"]:GetText());
		row.value:SetText(_G[source.."StatText"]:GetText());
		row.tooltip, row.tooltip2 = _G[source].tooltip, _G[source].tooltip2;
	end
end

local function RefreshHeaderName()
	headerName:SetText(mode == "character" and (UnitPVPName("player") or UnitName("player")) or modeNames[mode]);
end

local function RefreshHeader()
	local className, class = UnitClass("player");
	local tint = RAID_CLASS_COLORS[class] or NORMAL_FONT_COLOR;
	RefreshHeaderName();
	levelText:SetFormattedText("Level %d |cff%02x%02x%02x%s|r", UnitLevel("player"),
		tint.r * 255, tint.g * 255, tint.b * 255, className);
	SetPortraitTexture(headerPortrait, "player");
	SetPortraitTexture(modeTabs.portrait, "player");
	SetPortraitTexture(statTabs.stats.icon, "player");
	if UnitExists("pet") then SetPortraitTexture(statTabs.pet.icon, "pet"); end
	Paint(classBackground, ART[class] and class or "StatsBackground");

	local _, race = UnitRace("player");
	if race then
		for i, background in ipairs(backgrounds) do
			background:SetTexture("Interface\\DressUpFrame\\DressUpBackground-"..race..i);
		end
	end
end

local function RefreshEquipmentQuality()
	for slot, border in pairs(slotQuality) do
		local quality = GetInventoryItemQuality("player", slot:GetID());
		if quality and quality > 1 then
			local r, g, b = GetItemQualityColor(quality);
			border:SetVertexColor(r, g, b);
			border:Show();
		else
			border:Hide();
		end
	end
end

local function UpdateSidebarTabs()
	local hasPet = UnitExists("pet");
	local count = hasPet and 4 or 3;
	local left = (RIGHT_WIDTH - SIDEBAR_TAB_SIZE * count) / 2;
	for i, key in ipairs(SIDEBAR_TABS) do
		local button = statTabs[key];
		button:SetPoint("TOPLEFT", sidebar, "TOPLEFT", left + (i - 1) * SIDEBAR_TAB_SIZE, SIDEBAR_TAB_Y);
		Paint(button.art, key == view and "StatsSelected" or "StatsTab");
	end
	ShowWhen(statTabs.pet, hasPet);
end

local function SelectView(nextView)
	if nextView == "pet" and not UnitExists("pet") then nextView = "stats"; end
	view = nextView;
	ShowWhen(stats, view == "stats");
	ShowWhen(pet, view == "pet");
	ShowWhen(titlePane, view == "titles");
	if view == "titles" then titlePane.Refresh(); end
	ShowWhen(scrollBar, view == "stats" and stats:GetVerticalScrollRange() > 0);
	ShowWhen(sidebar.managerHint, view == "gear" and not GetCVarBool("equipmentManager"));
	UpdateSidebarTabs();
	ShowWhen(GearManagerDialog, view == "gear" and GetCVarBool("equipmentManager"));
	ShowWhen(sidebar.fade, view == "stats");
	dirty, elapsed = true, 1;
end

local function UpdateModeWidth()
	local details = mode == "character" and not collapsed
		or mode ~= "character" and subpanes:HasDetails();
	local width = LEFT_WIDTH + (details and RIGHT_WIDTH or 0);
	window:SetWidth(width);
	ShowWhen(sidebar, mode == "character" and not collapsed);
	local panelWidth = width + 53;
	if CharacterFrame:GetAttribute("UIPanelLayout-width") ~= panelWidth then
		CharacterFrame:SetAttribute("UIPanelLayout-width", panelWidth);
		UpdateUIPanelPositions(CharacterFrame);
	end
end

local function SetCollapsed(value)
	collapsed = value;
	if collapsed and view == "gear" then SelectView("stats"); end
	collapseButton.art:SetTexCoord(collapsed and 1 or 0, collapsed and 0 or 1, 0, 1);
	UpdateModeWidth();
end

local function UpdateModelPosition()
	local x, y, z = unpack(nativeModelPosition);
	local aspect = GetScreenWidth() / GetScreenHeight();
	-- Match the model renderer's aspect-dependent scale so the portrait target stays fixed.
	local modelScale = 5 / (3 * math.sqrt(aspect * aspect + 1));
	local zoomOffset = (zoom - 1) * faceHeight * modelScale;
	model:SetPosition(x, y + panX, z + panY - zoomOffset);
end

local function SetZoom(value)
	zoom = math.max(0.75, math.min(2.4, value));
	model:SetModelScale(zoom);
	UpdateModelPosition();
end

local function ResetModel()
	panX, panY, dragButton = 0, 0, nil;
	SetZoom(1);
	model.rotation = 0.06;
	model:SetRotation(model.rotation);
end

local function CreateBorder()
	local border = CreateFrame("Frame", nil, window);
	border:SetAllPoints();
	border:SetFrameLevel(window:GetFrameLevel() + 3);
	local tl = Sprite(border, "FrameTopLeft", "ARTWORK", 95, 95, "TOPLEFT", 0, 0);
	local tr = Sprite(border, "FrameTopRight", "ARTWORK", 95, 95, "TOPRIGHT", 0, 0);
	local bl = Sprite(border, "FrameBottomLeft", "ARTWORK", 95, 100, "BOTTOMLEFT", 0, 0);
	local br = Sprite(border, "FrameBottomRight", "ARTWORK", 95, 100, "BOTTOMRIGHT", 0, 0);
	local top = Sprite(border, "FrameTop", "ARTWORK", 1, 95, "TOP", 0, 0);
	top:ClearAllPoints();
	top:SetPoint("TOPLEFT", tl, "TOPRIGHT", 0, 0);
	top:SetPoint("TOPRIGHT", tr, "TOPLEFT", 0, 0);
	local bottom = Sprite(border, "FrameBottom", "ARTWORK", 1, 100, "BOTTOM", 0, 0);
	bottom:ClearAllPoints();
	bottom:SetPoint("BOTTOMLEFT", bl, "BOTTOMRIGHT", 0, 0);
	bottom:SetPoint("BOTTOMRIGHT", br, "BOTTOMLEFT", 0, 0);
	local left = Sprite(border, "FrameLeft", "ARTWORK", 95, 1, "LEFT", 0, 0);
	left:ClearAllPoints();
	left:SetPoint("TOPLEFT", tl, "BOTTOMLEFT", 0, 0);
	left:SetPoint("BOTTOMLEFT", bl, "TOPLEFT", 0, 0);
	local right = Sprite(border, "FrameRight", "ARTWORK", 95, 1, "RIGHT", 0, 0);
	right:ClearAllPoints();
	right:SetPoint("TOPRIGHT", tr, "BOTTOMRIGHT", 0, 0);
	right:SetPoint("BOTTOMRIGHT", br, "TOPRIGHT", 0, 0);

	headerPortrait = border:CreateTexture(nil, "BORDER");
	Size(headerPortrait, 51, 51);
	headerPortrait:SetPoint("TOPLEFT", 12, -12);

	headerName = Label(border, "GameFontHighlight", "TOP", 0, -21);

	closeButton = CreateFrame("Button", nil, border, "UIPanelCloseButton");
	closeButton:SetPoint("TOPRIGHT", -1, -12);
	closeButton:SetScript("OnClick", function() HideUIPanel(CharacterFrame); end);
end

local function CreatePreview()
	preview = CreateFrame("Frame", nil, window);
	Size(preview, LEFT_WIDTH, HEIGHT - 24);
	preview:SetPoint("BOTTOMLEFT");
	Sprite(preview, "PreviewBackground", "BACKGROUND", LEFT_WIDTH, HEIGHT - 24, "TOPLEFT", 0, 0);

	backgrounds = {};
	for i = 1, 4 do
		local top, left = i < 3, i % 2 == 1;
		local point = (top and "TOP" or "BOTTOM")..(left and "LEFT" or "RIGHT");
		local background = preview:CreateTexture(nil, "BORDER");
		Size(background, left and 312 or 80, top and 299 or 132);
		background:SetPoint(point, preview, point, left and 3 or -3, top and -30 or 3);
		background:SetTexCoord(left and 0.171875 or 0, left and 1 or 0.296875,
			top and 0.039215686 or 0, top and 1 or 0.62);
		background:SetVertexColor(0.65, 0.65, 0.65);
		backgrounds[i] = background;
	end
	local shadow = Sprite(preview, "RaceOverlay", "ARTWORK", 392, 428, "BOTTOMLEFT", 3, 3);
	shadow:SetAlpha(0.65);

	controls = CreateFrame("Frame", nil, preview);
	controls:SetFrameLevel(preview:GetFrameLevel() + 6);
	Size(controls, 130, 26);
	controls:SetPoint("TOP", 0, TOP_CONTROL_Y);
	local actions = {
		{ "ZoomIn", "Zoom In", function() SetZoom(zoom + 0.15); end },
		{ "ZoomOut", "Zoom Out", function() SetZoom(zoom - 0.15); end },
		{ "RotateLeft", "Rotate Left", nil, -1 },
		{ "RotateRight", "Rotate Right", nil, 1 },
		{ "Reset", "Reset Position", ResetModel },
	};
	for i, action in ipairs(actions) do
		local button = ArtButton(controls, "ModelButton", 24, 24, (i - 1) * 26, 0, action[2], action[3]);
		Sprite(button, action[1], "OVERLAY", 17, 17, "CENTER", 0, 0);
		local direction = action[4];
		if direction then
			button:SetScript("OnMouseDown", function(_, mouseButton)
				if mouseButton ~= "LeftButton" then return; end
				rotateDirection = direction;
				model.rotation = model.rotation + direction * 0.12;
				model:SetRotation(model.rotation);
				PlaySound("igInventoryRotateCharacter");
			end);
			local function StopRotation()
				if rotateDirection == direction then rotateDirection = nil; end
			end
			button:SetScript("OnMouseUp", StopRotation);
			button:SetScript("OnHide", StopRotation);
		end
	end
	collapseButton = CreateFrame("Button", nil, controls);
	collapseButton:EnableMouse(true);
	Size(collapseButton, 23, 23);
	collapseButton:SetPoint("TOPRIGHT", preview, "TOPRIGHT", -9, TOP_CONTROL_Y);
	collapseButton.art = collapseButton:CreateTexture(nil, "ARTWORK");
	collapseButton.art:SetAllPoints();
	collapseButton.art:SetTexture("Interface\\Buttons\\UI-SpellbookIcon-PrevPage-Up");
	collapseButton:SetScript("OnClick", function() SetCollapsed(not collapsed); end);
	Tip(collapseButton, "Show or hide character details");
end

local function CreateStats()
	local x, y = 9, -87;
	stats = CreateFrame("ScrollFrame", "CenturionForeverStatsScroll", sidebar);
	Size(stats, RIGHT_WIDTH - 32, HEIGHT - 126);
	stats:SetPoint("TOPLEFT", x, y);
	stats:EnableMouseWheel(true);
	statContent = CreateFrame("Frame", nil, stats);
	Size(statContent, stats:GetWidth(), stats:GetHeight());
	stats:SetScrollChild(statContent);

	scrollBar = CreateFrame("Slider", nil, sidebar);
	scrollBar:SetWidth(10);
	scrollBar:SetPoint("TOPRIGHT", stats, "TOPRIGHT", 10, -10);
	scrollBar:SetPoint("BOTTOMRIGHT", stats, "BOTTOMRIGHT", 10, 18);
	scrollBar:SetOrientation("VERTICAL");
	scrollBar:SetMinMaxValues(0, 0);
	scrollBar:SetValueStep(1);
	local thumb = Sprite(scrollBar, "ScrollThumb", "ARTWORK", 8, 62, "CENTER", 0, 0);
	scrollBar:SetThumbTexture(thumb);
	scrollBar:SetScript("OnValueChanged", function(_, value) stats:SetVerticalScroll(value); end);
	local function Scroll(delta)
		local lo, hi = scrollBar:GetMinMaxValues();
		scrollBar:SetValue(math.max(lo, math.min(hi, scrollBar:GetValue() + delta)));
	end
	stats:SetScript("OnMouseWheel", function(_, delta) Scroll(-delta * 39); end);
	ArtButton(scrollBar, "ScrollUp", 16, 11, -3, 10, "Scroll up", function() Scroll(-39); end);
	local down = ArtButton(scrollBar, "ScrollDown", 16, 11, -3, 0, "Scroll down", function() Scroll(39); end);
	down:ClearAllPoints();
	down:SetPoint("TOP", scrollBar, "BOTTOM", 0, -1);

	rows = {};
	for group in pairs(groups) do
		rows[group] = {};
		for i = 1, 6 do
			rows[group][i] = MakeStat(statContent, "CenturionForever"..group..i);
		end
	end
	meters = {};
	for _, key in ipairs({ "health", "power", "offhand", "hit", "crit", "haste", "expertise", "armorPen" }) do
		meters[key] = MakeStat(statContent, "CenturionForeverStat"..key);
	end
	for _, name in ipairs({ "General", "Attributes", "Weapons", "Modifiers", "Defense" }) do
		meters[name] = Heading(statContent, name);
	end
	sidebar.fade = Sprite(sidebar, "StatFade", "OVERLAY", ROW_WIDTH, 24, "BOTTOMLEFT", 13, 16);
end

local function CreateTitleManager()
	-- Forever's TitleManagerPane and PlayerTitleButtonTemplate on 3.3.5 frames.
	local paneHeight, rowWidth, rowHeight = HEIGHT - 24 - 85, 169, 22;
	local scrollHeight = paneHeight - 38;
	titlePane = CreateFrame("Frame", "CenturionForeverTitleManagerPane", sidebar);
	Size(titlePane, RIGHT_WIDTH, paneHeight);
	titlePane:SetPoint("TOPLEFT", 0, -85);
	local border = Sprite(titlePane, "TitleInsideFrame", "BORDER", RIGHT_WIDTH - 5, paneHeight,
		"TOPLEFT", 1, 1);
	border:SetPoint("BOTTOMRIGHT", titlePane, "BOTTOMRIGHT", -4, 2);

	local scroll = CreateFrame("ScrollFrame", nil, titlePane);
	Size(scroll, RIGHT_WIDTH - 40, scrollHeight);
	scroll:SetPoint("TOPLEFT", 10, -8);
	scroll:EnableMouseWheel(true);
	local content = CreateFrame("Frame", nil, scroll);
	Size(content, scroll:GetWidth(), scrollHeight);
	scroll:SetScrollChild(content);

	local slider = CreateFrame("Slider", nil, titlePane);
	Size(slider, 10, scrollHeight - 12);
	slider:SetPoint("TOPLEFT", scroll, "TOPRIGHT", 5, -12);
	slider:SetOrientation("VERTICAL");
	slider:SetMinMaxValues(0, 0);
	slider:SetValueStep(1);
	slider:SetThumbTexture(Sprite(slider, "ScrollThumb", "ARTWORK", 8, 62, "CENTER", 0, 0));
	slider:SetScript("OnValueChanged", function(_, value) scroll:SetVerticalScroll(value); end);
	scroll:SetScript("OnMouseWheel", function(_, delta)
		local _, maximum = slider:GetMinMaxValues();
		slider:SetValue(math.max(0, math.min(maximum, slider:GetValue() - delta * 3 * rowHeight)));
	end);

	local buttons, currentTitle = {};
	local function MakeTitleRow(index)
		local row = CreateFrame("Button", nil, content);
		row:EnableMouse(true);
		row:RegisterForClicks("LeftButtonUp");
		Size(row, rowWidth, rowHeight);
		row:SetPoint("TOPLEFT", 2, -4 - (index - 1) * rowHeight);
		if index % 2 == 0 then Sprite(row, "StatStripe", "BACKGROUND", rowWidth, rowHeight, "CENTER", 0, 0); end
		row.check = row:CreateTexture(nil, "BORDER");
		Size(row.check, 16, 16);
		row.check:SetPoint("LEFT", 8, 0);
		row.check:SetTexture("Interface\\Buttons\\UI-CheckBox-Check");
		row.selected = row:CreateTexture(nil, "OVERLAY");
		row.selected:SetAllPoints();
		row.selected:SetTexture("Interface\\FriendsFrame\\UI-FriendsFrame-HighlightBar");
		row.selected:SetBlendMode("ADD");
		row.selected:SetAlpha(0.4);
		row:SetHighlightTexture(ASSETS.."title-row-hover.blp", "ADD");
		row.text = Label(row, "GameFontNormalSmall", "LEFT", 27, 0);
		row.text:SetPoint("RIGHT", -3, 0);
		row.text:SetJustifyH("LEFT");
		row:SetScript("OnClick", function(self)
			PlaySound("igMainMenuOptionCheckBoxOff");
			SetCurrentTitle(self.titleId);
		end);
		return row;
	end

	function titlePane.UpdateSelection()
		local selected = GetCurrentTitle() or -1;
		if selected <= 0 then selected = -1; end
		if selected == currentTitle then return; end
		currentTitle = selected;
		RefreshHeaderName();
		for _, row in ipairs(buttons) do
			ShowWhen(row.check, row.titleId == selected);
			ShowWhen(row.selected, row.titleId == selected);
		end
	end

	function titlePane.Refresh()
		local titles = {};
		for id = 1, GetNumTitles() do
			local known = IsTitleKnown(id);
			local name = known and known ~= 0 and GetTitleName(id);
			if name and name ~= "" then titles[#titles + 1] = { id = id, name = strtrim(name) }; end
		end
		table.sort(titles, function(a, b) return a.name < b.name; end);
		table.insert(titles, 1, { id = -1, name = PLAYER_TITLE_NONE or NONE or "None" });
		for index, title in ipairs(titles) do
			local row = buttons[index] or MakeTitleRow(index);
			buttons[index] = row;
			row.titleId = title.id;
			row.text:SetText(title.name);
			row:Show();
		end
		for index = #titles + 1, #buttons do buttons[index]:Hide(); end
		local contentHeight = math.max(scrollHeight, 4 + #titles * rowHeight);
		local overflow = contentHeight - scrollHeight;
		content:SetHeight(contentHeight);
		slider:SetMinMaxValues(0, overflow);
		slider:SetValue(math.min(slider:GetValue(), overflow));
		scroll:SetVerticalScroll(slider:GetValue());
		ShowWhen(slider, overflow > 0);
		currentTitle = nil;
		titlePane.UpdateSelection();
	end
	titlePane:Hide();
end

local function CreateSidebar()
	sidebar = CreateFrame("Frame", nil, window);
	Size(sidebar, RIGHT_WIDTH, HEIGHT - 24);
	sidebar:SetPoint("TOPLEFT", LEFT_WIDTH, -24);
	Sprite(sidebar, "StatsBackground", "BACKGROUND", RIGHT_WIDTH, HEIGHT - 24, "TOPLEFT", 0, 0);
	classBackground = Sprite(sidebar, "StatsBackground", "BORDER", RIGHT_WIDTH, 383, "BOTTOMLEFT", 0, 0);
	Sprite(sidebar, "StatsBanner", "ARTWORK", RIGHT_WIDTH, 85, "TOPLEFT", 0, 0);
	Sprite(sidebar, "Divider", "OVERLAY", 10, HEIGHT - 27, "TOPLEFT", -5, -2);

	levelText = Label(sidebar, "GameFontNormalLarge", "TOP", 0, -59);
	statTabs = {};
	local labels = { stats = "Character Stats", gear = EQUIPMENT_MANAGER, titles = TITLES or "Titles", pet = PET or "Pet" };
	for _, key in ipairs(SIDEBAR_TABS) do
		local button = ArtButton(sidebar, "StatsTab", SIDEBAR_TAB_SIZE, SIDEBAR_TAB_SIZE, 0, SIDEBAR_TAB_Y,
			labels[key], function() SelectView(key); end);
		button:SetFrameLevel(sidebar:GetFrameLevel() + 4);
		button.icon = button:CreateTexture(nil, "BORDER");
		button.icon:SetPoint("TOPLEFT", 3, -3);
		button.icon:SetPoint("BOTTOMRIGHT", -3, 3);
		statTabs[key] = button;
	end
	statTabs.gear.icon:SetTexture("Interface\\Icons\\INV_Misc_Gear_01");
	Paint(statTabs.titles.icon, "Titles");

	CreateStats();
	CreateTitleManager();
	pet = CreateFrame("Frame", nil, sidebar);
	pet:SetAllPoints();
	pet.name = Label(pet, "GameFontNormal", "TOP", 0, -96);
	petRows = {};
	for i = 1, 6 do
		local row = MakeStat(pet, "CenturionForeverPet"..i);
		row:SetPoint("TOP", 0, -118 - (i - 1) * ROW_HEIGHT);
		petRows[i] = row;
	end
	sidebar.managerHint = Label(sidebar, "GameFontNormalSmall", "TOP", 0, -98);
	sidebar.managerHint:SetText("Enable Equipment Manager in Interface options.");
	sidebar.managerHint:SetWidth(RIGHT_WIDTH - 26);
end

local function CreateModeTabs()
	modeTabs = CreateFrame("Frame", nil, window);
	modeTabs:SetPoint("TOPLEFT", window, "TOPRIGHT", -3, -30);
	modeTabs:SetFrameLevel(window:GetFrameLevel() + 2);
	Size(modeTabs, 55, 344);
	local tabs = {
		{ "character" }, { "reputation", "Reputation" }, { "skills", "Skills" },
		{ "pvp", UnitFactionGroup("player") == "Horde" and "HonorHorde" or "HonorAlliance" },
		{ "currency", "Currency" }, { "statistics", "Statistics" },
	};
	for i, tab in ipairs(tabs) do
		local key = tab[1];
		local button = ArtButton(modeTabs, key == mode and "SideSelected" or "SideTab",
			55, 60, 0, -(i - 1) * 56, modeNames[key], function() SetMode(key); end);
		modeTabs[key] = button;
		local icon = button:CreateTexture(nil, "OVERLAY");
		Size(icon, 43, 43);
		icon:SetPoint("CENTER", -1, 0);
		if tab[2] then Paint(icon, tab[2]); else modeTabs.portrait = icon; end
		button:HookScript("OnEnter", function() Paint(button.art, "SideHover"); end);
		button:HookScript("OnLeave", function() Paint(button.art, key == mode and "SideSelected" or "SideTab"); end);
	end
end

SetMode = function(nextMode)
	if mode ~= nextMode and view == "gear" then SelectView("stats"); end
	mode = nextMode;
	rotateDirection, dragButton = nil, nil;
	ShowWhen(preview, mode == "character");
	subpanes:Select(mode);
	for key in pairs(modeNames) do
		Paint(modeTabs[key].art, key == mode and "SideSelected" or "SideTab");
	end
	RefreshHeaderName();
	UpdateModeWidth();
	dirty = true;
end;

local function CreateWindow()
	window = CreateFrame("Frame", "CenturionForeverCharacterPane", PaperDollFrame);
	window:Hide();
	window:SetPoint("TOPLEFT", PaperDollFrame, "TOPLEFT", 0, 0);
	Size(window, LEFT_WIDTH + RIGHT_WIDTH, HEIGHT);
	window:EnableMouse(true);
	slotArt, slotQuality = {}, {};

	CreatePreview();
	CreateSidebar();
	CreateModeTabs();
	CreateBorder();
	subpanes = CenturionForeverCreateSubpanes(window, {
		Size = Size, Sprite = Sprite, Label = Label, Paint = Paint,
		Button = ArtButton, Show = ShowWhen, Resize = UpdateModeWidth,
	});

	window:SetScript("OnUpdate", function(_, delta)
		if mode ~= "character" then return; end
		if rotateDirection then
			if IsMouseButtonDown("LeftButton") then
				model.rotation = model.rotation + rotateDirection * delta * 2.4;
				model:SetRotation(model.rotation);
			else
				rotateDirection = nil;
			end
		end
		if dragButton then
			if IsMouseButtonDown(dragButton) then
				local x, y = GetCursorPosition();
				local dx, dy = x - dragX, y - dragY;
				if dragButton == "LeftButton" then
					model.rotation = model.rotation + dx / 90;
					model:SetRotation(model.rotation);
				else
					local step = faceHeight * 1.6 / (model:GetHeight() * model:GetEffectiveScale());
					panX, panY = panX + dx * step, panY + dy * step;
					UpdateModelPosition();
				end
				dragX, dragY = x, y;
			else
				dragButton = nil;
			end
		end
		if collapsed then return; end
		elapsed = elapsed + delta;
		if elapsed < 0.20 then return; end
		elapsed = 0;
		if view == "stats" then
			if dirty then RefreshStats(); else PaperDollFrame_SetMovementSpeed(rows.base[6]); end
		elseif view == "titles" then
			titlePane.UpdateSelection();
		elseif view == "pet" and dirty then
			if UnitExists("pet") then RefreshPet(); else SelectView("stats"); end
		end
		dirty = false;
	end);
	window:SetScript("OnEvent", function(_, event, unit)
		if not active then return; end
		if event == "UNIT_PET" and unit == "player" then
			SelectView(view);
			RefreshHeader();
		elseif unit == "player" and (event == "UNIT_LEVEL" or event == "UNIT_NAME_UPDATE"
			or event == "UNIT_PORTRAIT_UPDATE") then
			RefreshHeader();
		elseif event == "PLAYER_EQUIPMENT_CHANGED" then
			RefreshEquipmentQuality();
		elseif event == "KNOWN_TITLES_UPDATE" then
			RefreshHeaderName();
			if view == "titles" then titlePane.Refresh(); end
		end
		dirty = true;
	end);
	for _, event in ipairs({ "UNIT_PET", "UNIT_STATS", "UNIT_RESISTANCES", "UNIT_AURA",
		"UNIT_LEVEL", "UNIT_NAME_UPDATE", "UNIT_PORTRAIT_UPDATE", "UNIT_MAXHEALTH", "UNIT_MAXMANA",
		"PLAYER_EQUIPMENT_CHANGED", "ACTIVE_TALENT_GROUP_CHANGED", "PLAYER_TALENT_UPDATE", "KNOWN_TITLES_UPDATE" }) do
		window:RegisterEvent(event);
	end
	local function HideStockTitleControl(frame)
		if active then frame:Hide(); end
	end
	PlayerTitleFrame:HookScript("OnShow", HideStockTitleControl);
	PlayerTitlePickerFrame:HookScript("OnShow", HideStockTitleControl);
	hooksecurefunc("PaperDollFrame_UpdateStats", function() dirty = true; end);
	local function ResetZoomAfterRefresh()
		if active then SetZoom(1); end
	end
	-- The stock paper doll reloads the model on appearance and display changes.
	hooksecurefunc(model, "SetUnit", ResetZoomAfterRefresh);
	hooksecurefunc(model, "RefreshUnit", ResetZoomAfterRefresh);
	model:HookScript("OnMouseDown", function(_, button)
		if not active or (button ~= "LeftButton" and button ~= "RightButton") or CursorHasItem() then return; end
		dragButton = button;
		dragX, dragY = GetCursorPosition();
	end);
	model:HookScript("OnMouseUp", function(_, button)
		if button == dragButton then dragButton = nil; end
	end);
	model:HookScript("OnMouseWheel", function(_, delta)
		if active then SetZoom(zoom + delta * 0.15); end
	end);
end

local function PlaceEquipment()
	for column, slots in ipairs(equipment) do
		for i, name in ipairs(slots) do
			local slot = _G["Character"..name.."Slot"];
			local x = column == 3 and 119 + (i - 1) * 44 or column == 2 and 344 or 24;
			local y = column == 3 and -394 or -59 - (i - 1) * 43;
			local small = name == "Ammo";
			Place(slot, preview, "TOPLEFT", x, y, small and 26 or 36, small and 26 or 36);
			slot:SetFrameLevel(model:GetFrameLevel() + 1);
			if not slotArt[slot] then
				slotArt[slot] = Sprite(slot, small and "SmallSlot" or "Slot", "BACKGROUND",
					small and 35 or 50, small and 35 or 50, "CENTER", 0, 0);
				local border = slot:CreateTexture(nil, "OVERLAY");
				border:SetTexture("Interface\\Buttons\\UI-ActionButton-Border");
				border:SetBlendMode("ADD");
				border:SetPoint("CENTER");
				Size(border, small and 42 or 57, small and 42 or 57);
				slotQuality[slot] = border;
			end
			slotArt[slot]:Show();
			HideOriginal(slot:GetNormalTexture());
		end
	end
end

local function Activate()
	if active or CENTURION_EXPANDED_CHARACTER_PANE ~= true or not PaperDollFrame:IsVisible() then return; end
	if not window then CreateWindow(); end
	active = true;
	hidden, moved = {}, {};
	nativeWidth = CharacterFrame:GetAttribute("UIPanelLayout-width");
	nativeRotation, nativeZoom = model.rotation, model:GetModelScale();
	nativeModelPosition = { model:GetPosition() };
	local _, race = UnitRace("player");
	local heights = portraitHeight[race];
	faceHeight = heights and heights[UnitSex("player") == 3 and 2 or 1] or 1.8;
	for _, region in ipairs({ PaperDollFrame:GetRegions() }) do HideOriginal(region); end
	HideOriginal(PlayerTitleFrame);
	HideOriginal(PlayerTitleFrameButton);
	for _, region in ipairs({ CharacterFramePortrait, CharacterNameFrame, CharacterFrameCloseButton,
		CharacterAttributesFrame, CharacterResistanceFrame, GearManagerToggleButton,
		CharacterModelFrameRotateLeftButton, CharacterModelFrameRotateRightButton }) do
		HideOriginal(region);
	end
	for i = 1, 5 do HideOriginal(_G["CharacterFrameTab"..i]); end
	Place(model, preview, "TOPLEFT", 45, -29, 308, 416);
	model.mouseWasEnabled = model:IsMouseEnabled();
	model.wheelWasEnabled = model:IsMouseWheelEnabled();
	model:EnableMouse(true);
	model:EnableMouseWheel(true);
	ResetModel();
	PlaceEquipment();
	RefreshEquipmentQuality();
	Place(GearManagerDialog, sidebar, "TOPLEFT", 14, -99);
	GearManagerDialog:SetScale(0.81);
	GearManagerDialog:SetFrameLevel(sidebar:GetFrameLevel() + 10);
	PlayerTitlePickerFrame:Hide();
	window:Show();
	RefreshHeader();
	SelectView(view);
	SetCollapsed(collapsed);
	SetMode(mode);
end

local function Deactivate()
	if not active then return; end
	active = false;
	if view == "gear" then view = "stats"; end
	GearManagerDialog:Hide();
	PlayerTitlePickerFrame:Hide();
	for _, art in pairs(slotArt) do art:Hide(); end
	for _, border in pairs(slotQuality) do border:Hide(); end
	window:Hide();
	rotateDirection, dragButton, model.rotation = nil, nil, nativeRotation;
	model:EnableMouse(model.mouseWasEnabled);
	model:EnableMouseWheel(model.wheelWasEnabled);
	model:SetModelScale(nativeZoom);
	model:SetPosition(unpack(nativeModelPosition));
	model:SetRotation(nativeRotation);
	for _, state in ipairs(moved) do
		local frame = state.frame;
		frame:SetParent(state.parent);
		frame:SetFrameLevel(state.level);
		frame:SetScale(state.scale);
		frame:ClearAllPoints();
		for _, anchor in ipairs(state.anchors) do frame:SetPoint(unpack(anchor)); end
		Size(frame, state.width, state.height);
	end
	for _, state in ipairs(hidden) do ShowWhen(state[1], state[2]); end
	PlayerTitleFrame_UpdateTitles();
	CharacterFrame:SetAttribute("UIPanelLayout-width", nativeWidth);
	if CharacterFrame:IsVisible() then UpdateUIPanelPositions(CharacterFrame); end
end

if CenturionForeverPaneStandalone then
	-- Run after the stock window's show or hide scripts have finished.
	local update = CreateFrame("Frame");
	local function SyncVisibility(self)
		self:SetScript("OnUpdate", nil);
		if PaperDollFrame:IsVisible() then Activate(); else Deactivate(); end
	end
	local function QueueVisibilitySync()
		update:SetScript("OnUpdate", SyncVisibility);
	end
	local visibility = CreateFrame("Frame", nil, PaperDollFrame);
	visibility:SetScript("OnShow", QueueVisibilitySync);
	visibility:SetScript("OnHide", QueueVisibilitySync);
	if visibility:IsVisible() then QueueVisibilitySync(); end
else
	PaperDollFrame:HookScript("OnShow", Activate);
	PaperDollFrame:HookScript("OnHide", Deactivate);
end
local NativeToggleCharacter = ToggleCharacter;
local nativeModes = {
	PaperDollFrame = "character", ReputationFrame = "reputation",
	SkillFrame = "skills", TokenFrame = "currency",
};
function ToggleCharacter(tab)
	local request = nativeModes[tab];
	if CENTURION_EXPANDED_CHARACTER_PANE ~= true or not request then
		return NativeToggleCharacter(tab);
	end
	if active and CharacterFrame:IsShown() then
		if mode == request then HideUIPanel(CharacterFrame); else SetMode(request); end
		return;
	end
	mode = request;
	NativeToggleCharacter("PaperDollFrame");
end
GearManagerDialog:HookScript("OnHide", function()
	if active and view == "gear" then SelectView("stats"); end
end);

local check = CreateFrame("CheckButton", "CenturionExpandedCharacterPaneCheck",
	CenturionOptionsPanel, "InterfaceOptionsCheckButtonTemplate");
check:SetPoint("BOTTOMLEFT", CenturionOptionsPanel, "BOTTOMLEFT", 14, 19);
CenturionExpandedCharacterPaneCheckText:SetText("WoW Forever character pane");
check.tooltipText = "Use the WoW Forever character window with a larger preview and scrollable stats.";
check:SetScript("OnClick", function(self)
	CENTURION_EXPANDED_CHARACTER_PANE = self:GetChecked() and true or false;
	if CENTURION_EXPANDED_CHARACTER_PANE then Activate(); else Deactivate(); end
	PlaySound(CENTURION_EXPANDED_CHARACTER_PANE and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
end);
CenturionOptionsPanel:HookScript("OnShow", function()
	check:SetChecked(CENTURION_EXPANDED_CHARACTER_PANE == true);
end);
