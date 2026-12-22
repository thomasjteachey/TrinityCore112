-- The Forever side panes translate the 3.3.5 client lists to the same
-- scrollable rows and selection-driven detail pane used by the character UI.
function CenturionForeverCreateSubpanes(window, ui)
	local Size, Sprite, Label, Paint = ui.Size, ui.Sprite, ui.Label, ui.Paint;
	local Button, Show = ui.Button, ui.Show;
	local LEFT, RIGHT, HEIGHT = 398, 233, 464;
	local ROW_WIDTH, ROW_HEIGHT, VISIBLE = 352, 28, 14;

	local left = CreateFrame("Frame", "CenturionForeverSubpanes", window);
	Size(left, LEFT, HEIGHT);
	left:SetPoint("TOPLEFT", 0, -24);
	left:Hide();
	left:EnableMouseWheel(true);
	Sprite(left, "PreviewBackground", "BACKGROUND", LEFT, HEIGHT, "TOPLEFT", 0, 0);
	local list = CreateFrame("Frame", nil, left);
	Size(list, ROW_WIDTH, ROW_HEIGHT * VISIBLE);
	list:SetPoint("TOPLEFT", 12, -40);
	Sprite(list, "ListRule", "ARTWORK", 384, 8, "TOP", 4, 0);
	Sprite(list, "ListRule", "ARTWORK", 384, 8, "BOTTOM", 4, -2);

	local right = CreateFrame("Frame", "CenturionForeverSubpaneDetails", window);
	Size(right, RIGHT, HEIGHT);
	right:SetPoint("TOPLEFT", LEFT, -24);
	right:Hide();
	Sprite(right, "StatsBackground", "BACKGROUND", RIGHT, HEIGHT, "TOPLEFT", 0, 0);
	Sprite(right, "StatsBanner", "BORDER", RIGHT, 85, "TOPLEFT", 0, 0);
	Sprite(right, "Divider", "OVERLAY", 10, HEIGHT - 3, "TOPLEFT", -5, -2);
	Sprite(right, "ListRule", "ARTWORK", 205, 8, "TOP", 0, -82);

	local detailName = Label(right, "GameFontNormalLarge", "TOP", 0, -18);
	detailName:SetWidth(RIGHT - 24);
	local detailValue = Label(right, "GameFontHighlight", "TOP", 0, -48);
	local description = Label(right, "GameFontHighlightSmall", "TOPLEFT", 19, -123);
	description:SetWidth(RIGHT - 38);
	description:SetHeight(126);
	description:SetJustifyH("LEFT");
	description:SetJustifyV("TOP");

	local function Bar(parent, width, height, point, x, y)
		local bar = CreateFrame("StatusBar", nil, parent);
		Size(bar, width, height);
		bar:SetPoint(point, parent, point, x, y);
		bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar");
		local background = bar:CreateTexture(nil, "BACKGROUND");
		background:SetAllPoints();
		background:SetTexture(0.06, 0.043, 0.029, 1);
		local border = Sprite(bar, "StatStripe", "BORDER", width, height + 4, "CENTER", 0, 0);
		border:SetAlpha(0.46);
		local text = Label(bar, "GameFontHighlightSmall", "CENTER", 0, 0);
		bar.text = text;
		return bar;
	end

	local detailBar = Bar(right, 180, 20, "TOP", 0, -94);
	local checks, mode, selected = {}, "character", {};
	local records, rowFrames, statsOpen = {}, {}, {};
	local reputationFilter = "all";
	local Refresh, Render;
	local unlearn = Button(right, "Heading", 156, 26, 38, -266, UNLEARN or "Unlearn", function(self)
		local dialog = StaticPopup_Show("UNLEARN_SKILL", self.entry.name);
		if dialog then dialog.data = self.entry.unlearn; end
	end);
	Label(unlearn, "GameFontHighlight", "CENTER", 0, 0):SetText(UNLEARN or "Unlearn");

	local function SetBar(bar, entry)
		bar:SetMinMaxValues(0, math.max(1, entry.maximum));
		bar:SetValue(math.min(entry.maximum, math.max(0, entry.current)));
		bar:SetStatusBarColor(unpack(entry.color));
		bar.text:SetText(entry.value);
	end

	local function ShowDetail(entry)
		if not entry then
			right:Hide();
			return;
		end
		detailName:SetText(entry.name);
		detailValue:SetText(entry.detailValue or entry.value);
		description:SetText(entry.description or "");
		unlearn.entry = entry;
		Show(unlearn, entry.unlearn);
		if entry.maximum then
			SetBar(detailBar, entry);
			detailBar:Show();
		else
			detailBar:Hide();
		end
		for i, check in ipairs(checks) do
			local setting = entry.options and entry.options[i];
			check:SetScript("OnClick", nil);
			if setting then
				check.text:SetText(setting.label);
				check:SetChecked(setting.checked);
				if setting.disabled then check:Disable(); else check:Enable(); end
				check:SetScript("OnClick", function(self)
					setting.change(self:GetChecked() and true or false);
					Refresh();
				end);
				check:Show();
			else
				check:Hide();
			end
		end
		right:Show();
	end

	for i = 1, 3 do
		local check = CreateFrame("CheckButton", nil, right);
		Size(check, 25, 25);
		check:SetPoint("TOPLEFT", 23, -252 - (i - 1) * 32);
		Sprite(check, "Checkbox", "BACKGROUND", 25, 25, "CENTER", 0, 0);
		local mark = Sprite(check, "Checkmark", "ARTWORK", 25, 25, "CENTER", 0, 0);
		check:SetCheckedTexture(mark);
		check.text = Label(check, "GameFontHighlight", "LEFT", 31, 0);
		checks[i] = check;
	end

	local bar = CreateFrame("Slider", nil, left);
	Size(bar, 9, ROW_HEIGHT * VISIBLE - 21);
	bar:SetPoint("TOPRIGHT", -19, -50);
	bar:SetOrientation("VERTICAL");
	bar:SetMinMaxValues(0, 0);
	bar:SetValueStep(1);
	bar:SetThumbTexture(Sprite(bar, "ScrollThumb", "ARTWORK", 7, 58, "TOP", 0, 0));
	bar:SetScript("OnValueChanged", function() Render(); end);
	local function Scroll(distance)
		local _, maximum = bar:GetMinMaxValues();
		bar:SetValue(math.max(0, math.min(maximum, bar:GetValue() + distance)));
	end
	left:SetScript("OnMouseWheel", function(_, delta)
		if mode ~= "pvp" then Scroll(-delta * 3); end
	end);
	local up = Button(left, "ScrollUp", 16, 11, LEFT - 31, -39, "Scroll up", function() Scroll(-1); end);
	local down = Button(left, "ScrollDown", 16, 11, LEFT - 31, -428, "Scroll down", function() Scroll(1); end);

	local empty = Label(list, "GameFontDisable", "TOP", 0, -34);
	empty:SetText("No entries");

	local function Choose(row)
		local entry = row.entry;
		if not entry then return; end
		if entry.details then
			selected[mode] = selected[mode] ~= entry.key and entry.key or nil;
			if entry.select then entry.select(selected[mode] ~= nil); end
		elseif entry.expand then
			entry.expand();
		end
		Refresh();
	end

	for i = 1, VISIBLE do
		local row = CreateFrame("Button", nil, list);
		Size(row, ROW_WIDTH, ROW_HEIGHT);
		row:SetPoint("TOPLEFT", 0, -(i - 1) * ROW_HEIGHT);
		row.group = Sprite(row, "GroupBar", "BACKGROUND", ROW_WIDTH, 25, "TOPLEFT", 0, -2);
		row.stripe = Sprite(row, "StatStripe", "BACKGROUND", ROW_WIDTH, ROW_HEIGHT, "TOPLEFT", 0, 0);
		row.highlight = Sprite(row, "ListHover", "BORDER", ROW_WIDTH, ROW_HEIGHT, "TOPLEFT", 0, 0);
		row.toggle = CreateFrame("Button", nil, row);
		Size(row.toggle, 24, ROW_HEIGHT);
		row.toggle:SetPoint("LEFT", 5, 0);
		row.arrow = Sprite(row.toggle, "GroupClosed", "ARTWORK", 21, 21, "CENTER", 0, 0);
		row.toggle:SetScript("OnClick", function()
			if row.entry and row.entry.expand then row.entry.expand(); Refresh(); end
		end);
		row.icon = row:CreateTexture(nil, "ARTWORK");
		Size(row.icon, 20, 20);
		row.icon:SetPoint("LEFT", 11, 0);
		row.label = Label(row, "GameFontHighlight", "LEFT", 12, 0);
		row.label:SetJustifyH("LEFT");
		row.label:SetWidth(199);
		row.value = Label(row, "GameFontHighlight", "RIGHT", -9, 0);
		row.progress = Bar(row, 143, 17, "RIGHT", -7, 0);
		row:SetScript("OnClick", Choose);
		row:SetScript("OnEnter", function(self)
			self.highlight:Show();
			local entry = self.entry;
			if not entry or entry.expand then return; end
			GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
			if entry.tooltip then
				entry.tooltip(GameTooltip);
			else
				GameTooltip:SetText(entry.name);
				if entry.description and entry.description ~= "" then
					GameTooltip:AddLine(entry.description, 1, 0.82, 0, true);
				end
				if entry.detailValue then GameTooltip:AddLine(entry.detailValue, 1, 1, 1); end
			end
			GameTooltip:Show();
		end);
		row:SetScript("OnLeave", function(self)
			Show(self.highlight, self.entry and self.entry.details and selected[mode] == self.entry.key);
			GameTooltip_Hide();
		end);
		rowFrames[i] = row;
	end

	Render = function()
		local offset = math.floor(bar:GetValue());
		for i, row in ipairs(rowFrames) do
			local entry = records[offset + i];
			row.entry = entry;
			if entry then
				local header = not not entry.expand;
				Show(row.group, header);
				Show(row.stripe, not header and (offset + i) % 2 == 1);
				Show(row.highlight, entry.details and entry.key == selected[mode]);
				Show(row.toggle, header);
				if header then Paint(row.arrow, entry.open and "GroupOpen" or "GroupClosed"); end
				Show(row.icon, entry.icon);
				if entry.icon then row.icon:SetTexture(entry.icon); end
				local indent = entry.indent or 0;
				local inset = header and 31 or entry.icon and 37 or 12;
				row.label:SetPoint("LEFT", row, "LEFT", inset + indent, 0);
				local rightWidth = mode == "statistics" and 115 or 81;
				row.label:SetWidth(entry.maximum and 199 - indent or ROW_WIDTH - inset - indent - rightWidth);
				row.label:SetText(entry.name);
				row.label:SetTextColor(1, header and 0.82 or 1, header and 0 or 1);
				row.value:SetText(entry.maximum and "" or entry.value);
				row.value:SetWidth(mode == "statistics" and 108 or 76);
				row.value:SetJustifyH("RIGHT");
				if entry.maximum then SetBar(row.progress, entry); end
				Show(row.progress, entry.maximum);
				row:Show();
			else
				row:Hide();
			end
		end
	end

	local function ReputationRows()
		local result = {};
		local sex = UnitSex("player");
		for i = 1, GetNumFactions() do
			local name, info, rank, lo, hi, value, atWar, canWar, group, closed, hasRep, watched, child = GetFactionInfo(i);
			local inactive = IsFactionInactive(i);
			if name and (group or reputationFilter == "all" or not inactive) then
				local entry = {name = name, key = name, indent = child and 12 or 0};
				if group then
					entry.open = not closed;
					entry.expand = function()
						if closed then ExpandFactionHeader(i); else CollapseFactionHeader(i); end
					end;
				end
				if not group or hasRep then
					local tier = GetText("FACTION_STANDING_LABEL"..rank, sex);
					local color = FACTION_BAR_COLORS[rank] or NORMAL_FONT_COLOR;
					entry.maximum, entry.current = hi - lo, value - lo;
					entry.color = {color.r, color.g, color.b};
					entry.value = tier;
					entry.details = true;
					entry.description = info;
					entry.detailValue = ("%d / %d"):format(entry.current, entry.maximum);
					entry.select = function(on) SetSelectedFaction(on and i or 0); end;
					entry.options = {
						{label = AT_WAR or "At War", checked = atWar, disabled = not canWar, change = function()
							FactionToggleAtWar(i);
						end},
						{label = SHOW_AS_XP_BAR or "Show as Experience Bar", checked = watched, change = function(on)
							SetWatchedFactionIndex(on and i or 0);
						end},
						{label = MOVE_TO_INACTIVE or "Move to Inactive", checked = inactive, change = function(on)
							if on then SetFactionInactive(i); else SetFactionActive(i); end
						end},
					};
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local function SkillRows()
		local result = {};
		for i = 1, GetNumSkillLines() do
			local name, group, expanded, rank, bonus, modifier, cap, abandonable, _, _, _, _, info = GetSkillLineInfo(i);
			if name then
				local entry = {name = name, key = name};
				if group then
					entry.open = expanded;
					entry.expand = function()
						if expanded then CollapseSkillHeader(i); else ExpandSkillHeader(i); end
					end;
				else
					entry.details, entry.description = true, info;
				entry.unlearn = abandonable and i or nil;
					entry.current = rank + (bonus or 0) + (modifier or 0);
					entry.maximum = cap;
					entry.value = ("%d / %d"):format(entry.current, cap);
					entry.color = {0.26, 0.44, 0.72};
					entry.select = function(on) if on then SetSelectedSkill(i); end end;
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local function CurrencyRows()
		local result = {};
		for i = 1, GetCurrencyListSize() do
			local name, group, expanded, inactive, watched, amount, special, icon, item = GetCurrencyListInfo(i);
			if name then
				local entry = {name = name, key = item and item > 0 and item or name};
				if group then
					entry.open = expanded;
					entry.expand = function() ExpandCurrencyList(i, expanded and 0 or 1); end;
				else
				if special == 1 then icon = "Interface\\PVPFrame\\PVP-ArenaPoints-Icon"; end
				if special == 2 then icon = "Interface\\TargetingFrame\\UI-PVP-"..UnitFactionGroup("player"); end
				entry.details, entry.icon, entry.value = true, icon, amount or 0;
				if item and item > 0 then
					entry.tooltip = function(tip) tip:SetHyperlink("item:"..item); end;
				end
					entry.options = {
						{label = SHOW_ON_BACKPACK or "Show on Backpack", checked = watched, change = function(on)
							SetCurrencyBackpack(i, on and 1 or 0);
						end},
						{label = MOVE_TO_INACTIVE or "Move to Inactive", checked = inactive, change = function(on)
							SetCurrencyUnused(i, on and 1 or 0);
						end},
					};
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local function StatisticRows()
		local result, children, present = {}, {}, {};
		local ids = GetStatisticsCategoryList() or {};
		for _, id in ipairs(ids) do present[id] = true; end
		for _, id in ipairs(ids) do
			local _, parent = GetCategoryInfo(id);
			parent = present[parent] and parent ~= id and parent or 0;
			children[parent] = children[parent] or {};
			table.insert(children[parent], id);
		end
		local function makeGroup(id, depth)
			local name = GetCategoryInfo(id);
			local open = statsOpen[id];
			result[#result + 1] = {
				name = name, key = id, open = open, indent = depth * 12,
				expand = function() statsOpen[id] = not open; end,
			};
			if not open then return; end
			for index = 1, GetCategoryNumAchievements(id) do
				local achievement, item, _, _, _, _, _, info = GetAchievementInfo(id, index);
				if achievement and item then
					result[#result + 1] = {
						name = item, value = GetStatistic(achievement) or "--", description = info,
						indent = (depth + 1) * 12,
					};
				end
			end
			for _, child in ipairs(children[id] or {}) do makeGroup(child, depth + 1); end
		end
		for _, id in ipairs(children[0] or {}) do makeGroup(id, 0); end
		return result;
	end

	local filter = Button(left, "DropField", 105, 24, 242, -9, "Reputation filter", function(self)
		ToggleDropDownMenu(1, nil, self.menu, self, 0, 0);
	end);
	filter.text = Label(filter, "GameFontHighlightSmall", "LEFT", 10, 0);
	filter.text:SetText(ALL or "All");
	filter.menu = CreateFrame("Frame", "CenturionForeverReputationFilter", left, "UIDropDownMenuTemplate");
	UIDropDownMenu_Initialize(filter.menu, function()
		for _, choice in ipairs({ {"all", ALL or "All"}, {"active", "Active"} }) do
			local key, text = choice[1], choice[2];
			local item = UIDropDownMenu_CreateInfo();
			item.text, item.checked = text, reputationFilter == key;
			item.func = function()
				reputationFilter = key;
				filter.text:SetText(text);
				Refresh();
			end;
			UIDropDownMenu_AddButton(item);
		end
	end, "MENU");

	local honor = CreateFrame("Frame", nil, left);
	honor:SetAllPoints();
	local faction = UnitFactionGroup("player") == "Horde" and "HonorHordeMedal" or "HonorAllianceMedal";
	Sprite(honor, "HonorGlow", "BACKGROUND", 230, 230, "TOP", 0, -93);
	Sprite(honor, "HonorRing", "BORDER", 230, 201, "TOP", 0, -112);
	Sprite(honor, faction, "ARTWORK", 78, 78, "TOP", 0, -174);
	Sprite(honor, "HonorLevel", "BACKGROUND", 345, 61, "TOP", 0, -49);
	local honorTitle = Label(honor, "GameFontHighlightLarge", "TOP", 0, -64);
	honorTitle:SetText(HONOR or "Honor");
	local honorAmount = Label(honor, "GameFontNormalLarge", "TOP", 0, -307);
	local honorStats = Label(honor, "GameFontHighlight", "TOP", 0, -337);
	local bg = Button(honor, "Heading", 169, 27, (LEFT - 169) / 2, -413, BATTLEGROUNDS or "Battlegrounds",
		function() TogglePVPFrame(); end);
	Label(bg, "GameFontHighlight", "CENTER", 0, 0):SetText(BATTLEGROUNDS or "Battlegrounds");

	local providers = {reputation = ReputationRows, skills = SkillRows, currency = CurrencyRows, statistics = StatisticRows};
	Refresh = function()
		local provider = providers[mode];
		if mode == "pvp" then
			honorAmount:SetFormattedText("%s  %s", GetHonorCurrency(), HONOR or "Honor");
			honorStats:SetFormattedText("%s  %d\n%s  %d", "Lifetime Honorable Kills",
				GetPVPLifetimeStats() or 0, "Arena Points", GetArenaCurrency());
			return;
		end
		if not provider then return; end
		records = provider();
		local current;
		for _, entry in ipairs(records) do
			if entry.details and entry.key == selected[mode] then current = entry; break; end
		end
		if not current then selected[mode] = nil; end
		ShowDetail(current);
		local maximum = math.max(0, #records - VISIBLE);
		bar:SetMinMaxValues(0, maximum);
		bar:SetValue(math.min(bar:GetValue(), maximum));
		Show(bar, maximum > 0);
		Show(up, maximum > 0);
		Show(down, maximum > 0);
		Show(empty, #records == 0);
		Render();
		ui.Resize();
	end

	local updates = {
		UPDATE_FACTION = "reputation", SKILL_LINES_CHANGED = "skills",
		CURRENCY_DISPLAY_UPDATE = "currency", CRITERIA_UPDATE = "statistics",
		HONOR_CURRENCY_UPDATE = "pvp", PLAYER_PVP_RANK_CHANGED = "pvp",
	};
	for event in pairs(updates) do left:RegisterEvent(event); end
	left:SetScript("OnEvent", function(_, event)
		if left:IsVisible() and mode == updates[event] then Refresh(); end
	end);

	local controller = {};
	function controller:HasDetails() return mode ~= "character" and right:IsShown(); end
	function controller:Select(nextMode)
		local changed = mode ~= nextMode;
		mode = nextMode;
		if changed then bar:SetValue(0); end
		Show(left, mode ~= "character");
		Show(honor, mode == "pvp");
		Show(list, mode ~= "pvp");
		Show(filter, mode == "reputation");
		if mode == "pvp" or mode == "character" then
			right:Hide();
			bar:Hide();
			up:Hide();
			down:Hide();
		end
		if mode ~= "character" then Refresh(); end
	end
	return controller;
end
