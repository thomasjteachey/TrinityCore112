"""python test_gear_paint_window.py <Mados source root>

Loads CenturionGearPaint.lua into Lua 5.1 (lupa) on a small frame mock and a stand-in for the client's
CenturionPaint_* functions, then paints, erases, buys and gets refused the way a player would.
No running client or realm required.
"""
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
MOCK = { strokes = {}, errors = {}, x = 0, y = 0, down = {} }
local methods = {}
local meta = { __index = function(_, key) return methods[key] or (type(key) == "string" and key:match("^%u") and function() end or nil) end }
function CreateFrame(kind, name, parent)
    local f = setmetatable({ kind = kind, name = name, parent = parent, scripts = {}, shown = true, enabled = true }, meta)
    if name then
        _G[name] = f
        for _, part in ipairs({ "Text", "Low", "High" }) do _G[name .. part] = CreateFrame("FontString") end
    end
    return f
end
function methods:SetScript(what, f) self.scripts[what] = f end
function methods:CreateTexture() return CreateFrame("Texture") end
methods.CreateFontString = methods.CreateTexture
function methods:Show() self.shown = true end
function methods:Hide() if self.shown then self.shown = false if self.scripts.OnHide then self.scripts.OnHide(self) end end end
function methods:IsShown() return self.shown end
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:SetText(text) self.text = text end
function methods:SetValue(value) self.value = value if self.scripts.OnValueChanged then self.scripts.OnValueChanged(self, self.value) end end
function methods:GetValue() return self.value end
function methods:SetChecked(on) self.checked = on end
function methods:GetChecked() return self.checked end
function methods:GetEffectiveScale() return 0.5 end
function methods:GetLeft() return 100 end
function methods:GetBottom() return 200 end
function methods:SetWidth(width) self.ownWidth = width end
function methods:SetHeight(height) self.ownHeight = height end
-- As in the client: a model frame without a size of its own answers with that of the 3D model.
function methods:GetWidth() return self.ownWidth or self.kind == "PlayerModel" and 2500 or 320 end
function methods:GetHeight() return self.ownHeight or self.kind == "PlayerModel" and 4000 or 400 end
function methods:SetFacing(v) self.shownFacing = v end
function methods:SetPosition(...) self.position = { ... } end
function methods:SetUnit(unit) self.unit, self.stoodAt = unit, self.position and self.position[1] end
function methods:SetColorRGB(r, g, b) self.rgb = { r, g, b } end
function methods:GetColorRGB() return unpack(self.rgb) end
UIParent = CreateFrame("Frame")
ColorPickerFrame = CreateFrame("Frame")
UIErrorsFrame = CreateFrame("Frame")
function UIErrorsFrame:AddMessage(text) table.insert(MOCK.errors, text) end
UISpecialFrames, StaticPopupDialogs = {}, {}
tinsert, format, ACCEPT, CANCEL = table.insert, string.format, "Accept", "Cancel"
function PlaySound() end
function UnitName() return "Tester" end
function GetCursorPosition() return MOCK.x, MOCK.y end
function IsMouseButtonDown(button) return MOCK.down[button] end
function StaticPopup_Show(which, what, cost) MOCK.popup = { which, cost, what } end
function StaticPopup_Hide() end
CenturionOptions = { home = "Display" }
function CenturionOptions.Section(page, key)
    return { CVarCheck = function(_, _, cvar) MOCK.option, MOCK.page = cvar, page end }
end

function CenturionPaint_Open() if MOCK.cannot then return nil, MOCK.cannot end MOCK.open = true return true end
function CenturionPaint_Close() MOCK.open = false end
function CenturionPaint_Bare(model, ...) MOCK.bare, MOCK.over = (MOCK.bare or 0) + 1, table.concat({ tostring((...)), tostring((select(2, ...))), tostring((select(3, ...))) }, " ") end
MOCK.hands = { true, false, true }
function CenturionPaint_Hands() return unpack(MOCK.hands) end
function CenturionPaint_Item(model, hand) if MOCK.hands[hand] then MOCK.item, model.unit = hand, nil return true end end
function CenturionPaint_Begin() MOCK.steps = (MOCK.steps or 0) + 1 end
function CenturionPaint_Undo() MOCK.steps = MOCK.steps - 1 return MOCK.steps end
function CenturionPaint_Clear(only) MOCK.cleared = only or "all" end
MOCK.slots, MOCK.changes = { 1, 3, 15, 5 }, { 3, 0 }
function CenturionPaint_Slots() return unpack(MOCK.slots) end
function CenturionPaint_Changes() if MOCK.why then return nil, MOCK.why end return unpack(MOCK.changes) end
function UIDropDownMenu_SetWidth() end
function UIDropDownMenu_JustifyText() end
function UIDropDownMenu_SetText(frame, text) frame.text = text end
function UIDropDownMenu_Initialize(frame, fill) frame.fill = fill end
function UIDropDownMenu_CreateInfo() return {} end
function UIDropDownMenu_AddButton(info) table.insert(MOCK.menu, info) end
function MOCK.Pick(text)
    MOCK.menu = {} CenturionGearPaintOnly.fill()
    for _, info in ipairs(MOCK.menu) do if info.text == text then return info.func() end end
    error("not in the menu: " .. text, 2)
end
function CenturionPaint_Stroke(...) table.insert(MOCK.strokes, { n = select("#", ...), ... }) return true end
function CenturionPaint_Save() if MOCK.why then return nil, MOCK.why end MOCK.saved = true return true end
"""

TESTS = r"""
local function eq(a, b, what) if a ~= b then error((what or "") .. ": " .. tostring(a) .. " is not " .. tostring(b), 2) end end
local function near(a, b, what) if math.abs(a - b) > 1e-6 then error((what or "") .. ": " .. a .. " is not " .. b, 2) end end
local handler
for _, f in ipairs(FRAMES or {}) do end
local function Say(text, sender) EVENTS.scripts.OnEvent(EVENTS, "CHAT_MSG_ADDON", "CCGAME", text, "WHISPER", sender or "Tester") end
local function LastError() return MOCK.errors[#MOCK.errors] end

eq(MOCK.option, "gearPaintShowOthers")
eq(MOCK.page, "Display")
Say("PAINT:OPEN:1:1:Mark of Honor", "Somebody")
eq(CenturionGearPaintFrame, nil, "another player's message opens nothing")

-- not in one's own shape, or the old painting is still on its way
MOCK.cannot = "loading" Say("PAINT:OPEN:1:1:Mark of Honor") assert(LastError():find("moment"))
MOCK.cannot = "shape" Say("PAINT:OPEN:1:1:Mark of Honor") assert(LastError():find("own shape"))
assert(not CenturionGearPaintFrame:IsShown())
MOCK.cannot = nil

Say("PAINT:OPEN:1:1:Mark of Honor: Horde")
local window, model = CenturionGearPaintFrame, CenturionGearPaintModel
assert(window:IsShown() and MOCK.open)
eq(window.cost.text, "Cost: 1 x Mark of Honor: Horde")
eq(model.unit, "player") eq(MOCK.bare, 1) eq(window.undo.enabled, false)

-- a stroke: scale 0.5, frame at 100, 200, 320 x 470
MOCK.x, MOCK.y, MOCK.down.LeftButton = (100 + 160) * 0.5, (200 + 117.5) * 0.5, true
model.scripts.OnMouseDown(model, "LeftButton")
local s = MOCK.strokes[1]
near(s[2], 0.5) near(s[3], 0.25) near(s[4], 0.5) near(s[6], 20 / 2 / 470, "radius") eq(s[7], 0xC81E1E)
eq(window.undo.enabled, true)
model.scripts.OnUpdate(model) eq(#MOCK.strokes, 1, "a mouse at rest does not paint again")
MOCK.x = (100 + 240) * 0.5 model.scripts.OnUpdate(model)
s = MOCK.strokes[2] near(s[2], 0.5) near(s[4], 0.75)
MOCK.down.LeftButton = nil model.scripts.OnUpdate(model) MOCK.x = 0 model.scripts.OnUpdate(model)
eq(#MOCK.strokes, 2, "let go outside the window")

-- eraser, a swatch, any color
window.eraser.checked = 1 window.eraser.scripts.OnClick(window.eraser)
model.scripts.OnMouseDown(model, "LeftButton") eq(MOCK.strokes[3][7], nil, "the eraser has no color")
window.swatches[1].scripts.OnClick(window.swatches[1]) eq(window.eraser.checked, false)
model.scripts.OnMouseDown(model, "LeftButton") eq(MOCK.strokes[4][7], 0xF2F2F2)
model.painting = nil

-- thin paint
eq(CenturionGearPaintOpacityText.text, "Opacity: 100%")
CenturionGearPaintOpacity:SetValue(40) eq(CenturionGearPaintOpacityText.text, "Opacity: 40%")
model.scripts.OnMouseDown(model, "LeftButton") eq(table.remove(MOCK.strokes)[7], 0x99F2F2F2, "how far the armor shows through goes with the color")
CenturionGearPaintOpacity:SetValue(100) model.painting = nil

-- turn and zoom
MOCK.x, MOCK.y, MOCK.down.RightButton = 100, 100, true
model.scripts.OnMouseDown(model, "RightButton") MOCK.x = 150 model.scripts.OnUpdate(model)
near(model.shownFacing, 1.2) MOCK.down.RightButton = nil model.scripts.OnUpdate(model)
for i = 1, 50 do model.scripts.OnMouseWheel(model, 1) end near(model.position[1], 2.5)
for i = 1, 50 do model.scripts.OnMouseWheel(model, -1) end near(model.position[1], 0)

-- what hides the armor can be put away
eq(MOCK.over, "true true true", "all of it at first")
local shoulders = CenturionGearPaintShoulders
shoulders.checked = nil shoulders.scripts.OnClick(shoulders) eq(MOCK.over, "true false true") eq(MOCK.bare, 2)
shoulders.checked = 1 shoulders.scripts.OnClick(shoulders) eq(MOCK.over, "true true true")

-- one piece alone
local only = CenturionGearPaintOnly
eq(only.text, "Paint everything") eq(MOCK.strokes[4][8], nil, "everything at first")
MOCK.Pick("Chest") eq(only.text, "Only: Chest")
model.scripts.OnMouseDown(model, "LeftButton") eq(MOCK.strokes[5][8], 5) eq(MOCK.strokes[5][7], 0xF2F2F2) model.painting = nil
window.eraser.checked = 1 window.eraser.scripts.OnClick(window.eraser)
model.scripts.OnMouseDown(model, "LeftButton") eq(MOCK.strokes[6][7], nil) eq(MOCK.strokes[6][8], 5, "the eraser too") model.painting = nil
window.swatches[1].scripts.OnClick(window.swatches[1])
shoulders.checked = nil shoulders.scripts.OnClick(shoulders) eq(MOCK.over, "true false true")
MOCK.Pick("Shoulders") eq(MOCK.over, "true true true", "a piece that was put away comes back when it is chosen") eq(shoulders.checked, true)
MOCK.Pick("Chest") MOCK.slots = { 1, 3, 15 } EVENTS.scripts.OnEvent(EVENTS, "UNIT_MODEL_CHANGED", "player")
eq(only.text, "Paint everything", "taken off: no longer the only one") MOCK.slots = { 1, 3, 15, 5 }
MOCK.Pick("Helm") window.views[1].scripts.OnClick(window.views[1]) eq(only.shown, false)
model.scripts.OnMouseDown(model, "LeftButton") eq(MOCK.strokes[7][8], nil, "a weapon alone is all there is") model.painting = nil
window.views[0].scripts.OnClick(window.views[0]) eq(only.shown, true) eq(only.text, "Only: Helm") MOCK.Pick("Everything") eq(only.text, "Paint everything")
MOCK.item, MOCK.bare = nil, 2

-- a weapon alone; the hand without one cannot be chosen
eq(window.views[2].enabled, false) eq(window.views[1].enabled, true) eq(window.views[3].enabled, true)
model.scripts.OnMouseWheel(model, 1)
window.views[3].scripts.OnClick(window.views[3])
eq(MOCK.item, 3) eq(model.unit, nil) near(model.position[1], 0, "a new view begins at rest") near(model.shownFacing, 0)
eq(shoulders.shown, false, "nothing to put away there")
MOCK.item = nil EVENTS.scripts.OnEvent(EVENTS, "UNIT_MODEL_CHANGED", "player") eq(MOCK.item, 3, "still that weapon")
MOCK.hands[3] = false EVENTS.scripts.OnEvent(EVENTS, "UNIT_MODEL_CHANGED", "player")
eq(model.unit, "player", "put away: back to the armor") eq(window.views[3].enabled, false) eq(shoulders.shown, true)
MOCK.bare = 1

-- another armor while the window is open
EVENTS.scripts.OnEvent(EVENTS, "UNIT_MODEL_CHANGED", "party1") eq(MOCK.bare, 1)
model.scripts.OnMouseWheel(model, 1)
EVENTS.scripts.OnEvent(EVENTS, "UNIT_MODEL_CHANGED", "player") eq(MOCK.bare, 2)
eq(model.stoodAt, 0, "the camera is placed with the model at its spot") near(model.position[1], 0.25, "and the zoom stays")

-- buying
window.save.scripts.OnClick(window.save) eq(MOCK.popup[2], "1 x Mark of Honor: Horde") assert(MOCK.popup[3]:find("^Paint 3 "))
MOCK.changes = { 0, 2 } window.save.scripts.OnClick(window.save) eq(MOCK.popup[2], "free", "washing") assert(MOCK.popup[3]:find("^Wash the paint off 2 "))
MOCK.changes, MOCK.popup, MOCK.why = { 3, 0 }, nil, "same" window.save.scripts.OnClick(window.save) eq(MOCK.popup, nil, "nothing changed: nothing to ask") MOCK.why = nil
Say("PAINT:NO:moved") assert(LastError():find("same gear"))
local buy = StaticPopupDialogs.CENTURION_GEAR_PAINT.OnAccept
MOCK.why = "same" buy() assert(LastError():find("already looks")) eq(window.save.enabled, true) eq(MOCK.saved, nil)
MOCK.why = nil buy() eq(MOCK.saved, true) eq(window.save.enabled, false)
Say("PAINT:NO:poor") assert(LastError():find("enough")) eq(window.save.enabled, true) assert(window:IsShown())
Say("PAINT:NO:off") assert(LastError():find("transmog on"))
buy() Say("PAINT:SAVED") assert(not window:IsShown()) eq(MOCK.open, false)

-- opened again, and carried off to another map
window.views[1].scripts.OnClick(window.views[1]) window:Hide()
Say("PAINT:OPEN:0:1:x") eq(model.unit, "player", "it opens with the armor") eq(window.cost.text, "Cost: free") eq(window.save.enabled, true) eq(window.save.text, "Paint")
EVENTS.scripts.OnEvent(EVENTS, "PLAYER_LEAVING_WORLD") assert(not window:IsShown())
"""

module = Path(sys.argv[1]) / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionGearPaint.lua"
lua = LuaRuntime()
lua.execute(MOCK)
lua.execute('local make = CreateFrame function CreateFrame(kind, name, parent) local f = make(kind, name, parent) '
            'if kind == "Frame" and not name and not parent then EVENTS = f end return f end')
lua.execute(module.read_text(encoding="utf-8"), name="@CenturionGearPaint.lua")
lua.execute("local events = EVENTS " + "EVENTS = events")
lua.execute("local make = CreateFrame local keep = EVENTS function CreateFrame(...) local f = make(...) EVENTS = keep return f end")
lua.execute(TESTS, name="@tests")
print("OK")
