-- Loaded last by test_cooldown_viewer.py, once without and once with the real Edit Mode.
local function check(cond, msg)
	if not cond then error("FAIL: " .. msg, 2) end
	print("ok   " .. msg)
end
local function near(a, b) return a and b and math.abs(a - b) <= 0.01 end
local function same(list, want)
	if #list ~= #want then return false end
	for i, v in ipairs(want) do
		if list[i] ~= v then return false end
	end
	return true
end
local function show(list) return "{" .. table.concat(list, ",") .. "}" end

local M = CenturionCooldownViewer
local Data, Layouts, Alerts, GroupBuffs = M.Data, M.Layouts, M.Alerts, M.GroupBuffs
local Category = Enum.CooldownViewerCategory
local AlertType, AlertEvent = Enum.CooldownViewerAlertType, Enum.CooldownViewerAlertEventType
local AlertStatus, Status = Enum.CooldownViewerAddAlertStatus, Enum.CooldownLayoutStatus
local essential, utility = EssentialCooldownViewer, UtilityCooldownViewer
local buffIcons, buffBars = BuffIconCooldownViewer, BuffBarCooldownViewer
local viewers = { essential, utility, buffIcons, buffBars }
local manager = M.manager

-- the manager's CVar poll and the items' own timers
local function tick(seconds)
	CV.now = CV.now + (seconds or 0)
	manager.scripts.OnUpdate(manager, 0.3)
end
local function setCVar(value)
	CV.cvars.cooldownViewerEnabled = value
	tick(0)
end
local function ids(category, unlearned) return Data:GetOrderedIDs(category, unlearned) end
-- back to a character with nothing saved
local function reset()
	CENTURION_COOLDOWN_VIEWER = nil
	Layouts:Load("")
	Data:Refresh()
end
local function itemOf(viewer, id)
	for _, frame in ipairs(viewer.frames) do
		if frame.item and frame.item.id == id then return frame end
	end
end
local function xy(frame)
	local _, _, _, x, y = frame:GetPoint(1)
	return x, y
end
local function isAt(frame, x, y)
	local fx, fy = xy(frame)
	return near(fx, x) and near(fy, y)
end

if WITH_EDIT_MODE then
	-- a saved layout that places and sets up the Utility viewer
	CENTURION_EDIT_MODE = {
		version = 1, showGrid = false, snap = false, gridSpacing = 40,
		active = { ["Centurion-Tester"] = "Mine" },
		layouts = { Mine = {
			CooldownViewerUtility = { point = "CENTER", x = 0, y = -120, orientation = "V", iconLimit = 3,
				iconDirection = "right", padding = 6, opacity = 70, visibility = "combat", scale = 1.5,
				showTooltips = false },
		} },
	}
end

-- the client's functions under the modern names -------------------------------
check(Category.Essential == 0 and Category.Utility == 1 and Category.TrackedBuff == 2 and Category.TrackedBar == 3,
	"the four viewer categories keep their numbers")
check(Enum.CooldownSetSpellFlags.HideAura == 1 and Enum.CooldownSetSpellFlags.HideByDefault == 2, "row flags")
check(same(C_CooldownViewer.GetCooldownViewerCategorySet(Category.Essential), { 101, 102 }),
	"GetCooldownViewerCategorySet lists the learned cooldowns")
check(same(C_CooldownViewer.GetCooldownViewerCategorySet(Category.Essential, true), { 101, 102, 103 }),
	"and the unlearned ones when asked")
check(C_CooldownViewer.GetCooldownViewerCooldownInfo(102).overrideSpellID == 1003, "GetCooldownViewerCooldownInfo passes the row on")
do
	local buffs = C_CooldownViewer.GetGroupBuffItems()
	check(#buffs == 2 and buffs[1].name == "Fortitude" and buffs[1].iconID == "icon1012", "group buffs get a name and an icon")
end
check(C_CooldownViewer.IsCooldownViewerAvailable(), "IsCooldownViewerAvailable")
check(MOCK.savedPerCharacter == "CENTURION_COOLDOWN_VIEWER", "the layouts are saved per character")

-- start up, switched off ------------------------------------------------------
FireEvent("VARIABLES_LOADED")
FireEvent("PLAYER_LOGIN")
FireEvent("PLAYER_ENTERING_WORLD")
for _, viewer in ipairs(viewers) do
	check(not viewer:IsShown(), viewer.def.name .. " is hidden while cooldownViewerEnabled is 0")
end
check(not (manager.events and manager.events.SPELL_UPDATE_COOLDOWN), "and the manager listens to no cooldown event")

-- where each cooldown starts --------------------------------------------------
check(same(ids(Category.Essential), { 101, 102 }) and same(ids(Category.Essential, true), { 101, 102, 103 }),
	"Essential: the learned ones, in the table's order")
check(same(ids(Category.Utility), { 104, 105 }) and same(ids(Category.HiddenActive), { 106 }),
	"a row flagged hide-by-default starts under Not Displayed")
check(same(ids(Category.TrackedBuff), { 201, 203 }) and same(ids(Category.HiddenPassive), { 202 })
	and #ids(Category.TrackedBar) == 0, "buffs: Tracked Buffs, none as bars, one not displayed")
check(same(ids(Category.EquipSlotEssential), { 301 }), "the trinket row waits under Items")
check(Data:GetItem(101).kind == "active" and Data:GetItem(201).kind == "passive", "cooldowns are active, buffs passive")
check(Layouts:GetActiveID() == M.STARTER_LAYOUT_ID and Layouts:GetActiveName() == "Starter Layout" and #Layouts.list == 0,
	"a new character is on the Starter Layout")

-- moving cooldowns ------------------------------------------------------------
check(Data:Move(102, Category.Essential, 101) == Status.Success and same(ids(Category.Essential), { 102, 101 }),
	"a cooldown moves in front of another")
check(#Layouts.list == 1 and Layouts:GetActiveName() == "Mage" and Layouts:IsDirty(),
	"changing the Starter Layout starts a layout named after the class")
check(Data:Move(101, Category.Utility) == Status.Success and same(ids(Category.Utility), { 104, 105, 101 })
	and same(ids(Category.Essential), { 102 }), "moved to another category it goes to that category's end")
check(Data:Move(101, Category.Utility, 104) == Status.Success and same(ids(Category.Utility), { 101, 104, 105 }),
	"and can be reordered there")
check(Data:Move(101, Category.TrackedBuff) == Status.InvalidOrderChange, "a cooldown cannot become a tracked buff")
check(Data:Move(201, Category.Essential) == Status.InvalidOrderChange, "nor a buff a cooldown")
check(Data:Move(101, Category.Utility, 101) == Status.InvalidOrderChange, "nor go in front of itself")
check(Data:Move(101, Category.Utility, 102) == Status.InvalidOrderChange, "nor in front of one from another category")
check(Data:Move(999, Category.Utility) == Status.InvalidOrderChange, "an unknown cooldown is refused")
check(Data:SetCategory(106, Category.Essential) == Status.Success and same(ids(Category.Essential), { 102, 106 }),
	"a hidden cooldown can be put on a bar")
check(Data:SetCategory(106, Category.HiddenActive) == Status.Success and Layouts:GetActive().category[106] == nil,
	"sent back it is at its default again")
check(Data:SetCategory(301, Category.Essential) == Status.Success and same(ids(Category.Essential), { 102, 301 }),
	"the trinket row can be put on Essential")
check(Data:SetCategory(301, Category.TrackedBuff) == Status.InvalidOrderChange, "but not on the buffs")
check(Data:SetCategory(201, Category.TrackedBar) == Status.Success and same(ids(Category.TrackedBar), { 201 })
	and same(ids(Category.TrackedBuff), { 203 }), "a buff moves to Tracked Bars")

-- saving and loading ----------------------------------------------------------
do
	local text = Layouts:Serialize()
	check(string.sub(text, 1, 4) == "CCV1", "the saved text starts with its header")
	check(Layouts:Save() and CENTURION_COOLDOWN_VIEWER.layoutData == text and not Layouts:IsDirty(),
		"Save writes it to the saved variable")
	check(C_CooldownViewer.GetLayoutData() == text, "GetLayoutData reads it back")
	check(not Layouts:Save(), "nothing to save twice")
	Layouts:Load(text)
	Data:Refresh()
	check(Layouts:Serialize() == text, "loading it gives the same layouts")
	check(Layouts:GetActiveName() == "Mage" and same(ids(Category.Utility), { 101, 104, 105 })
		and same(ids(Category.Essential), { 102, 301 }) and same(ids(Category.TrackedBar), { 201 }),
		"with the same order and categories")
	Layouts:Load("something else")
	check(#Layouts.list == 0 and Layouts:GetActiveID() == M.STARTER_LAYOUT_ID, "text that is not ours loads as nothing")
	Layouts:Load(text)
	Data:Refresh()
end

-- layouts ---------------------------------------------------------------------
check(not Layouts:IsValidName("") and not Layouts:IsValidName("  ") and not Layouts:IsValidName("starter layout")
	and not Layouts:IsValidName(string.rep("x", 33)) and not Layouts:IsValidName("mage") and Layouts:IsValidName("Raid"),
	"a name must be new, 1 to 32 letters, and not the starter's")
do
	local mage = Layouts:GetActive()
	local status, raid = Layouts:Create("Raid: 50%|x", mage)
	check(status == Status.Success and Layouts:GetActive() == raid and same(raid.order, mage.order)
		and raid.category[101] == Category.Utility, "a copy takes the order and categories and becomes active")
	Layouts:Load(Layouts:Serialize())
	check(Layouts:GetActiveName() == "Raid: 50%|x", "a name with odd characters survives saving")
	check(Layouts:Rename(Layouts:GetActiveID(), "Mage") == Status.InvalidLayoutName, "renaming to a taken name is refused")
	check(Layouts:Rename(Layouts:GetActiveID(), " Raid ") == Status.Success and Layouts:GetActiveName() == "Raid",
		"renaming trims the name")
	check(Layouts:Create("Empty") == Status.Success and same(ids(Category.Essential), { 101, 102 }),
		"an empty layout shows the starter order")
	check(Layouts:Create("Four") == Status.Success and Layouts:Create("Five") == Status.Success, "up to five layouts")
	check(Layouts:Create("Six") == Status.TooManyLayouts and #Layouts:ForTag() == 5, "a sixth is refused")
	check(Layouts:SetActive(M.STARTER_LAYOUT_ID) and Layouts:GetActive() == nil, "back to the Starter Layout")
	check(Data:Move(102, Category.Essential, 101) == Status.AttemptToModifyDefaultLayoutWouldCreateTooManyLayouts
		and same(ids(Category.Essential), { 101, 102 }), "with five layouts the Starter Layout cannot be changed")
	local five = Layouts:ForTag()[5]
	check(Layouts:SetActive(five.id) and Layouts:Delete(five.id) and Layouts:GetActiveID() == M.STARTER_LAYOUT_ID
		and #Layouts:ForTag() == 4, "deleting the active layout falls back to the starter")
	check(not Layouts:SetActive(12345), "a layout that does not exist cannot be made active")

	-- sharing: one layout as text, taken in under a new name
	local shared = Layouts:Serialize(Layouts:ForTag()[1])
	check(Layouts:Import(shared, "Borrowed") == Status.Success and Layouts:GetActiveName() == "Borrowed"
		and same(ids(Category.Utility), { 101, 104, 105 }), "Import makes a layout from shared text")
	check(Layouts:Delete(Layouts:GetActiveID()) and Layouts:Import("nonsense", "Other") == Status.InvalidLayoutName,
		"and refuses text that is no layout")

	-- Revert goes back to the last save
	Layouts:Save()
	Layouts:SetActive(Layouts:ForTag()[1].id)
	Data:Move(105, Category.Utility, 101)
	check(same(ids(Category.Utility), { 105, 101, 104 }) and Layouts:IsDirty(), "a change waits to be saved")
	Layouts:Revert()
	check(Layouts:GetActiveID() == M.STARTER_LAYOUT_ID and not Layouts:IsDirty() and same(ids(Category.Utility), { 104, 105 }),
		"Revert undoes it")

	Layouts:SetActive(Layouts:ForTag()[1].id)
	Layouts:ResetActive()
	check(Layouts:GetActiveName() == "Mage" and same(ids(Category.Utility), { 104, 105 }) and same(ids(Category.Essential), { 101, 102 }),
		"Reset to Default empties the layout and keeps it")
end

-- alerts ----------------------------------------------------------------------
reset()
check(same(Alerts:ValidEvents(101), { AlertEvent.Available, AlertEvent.OnCooldown }), "a cooldown can alert when available or on cooldown")
check(same(Alerts:ValidEvents(201), { AlertEvent.OnAuraApplied, AlertEvent.OnAuraRemoved, AlertEvent.PandemicTime }),
	"a buff when applied, removed or about to run out")
do
	local a, b = Alerts:Add(101, AlertType.Sound, AlertEvent.Available, "ding1")
	check(a == AlertStatus.Success and b == Status.Success and #Alerts:Get(101) == 1 and Layouts:GetActiveName() == "Mage",
		"adding an alert on the Starter Layout starts a layout too")
	check(Alerts:Add(101, AlertType.Sound, AlertEvent.Available, "ding1") == AlertStatus.DuplicateAlert, "the same alert twice is refused")
	check(Alerts:Add(101, AlertType.Sound, AlertEvent.OnAuraApplied, "ding1") == AlertStatus.InvalidEventType,
		"a buff event on a cooldown is refused")
	check(Alerts:Add(101, AlertType.Sound, AlertEvent.Available, "nosuchsound") == AlertStatus.InvalidAlertType
		and Alerts:Add(101, AlertType.Visual, AlertEvent.Available, "ding1") == AlertStatus.InvalidAlertType,
		"so is a sound or visual that does not exist")
	Alerts:Add(101, AlertType.Visual, AlertEvent.OnCooldown, "Flash")
	Alerts:Add(101, AlertType.Sound, AlertEvent.OnCooldown, "gong")
	a, b = Alerts:Add(101, AlertType.Sound, AlertEvent.OnCooldown, "cow")
	check(a == AlertStatus.Success and b == Status.TooManyAlerts and #Alerts:Get(101) == 3, "three alerts an item at most")
	check(Alerts:Describe(Alerts:Get(101)[1]) == "Sound: Ding 1 (Available)"
		and Alerts:Describe(Alerts:Get(101)[2]) == "Visual: Flash (On Cooldown)", "an alert reads as type, what and when")
	check(Alerts:Update(101, 3, AlertType.Sound, AlertEvent.Available, "ding1") == AlertStatus.DuplicateAlert,
		"an alert cannot be changed into a copy of another")
	check(Alerts:Update(101, 3, AlertType.Visual, AlertEvent.Available, "MarchingAntsRed") == AlertStatus.Success
		and Alerts:Get(101)[3].payload == "MarchingAntsRed", "but it can be changed")
	Layouts:Load(Layouts:Serialize())
	check(#Alerts:Get(101) == 3 and Alerts:Get(101)[3].type == AlertType.Visual and Alerts:Get(101)[3].event == AlertEvent.Available
		and Alerts:Get(101)[1].payload == "ding1", "alerts survive saving")
	check(Alerts:Remove(101, 2) and #Alerts:Get(101) == 2 and Alerts:Get(101)[2].payload == "MarchingAntsRed", "removing one closes the gap")
	check(not Alerts:Remove(101, 7), "removing one that is not there does nothing")
	check(Alerts:ClearAll(101) and #Alerts:Get(101) == 0 and not Alerts:ClearAll(101), "Clear all Alerts")
	CV.sounds = {}
	Alerts:PlaySound("ding2")
	check(CV.sounds[1] == "Sound\\Interface\\iTellMessage.wav", "a sound alert plays its file")
end

-- group buffs -----------------------------------------------------------------
reset()
do
	local shown, visual = CooldownViewer_IsGroupBuffShown(1012)
	check(shown == true and visual == nil, "a group buff is shown and unmarked to begin with")
	check(GroupBuffs:SetHidden(1012, true) == Status.Success and GroupBuffs:IsHidden(1012), "it can be hidden")
	check(GroupBuffs:SetAlert(1012, "FlashCyan") == Status.Success and GroupBuffs:SetAlert(1012, "ding1") == Status.NoValidAlerts,
		"and given a visual, but only a real one")
	Layouts:Load(Layouts:Serialize())
	shown, visual = CooldownViewer_IsGroupBuffShown(1012)
	check(shown == false and visual == "FlashCyan", "both survive saving")
	GroupBuffs:SetHidden(1012, false)
	GroupBuffs:SetAlert(1012, nil)
	shown, visual = CooldownViewer_IsGroupBuffShown(1012)
	check(shown == true and visual == nil, "and both can be taken back")
end

-- the viewers: switched on ----------------------------------------------------
reset()
setCVar("1")
check(essential:IsShown() and buffIcons:IsShown() and buffBars:IsShown(), "switched on, the viewers show")
check(manager.events.SPELL_UPDATE_COOLDOWN and manager.events.UNIT_AURA, "and the manager listens")
if WITH_EDIT_MODE then
	check(not utility:IsShown() and near(utility:GetAlpha(), 0.7) and near(utility:GetScale(), 1.5),
		"Utility takes its saved Edit Mode settings: in combat only, 70%, 150%")
	local point, relativeTo = utility:GetPoint(1)
	check(point == "CENTER" and relativeTo == UIParent, "and sits where the layout put it")
	-- upright with Icon Direction right (Up): the first icon is the lowest; spacing 6 - 4
	local a, b = itemOf(utility, 104), itemOf(utility, 105)
	check(isAt(a, 0, -32) and isAt(b, 0, 0) and near(utility:GetWidth(), 30) and near(utility:GetHeight(), 62),
		"upright and growing up, with its saved padding")
	check(a.mouse == false, "Show Tooltips off: its icons take no mouse")
	FireEvent("PLAYER_REGEN_DISABLED")
	check(utility:IsShown(), "in combat it shows")
	FireEvent("PLAYER_REGEN_ENABLED")
	check(not utility:IsShown(), "and hides after")
else
	check(utility:IsShown(), "Utility too")
end

-- rows and columns ------------------------------------------------------------
do
	local a, b = itemOf(essential, 101), itemOf(essential, 102)
	check(a and b and essential.shownCount == 2 and a:IsShown() and b:IsShown(), "Essential has its two cooldowns")
	check(near(a:GetWidth(), 50) and near(a:GetHeight(), 50), "as 50 px icons")
	check(isAt(a, 0, 0) and isAt(b, 48, 0) and near(essential:GetWidth(), 98) and near(essential:GetHeight(), 50),
		"side by side, the first on the left")
	essential:ApplySettings({ iconDirection = "left" })
	check(isAt(a, 48, 0) and isAt(b, 0, 0), "Icon Direction left: the first on the right")
	essential:ApplySettings({ orientation = "V", iconDirection = "left" })
	check(isAt(a, 0, 0) and isAt(b, 0, -48) and near(essential:GetWidth(), 50) and near(essential:GetHeight(), 98),
		"upright, the direction reads Down: the first on top")
	essential:ApplySettings({ orientation = "V", iconDirection = "right" })
	check(isAt(a, 0, -48) and isAt(b, 0, 0), "and Up: the first at the bottom")
	essential:ApplySettings({ iconLimit = 1, padding = 10 })
	check(isAt(a, 0, 0) and isAt(b, 0, -56) and near(essential:GetWidth(), 50) and near(essential:GetHeight(), 106),
		"one column: a second row, spaced by the padding")
	essential:ApplySettings({ opacity = 60 })
	check(near(essential:GetAlpha(), 0.6), "opacity 60%")
	essential:ApplySettings(nil)
	check(isAt(b, 48, 0) and near(essential:GetAlpha(), 1), "no saved settings: the defaults")
	check(near(itemOf(utility, 104):GetWidth(), 30), "Utility icons are 30 px")
end

-- cooldowns -------------------------------------------------------------------
do
	local a, b = itemOf(essential, 101), itemOf(essential, 102)
	check(a.icon.texture == "icon1001" and not a.cooldown:IsShown() and not a.icon.desaturated, "ready: the icon, no sweep")
	check(b.icon.texture == "icon1003", "a ranked spell shows the rank in use")
	CV.cooldowns[1001] = { CV.now, 30 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(a.cooldown:IsShown() and a.cooldown.cdStart == CV.now and a.cooldown.cdDuration == 30 and a.icon.desaturated,
		"on cooldown: the sweep runs and the icon greys")
	CV.cooldowns[1001] = { CV.now, 1.5 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(a.cooldown.cdDuration == 1.5 and not a.icon.desaturated, "the global cooldown sweeps without greying")
	CV.cooldowns[1001] = nil
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(not a.cooldown:IsShown() and not a.icon.desaturated, "over: the sweep goes")
	CV.cooldowns[1003] = { CV.now - 2, 8 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(b.cooldown:IsShown() and b.cooldown.cdStart == CV.now - 2 and not a.cooldown:IsShown(), "the rank in use is the one timed")
	CV.cooldowns[1003] = nil

	-- the flash as a cooldown ends
	CV.cooldowns[1001] = { CV.now, 10 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	tick(9)
	check(not a.flash:IsShown(), "no flash a second before the end")
	tick(0.5)
	check(a.flash:IsShown(), "the icon flashes over the last three quarters of a second")
	CV.cooldowns[1001] = nil
	tick(1)
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(not a.flash:IsShown(), "and stops")

	-- usable, mana, range
	local function colour(frame, r, g, b2) local c = frame.icon.color return near(c[1], r) and near(c[2], g) and near(c[3], b2) end
	check(colour(a, 1, 1, 1), "usable: untinted")
	CV.usable.Strike = "nomana"
	FireEvent("SPELL_UPDATE_USABLE")
	check(colour(a, 0.5, 0.5, 1), "not enough mana: blue")
	CV.usable.Strike = "no"
	FireEvent("SPELL_UPDATE_USABLE")
	check(colour(a, 0.4, 0.4, 0.4), "not usable: dark")
	CV.usable.Strike = nil
	CV.target, CV.range.Strike = true, 0
	FireEvent("PLAYER_TARGET_CHANGED")
	check(a.outOfRange:IsShown() and colour(a, 1, 1, 1) and not b.outOfRange:IsShown(), "out of range: shaded red")
	CV.range.Strike = 1
	manager.scripts.OnUpdate(manager, 0.3)
	check(not a.outOfRange:IsShown(), "back in range the shade goes on the next range check")
	CV.target, CV.range.Strike = false, nil
	FireEvent("PLAYER_TARGET_CHANGED")

	-- tooltips
	a.scripts.OnEnter(a)
	check(GameTooltip.lines[1] == "spell:1001", "an icon's tooltip is its spell's")
	b.scripts.OnEnter(b)
	check(GameTooltip.lines[1] == "spell:1003", "the rank in use for a ranked spell")
end

-- a spell's own buff comes before its cooldown --------------------------------
utility:ApplySettings({ visibility = "always" })
do
	local shield, blink = itemOf(utility, 104), itemOf(utility, 105)
	CV.cooldowns[1005] = { CV.now - 5, 60 }
	CV.auras.player = { { name = "Shield", id = 1005, duration = 20, expires = CV.now + 15, count = 3 } }
	FireEvent("UNIT_AURA", "player")
	check(shield.cooldown.cdStart == CV.now - 5 and shield.cooldown.cdDuration == 20 and not shield.icon.desaturated,
		"while the buff is up the sweep is the buff's")
	check(shield.count:IsShown() and shield.count:GetText() == 3, "with its stacks")
	CV.auras.player = {}
	FireEvent("UNIT_AURA", "player")
	check(shield.cooldown.cdDuration == 60 and shield.icon.desaturated and not shield.count:IsShown(),
		"once it is gone the cooldown shows")
	CV.target = true
	CV.auras.target = { { name = "Shield", id = 1005, duration = 20, expires = CV.now + 15 } }
	FireEvent("PLAYER_TARGET_CHANGED")
	check(shield.cooldown.cdDuration == 60, "a self buff is not looked for on the target")
	CV.target, CV.auras.target = false, {}
	CV.cooldowns[1005] = nil
	CV.cooldowns[1006] = { CV.now, 15 }
	CV.auras.player = { { name = "Blink", id = 1006, duration = 4, expires = CV.now + 4 } }
	FireEvent("PLAYER_TARGET_CHANGED")
	check(blink.cooldown.cdDuration == 15 and blink.icon.desaturated, "a row flagged hide-aura keeps showing its cooldown")
	CV.cooldowns[1006], CV.auras.player = nil, {}
	FireEvent("PLAYER_TARGET_CHANGED")
end

-- alerts go off ---------------------------------------------------------------
do
	Alerts:Add(101, AlertType.Sound, AlertEvent.OnCooldown, "ding2")
	Alerts:Add(101, AlertType.Sound, AlertEvent.Available, "ding1")
	Alerts:Add(101, AlertType.Visual, AlertEvent.Available, "MarchingAnts")
	local a = itemOf(essential, 101)
	CV.sounds = {}
	CV.cooldowns[1001] = { CV.now, 1.5 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(#CV.sounds == 0, "the global cooldown sets off no alert")
	CV.cooldowns[1001] = { CV.now, 20 }
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(#CV.sounds == 1 and CV.sounds[1] == "Sound\\Interface\\iTellMessage.wav", "On Cooldown plays its sound once")
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(#CV.sounds == 1, "and not again while the cooldown runs")
	CV.cooldowns[1001] = nil
	FireEvent("SPELL_UPDATE_COOLDOWN")
	check(#CV.sounds == 2 and CV.sounds[2] == "Sound\\Interface\\MapPing.wav", "Available plays its sound")
	check(a.alertEffect and a.alertEffect:IsShown() and a.alertEffect.kind == "ants", "and its visual walks round the icon")
	a.alertEffect.scripts.OnUpdate(a.alertEffect, 1)
	check(a.alertEffect:IsShown() and a.alertEffect.dashes[1]:IsShown(), "for three seconds")
	a.alertEffect.scripts.OnUpdate(a.alertEffect, 2.1)
	check(not a.alertEffect:IsShown(), "then it stops")
	M.PlayVisual(a, "FlashBlue")
	check(a.alertEffect:IsShown() and a.alertEffect.kind == "flash" and a.alertEffect.glow:IsShown()
		and not a.alertEffect.dashes[1]:IsShown(), "a flash visual pulses instead")
	a.alertEffect.scripts.OnUpdate(a.alertEffect, 1.6)
	Alerts:ClearAll(101)
end

-- tracked buffs ---------------------------------------------------------------
do
	local focus, totem = itemOf(buffIcons, 201), itemOf(buffIcons, 203)
	check(focus and totem and buffIcons.shownCount == 0 and not focus:IsShown(), "no buff up: Tracked Buffs shows no icon")
	check(near(buffIcons:GetWidth(), 2 * 40 + 1) and near(buffIcons:GetHeight(), 40), "and keeps the room of two")
	CV.auras.player = { { name = "Focus", id = 1008, duration = 12, expires = CV.now + 9, icon = "focusicon" } }
	FireEvent("UNIT_AURA", "player")
	check(focus:IsShown() and not totem:IsShown() and buffIcons.shownCount == 1 and isAt(focus, 0, 0), "a buff brings its icon")
	check(focus.cooldown.reverse == true and focus.cooldown.cdStart == CV.now - 3 and focus.cooldown.cdDuration == 12
		and focus.icon.texture == "focusicon", "sweeping the other way, with the buff's icon")
	CV.auras.player = { { name = "Clearcast", id = 1009, duration = 15, expires = CV.now + 15 } }
	FireEvent("UNIT_AURA", "player")
	check(focus:IsShown() and focus.cooldown.cdDuration == 15, "a linked buff counts for the same icon")
	focus.scripts.OnEnter(focus)
	check(GameTooltip.lines[1] == "spell:1009", "and is what the tooltip shows")
	CV.auras.player = { { name = "Focus", id = 77777, duration = 30, expires = CV.now + 30 } }
	FireEvent("UNIT_AURA", "player")
	check(focus:IsShown() and focus.cooldown.cdDuration == 30, "a rank the table does not list is matched by name")
	CV.auras.player = {}
	CV.target = true
	CV.auras.target = { { name = "Focus", id = 1008, duration = 8, expires = CV.now + 8, harmful = true } }
	FireEvent("PLAYER_TARGET_CHANGED")
	check(focus:IsShown() and focus.cooldown.cdDuration == 8, "the player's own effect on the target counts")
	CV.target, CV.auras.target = false, {}
	CV.totems[1] = { name = "Fire Totem IV", start = CV.now, duration = 60 }
	FireEvent("PLAYER_TOTEM_UPDATE")
	check(not focus:IsShown() and totem:IsShown() and totem.cooldown.cdDuration == 60 and isAt(totem, 0, 0),
		"a totem counts as its spell's buff")
	CV.totems[1] = nil
	FireEvent("PLAYER_TOTEM_UPDATE")
	check(buffIcons.shownCount == 0, "and goes with it")

	buffIcons:ApplySettings({ hideWhenInactive = false })
	check(buffIcons.shownCount == 2 and focus:IsShown() and focus.icon.desaturated and near(focus:GetAlpha(), 0.6)
		and isAt(totem, 41, 0), "Hide When Inactive off: every tracked buff, faded while it is down")
	buffIcons:ApplySettings(nil)

	-- its alerts
	Alerts:Add(201, AlertType.Sound, AlertEvent.OnAuraApplied, "gong")
	Alerts:Add(201, AlertType.Sound, AlertEvent.OnAuraRemoved, "cow")
	Alerts:Add(201, AlertType.Sound, AlertEvent.PandemicTime, "frog")
	focus = itemOf(buffIcons, 201)
	CV.sounds = {}
	CV.auras.player = { { name = "Focus", id = 1008, duration = 10, expires = CV.now + 10 } }
	FireEvent("UNIT_AURA", "player")
	check(#CV.sounds == 1 and CV.sounds[1] == M.SOUNDS.gong.file, "On Aura Applied")
	tick(6)
	check(#CV.sounds == 1, "nothing at 40% left")
	tick(1.5)
	check(#CV.sounds == 2 and CV.sounds[2] == M.SOUNDS.frog.file, "Pandemic: in the last 30%")
	tick(1)
	check(#CV.sounds == 2, "once")
	CV.auras.player = {}
	FireEvent("UNIT_AURA", "player")
	check(#CV.sounds == 3 and CV.sounds[3] == M.SOUNDS.cow.file, "On Aura Removed")
	Alerts:ClearAll(201)
end

-- tracked bars ----------------------------------------------------------------
do
	check(buffBars.shownCount == 0, "Tracked Bars starts empty")
	Data:SetCategory(201, Category.TrackedBar)
	local bar = itemOf(buffBars, 201)
	check(bar and not bar:IsShown() and itemOf(buffIcons, 201) == nil, "a buff moved there leaves Tracked Buffs")
	CV.auras.player = { { name = "Focus", id = 1008, duration = 20, expires = CV.now + 10, count = 2 } }
	FireEvent("UNIT_AURA", "player")
	check(bar:IsShown() and near(bar:GetWidth(), 220) and near(bar:GetHeight(), 30), "its bar shows, 220 x 30")
	check(near(bar.bar:GetWidth(), 188) and bar.fill:IsShown() and near(bar.fill.w, 94) and bar.pip:IsShown(),
		"half the time left: half the bar, with its edge mark")
	check(bar.name:GetText() == "Focus" and bar.durationText:GetText() == 10 and bar.count:GetText() == 2,
		"named, with the seconds left and the stacks")
	tick(5)
	check(near(bar.fill.w, 47) and bar.durationText:GetText() == 5, "it drains")
	buffBars:ApplySettings({ barContent = "name" })
	check(not bar.iconFrame:IsShown() and bar.name:IsShown() and near(bar.bar:GetWidth(), 220), "Name Only: the bar takes the icon's room")
	buffBars:ApplySettings({ barContent = "icon" })
	check(bar.iconFrame:IsShown() and not bar.name:IsShown(), "Icon Only: no name")
	buffBars:ApplySettings({ barWidth = 150, showTimer = false })
	check(near(bar:GetWidth(), 330) and not bar.durationText:IsShown(), "Bar Width 150%, Show Timer off")
	buffBars:ApplySettings(nil)
	check(near(bar:GetWidth(), 220) and bar.durationText:IsShown(), "and back")
	CV.auras.player = {}
	FireEvent("UNIT_AURA", "player")
	check(not bar:IsShown() and buffBars.shownCount == 0, "the bar goes with the buff")
	Data:SetCategory(201, Category.TrackedBuff)
end

-- the trinket row -------------------------------------------------------------
do
	Data:SetCategory(301, Category.Essential)
	local trinket = itemOf(essential, 301)
	check(trinket and trinket.icon.texture == "trinketicon" and essential.shownCount == 3, "the trinket in slot 13 shows on Essential")
	CV.itemCooldown[13] = { CV.now, 120 }
	FireEvent("BAG_UPDATE_COOLDOWN")
	check(trinket.cooldown.cdDuration == 120 and trinket.icon.desaturated, "with the item's cooldown")
	trinket.scripts.OnEnter(trinket)
	check(GameTooltip.lines[1] == "item 13", "and the item's tooltip")
	CV.itemCooldown[13] = nil
	Data:SetCategory(301, Category.EquipSlotEssential)
	check(essential.shownCount == 2, "sent back to Items it leaves the bar")
end

-- visibility ------------------------------------------------------------------
do
	essential:ApplySettings({ visibility = "combat" })
	check(not essential:IsShown(), "In Combat: hidden out of combat")
	FireEvent("PLAYER_REGEN_DISABLED")
	check(essential:IsShown(), "shown in it")
	FireEvent("PLAYER_REGEN_ENABLED")
	check(not essential:IsShown(), "hidden after")
	essential:ApplySettings({ visibility = "hidden" })
	FireEvent("PLAYER_REGEN_DISABLED")
	check(not essential:IsShown(), "Hidden: never")
	FireEvent("PLAYER_REGEN_ENABLED")
	essential:ApplySettings(nil)
	check(essential:IsShown(), "Always Visible")

	CV.spells[1004][2] = true
	FireEvent("SPELLS_CHANGED")
	check(essential.shownCount == 3 and itemOf(essential, 103), "a newly learned spell joins its viewer")
	CV.spells[1004][2] = false
	FireEvent("SPELLS_CHANGED")
	check(essential.shownCount == 2, "and an unlearned one leaves")

	setCVar("0")
	check(not essential:IsShown() and not buffIcons:IsShown() and not manager.events.SPELL_UPDATE_COOLDOWN,
		"switched off: everything hides and the manager stops listening")
	CV.unavailable = true
	setCVar("1")
	check(not essential:IsShown(), "a class without cooldown data gets no viewer")
	setCVar("0")
	CV.unavailable = nil
	setCVar("1")
	check(essential:IsShown(), "switched on again")
end

-- the options page ------------------------------------------------------------
do
	local box = CenturionCooldownViewerEnableCheck
	check(box.page == CenturionCombatOptionsPanel and box.heading == "Cooldown Manager",
		"its options are a section of Interface > Combat > Timers and Meters")
	check(box.label == "Enable Cooldown Manager" and box.cvar == "cooldownViewerEnabled", "with its Enable box")
	CenturionCooldownViewer_OpenOptions()
	check(CenturionOptions.opened == CenturionCombatOptionsPanel, "the viewers' menu opens that page")
	box:SetChecked(false)
	box.scripts.OnClick(box)
	check(CV.cvars.cooldownViewerEnabled == "0" and not essential:IsShown(), "unticking switches the viewers off at once")
	box:SetChecked(true)
	box.scripts.OnClick(box)
	check(CV.cvars.cooldownViewerEnabled == "1" and essential:IsShown(), "ticking switches them on")
end

-- the Cooldown Settings window ------------------------------------------------
reset()
local window = CooldownViewerSettings
local content = CooldownViewerSettingsScroll.children[1]
content:SetPoint("TOPLEFT", CooldownViewerSettingsScroll, "TOPLEFT", 0, 0)   -- what a scroll frame does with its child
local function shownEntries()
	local list = {}
	for _, child in ipairs(content.children) do
		if child.kind == "Button" and child:IsShown() then table.insert(list, child) end
	end
	return list
end
local function entryOf(key)
	for _, entry in ipairs(shownEntries()) do
		if entry.id == key or entry.spellID == key then return entry end
	end
end
local function sectionOf(title)
	for _, child in ipairs(content.children) do
		if child.kind == "Frame" and child.title and child:IsShown() and child.title:GetText() == title then return child end
	end
end
local function sectionTitles()
	local list = {}
	for _, child in ipairs(content.children) do
		if child.kind == "Frame" and child.title and child:IsShown() then table.insert(list, child.title:GetText()) end
	end
	return list
end
-- the keys of a section's entries, "-" for the empty slot
local function keysIn(title)
	local section, list = sectionOf(title), {}
	for _, entry in ipairs(shownEntries()) do
		if entry.section == section then table.insert(list, entry.empty and "-" or entry.id or entry.spellID) end
	end
	return list
end
local function buttonOf(parent, text)
	for _, child in ipairs(parent.children) do
		if child.kind == "Button" and child:GetText() == text then return child end
	end
end
local function menuItem(menu, text)
	for _, item in ipairs(menu) do
		if item.text == text then return item end
	end
end
local function texts(menu)
	local list = {}
	for _, item in ipairs(menu) do table.insert(list, item.text) end
	return list
end

check(not window:IsShown() and near(window:GetWidth(), 399) and near(window:GetHeight(), 609), "the window is 399 x 609, closed")
CooldownViewerSettings_Show()
check(window:IsShown(), "CooldownViewerSettings_Show opens it")
check(same(sectionTitles(), { "Essential Cooldowns", "Utility Cooldowns", "Not Displayed", "Items" }),
	"Spells: Essential, Utility, Not Displayed and Items: " .. show(sectionTitles()))
check(same(keysIn("Essential Cooldowns"), { 101, 102 }) and same(keysIn("Utility Cooldowns"), { 104, 105 })
	and same(keysIn("Not Displayed"), { 106 }) and same(keysIn("Items"), { 301 }), "each with its cooldowns")
do
	local a, b = entryOf(101), entryOf(102)
	check(near(a:GetWidth(), 38) and isAt(a, 0, -22) and isAt(b, 46, -22), "as 38 px icons, 8 px apart")
	check(a.icon.texture == "icon1001" and b.icon.texture == "icon1003" and not a.bell:IsShown(), "with their spell icons")
	a.scripts.OnEnter(a)
	check(GameTooltip.lines[1] == "spell:1001", "and spell tooltips")
	check(CooldownViewerSettingsLayoutDropDown.menuText == "Starter Layout" and not CooldownViewerSettingsRevertButton:IsEnabled(),
		"the layout reads Starter Layout; nothing to revert")
	check(buffIcons.shownCount == 2, "while the window is open the buff viewers show every tracked buff")
end

-- Options: Show Unlearned
do
	local options = buttonOf(window, "Options")
	options.scripts.OnClick(options)
	check(same(texts(MOCK.easyMenu), { "Show Unlearned", "Reset to Default" }) and not MOCK.easyMenu[1].checked
		and MOCK.easyMenu[2].disabled, "Options: Show Unlearned, and Reset to Default greyed on the starter")
	MOCK.easyMenu[1].func()
	check(CV.cvars.cooldownViewerShowUnlearned == "1" and same(keysIn("Essential Cooldowns"), { 101, 102, 103 })
		and entryOf(103).unlearned and entryOf(103).icon.desaturated, "Show Unlearned lists the unlearned spell, greyed")
	MOCK.easyMenu[1].func()
	check(same(keysIn("Essential Cooldowns"), { 101, 102 }), "and takes it away again")
end

-- search
do
	local box = CooldownViewerSettingsSearchBox
	box:SetText("  BLA ")
	box.scripts.OnTextChanged(box)
	check(same(keysIn("Essential Cooldowns"), { 102 }) and same(keysIn("Utility Cooldowns"), { "-" })
		and same(sectionTitles(), { "Essential Cooldowns", "Utility Cooldowns", "Not Displayed" }),
		"searching keeps the matches; empty sections show an empty slot, Items goes")
	box:SetText("")
	box.scripts.OnTextChanged(box)
	check(same(keysIn("Utility Cooldowns"), { 104, 105 }), "clearing the search brings everything back")
end

-- the right-click menu
do
	local a = entryOf(101)
	a.scripts.OnClick(a, "RightButton")
	check(same(texts(MOCK.easyMenu), { "Strike", "Assign to Utility Cooldowns", "Remove from Bar", "Add Alert (0/3)", "Cancel" }),
		"right-click: assign, remove, add alert: " .. table.concat(texts(MOCK.easyMenu), " / "))
	menuItem(MOCK.easyMenu, "Assign to Utility Cooldowns").func()
	check(same(keysIn("Utility Cooldowns"), { 104, 105, 101 }) and same(keysIn("Essential Cooldowns"), { 102 }),
		"Assign to Utility Cooldowns moves it")
	check(CooldownViewerSettingsLayoutDropDown.menuText == "Mage" and CooldownViewerSettingsRevertButton:IsEnabled(),
		"the change made a layout and can be reverted")
	check(itemOf(utility, 101) ~= nil and itemOf(essential, 101) == nil, "the HUD follows at once")
	a = entryOf(101)
	a.scripts.OnClick(a, "RightButton")
	menuItem(MOCK.easyMenu, "Remove from Bar").func()
	check(same(keysIn("Not Displayed"), { 106, 101 }), "Remove from Bar sends it to Not Displayed")
	a = entryOf(101)
	a.scripts.OnClick(a, "RightButton")
	check(menuItem(MOCK.easyMenu, "Remove from Bar") == nil and menuItem(MOCK.easyMenu, "Assign to Essential Cooldowns"),
		"from there it can only be assigned")
	menuItem(MOCK.easyMenu, "Assign to Essential Cooldowns").func()
	check(same(keysIn("Essential Cooldowns"), { 102, 101 }), "back on Essential")
end

-- the alert editor
do
	local dialog = CooldownViewerAlertDialog
	local a = entryOf(101)
	a.scripts.OnClick(a, "RightButton")
	menuItem(MOCK.easyMenu, "Add Alert (0/3)").func()
	check(dialog:IsShown() and dialog.title:GetText() == "New Alert" and dialog.spell:GetText() == "Strike"
		and near(dialog:GetWidth(), 310) and near(dialog:GetHeight(), 385), "Add Alert opens the editor for the spell")
	check(CooldownViewerAlertTypeDropDown.menuText == "Sound" and CooldownViewerAlertEventDropDown.menuText == "Available"
		and CooldownViewerAlertPayloadDropDown.menuText == "Ding 1", "starting at Sound, Available, Ding 1")
	check(same(texts(OpenMenu(CooldownViewerAlertEventDropDown)), { "Available", "On Cooldown" }), "When offers the cooldown events")
	check(same(texts(OpenMenu(CooldownViewerAlertPayloadDropDown)), { "Short", "Instruments", "Devices", "Impacts", "Animals" }),
		"sounds come in groups")
	UIDROPDOWNMENU_MENU_VALUE = "Animals"
	CV.sounds = {}
	menuItem(OpenMenu(CooldownViewerAlertPayloadDropDown, 2), "Cow").func()
	check(CooldownViewerAlertPayloadDropDown.menuText == "Cow" and CV.sounds[1] == M.SOUNDS.cow.file, "picking a sound plays it")
	OpenMenu(CooldownViewerAlertEventDropDown)[2].func()
	local add = buttonOf(dialog, "Add Alert")
	add.scripts.OnClick(add)
	check(not dialog:IsShown() and #Alerts:Get(101) == 1 and Alerts:Get(101)[1].payload == "cow"
		and Alerts:Get(101)[1].event == AlertEvent.OnCooldown, "Add Alert saves it")
	a = entryOf(101)
	check(a.bell:IsShown(), "and the icon gets its alert mark")
	a.scripts.OnEnter(a)
	local listed = false
	for _, line in ipairs(GameTooltip.lines) do listed = listed or line == "Sound: Cow (On Cooldown)" end
	check(listed, "its tooltip lists the alert")
	a.scripts.OnClick(a, "RightButton")
	local line = menuItem(MOCK.easyMenu, "Sound: Cow (On Cooldown)")
	check(menuItem(MOCK.easyMenu, "Add Alert (1/3)") and line and same(texts(line.menuList), { "Edit Alert", "Play Sample", "Delete Alert" })
		and menuItem(MOCK.easyMenu, "Clear all Alerts"), "the menu lists it with Edit, Play Sample and Delete")
	line.menuList[1].func()
	check(dialog:IsShown() and dialog.title:GetText() == "Edit Alert" and buttonOf(dialog, "Apply Changes")
		and CooldownViewerAlertPayloadDropDown.menuText == "Cow", "Edit Alert opens it filled in")
	OpenMenu(CooldownViewerAlertTypeDropDown)[2].func()
	check(CooldownViewerAlertTypeDropDown.menuText == "Visual" and CooldownViewerAlertPayloadDropDown.menuText == "Marching Ants"
		and CooldownViewerAlertPayloadDropDown.label:GetText() == "Visual Alert", "Type Visual switches the list to visuals")
	check(#OpenMenu(CooldownViewerAlertPayloadDropDown) == 10, "ten of them")
	local apply = buttonOf(dialog, "Apply Changes")
	apply.scripts.OnClick(apply)
	check(not dialog:IsShown() and Alerts:Get(101)[1].type == AlertType.Visual and Alerts:Get(101)[1].payload == "MarchingAnts",
		"Apply Changes rewrites the alert")
	-- a duplicate is refused in the editor
	a = entryOf(101)
	a.scripts.OnClick(a, "RightButton")
	menuItem(MOCK.easyMenu, "Add Alert (1/3)").func()
	OpenMenu(CooldownViewerAlertTypeDropDown)[2].func()
	OpenMenu(CooldownViewerAlertEventDropDown)[2].func()
	add = buttonOf(dialog, "Add Alert")
	add.scripts.OnClick(add)
	check(dialog:IsShown() and dialog.note:GetText() == "This item already has that alert." and #Alerts:Get(101) == 1,
		"the same alert twice is refused with a note")
	dialog:Hide()
	a.scripts.OnClick(a, "RightButton")
	menuItem(MOCK.easyMenu, "Clear all Alerts").func()
	check(#Alerts:Get(101) == 0 and not entryOf(101).bell:IsShown(), "Clear all Alerts takes the mark away")
end

-- dragging
local cursorIcon
for _, child in ipairs(UIParent.children) do
	if child.texture and child.strata == "TOOLTIP" then cursorIcon = child end
end
local function dragTo(key, over, cursorX, cursorY)
	local entry = entryOf(key)
	entry.scripts.OnDragStart(entry)
	MOCK.over, MOCK.cursorX, MOCK.cursorY = over, cursorX or 0, cursorY or 0
	cursorIcon.scripts.OnUpdate(cursorIcon, 0.01)
	entry.scripts.OnDragStop(entry)
	MOCK.over = nil
end
do
	check(cursorIcon and not cursorIcon:IsShown(), "no icon on the cursor to begin with")
	local a = entryOf(102)
	a.scripts.OnDragStart(a)
	check(cursorIcon:IsShown() and cursorIcon.texture.texture == "icon1003" and near(a:GetAlpha(), 0.35),
		"dragging puts the icon on the cursor and fades its slot")
	a.scripts.OnDragStop(a)
	check(not cursorIcon:IsShown() and near(a:GetAlpha(), 1) and same(keysIn("Essential Cooldowns"), { 102, 101 }),
		"dropped nowhere it stays")

	local target = entryOf(104)
	dragTo(101, target, target:GetLeft() + 2)
	check(same(keysIn("Utility Cooldowns"), { 101, 104, 105 }), "dropped on the near half of an icon it goes in front of it")
	target = entryOf(104)
	dragTo(101, target, target:GetLeft() + 30)
	check(same(keysIn("Utility Cooldowns"), { 104, 101, 105 }), "on the far half, behind it")
	target = entryOf(105)
	dragTo(101, target, target:GetLeft() + 30)
	check(same(keysIn("Utility Cooldowns"), { 104, 105, 101 }), "behind the last one, at the end")
	dragTo(101, sectionOf("Essential Cooldowns"))
	check(same(keysIn("Essential Cooldowns"), { 102, 101 }), "dropped on a section's free room it goes to its end")
	dragTo(301, sectionOf("Essential Cooldowns"))
	check(same(keysIn("Essential Cooldowns"), { 102, 101, 301 }) and sectionOf("Items") == nil,
		"the trinket can be dragged onto Essential; the empty Items section goes")
	dragTo(301, entryOf(106), 0)
	check(same(keysIn("Not Displayed"), { 301, 106 }), "and onto Not Displayed")
end

-- the Buffs tab
do
	CooldownViewerSettingsTab2.scripts.OnClick(CooldownViewerSettingsTab2)
	check(same(sectionTitles(), { "Tracked Buffs", "Tracked Bars", "Not Displayed" }), "Buffs: Tracked Buffs, Tracked Bars, Not Displayed")
	check(same(keysIn("Tracked Buffs"), { 201, 203 }) and same(keysIn("Tracked Bars"), { "-" }) and same(keysIn("Not Displayed"), { 202 }),
		"with an empty slot where Tracked Bars has nothing")
	local empty = shownEntries()[3]
	check(empty.empty and empty.emptyArt:IsShown() and not empty.icon:IsShown(), "drawn as an empty slot")
	dragTo(201, empty)
	check(same(keysIn("Tracked Bars"), { 201 }) and same(keysIn("Tracked Buffs"), { 203 }), "a buff dropped on it becomes a bar")
	local row = entryOf(201)
	check(near(row:GetWidth(), 317) and row.barName:IsShown() and row.barName:GetText() == "Focus", "listed as a 317 px named row")
	dragTo(203, row, 0, row:GetBottom() + 30)
	check(same(keysIn("Tracked Bars"), { 203, 201 }), "rows reorder by their upper and lower halves")
	dragTo(203, entryOf(201), 0, entryOf(201):GetBottom() + 2)
	check(same(keysIn("Tracked Bars"), { 201, 203 }), "below the last row is the end")
	row = entryOf(201)
	row.scripts.OnClick(row, "RightButton")
	check(same(texts(MOCK.easyMenu), { "Focus", "Assign to Tracked Buffs", "Remove from Bar", "Add Alert (0/3)", "Cancel" }),
		"a buff's menu offers the buff categories")
	menuItem(MOCK.easyMenu, "Add Alert (0/3)").func()
	check(same(texts(OpenMenu(CooldownViewerAlertEventDropDown)), { "On Aura Applied", "On Aura Removed", "Pandemic" }),
		"and the buff events for its alerts")
	CooldownViewerAlertDialog:Hide()
end

-- the Group Buffs tab
do
	CooldownViewerSettingsTab3.scripts.OnClick(CooldownViewerSettingsTab3)
	check(same(sectionTitles(), { "Group Frame Buffs", "Not Displayed" }) and same(keysIn("Group Frame Buffs"), { 1012 })
		and same(keysIn("Not Displayed"), { "-" }), "Group Buffs: the learned group buff, shown")
	dragTo(1012, sectionOf("Not Displayed"))
	check(same(keysIn("Not Displayed"), { 1012 }) and GroupBuffs:IsHidden(1012), "dragged to Not Displayed it is hidden")
	local buff = entryOf(1012)
	buff.scripts.OnClick(buff, "RightButton")
	check(same(texts(MOCK.easyMenu), { "Fortitude", "Assign to Group Frame Buffs", "New Visual Alert", "Cancel" }),
		"its menu: assign and a visual")
	menuItem(MOCK.easyMenu, "Assign to Group Frame Buffs").func()
	check(not GroupBuffs:IsHidden(1012), "Assign brings it back")
	buff = entryOf(1012)
	buff.scripts.OnClick(buff, "RightButton")
	menuItem(MOCK.easyMenu, "New Visual Alert").menuList[7].func()
	check(GroupBuffs:GetAlert(1012) == "FlashRed" and entryOf(1012).bell:IsShown(), "a visual marks it")
	CooldownViewerSettingsTab1.scripts.OnClick(CooldownViewerSettingsTab1)
	check(same(sectionTitles(), { "Essential Cooldowns", "Utility Cooldowns", "Not Displayed" }), "back on Spells")
end

-- Revert, saving on close
do
	local revert = CooldownViewerSettingsRevertButton
	revert.scripts.OnClick(revert)
	PressPopup("CENTURION_COOLDOWN_VIEWER_REVERT", 1)
	check(Layouts:GetActiveID() == M.STARTER_LAYOUT_ID and same(keysIn("Essential Cooldowns"), { 101, 102 })
		and same(keysIn("Items"), { 301 }) and not revert:IsEnabled(), "Revert undoes everything since the window opened")
	MOCK.lastChat = nil
	window:Hide()
	check(MOCK.lastChat == nil, "closing with nothing changed saves nothing")
	check(buffIcons.shownCount == 0, "and the buff viewers go back to showing what is up")
	ToggleCooldownViewerSettings()
	check(window:IsShown(), "ToggleCooldownViewerSettings opens it")
	dragTo(102, entryOf(101), entryOf(101):GetLeft() + 2)
	SlashCmdList.CENTURIONCOOLDOWNVIEWER()
	check(not window:IsShown() and MOCK.lastChat == "Cooldown Manager Layout Saved"
		and string.find(CENTURION_COOLDOWN_VIEWER.layoutData, "O|102,101", 1, true), "/cdm closes it, and a change is saved")
	check(SLASH_CENTURIONCOOLDOWNVIEWER1 == "/cdm" and BINDING_NAME_TOGGLECOOLDOWNVIEWERSETTINGS == "Toggle Cooldown Settings",
		"with a slash command and a key binding")
end

-- the layout menu
do
	local dropDown, dialog = CooldownViewerSettingsLayoutDropDown, CooldownViewerLayoutDialog
	local first = CooldownViewerLayoutDialogFirst
	CooldownViewerSettings_Show()
	local menu = OpenMenu(dropDown)
	check(same(texts(menu), { "Starter Layout", "Mage Specific", "Mage", "New Layout", "Rename/Copy Layout", "Delete Layout",
		"Import", "Copy To Clipboard |cffffd100(to share online)|r" }), "the layout menu: " .. table.concat(texts(menu), " / "))
	check(menu[3].checked and not menu[1].checked, "the active layout is ticked")
	menuItem(menu, "New Layout").func()
	check(dialog:IsShown() and dialog.title:GetText() == "Name the New Layout", "New Layout asks for a name")
	first:SetText("mage")
	dialog.accept.scripts.OnClick(dialog.accept)
	check(dialog:IsShown() and dialog.note:GetText() == "Pick a different name.", "a taken name is refused")
	first:SetText("Raid")
	first.scripts.OnEnterPressed(first)
	check(not dialog:IsShown() and Layouts:GetActiveName() == "Raid" and dropDown.menuText == "Raid"
		and same(keysIn("Essential Cooldowns"), { 101, 102 }), "a good one makes an empty layout and switches to it")
	menu = OpenMenu(dropDown)
	menuItem(menu, "Mage").func()
	check(dropDown.menuText == "Mage" and same(keysIn("Essential Cooldowns"), { 102, 101 }), "picking a layout switches to it")

	check(same(texts(OpenMenu(dropDown, 2)), { "Change Name", "Copy Layout" }), "Rename/Copy opens Change Name and Copy Layout")
	OpenMenu(dropDown, 2)[1].func()
	check(first:GetText() == "Mage", "Change Name starts from the current name")
	first:SetText("Fire")
	dialog.accept.scripts.OnClick(dialog.accept)
	check(Layouts:GetActiveName() == "Fire" and #Layouts:ForTag() == 2, "and renames")
	OpenMenu(dropDown, 2)[2].func()
	check(first:GetText() == "Fire 2", "Copy Layout suggests a name")
	dialog.accept.scripts.OnClick(dialog.accept)
	check(Layouts:GetActiveName() == "Fire 2" and #Layouts:ForTag() == 3 and same(keysIn("Essential Cooldowns"), { 102, 101 }),
		"and copies the layout")

	menuItem(OpenMenu(dropDown), "Copy To Clipboard |cffffd100(to share online)|r").func()
	local shared = first:GetText()
	check(dialog:IsShown() and string.sub(shared, 1, 5) == "CCV1~" and not string.find(shared, "\n", 1, true)
		and not dialog.cancel:IsShown(), "Copy To Clipboard shows the layout as one line of text")
	dialog.accept.scripts.OnClick(dialog.accept)
	menuItem(OpenMenu(dropDown), "Import").func()
	check(dialog:IsShown() and dialog.title:GetText() == "Import Layout" and CooldownViewerLayoutDialogSecond:IsShown()
		and dialog.cancel:IsShown(), "Import asks for a name and the text")
	dialog.accept.scripts.OnClick(dialog.accept)
	check(dialog:IsShown() and dialog.note:GetText() ~= "", "both are needed")
	first:SetText("Shared")
	CooldownViewerLayoutDialogSecond:SetText("rubbish")
	dialog.accept.scripts.OnClick(dialog.accept)
	check(dialog:IsShown() and #Layouts:ForTag() == 3, "text that is no layout is refused")
	CooldownViewerLayoutDialogSecond:SetText(shared)
	dialog.accept.scripts.OnClick(dialog.accept)
	check(not dialog:IsShown() and Layouts:GetActiveName() == "Shared" and same(keysIn("Essential Cooldowns"), { 102, 101 }),
		"the copied text comes in as a new layout")

	menuItem(OpenMenu(dropDown), "Delete Layout").func()
	check(MOCK.popups.CENTURION_COOLDOWN_VIEWER_DELETE.text1 == "Shared", "Delete Layout asks first")
	PressPopup("CENTURION_COOLDOWN_VIEWER_DELETE", 1)
	check(#Layouts:ForTag() == 3 and dropDown.menuText == "Starter Layout", "and then deletes, falling back to the starter")
	menu = OpenMenu(dropDown)
	check(menuItem(menu, "Delete Layout").disabled and menuItem(menu, "Rename/Copy Layout").disabled
		and menuItem(menu, "Copy To Clipboard |cffffd100(to share online)|r").disabled,
		"the Starter Layout cannot be renamed, deleted or shared")

	-- Reset to Default
	menuItem(menu, "Fire").func()
	local options = buttonOf(window, "Options")
	options.scripts.OnClick(options)
	check(not MOCK.easyMenu[2].disabled, "Reset to Default is offered on a layout of one's own")
	MOCK.easyMenu[2].func()
	PressPopup("CENTURION_COOLDOWN_VIEWER_RESET", 1)
	check(Layouts:GetActiveName() == "Fire" and same(keysIn("Essential Cooldowns"), { 101, 102 }), "and puts the starter order back")
	window:Hide()
end

if not WITH_EDIT_MODE then
	print("cooldown viewer alone: all passed")
	return
end

-- Edit Mode -------------------------------------------------------------------
local function overlayOf(key)
	for _, c in ipairs(CenturionEditModeOverlays.children) do
		if c.sys and c.sys.key == key then return c end
	end
end
local function pageOf(key)
	local box = overlayOf(key)
	box.scripts.OnMouseDown(box, "LeftButton")
	box.scripts.OnMouseUp(box, "LeftButton")
	for _, child in ipairs(CenturionEditModeSettings.children) do
		if child.controls and child:IsShown() then return child end
	end
end
local function labels(page)
	local list = {}
	for _, control in ipairs(page.controls) do table.insert(list, control.def.label) end
	return list
end
local function controlOf(page, label)
	for _, control in ipairs(page.controls) do
		if control.def.label == label then return control end
	end
end

reset()
setCVar("0")
CenturionEditMode_Open()
for _, key in ipairs({ "CooldownViewerEssential", "CooldownViewerUtility", "CooldownViewerBuffIcon", "CooldownViewerBuffBar" }) do
	check(overlayOf(key) and not overlayOf(key):IsShown(), key .. ": no box while the manager is off")
end
setCVar("1")
check(overlayOf("CooldownViewerEssential"):IsShown() and overlayOf("CooldownViewerUtility"):IsShown()
	and overlayOf("CooldownViewerBuffIcon"):IsShown() and overlayOf("CooldownViewerBuffBar"):IsShown(),
	"switched on, each viewer has its box")
check(overlayOf("CooldownViewerEssential").label:GetText() == "Essential Cooldowns"
	and overlayOf("CooldownViewerBuffBar").label:GetText() == "Tracked Bars", "under its name")
check(utility:IsShown(), "Edit Mode shows a viewer whatever its Visibility")
do
	local a, b = itemOf(essential, 101), itemOf(essential, 102)
	check(a.cooldown:IsShown() and a.cooldown.cdDuration == 5 and b.cooldown.cdDuration == 10, "ready cooldowns show sample sweeps")
	local start = a.cooldown.cdStart
	tick(3)
	check(near(a.cooldown.cdStart, start + 3), "that stand still")
	check(buffIcons.shownCount == 2 and itemOf(buffIcons, 201).cooldown.cdDuration == 15, "tracked buffs show as samples too")
end

do
	local page = pageOf("CooldownViewerEssential")
	check(page and same(labels(page), { "Orientation", "# Columns", "Icon Direction", "Icon Size", "Icon Padding", "Opacity",
		"Visibility", "Show Timer", "Show Tooltips", "Advanced Cooldown Settings", "Cooldown Manager Options" }),
		"Essential's settings: " .. table.concat(labels(page), " / "))
	local padding = controlOf(page, "Icon Padding")
	padding.scripts.OnValueChanged(padding, 8)
	check(isAt(itemOf(essential, 102), 54, 0), "Icon Padding 8 spaces the icons")
	local opacity = controlOf(page, "Opacity")
	opacity.scripts.OnValueChanged(opacity, 80)
	check(near(essential:GetAlpha(), 0.8), "Opacity 80%")
	local size = controlOf(page, "Icon Size")
	size.scripts.OnValueChanged(size, 150)
	check(near(essential:GetScale(), 1.5), "Icon Size 150% scales the viewer")
	local _, bottom = essential:ScreenRect()
	check(near(bottom, 310 * UIParent:GetEffectiveScale()), "and an unmoved viewer stays at its height on the screen")
	local tips = controlOf(page, "Show Tooltips")
	tips:SetChecked(false)
	tips.scripts.OnClick(tips)
	check(itemOf(essential, 101).mouse == false, "Show Tooltips off")
	local advanced = controlOf(page, "Advanced Cooldown Settings")
	advanced.scripts.OnClick(advanced)
	check(CooldownViewerSettings:IsShown(), "Advanced Cooldown Settings opens the Cooldown Settings window")
	CooldownViewerSettings:Hide()

	page = pageOf("CooldownViewerUtility")
	check(same(labels(page), { "Orientation", "# Rows", "Icon Direction", "Icon Size", "Icon Padding", "Opacity",
		"Visibility", "Show Timer", "Show Tooltips", "Advanced Cooldown Settings", "Cooldown Manager Options" }),
		"an upright viewer counts rows: " .. table.concat(labels(page), " / "))
	local direction = controlOf(page, "Icon Direction")
	check(direction.def.choices[1][2] == "Down" and direction.def.choices[2][2] == "Up", "and its direction reads Down and Up")

	page = pageOf("CooldownViewerBuffIcon")
	check(same(labels(page), { "Orientation", "Icon Direction", "Icon Size", "Icon Padding", "Opacity", "Visibility",
		"Hide When Inactive", "Show Timer", "Show Tooltips", "Advanced Cooldown Settings", "Cooldown Manager Options" }),
		"Tracked Buffs' settings: " .. table.concat(labels(page), " / "))
	page = pageOf("CooldownViewerBuffBar")
	check(same(labels(page), { "Icon Size", "Icon Padding", "Bar Width", "Opacity", "Visibility", "Display Mode",
		"Hide When Inactive", "Show Timer", "Show Tooltips", "Advanced Cooldown Settings", "Cooldown Manager Options" }),
		"Tracked Bars' settings: " .. table.concat(labels(page), " / "))
	local width = controlOf(page, "Bar Width")
	width.scripts.OnValueChanged(width, 150)
	Data:SetCategory(201, Category.TrackedBar)
	local bar = itemOf(buffBars, 201)
	check(bar:IsShown() and near(bar:GetWidth(), 330) and bar.fill:IsShown() and bar.durationText:GetText() == 9,
		"Bar Width 150%; a tracked bar shows as a sample")
end

setCVar("0")
check(not overlayOf("CooldownViewerEssential"):IsShown() and not essential:IsShown(), "manager off in Edit Mode: no box, no viewer")
setCVar("1")
check(overlayOf("CooldownViewerEssential"):IsShown() and essential:IsShown() and near(essential:GetAlpha(), 0.8),
	"on again: the box, the viewer and its settings are back")

CenturionEditModeManager:Hide()
for _, popup in ipairs({ "CENTURION_EDITMODE_UNSAVED" }) do
	local dialog = StaticPopupDialogs and StaticPopupDialogs[popup]
	if dialog and dialog.OnCancel then dialog.OnCancel(nil, { close = true }) end
end
check(not itemOf(essential, 101).cooldown:IsShown() and buffIcons.shownCount == 0, "leaving Edit Mode ends the samples")
print("cooldown viewer with Edit Mode: all passed")
