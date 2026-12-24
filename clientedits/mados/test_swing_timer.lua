-- Loaded last by test_swing_timer.py, once without and once with the real Edit Mode.
local function check(cond, msg)
	if not cond then error("FAIL: " .. msg, 2) end
	print("ok   " .. msg)
end
local function near(a, b) return a and b and math.abs(a - b) <= 0.01 end

local main, off, ranged = SwingTimerMainHandFrame, SwingTimerOffHandFrame, SwingTimerRangedFrame
local manager = SwingTimerManagerFrame
local MAIN, OFF, RANGED = 0, 1, 2

-- the manager's CVar poll and a bar's own timer
local function tick(seconds)
	SWING.now = SWING.now + seconds
	manager.scripts.OnUpdate(manager, 0.3)
	for _, bar in ipairs({ main, off, ranged }) do
		if bar.scripts.OnUpdate and bar:IsShown() then bar.scripts.OnUpdate(bar, seconds) end
	end
end
local function setCVar(value)
	SWING.cvars.showSwingTimer = value
	tick(0)
end

CENTURION_EDIT_MODE = {
	version = 1, showGrid = false, snap = false, gridSpacing = 40,
	active = { ["Centurion-Tester"] = "Mine" },
	layouts = { Mine = {
		SwingTimerRanged = { point = "CENTER", x = 0, y = -150, width = 300, height = 20, opacity = 60,
			showTime = false, visibility = "combat", scale = 1.5 },
	} },
}
FireEvent("PLAYER_LOGIN")
FireEvent("PLAYER_ENTERING_WORLD")

-- disabled -------------------------------------------------------------------
check(not main:IsShown() and not off:IsShown() and not ranged:IsShown(), "no bar while showSwingTimer is 0")
check(not manager:IsEventRegistered("PLAYER_SWING") and not manager:IsEventRegistered("PLAYER_TARGET_CHANGED"),
	"the manager listens to nothing while disabled")
check(next(SWING.enabled) == nil, "no range check is asked for while disabled")
FireEvent("PLAYER_SWING", 2.6, MAIN)
check(not main:HasSwingTimer(), "a swing is ignored while disabled")

-- enabled --------------------------------------------------------------------
setCVar("1")
check(main:IsShown() and not off:IsShown() and not ranged:IsShown(), "only Main Hand shows without other weapons")
check(main.StatusBar.TypeLabel:GetText() == "Main Hand" and main.StatusBar.TimeLabel:GetText() == "0.0",
	"an idle bar reads Main Hand, 0.0")
check(near(main:GetWidth(), 426) and near(main:GetHeight(), 30), "Forever's default size, 426 x 30")
check(manager:IsEventRegistered("PLAYER_SWING") and SWING.enabled[MAIN] and not SWING.enabled[OFF],
	"swings and the main hand range check are on")
do
	local point, relativeTo = main:GetPoint(1)
	check(point == "BOTTOM" and relativeTo == CastingBarFrame, "the unmoved bar sits above the cast bar")
end

-- a swing fills the bar --------------------------------------------------------
FireEvent("PLAYER_SWING", 2.6, MAIN)
check(main:HasSwingTimer() and main.StatusBar.TimeLabel:GetText() == "2.6" and main.StatusBar.Pip:IsShown(),
	"a main hand swing starts the timer at 2.6 with the pip up")
tick(1.3)
check(near(main.StatusBar:GetValue(), 0.5) and main.StatusBar.TimeLabel:GetText() == "1.3", "half way after 1.3 s")
check(near(main.StatusBar:GetStatusBarTexture():GetWidth(), (426 - 10) / 2), "the filling is half the bar wide")
do
	local l, r = unpack(main.StatusBar:GetStatusBarTexture().coords)
	check(near((r - l) * 512, 418 / 2), "and shows the left half of its art")
end
FireEvent("PLAYER_SWING", 2.6, OFF)
check(near(main.StatusBar:GetValue(), 0.5), "an off hand swing leaves the main hand bar alone")
tick(1.4)
check(not main:HasSwingTimer() and main.StatusBar:GetValue() == 0 and not main.StatusBar.Pip:IsShown(),
	"the bar empties when the swing is due")

-- range ------------------------------------------------------------------------
FireEvent("PLAYER_SWING_RANGE_UPDATE", MAIN, false, true)
check(main:IsOutOfRange() and near(main.Background:GetAlpha(), 0.4) and main.StatusBar.TypeLabel.color[2] < 0.5,
	"out of range dims the bar and reddens its text")
FireEvent("PLAYER_SWING", 2.6, MAIN)
check(near(main.Background:GetAlpha(), 1), "a swing in progress is drawn in range")
tick(3)
check(near(main.Background:GetAlpha(), 0.4), "and dims again once it is over")
FireEvent("PLAYER_SWING_RANGE_UPDATE", MAIN, false, false)
check(not main:IsOutOfRange(), "no check made (no target) is not out of range")
SWING.range[MAIN] = false
FireEvent("PLAYER_TARGET_CHANGED")
check(main:IsOutOfRange(), "a new target out of range dims at once")
SWING.range[MAIN] = nil
FireEvent("PLAYER_TARGET_CHANGED")
check(not main:IsOutOfRange(), "nil from the range call is not out of range")

-- weapons ----------------------------------------------------------------------
SWING.offHand = 1.8
FireEvent("PLAYER_EQUIPMENT_CHANGED", 17, 1)
check(off:IsShown() and SWING.enabled[OFF], "equipping an off hand brings its bar")
do
	local point, relativeTo, relativePoint, _, y = off:GetPoint(1)
	check(relativeTo == CastingBarFrame, "Off Hand takes the bottom of the stack")
	point, relativeTo, relativePoint, _, y = main:GetPoint(1)
	check(relativeTo == off and relativePoint == "TOP" and y == -6, "Main Hand stacks on it, 6 closer")
end
FireEvent("PLAYER_SWING", 1.8, OFF)
check(off:HasSwingTimer() and not main:HasSwingTimer(), "an off hand swing runs the off hand bar")
FireEvent("PLAYER_EQUIPMENT_CHANGED", 5, 1)
check(off:HasSwingTimer(), "a chest piece changes nothing")
SWING.offHand = nil
FireEvent("UNIT_INVENTORY_CHANGED", "player")
check(not off:IsShown() and not off:HasSwingTimer() and not SWING.enabled[OFF], "unequipping hides and clears it")
SWING.ranged, SWING.relic = 2.9, true
FireEvent("UNIT_INVENTORY_CHANGED", "player")
check(not ranged:IsShown(), "a relic in the ranged slot is no ranged weapon")
SWING.relic = nil

if not WITH_EDIT_MODE then
	FireEvent("UNIT_INVENTORY_CHANGED", "player")
	check(ranged:IsShown(), "a bow brings the Ranged bar")
	FireEvent("PLAYER_SWING", 2.9, RANGED)
	check(ranged:HasSwingTimer() and ranged.StatusBar.TimeLabel:GetText() == "2.9", "a shot runs it")

	-- shot lines: x of a line from the left edge of the 416 px filling
	local auto, multi = ranged.AutoShotLine, ranged.MultiShotLine
	local function lineX(line) return (select(4, line:GetPoint(1))) end
	local function refresh() ranged.shotLines.scripts.OnUpdate(ranged.shotLines, 0.3) end
	check(not auto:IsShown() and not multi:IsShown(), "no shot lines for a class without Auto Shot")
	SWING.spells[75], SWING.weaponSpeed = true, 2.9
	FireEvent("SPELLS_CHANGED")
	check(auto:IsShown() and not multi:IsShown(), "Auto Shot known: its line shows, Multi-Shot's does not")
	check(near(lineX(auto), 416 * (1 - 0.5 / 2.9)), "the Auto Shot line sits 0.5 s before the end of a 2.9 s swing")
	-- a 15% quiver: the swing and the aim shrink together, so the line stays where it is
	FireEvent("PLAYER_SWING", 2.9 / 1.15, RANGED)
	refresh()
	check(near(lineX(auto), 416 * (1 - 0.5 / 2.9)), "haste scales the aim with the swing: the line does not move")
	SWING.spells[2643] = true
	FireEvent("SPELLS_CHANGED")
	do
		local swing = 2.9 / 1.15
		local aim = 0.5 / 1.15
		check(multi:IsShown() and near(lineX(multi), 416 * (1 - (aim + 0.5) / swing)),
			"Multi-Shot known: its line is the 0.5 s cast ahead of the aim")
		local before = lineX(multi)
		FireEvent("PLAYER_SWING", 2.9, RANGED)
		refresh()
		check(near(lineX(multi), 416 * (1 - 1.0 / 2.9)) and lineX(multi) > before,
			"haste does not shorten the cast: without the quiver the line is nearer the end")
		FireEvent("PLAYER_SWING", 0.5, RANGED)
		refresh()
		check(near(lineX(multi), 0), "a line that would leave the bar stops at its left edge")
		FireEvent("PLAYER_SWING", 2.9, RANGED)
	end
	SWING.weaponSpeed = nil
	refresh()
	check(not auto:IsShown() and not multi:IsShown(), "no lines while the weapon's speed is unknown")
	SWING.weaponSpeed = 2.9
	refresh()
	check(auto:IsShown() and multi:IsShown(), "and back with it")

	-- the hunter's bar waits at the Auto Shot line (a 2.9 s swing: the aim is its last 0.5 s)
	local function value() return ranged.StatusBar:GetValue() end
	local atLine = (2.9 - 0.5) / 2.9
	SWING.autoShot = true
	FireEvent("PLAYER_SWING", 2.9, RANGED)
	tick(1.0)
	check(near(value(), 1.0 / 2.9), "standing still it fills as before")
	SWING.moving = true
	tick(1.7)
	check(near(value(), atLine) and ranged.StatusBar.TimeLabel:GetText() == "0.5", "moving past the line: it stops there, 0.5 on the clock")
	tick(3)
	check(near(value(), atLine) and ranged:HasSwingTimer(), "and stays there however long the move lasts")
	SWING.moving = nil
	tick(0.3)
	check(near(value(), (2.9 - 0.2) / 2.9), "standing again: the aim runs from the line")
	SWING.falling = true
	tick(0.1)
	check(near(value(), atLine), "a jump during the aim puts it back on the line")
	SWING.falling = nil
	tick(0.5)
	tick(2)
	check(near(value(), 1) and ranged:HasSwingTimer() and ranged.StatusBar.TimeLabel:GetText() == "0.0",
		"aimed with no shot going (range, facing): it waits full, it does not empty")
	FireEvent("PLAYER_SWING", 2.9, RANGED)
	check(near(value(), 0), "the shot starts it over")
	tick(2.5)
	FireEvent("UNIT_SPELLCAST_SENT", "player", "Multi-Shot")
	tick(0.3)
	check(near(value(), atLine), "a Multi-Shot under way holds it at the line")
	FireEvent("UNIT_SPELLCAST_SUCCEEDED", "player", "Auto Shot")
	tick(0.1)
	check(near(value(), atLine), "an Auto Shot going off does not end that hold")
	FireEvent("UNIT_SPELLCAST_SUCCEEDED", "player", "Multi-Shot")
	tick(0.2)
	check(near(value(), (2.9 - 0.3) / 2.9), "the Multi-Shot's end does")
	SWING.casting = "Aimed Shot"
	tick(0.1)
	check(near(value(), atLine), "so does a cast with a cast bar")
	SWING.casting = nil
	SWING.autoShot = nil
	tick(5)
	check(near(value(), atLine) and ranged:HasSwingTimer(), "Auto Shot switched off: the bar waits at the line")
	SWING.spells[75] = nil
	FireEvent("SPELLS_CHANGED")
	tick(1)
	check(not ranged:HasSwingTimer() and near(value(), 0), "a class without Auto Shot keeps Forever's bar: it runs out and empties")
	SWING.spells[75] = true
	FireEvent("SPELLS_CHANGED")
	FireEvent("PLAYER_SWING", 2.9, RANGED)
	setCVar("0")
	check(not main:IsShown() and not ranged:IsShown() and not ranged:HasSwingTimer() and next(SWING.enabled) == nil
		and not manager:IsEventRegistered("PLAYER_SWING"), "switching the timer off hides and stops everything")
	print("swing timer alone: all passed")
	return
end

-- Edit Mode --------------------------------------------------------------------
local function overlayOf(key)
	for _, c in ipairs(CenturionEditModeOverlays.children) do
		if c.sys and c.sys.key == key then return c end
	end
end

-- the saved Ranged layout: placed, 300 x 20, 60%, no time, in combat only, 150%
FireEvent("UNIT_INVENTORY_CHANGED", "player")
check(not ranged:IsShown(), "Ranged is set to In Combat: hidden out of combat")
check(near(ranged:GetWidth(), 300) and near(ranged:GetHeight(), 20) and near(ranged:GetAlpha(), 0.6)
	and near(ranged:GetScale(), 1.5), "its saved width, height, opacity and scale are applied")
check(not ranged.StatusBar.TimeLabel:IsShown() and ranged.StatusBar.TypeLabel:IsShown(), "its time is hidden, its title is not")
do
	local point, relativeTo = ranged:GetPoint(1)
	check(point == "CENTER" and relativeTo == UIParent, "and it sits where the layout put it")
end
FireEvent("PLAYER_SWING", 2.9, RANGED)
check(ranged:HasSwingTimer(), "a hidden In Combat bar still takes the first shot")
SWING.combat = true
FireEvent("PLAYER_REGEN_DISABLED")
check(ranged:IsShown(), "it shows in combat")
SWING.combat = nil
FireEvent("PLAYER_REGEN_ENABLED")
check(not ranged:IsShown(), "and hides after")

CenturionEditMode_Open()
check(main:IsShown() and off:IsShown() and ranged:IsShown(), "Edit Mode shows all three bars")
check(overlayOf("SwingTimerMainHand"):IsShown() and overlayOf("SwingTimerOffHand"):IsShown()
	and overlayOf("SwingTimerRanged"):IsShown(), "each with its box")
check(overlayOf("SwingTimerMainHand").label:GetText() == "Swing Timer: Main Hand", "named Swing Timer: Main Hand")
do
	-- Ranged is placed, so the stack is Off Hand under Main Hand
	local _, relativeTo = off:GetPoint(1)
	check(relativeTo == CastingBarFrame, "the unplaced bars stack without the placed one")
	_, relativeTo = main:GetPoint(1)
	check(relativeTo == off, "Main Hand on Off Hand")
end

-- its settings page: a saved checkbox and the width slider
local box = overlayOf("SwingTimerMainHand")
box.scripts.OnMouseDown(box, "LeftButton")
box.scripts.OnMouseUp(box, "LeftButton")
local page
for _, child in ipairs(CenturionEditModeSettings.children) do
	if child.controls and child:IsShown() then page = child end
end
check(page and #page.controls == 7, "seven settings, no generic Show box")
local byLabel = {}
for _, control in ipairs(page.controls) do byLabel[control.def.label] = control end
check(byLabel["Show Bar Title"]:GetChecked(), "Show Bar Title starts ticked")
byLabel["Show Bar Title"]:SetChecked(false)
byLabel["Show Bar Title"].scripts.OnClick(byLabel["Show Bar Title"])
check(not main.StatusBar.TypeLabel:IsShown() and not main.StatusBar.TypeLabelShadow:IsShown(),
	"unticking it hides the title and its shadow")
check(byLabel["Show Shot Lines"] == nil, "Main Hand has no Show Shot Lines box")
byLabel["Width"].scripts.OnValueChanged(byLabel["Width"], 644)
check(near(main:GetWidth(), 643), "the width slider steps in tens from 213")
byLabel["Opacity"].scripts.OnValueChanged(byLabel["Opacity"], 75)
check(near(main:GetAlpha(), 0.75), "opacity 75%")
do
	local _, relativeTo = main:GetPoint(1)
	check(relativeTo == off, "changing settings leaves an unmoved bar in the stack")
end

-- switching the timer off in Edit Mode takes the boxes away
setCVar("0")
check(not overlayOf("SwingTimerMainHand"):IsShown() and not main:IsShown(), "timer off: no box, no bar")
check(near(main:GetWidth(), 426), "and the bar is back at its defaults underneath")
setCVar("1")
check(overlayOf("SwingTimerMainHand"):IsShown() and main:IsShown() and near(main:GetWidth(), 643),
	"timer on again: the box, the bar and its layout are back")

CenturionEditModeManager:Hide()
for _, popup in ipairs({ "CENTURION_EDITMODE_UNSAVED" }) do
	local dialog = StaticPopupDialogs and StaticPopupDialogs[popup]
	if dialog and dialog.OnCancel then dialog.OnCancel(nil, { close = true }) end
end
print("swing timer with Edit Mode: all passed")
