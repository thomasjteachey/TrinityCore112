-- Loaded last by test_damage_meter.py, once without and once with the real Edit Mode.
local function check(cond, msg)
	if not cond then error("FAIL: " .. msg, 2) end
	print("ok   " .. msg)
end
local function near(a, b) return a and b and math.abs(a - b) <= 0.01 end

local M = CenturionDamageMeter
local E = M.Enum
local T, S = E.DamageMeterType, E.DamageMeterSessionType
local MEDIA = "Interface\\Centurion\\DamageMeter\\"

local function setCVar(value)
	DM.cvars.damageMeterEnabled = value
	CenturionDamageMeter_Refresh()   -- what the module's own poll calls
end
local function texts(menu)
	local out = {}
	for i, info in ipairs(menu) do out[i] = info.text end
	return table.concat(out, "|")
end
local function byText(menu, text)
	for _, info in ipairs(menu) do
		if info.text == text then return info end
	end
end
-- the buttons a menu function adds at a level
local function build(fn, window, level, value)
	MOCK.currentMenu = { menu = {} }
	local menu = MOCK.currentMenu.menu
	fn(window, level, value)
	MOCK.currentMenu = nil
	return menu
end
local function click(button) button.scripts.OnClick(button) end
local function shownRows(list)
	local n = 0
	for _, row in ipairs(list.rows) do
		if row:IsShown() then n = n + 1 end
	end
	return n
end

local function source(name, class, total, perSecond, extra)
	local s = { name = name, classFilename = class, totalAmount = total, amountPerSecond = perSecond,
		sourceGUID = "0x" .. name, sourceDisplayType = E.DamageMeterSourceDisplayType.Ally }
	for k, v in pairs(extra or {}) do s[k] = v end
	return s
end
local function session(sources, duration)
	local total, most = 0, 0
	for _, s in ipairs(sources) do
		total = total + s.totalAmount
		most = math.max(most, s.totalAmount)
	end
	return { combatSources = sources, maxAmount = most, totalAmount = total, durationSeconds = duration or 0 }
end

-- numbers and names ------------------------------------------------------------
check(M.ShortNumber(950) == "950" and M.ShortNumber(1234) == "1.2K" and M.ShortNumber(1234567) == "1.23M"
	and M.ShortNumber(2.5e9) == "2.50B" and M.ShortNumber(nil) == "0", "950, 1.2K, 1.23M, 2.50B")
check(M.Clock(65) == "1:05" and M.Clock(3723) == "1:02:03" and M.Clock(0) == "0:00", "a clock reads 1:05 and 1:02:03")
check(M.DeathTime(45) == "45s" and M.DeathTime(125) == "2m 5s", "a death reads 45s and 2m 5s into the fight")

do
	local N = E.DamageMeterNumbers
	local row = { totalAmount = 1500, amountPerSecond = 150, listTotal = 2500 }
	check(M.ValueText(row, N.Minimal) == "1.5K", "Minimal: the amount")
	check(M.ValueText(row, N.Compact) == "1.5K (150)", "Compact: the amount and its rate")
	check(M.ValueText(row, N.Complete) == "1.5K (150) 60%", "Complete: with its share of the whole")
	row.perSecondFirst = true
	check(M.ValueText(row, N.Minimal) == "150" and M.ValueText(row, N.Compact) == "150 (1.5K)"
		and M.ValueText(row, N.Complete) == "150 (1.5K) 60%", "DPS and HPS lead with the rate")
	local count = { totalAmount = 3, noPerSecond = true, listTotal = 4 }
	check(M.ValueText(count, N.Compact) == "3" and M.ValueText(count, N.Complete) == "3 75%",
		"interrupts and dispels have no rate")
	check(M.ValueText({ deathRecapID = 4, deathTimeSeconds = 65 }, N.Complete) == "1m 5s"
		and M.ValueText({ deathRecapID = 4, deathTimeSeconds = -1 }, N.Complete) == "",
		"a death shows when it happened, or nothing when that is unknown")

	check(M.SourceName({ index = 3, name = "Alice" }, true) == "3. Alice", "rows are numbered")
	check(M.SourceName({ index = 3, name = "Alice", deathRecapID = 2 }, true) == "Alice", "deaths are not")
	local enemy = { index = 1, name = "Grom", sourceDisplayType = E.DamageMeterSourceDisplayType.Enemy, factionGroup = "Horde" }
	check(M.SourceName(enemy, true):find("UI%-PVP%-Horde") and M.SourceName(enemy, true):find("Grom$")
		and M.SourceName(enemy, false) == "1. Grom", "an enemy player carries a faction mark while class colours are on")

	DM.names[133] = "Fireball"
	check(M.SpellName({ spellID = 133 }) == "Fireball", "a spell by its name")
	check(M.SpellName({ spellID = 133, creatureName = "Imp" }) == "Fireball (Imp)", "a pet's spell names the pet")
	check(M.SpellName({ spellID = 133, combatSpellDetails = { unitName = "Bob", unitClassFilename = "MAGE" } })
		== "Fireball - |cff68ccefBob|r", "damage taken names who did it, in class colour")
	check(M.SpellName({ spellID = 0, combatSpellDetails = { unitName = "FALLING" } }) == "Falling",
		"what the environment did is named by its kind")
	check(M.SpellName({ spellID = 0, combatSpellDetails = { unitName = "Boar" } }) == "Boar", "or just the unit")
end

check(DM.saved.DamageMeterPerCharacterSettings, "the window list is saved per character")

if not WITH_EDIT_MODE then
	FireEvent("PLAYER_LOGIN")
	FireEvent("PLAYER_ENTERING_WORLD")
	local meter = DamageMeter
	local w1 = M.GetWindow(1)

	-- defaults ---------------------------------------------------------------------
	check(not meter:IsShown(), "no meter while damageMeterEnabled is 0")
	check(w1 and not M.GetWindow(2) and not M.GetWindow(3), "one window to start with")
	check(w1.damageMeterType == T.DamageDone and w1.sessionType == S.Overall, "it lists Damage Done, Overall")
	check(w1.typeName:GetText() == "Damage Done" and w1.sessionName:GetText() == "O", "its header reads Damage Done and O")
	check(near(meter:GetWidth(), 400) and near(meter:GetHeight(), 140), "Forever's default size, 400 x 140")
	check(near(w1:GetWidth(), 400) and near(w1:GetHeight(), 140), "the first window fills the meter")
	do
		local saved = DamageMeterPerCharacterSettings.windowDataList[1]
		check(saved.damageMeterType == T.DamageDone and saved.sessionType == S.Overall and saved.shown == true,
			"and is saved")
	end
	check(DM.section.page == CenturionCombatOptionsPanel and DM.section.slot == "damageMeter" and #DM.section.checks == 2
		and #DM.pages == 0, "its two options sit in their slot on Centurion's Combat page, no page of its own")
	check(DM.section.checks[1].label == "Enable Damage Meter" and DM.section.checks[2].label == "Auto Reset Damage Meter",
		"Enable Damage Meter and Auto Reset Damage Meter")

	-- the options page switches it on at once
	CenturionDamageMeterCheck:SetChecked(true)
	click(CenturionDamageMeterCheck)
	check(DM.cvars.damageMeterEnabled == "1" and meter:IsShown(), "Enable Damage Meter shows the meter at once")
	CenturionDamageMeterResetCheck:SetChecked(true)
	click(CenturionDamageMeterResetCheck)
	check(DM.cvars.damageMeterResetOnNewInstance == "1", "Auto Reset Damage Meter sets its CVar")
	setCVar("0")
	check(not meter:IsShown(), "switching it off hides it")
	setCVar("1")

	-- art ----------------------------------------------------------------------------
	check(w1.cog:GetNormalTexture().texture == MEDIA .. "DamageMeter.tga" and near(w1.cog:GetNormalTexture().coords[1], 0.0078),
		"the cog comes from the generated sheet")

	-- rows -----------------------------------------------------------------------------
	local alice = source("Alice", "MAGE", 1500, 150, { isLocalPlayer = true })
	local bob = source("Bob", "ROGUE", 750, 75)
	local boar = { name = "Boar", classFilename = "", sourceCreatureID = 3098, totalAmount = 250, amountPerSecond = 25,
		sourceDisplayType = E.DamageMeterSourceDisplayType.None }
	DM.byType[S.Overall] = { [T.DamageDone] = session({ alice, bob, boar }, 10) }
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	local rows = w1.list.rows
	check(shownRows(w1.list) == 3, "three sources, three rows")
	check(rows[1].name:GetText() == "1. Alice" and rows[1].value:GetText() == "1.5K (150)", "1. Alice   1.5K (150)")
	check(rows[2].name:GetText() == "2. Bob" and rows[3].name:GetText() == "3. Boar", "in the order the client gives them")
	check(near(rows[1].bar.value, 1500) and near(rows[2].bar.value, 750) and near(rows[1].bar.hi, 1500),
		"bars are measured against the largest")
	check(near(rows[1].bar.barColor[1], 0.41) and near(rows[2].bar.barColor[2], 0.96), "players in class colour")
	check(near(rows[3].bar.barColor[1], 1) and near(rows[3].bar.barColor[2], 0.125), "creatures in red")
	check(rows[1].icon:IsShown() and rows[1].icon.texture == "Interface\\WorldStateFrame\\Icons-Classes",
		"a class icon in front")
	check(rows[1].bar.barTexture.texture == MEDIA .. "Bar.tga", "bars use the generated fill")
	check(near(rows[1]:GetHeight(), 16), "rows are 16 high")
	do
		local _, _, _, _, y = rows[2]:GetPoint(1)
		check(near(y, -20), "and 4 apart")
	end

	local calls = DM.sessionCalls
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.HealingDone, 0)
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 5)
	check(DM.sessionCalls == calls, "another type or another fight's update is not this window's business")
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	check(DM.sessionCalls > calls, "its own is")

	-- the timer only runs for Overall and the current fight while fighting
	check(w1.timer:GetText() == "", "no timer out of combat")
	DM.combat = true
	FireEvent("PLAYER_REGEN_DISABLED")
	check(w1.timer:GetText() == "[0:10] ", "in combat it shows the fight's length")
	DM.duration[S.Overall] = 75
	w1.scripts.OnUpdate(w1, 0.2)
	check(w1.timer:GetText() == "[1:15] ", "and counts on")
	DM.combat = nil
	FireEvent("PLAYER_REGEN_ENABLED")
	check(w1.timer:GetText() == "", "gone again after")

	-- the type menu ------------------------------------------------------------------
	click(w1.typeButton)
	check(DM.menuAnchor == w1.typeButton and texts(DamageMeterMenu.menu) == "Damage|Healing|Actions"
		and DamageMeterMenu.menu[1].hasArrow, "the type menu has Damage, Healing and Actions")
	check(texts(build(M.Menus.Type, w1, 2, 1)) == "Damage Done|DPS|Damage Taken|Avoidable Damage Taken|Enemy Damage Taken",
		"Damage: done, DPS, taken, avoidable, enemy")
	check(texts(build(M.Menus.Type, w1, 2, 2)) == "Healing Done|HPS", "Healing: done, HPS")
	check(texts(build(M.Menus.Type, w1, 2, 3)) == "Interrupts|Dispels|Deaths", "Actions: interrupts, dispels, deaths")
	check(byText(build(M.Menus.Type, w1, 2, 1), "Damage Done").checked, "the current type is ticked")

	DM.byType[S.Overall][T.Dps] = session({ alice, bob }, 10)
	byText(build(M.Menus.Type, w1, 2, 1), "DPS").func()
	check(w1.damageMeterType == T.Dps and w1.typeName:GetText() == "DPS", "picking DPS switches the window")
	check(rows[1].value:GetText() == "150 (1.5K)", "DPS rows lead with the rate")
	check(DamageMeterPerCharacterSettings.windowDataList[1].damageMeterType == T.Dps, "and the choice is saved")

	DM.byType[S.Overall][T.Interrupts] = session({ source("Bob", "ROGUE", 3, 0.3) })
	M.SetWindowType(w1, T.Interrupts)
	check(rows[1].value:GetText() == "3", "interrupts show a count alone")

	DM.byType[S.Overall][T.EnemyDamageTaken] = session({ boar })
	M.SetWindowType(w1, T.EnemyDamageTaken)
	check(not rows[1].icon:IsShown(), "enemy damage taken has no icons")

	M.SetWindowType(w1, T.AvoidableDamageTaken)
	check(shownRows(w1.list) == 0 and w1.notice:GetText():find("avoid"), "avoidable damage says why it is empty")
	M.SetWindowType(w1, T.DamageDone)
	check(w1.notice:GetText() == "", "other lists say nothing")

	-- the session menu ----------------------------------------------------------------
	DM.available = { { sessionID = 1, name = "", durationSeconds = 65 }, { sessionID = 2, name = "Onyxia", durationSeconds = 125 } }
	click(w1.sessionButton)
	do
		local menu = DamageMeterMenu.menu
		check(texts(menu) == "Combat 1 [1:05]|Onyxia [2:05]||Current Segment|Overall",
			"the session menu: each fight with its length, then Current Segment and Overall")
		check(menu[5].checked and not menu[4].checked and not menu[1].checked, "Overall is ticked")
		DM.byID[2] = { [T.DamageDone] = session({ bob }, 125) }
		menu[2].func()
	end
	check(w1.sessionID == 2 and w1.sessionType == nil and w1.sessionName:GetText() == "2", "picking a fight shows its number")
	check(rows[1].name:GetText() == "1. Bob" and shownRows(w1.list) == 1, "and its rows")
	check(w1.timer:GetText() == "[2:05] ", "an earlier fight always shows how long it was")
	check(DamageMeterPerCharacterSettings.windowDataList[1].sessionType == nil
		and DamageMeterPerCharacterSettings.windowDataList[1].sessionID == nil, "a fight's number is not saved")
	calls = DM.sessionCalls
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	check(DM.sessionCalls == calls, "a window on a fight ignores the Overall update")
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 2)
	check(DM.sessionCalls > calls, "and takes its own")
	click(w1.sessionButton)
	DamageMeterMenu.menu[4].func()
	check(w1.sessionType == S.Current and w1.sessionName:GetText() == "C", "Current Segment reads C")
	calls = DM.sessionCalls
	FireEvent("DAMAGE_METER_CURRENT_SESSION_UPDATED")
	check(DM.sessionCalls > calls, "a new current fight redraws it")
	M.SetWindowSession(w1, S.Overall, nil)

	-- the breakdown ---------------------------------------------------------------------
	DM.names[116] = "Frostbolt"
	DM.spells["0xAlice"] = { maxAmount = 1000, totalAmount = 1500, combatSpells = {
		{ spellID = 133, totalAmount = 1000, amountPerSecond = 100 },
		{ spellID = 116, totalAmount = 500, amountPerSecond = 50, creatureName = "Water Elemental" },
	} }
	click(rows[1])
	local breakdown = w1.breakdown
	check(breakdown:IsShown(), "clicking a row opens its breakdown")
	do
		local last = DM.sourceCalls[#DM.sourceCalls]
		check(last[1] == "type" and last[2] == S.Overall and last[3] == T.DamageDone and last[4] == "0xAlice",
			"asked for by the window's session, type and the row's unit")
		local spellRows = breakdown.list.rows
		check(spellRows[1].name:GetText() == "Fireball" and spellRows[1].value:GetText() == "1.0K (100) 67%",
			"Fireball   1.0K (100) 67%: a breakdown always shows everything")
		check(spellRows[2].name:GetText() == "Frostbolt (Water Elemental)", "a pet's spell names the pet")
		check(spellRows[1].icon.texture == "icon133", "spells show their icon")
		check(near(spellRows[1].bar.barColor[1], 0.41), "in the unit's class colour")
		local point, relativeTo, relativePoint = breakdown:GetPoint(1)
		check(point == "TOPRIGHT" and relativeTo == w1 and relativePoint == "TOPLEFT",
			"a window on the right half of the screen opens it to the left")
		check(not breakdown.close:IsShown(), "no close button on a passing breakdown")
	end
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	DM.mouseDown, DM.over = true, breakdown
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	check(breakdown:IsShown(), "a click inside it keeps it")
	DM.mouseDown = nil
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	DM.mouseDown, DM.over = true, nil
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	check(not breakdown:IsShown(), "a click anywhere else closes it")
	DM.mouseDown = nil

	DM.shift = true
	click(rows[1])
	DM.shift = nil
	check(breakdown:IsShown() and breakdown.close:IsShown(), "shift-click pins it, with a close button")
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	DM.mouseDown = true
	breakdown.scripts.OnUpdate(breakdown, 0.1)
	DM.mouseDown = nil
	check(breakdown:IsShown(), "a pinned breakdown survives a click elsewhere")
	-- its rows follow the unit's total
	local sourceCalls = #DM.sourceCalls
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	check(#DM.sourceCalls == sourceCalls, "an update that changes nothing for the unit leaves the breakdown alone")
	alice.totalAmount = 1600
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	check(#DM.sourceCalls == sourceCalls + 1, "a new total refreshes it")
	click(breakdown.close)
	check(not breakdown:IsShown(), "its button closes it")

	-- deaths open the recap
	DM.byType[S.Overall][T.Deaths] = session({ source("Bob", "ROGUE", 1, 0, { deathRecapID = 7, deathTimeSeconds = 65 }) })
	DM.recaps[7] = {
		{ event = "SPELL_DAMAGE", spellId = 133, amount = 900, overkill = 100, currentHP = 0, sourceName = "Kael" },
		{ event = "SWING_DAMAGE", amount = 200, currentHP = 800, sourceName = "Boar" },
	}
	M.SetWindowType(w1, T.Deaths)
	check(rows[1].name:GetText() == "Bob" and rows[1].value:GetText() == "1m 5s" and near(rows[1].bar.value, 1),
		"a death: the name, a full bar and when it happened")
	click(rows[1])
	check(DamageMeterDeathRecap and DamageMeterDeathRecap:IsShown() and not breakdown:IsShown(),
		"clicking a death opens the recap, not a breakdown")
	do
		local lines = DamageMeterDeathRecap.lines
		check(lines[1]:IsShown() and lines[2]:IsShown() and not lines[3]:IsShown(), "one line per hit")
		check(lines[2].amount:GetText() == "-900 (100 overkill)" and lines[2].what:GetText() == "Fireball - Kael",
			"the killing blow last, with its overkill")
		check(lines[1].health:GetText() == "80%", "and the health each hit landed on")
	end
	DamageMeterDeathRecap:Hide()
	M.SetWindowType(w1, T.DamageDone)

	-- the settings menu -------------------------------------------------------------------
	click(w1.cog)
	check(texts(DamageMeterMenu.menu) == "Settings|Edit Mode||Make Noninteractive|Reset Data|Delete Window||Create New Window",
		"the first window's menu (it cannot be locked)")
	check(byText(DamageMeterMenu.menu, "Delete Window").disabled and not byText(DamageMeterMenu.menu, "Create New Window").disabled,
		"the first window cannot be deleted")
	byText(DamageMeterMenu.menu, "Settings").func()
	check(DM.opened == CenturionCombatOptionsPanel, "Settings opens the options page")
	byText(DamageMeterMenu.menu, "Reset Data").func()
	check(DM.resets == 1, "Reset Data clears every session")
	calls = DM.sessionCalls
	FireEvent("DAMAGE_METER_RESET")
	check(DM.sessionCalls > calls, "and the windows redraw")

	DM.noArt = true    -- the next window is built without the generated sheet
	byText(DamageMeterMenu.menu, "Create New Window").func()
	DM.noArt = nil
	local w2 = M.GetWindow(2)
	check(w2 and w2:IsShown() and w2.damageMeterType == T.DamageDone and w2.sessionType == S.Overall,
		"Create New Window: a second window on Damage Done, Overall")
	check(w2.cog:GetNormalTexture().texture == "Interface\\Icons\\INV_Misc_Gear_01", "stock art stands in for a missing sheet")
	check(near(w2:GetLeft(), meter:GetLeft() + 40) and near(w2:GetTop(), meter:GetTop() - 40) and near(w2:GetWidth(), 400)
		and near(w2:GetHeight(), 200), "stepped down and right from the first, 400 x 200")
	do
		local saved = DamageMeterPerCharacterSettings.windowDataList[2]
		check(saved.shown == true and saved.left and saved.top and near(saved.width, 400), "saved with its place and size")
	end
	click(w2.cog)
	check(texts(DamageMeterMenu.menu) == "Settings|Edit Mode||Lock Window|Make Noninteractive|Reset Data|Delete Window||Create New Window",
		"other windows can be locked")
	w2.scripts.OnDragStart(w2)
	check(w2.dragged and w2.moving, "and dragged")
	w2.scripts.OnDragStop(w2)
	w2.dragged = nil
	byText(DamageMeterMenu.menu, "Lock Window").func()
	w2.scripts.OnDragStart(w2)
	check(not w2.dragged, "a locked window stays put")
	w2.grip.scripts.OnMouseDown(w2.grip, "LeftButton")
	check(not w2.sizingFrom, "and keeps its size")
	click(w2.cog)
	check(byText(DamageMeterMenu.menu, "Unlock Window") and DamageMeterPerCharacterSettings.windowDataList[2].locked == true,
		"its menu now offers Unlock Window")
	byText(DamageMeterMenu.menu, "Unlock Window").func()
	w2.grip.scripts.OnMouseDown(w2.grip, "LeftButton")
	check(w2.sizingFrom == "BOTTOMRIGHT", "unlocked, the corner grip sizes it")
	w2.grip.scripts.OnMouseUp(w2.grip)
	w1.scripts.OnDragStart(w1)
	check(not w1.dragged, "the first window is only moved in Edit Mode")

	byText(DamageMeterMenu.menu, "Create New Window").func()
	local w3 = M.GetWindow(3)
	check(w3 and w3:IsShown(), "a third window")
	click(w3.cog)
	check(byText(DamageMeterMenu.menu, "Create New Window").disabled and not M.NewWindow(), "three is the most")
	click(w2.cog)
	byText(DamageMeterMenu.menu, "Delete Window").func()
	check(not w2:IsShown() and DamageMeterPerCharacterSettings.windowDataList[2].shown == false, "Delete Window puts one away")
	check(M.NewWindow() == w2 and w2:IsShown(), "its slot is the next to be used")
	M.DeleteWindow(w2)
	M.DeleteWindow(w3)

	-- click-through --------------------------------------------------------------------------
	click(w1.cog)
	byText(DamageMeterMenu.menu, "Make Noninteractive").func()
	check(not w1:IsMouseEnabled() and not w1.typeButton:IsMouseEnabled() and not w1.sessionButton:IsMouseEnabled()
		and not rows[1]:IsMouseEnabled() and not w1.grip:IsMouseEnabled(), "a noninteractive window lets clicks through")
	check(w1.cog:IsMouseEnabled() ~= false and w1.minimize:IsMouseEnabled() ~= false, "but its cog and minimize button still work")
	FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
	check(not rows[1]:IsMouseEnabled(), "rows drawn later let clicks through too")
	click(w1.cog)
	check(byText(DamageMeterMenu.menu, "Make Interactive"), "the menu offers the way back")
	byText(DamageMeterMenu.menu, "Make Interactive").func()
	check(w1:IsMouseEnabled() and rows[1]:IsMouseEnabled(), "and it works")

	-- minimize ---------------------------------------------------------------------------------
	click(w1.minimize)
	check(not w1.body:IsShown() and w1.header:IsShown() and DamageMeterPerCharacterSettings.windowDataList[1].minimized == true,
		"minimized: only the header is left")
	click(w1.minimize)
	check(w1.body:IsShown() and not DamageMeterPerCharacterSettings.windowDataList[1].minimized, "and back")

	-- the player's own row stays in sight ----------------------------------------------------
	do
		local many = {}
		for i = 1, 20 do
			many[i] = source("Unit" .. i, "WARRIOR", 2100 - i * 100, 10)
		end
		many[20].isLocalPlayer = true
		DM.byType[S.Overall][T.DamageDone] = session(many)
		FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
		local list, pinned = w1.list, w1.pinned
		check(shownRows(list) == 20 and list.slider:IsShown(), "twenty rows scroll")
		check(pinned:IsShown() and pinned.name:GetText() == "20. Unit20" and pinned:GetPoint(1) == "BOTTOMLEFT",
			"the player's row is held at the bottom while it is below")
		list.scroll.scripts.OnMouseWheel(list.scroll, -1)
		check(near(list.offset, 40), "the wheel moves two rows")
		FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
		check(near(list.offset, 40), "an update keeps the scroll position")
		list:SetOffset(9999)
		check(near(list.offset, list:MaxOffset()) and not pinned:IsShown(), "scrolled to it, the copy goes")
		many[20].isLocalPlayer, many[1].isLocalPlayer = nil, true
		FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.DamageDone, 0)
		check(pinned:IsShown() and pinned.name:GetText() == "1. Unit1" and pinned:GetPoint(1) == "TOPLEFT",
			"and it is held at the top while it is above")
		FireEvent("DAMAGE_METER_RESET")
		check(near(list.offset, 0) and not pinned:IsShown(), "a reset starts the list at the top")
		DM.byType[S.Overall][T.Deaths] = session(many)
		M.SetWindowType(w1, T.Deaths)
		check(not pinned:IsShown(), "deaths do not hold the player's row")
		M.SetWindowType(w1, T.DamageDone)
	end

	print("damage meter alone: all passed")
	return
end

-- saved windows and Edit Mode ------------------------------------------------------
local function overlayOf(key)
	for _, c in ipairs(CenturionEditModeOverlays.children) do
		if c.sys and c.sys.key == key then return c end
	end
end

DamageMeterPerCharacterSettings = { windowDataList = {
	[1] = { damageMeterType = T.HealingDone, sessionType = S.Current, shown = true, minimized = true },
	[2] = { damageMeterType = "bogus", shown = true },
	[3] = { damageMeterType = T.DamageTaken, shown = true, locked = true, nonInteractive = true,
		left = 300, top = -200, width = 250, height = 700 },
} }
CENTURION_EDIT_MODE = {
	version = 1, showGrid = false, snap = false, gridSpacing = 40,
	active = { ["Centurion-Tester"] = "Mine" },
	layouts = { Mine = {
		DamageMeter = { point = "TOPLEFT", x = 20, y = -300, width = 300, height = 200, barHeight = 20, padding = 6,
			opacity = 80, background = 25, textSize = 120, meterStyle = "thin", numbers = "complete",
			visibility = "combat", showIcon = false, classColor = false },
	} },
}
FireEvent("PLAYER_LOGIN")
FireEvent("PLAYER_ENTERING_WORLD")
local meter = DamageMeter
local w1, w3 = M.GetWindow(1), M.GetWindow(3)

check(w1.damageMeterType == T.HealingDone and w1.sessionType == S.Current and w1.sessionName:GetText() == "C"
	and w1.typeName:GetText() == "Healing Done", "the first window comes back on Healing Done, Current Segment")
check(w1.minimized and not w1.body:IsShown(), "minimized as it was left")
check(not M.GetWindow(2), "a damaged entry is passed over")
check(w3 and w3.damageMeterType == T.DamageTaken and w3.sessionType == S.Overall,
	"a window saved on a fight comes back on Overall")
check(w3.locked and not w3:IsMouseEnabled(), "locked and noninteractive as saved")
check(near(w3:GetLeft(), 300) and near(w3:GetTop(), 1080 - 200) and near(w3:GetWidth(), 250) and near(w3:GetHeight(), 400),
	"where it was, its height brought back inside the limit")

check(not meter:IsShown() and near(meter:GetWidth(), 400), "disabled: hidden, and no layout applied")
setCVar("1")
check(near(meter:GetWidth(), 300) and near(meter:GetHeight(), 200), "enabled: the saved Frame Width and Frame Height")
do
	local point, relativeTo, _, x, y = meter:GetPoint(1)
	check(point == "TOPLEFT" and relativeTo == UIParent and near(x, 20) and near(y, -300), "where the layout put it")
end
check(near(w1:GetAlpha(), 0.8) and near(w3:GetAlpha(), 0.8), "Transparency 80% on every window")
check(near(w1.background:GetAlpha(), 0.25), "Background 25%")
do
	local look = M.GetLook()
	check(look.style == E.DamageMeterStyle.Thin and look.numbers == E.DamageMeterNumbers.Complete and look.barHeight == 20
		and look.spacing == 6 and near(look.textScale, 1.2) and not look.showIcons and not look.classColor,
		"style, numbers, bar height, padding, text size, icon and colour settings")
end
check(not meter:IsShown(), "Visibility is In Combat: hidden out of combat")
DM.combat = true
FireEvent("PLAYER_REGEN_DISABLED")
check(meter:IsShown(), "shown in combat")

M.SetWindowMinimized(w1, false)
DM.byType[S.Current] = { [T.HealingDone] = session({ source("Alice", "PRIEST", 1500, 150),
	source("Grom", "WARRIOR", 1000, 100, { sourceDisplayType = E.DamageMeterSourceDisplayType.Enemy }) }) }
FireEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED", T.HealingDone, 0)
do
	local rows = w1.list.rows
	check(rows[1].value:GetText() == "1.5K (150) 60%", "Complete numbers")
	check(not rows[1].icon:IsShown(), "no icons")
	check(near(rows[1].bar.barColor[1], 0.792) and near(rows[2].bar.barColor[2], 0.965),
		"class colours off: allies purple, enemies yellow")
	check(near(rows[1]:GetHeight(), 20), "rows 20 high")
	local _, _, _, _, y = rows[2]:GetPoint(1)
	check(near(y, -26), "6 apart")
	local point, relativeTo = rows[1].name:GetPoint(1)
	check(point == "TOPLEFT" and relativeTo == rows[1], "Thin: the text sits on its own line above the bar")
end
DM.combat = nil
FireEvent("PLAYER_REGEN_ENABLED")
check(not meter:IsShown(), "and hidden after")

-- Edit Mode
M.SetWindowMinimized(w1, true)
CenturionEditMode_Open()
check(meter:IsShown() and overlayOf("DamageMeter"):IsShown(), "Edit Mode shows the meter and its box whatever Visibility says")
check(overlayOf("DamageMeter").label:GetText() == "Damage Meter", "named Damage Meter")
check(w1.body:IsShown(), "a minimized window opens for the visit")
do
	local rows, n = w1.list.rows, 0
	for _, row in ipairs(rows) do
		if row:IsShown() then n = n + 1 end
	end
	check(n == 7 and rows[1].name:GetText() == "1. Death Knight" and rows[7].name:GetText() == "7. Paladin",
		"with seven sample rows")
	check(near(rows[1].bar.value, 100) and near(rows[7].bar.value, 50), "from 100 down to 50")
	local before = #DM.sourceCalls
	rows[1].scripts.OnClick(rows[1])
	check(#DM.sourceCalls == before and not w1.breakdown:IsShown(), "sample rows have no breakdown")
end

local box = overlayOf("DamageMeter")
box.scripts.OnMouseDown(box, "LeftButton")
box.scripts.OnMouseUp(box, "LeftButton")
local page
for _, child in ipairs(CenturionEditModeSettings.children) do
	if child.controls and child:IsShown() then page = child end
end
check(page and #page.controls == 12, "twelve settings, no generic Show box")
local byLabel = {}
for _, control in ipairs(page.controls) do byLabel[control.def.label] = control end
for _, label in ipairs({ "Style", "Numbers", "Frame Width", "Frame Height", "Bar Height", "Padding", "Transparency",
		"Background", "Text Size", "Visibility", "Show Class Icon", "Show Class Color" }) do
	check(byLabel[label], "a setting called " .. label)
end
byLabel["Frame Width"].scripts.OnValueChanged(byLabel["Frame Width"], 500)
check(near(meter:GetWidth(), 500) and near(w1:GetWidth(), 500), "Frame Width 500 widens the meter and its window")
byLabel["Bar Height"].scripts.OnValueChanged(byLabel["Bar Height"], 30)
check(near(w1.list.rows[1]:GetHeight(), 30), "Bar Height 30")
byLabel["Show Class Color"]:SetChecked(true)
byLabel["Show Class Color"].scripts.OnClick(byLabel["Show Class Color"])
check(near(w1.list.rows[1].bar.barColor[1], 0.77), "Show Class Color colours the sample rows")
check(CenturionEditMode_SetSetting("DamageMeter", "meterStyle", "bordered") and M.GetLook().style == E.DamageMeterStyle.Bordered,
	"a setting can be changed from outside its page")

-- the corner handle writes Frame Width and Frame Height
local grip = meter.editGrip
check(grip and grip:IsShown(), "a size handle on the meter's corner")
MOCK.cursorX, MOCK.cursorY = 800, 400
grip.scripts.OnMouseDown(grip, "LeftButton")
MOCK.cursorX, MOCK.cursorY = 850, 370
grip.scripts.OnUpdate(grip, 0.01)
check(near(meter:GetWidth(), 550) and near(meter:GetHeight(), 230), "dragging it 50 right and 30 down: 550 x 230")
MOCK.cursorX, MOCK.cursorY = 2000, 2000
grip.scripts.OnUpdate(grip, 0.01)
check(near(meter:GetWidth(), 600) and near(meter:GetHeight(), 120), "inside Forever's limits, 200-600 by 120-400")
grip.scripts.OnMouseUp(grip)
check(grip.scripts.OnUpdate == nil, "letting go ends the drag")

-- switching the meter off in Edit Mode takes the box away
setCVar("0")
check(not overlayOf("DamageMeter"):IsShown() and not meter:IsShown() and not grip:IsShown(), "meter off: no box, no meter")
check(near(meter:GetWidth(), 400), "and its defaults underneath")
setCVar("1")
check(overlayOf("DamageMeter"):IsShown() and meter:IsShown() and near(meter:GetWidth(), 600), "on again: the box and its layout are back")

CenturionEditModeManager:Hide()
for _, popup in ipairs({ "CENTURION_EDITMODE_UNSAVED" }) do
	local dialog = StaticPopupDialogs and StaticPopupDialogs[popup]
	if dialog and dialog.OnCancel then dialog.OnCancel(nil, { close = true }) end
end
check(not w1.body:IsShown() and not grip:IsShown(), "leaving Edit Mode minimizes the window again")
print("damage meter with Edit Mode: all passed")
