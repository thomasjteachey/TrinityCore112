-- CENTURION: the Auction House, PvP and Interface pages under
-- Interface > Game > Centurion, for the settings of the modules that used to be
-- addons (Auto Auction, Diminish, ClassBoot, First Run Defaults).
--
-- Loads after every module, so their hooks exist: CenturionAutoAuction_Options,
-- CenturionDiminish_Refresh, ClassBoot_(Set)IncludeGlobals and
-- CenturionDefaults_ApplyNow / _ApplyNextLogin. Every change applies at once.
-- Where frames sit is Edit Mode's job, not these pages'.

local AA = CenturionAutoAuction_Options;

-- The stock panel container is 413 x 428 (InterfaceOptionsFrame.xml): every
-- page below is laid out to fit it (render: staged-centurion-ui/render/
-- centurion_pages_render.py). InterfaceOptions_AddCategory puts each child
-- straight under its parent, so the pages are registered last-first.
local pages = {};

local function NewPage(globalName, name, text)
	local panel = CreateFrame("Frame", globalName, UIParent);
	panel.name = name;
	panel.parent = "Centurion";
	panel:Hide();
	panel.widgets = {};

	local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
	title:SetPoint("TOPLEFT", 16, -16);
	title:SetText(name);

	local subtitle = panel:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
	subtitle:SetPoint("TOPLEFT", title, "BOTTOMLEFT", 0, -8);
	subtitle:SetPoint("RIGHT", panel, "RIGHT", -32, 0);
	subtitle:SetJustifyH("LEFT");
	subtitle:SetJustifyV("TOP");
	subtitle:SetNonSpaceWrap(true);
	subtitle:SetHeight(36); -- a FontString only wraps when it has a height
	subtitle:SetText(text);
	panel.subtitle = subtitle;
	tinsert(pages, 1, panel);

	panel:SetScript("OnShow", function(self)
		for _, widget in ipairs(self.widgets) do
			widget:Load();
		end
	end);
	return panel;
end

local function Header(panel, text, anchor, x, y)
	local header = panel:CreateFontString(nil, "ARTWORK", "GameFontNormal");
	header:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	header:SetText(text);
	return header;
end

local function Note(panel, text, anchor, x, y, height)
	local note = panel:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");
	note:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	note:SetPoint("RIGHT", panel, "RIGHT", -32, 0);
	note:SetJustifyH("LEFT");
	note:SetJustifyV("TOP");
	note:SetHeight(height or 12);
	note:SetText(text);
	return note;
end

local function Check(panel, name, label, anchor, x, y, get, set, aside)
	local check = CreateFrame("CheckButton", name, panel, "InterfaceOptionsCheckButtonTemplate");
	check:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	_G[name.."Text"]:SetText(label);
	if ( aside ) then
		local note = panel:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");
		note:SetPoint("LEFT", _G[name.."Text"], "RIGHT", 8, 0);
		note:SetText(aside);
	end
	check:SetScript("OnClick", function(self)
		local on = self:GetChecked() and true or false;
		set(on);
		PlaySound(on and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
	end);
	check.Load = function(self)
		self:SetChecked(get() and true or false);
	end;
	tinsert(panel.widgets, check);
	return check;
end

local function Slider(panel, name, label, lo, hi, step, fmt, anchor, x, y, get, set)
	local slider = CreateFrame("Slider", name, panel, "OptionsSliderTemplate");
	slider:SetWidth(170);
	slider:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	slider:SetMinMaxValues(lo, hi);
	slider:SetValueStep(step);
	_G[name.."Low"]:SetText(format(fmt, lo));
	_G[name.."High"]:SetText(format(fmt, hi));
	local function Label(value)
		_G[name.."Text"]:SetText(label..": |cffffffff"..format(fmt, value).."|r");
	end
	slider:SetScript("OnValueChanged", function(self, value)
		value = math.floor(value / step + 0.5) * step;
		Label(value);
		if ( not self.loading ) then
			set(value);
		end
	end);
	slider.Load = function(self)
		local value = tonumber(get()) or lo;
		self.loading = true;
		self:SetValue(value);
		self.loading = nil;
		Label(value);
	end;
	tinsert(panel.widgets, slider);
	return slider;
end

-- A label and a box beside it. parse turns the text into a value (nil = refused,
-- the box goes back to the saved value); show turns the value into text.
local function Box(panel, name, label, width, anchor, x, y, get, set, parse, show, aside)
	local text = panel:CreateFontString(nil, "ARTWORK", "GameFontHighlight");
	text:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	text:SetText(label);
	local box = CreateFrame("EditBox", name, panel, "InputBoxTemplate");
	box:SetWidth(width);
	box:SetHeight(20);
	box:SetAutoFocus(false);
	box:SetPoint("LEFT", text, "RIGHT", 14, 0);
	if ( aside ) then
		local note = panel:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");
		note:SetPoint("LEFT", box, "RIGHT", 8, 0);
		note:SetText(aside);
	end
	local function Commit(self)
		local value = parse(self:GetText());
		if ( value ~= nil ) then
			set(value);
		end
		self:SetText(show(get()));
	end
	box:SetScript("OnEnterPressed", function(self)
		Commit(self);
		self:ClearFocus();
	end);
	box:SetScript("OnEditFocusLost", Commit);
	box:SetScript("OnEscapePressed", function(self)
		self:SetText(show(get()));
		self:ClearFocus();
	end);
	box.Load = function(self)
		if ( not self:HasFocus() ) then
			self:SetText(show(get()));
		end
	end;
	text.box = box;
	tinsert(panel.widgets, box);
	return text;
end

-- ====================================================================
-- Auction House (Auto Auction)
-- ====================================================================
if ( AA ) then
	local page = NewPage("CenturionAuctionOptionsPanel", "Auction House",
		"Auto Auction sells what is in your bags at the auction house. Buyout, bid, undercut and "..
		"rarities are on its panel there. Never sell an item: /aa skip <item link>.");
	local function Getter(key) return function() return AA.Get(key); end; end
	local function Setter(key) return function(value) AA.Set(key, value); end; end

	local auto = Check(page, "CenturionAuctionAuto", "Start selling when the auction house opens",
		page.subtitle, -2, -4, Getter("auto"), Setter("auto"));
	local showPanel = Check(page, "CenturionAuctionPanel", "Show the Auto Auction panel there",
		auto, 0, 0, Getter("panel"), Setter("panel"));
	local gear = Check(page, "CenturionAuctionGear", "Only sell gear",
		showPanel, 0, 0, Getter("gearOnly"), Setter("gearOnly"), "(things you can wear or wield)");
	local normalize = Check(page, "CenturionAuctionNormalize", "Price every duration off the 12h deposit",
		gear, 0, 0, Getter("normalize"), Setter("normalize"));
	local verbose = Check(page, "CenturionAuctionVerbose", "One chat line per listing",
		normalize, 0, 0, Getter("verbose"), Setter("verbose"));

	-- Listing duration
	local durationLabel = page:CreateFontString(nil, "ARTWORK", "GameFontHighlight");
	durationLabel:SetPoint("TOPLEFT", verbose, "BOTTOMLEFT", 6, -12);
	durationLabel:SetText("Listings run for");
	local duration = CreateFrame("Frame", "CenturionAuctionDuration", page, "UIDropDownMenuTemplate");
	duration:SetPoint("LEFT", durationLabel, "RIGHT", -6, -2);
	UIDropDownMenu_SetWidth(duration, 100);
	local HOURS = { 12, 24, 48 };
	UIDropDownMenu_Initialize(duration, function()
		for index, hours in ipairs(HOURS) do
			local info = UIDropDownMenu_CreateInfo();
			info.text = hours.." hours";
			info.value = index;
			info.checked = (AA.Get("duration") == index);
			info.func = function(button)
				AA.Set("duration", button.value);
				UIDropDownMenu_SetSelectedValue(duration, button.value);
				UIDropDownMenu_SetText(duration, HOURS[button.value].." hours");
			end;
			UIDropDownMenu_AddButton(info);
		end
	end);
	duration.Load = function(self)
		local index = AA.Get("duration") or 1;
		UIDropDownMenu_SetSelectedValue(self, index);
		UIDropDownMenu_SetText(self, (HOURS[index] or 12).." hours");
	end;
	tinsert(page.widgets, duration);

	local function Money(minimum)
		return function(text)
			local copper = AA.ParseMoney(text);
			return copper and math.max(minimum, copper) or nil;
		end
	end

	local prices = Header(page, "Prices", durationLabel, -4, -16);
	local minBuyout = Box(page, "CenturionAuctionMinBuyout", "Never list for less than", 80,
		prices, 8, -10, Getter("minBuyout"), Setter("minBuyout"), Money(1), AA.FormatMoney, "(e.g. 1g 50s)");
	local minDeposit = Box(page, "CenturionAuctionMinDeposit", "Smallest deposit to price from", 80,
		minBuyout, 0, -12, Getter("minDeposit"), Setter("minDeposit"), Money(1), AA.FormatMoney);

	local undercut = Header(page, "Undercutting", minDeposit, -8, -14);
	local floor = Box(page, "CenturionAuctionFloor", "Never undercut below", 40,
		undercut, 8, -10, Getter("undercutFloor"), Setter("undercutFloor"),
		function(text)
			local n = tonumber(text);
			return (n and n >= 0) and n or nil;
		end,
		function(n) return tostring(n or 0); end, "x the deposit (0: none)");
	Slider(page, "CenturionAuctionUndercutBid", "Opening bid", 1, 100, 1, "%d%%",
		floor, -2, -30, Getter("undercutBid"), Setter("undercutBid"));
	Slider(page, "CenturionAuctionPages", "Search pages per item", 1, 10, 1, "%d",
		floor, 193, -30, Getter("maxPages"), Setter("maxPages"));
end

-- ====================================================================
-- PvP (Diminish)
-- ====================================================================
do
	local page = NewPage("CenturionPvPOptionsPanel", "PvP",
		"Diminishing returns icons on enemy frames. Changes apply at once. Where PvP frames sit is set in Edit Mode.");
	local function DB()
		if ( type(DiminishStandaloneDB) ~= "table" ) then
			DiminishStandaloneDB = {};
		end
		return DiminishStandaloneDB;
	end
	local function Changed()
		if ( CenturionDiminish_Refresh ) then
			CenturionDiminish_Refresh();
		end
	end

	local header = Header(page, "Diminishing returns", page.subtitle, 0, -16);
	local grey = Check(page, "CenturionPvPDiminishGrey", "Grey out the icon while a diminish runs",
		header, -2, -4,
		function() return DB().greyOut; end,
		function(on) DB().greyOut = on; Changed(); end);
	Slider(page, "CenturionPvPDiminishSize", "Icon size", 16, 48, 1, "%d", grey, 8, -30,
		function() return DB().iconSize or 24; end,
		function(value) DB().iconSize = value; Changed(); end);
	Slider(page, "CenturionPvPDiminishSpacing", "Icon spacing", 0, 10, 1, "%d", grey, 203, -30,
		function() return DB().spacing or 2; end,
		function(value) DB().spacing = value; Changed(); end);
end

-- ====================================================================
-- Interface (ClassBoot macro sets, First Run Defaults)
-- ====================================================================
do
	local page = NewPage("CenturionInterfaceOptionsPanel", "Interface",
		"Macro sets and the Centurion starting settings. Where frames sit is set in Edit Mode.");

	local macros = Header(page, "Macro sets", page.subtitle, 0, -16);
	local globals = Check(page, "CenturionInterfaceMacroGlobals", "Include account-wide macros in macro sets",
		macros, -2, -4,
		function() return ClassBoot_IncludeGlobals and ClassBoot_IncludeGlobals(); end,
		function(on) if ( ClassBoot_SetIncludeGlobals ) then ClassBoot_SetIncludeGlobals(on); end end);
	local macroNote = Note(page, "/classboot msave and /classboot mload save and load them.",
		globals, 26, -2);

	local defaults = Header(page, "Centurion starting settings", macroNote, -24, -18);
	local about = Note(page, "What a new account starts with: auto loot, status text, camera zoomed out "..
		"further and never following, enemy nameplates on, all four extra action bars, the equipment "..
		"manager and talent previews.", defaults, 0, -6, 36);

	local done = page:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");

	local now = CreateFrame("Button", "CenturionInterfaceApplyNow", page, "UIPanelButtonTemplate");
	now:SetWidth(140);
	now:SetHeight(22);
	now:SetPoint("TOPLEFT", about, "BOTTOMLEFT", 0, -10);
	now:SetText("Apply now");
	now:SetScript("OnClick", function()
		if ( CenturionDefaults_ApplyNow ) then
			CenturionDefaults_ApplyNow();
			done:SetText("Applied. Your other settings are left as they are.");
		end
	end);

	local nextLogin = CreateFrame("Button", "CenturionInterfaceApplyNextLogin", page, "UIPanelButtonTemplate");
	nextLogin:SetWidth(150);
	nextLogin:SetHeight(22);
	nextLogin:SetPoint("LEFT", now, "RIGHT", 10, 0);
	nextLogin:SetText("Apply at next login");
	nextLogin:SetScript("OnClick", function()
		if ( CenturionDefaults_ApplyNextLogin ) then
			CenturionDefaults_ApplyNextLogin();
			done:SetText("They will be applied the next time you log in.");
		end
	end);

	done:SetPoint("TOPLEFT", now, "BOTTOMLEFT", 0, -8);
	page:HookScript("OnShow", function()
		done:SetText("Your other settings are left as they are.");
	end);
end

for _, page in ipairs(pages) do
	InterfaceOptions_AddCategory(page);
end
