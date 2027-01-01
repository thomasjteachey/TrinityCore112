"""The Context Window (what is on the big screen nearby) in Edit Mode, without a client.

    python test_context_window.py <centurion-mados checkout> [wow workspace root]

CenturionArenaScreen.lua and CenturionEditMode.lua on the frames of test_edit_mode.py: off until it is turned on, its box is
there all the same and has the switch, it is shown to be moved wherever you are, and stays where it was put after a new login.
"""
from pathlib import Path
import sys

from test_edit_mode import exercise

CLIENT = r"""
CVARS = { arenaScreen = "1", contextWindow = "0", arenaScreenVolume = "0.5" }
function GetCVar(name) return assert(CVARS[name], "unknown cvar " .. tostring(name)) end
function SetCVar(name, value) assert(CVARS[name], "unknown cvar " .. tostring(name)) CVARS[name] = tostring(value) end
NEAR, ITEM = false, nil
function CenturionArenaScreen_GetState() return NEAR, ITEM and 1 or 0, 5, "playing", false end
function CenturionArenaScreen_GetItem(n) if ITEM and n == 1 then return unpack(ITEM) end end
function CenturionArenaScreen_GetLive() end
GameTooltip = CreateFrame("Frame", "GameTooltip", UIParent)
local region = getmetatable(UIParent).__index
region.SetBackdropColor, region.SetBackdropBorderColor = function() end, function() end
function region:SetMovable(on) self.movable = on end
"""

HELP = r"""
local bar
local function Look() for _, f in ipairs(AllFrames()) do if f.scripts.OnUpdate and f.events and f.events.CHAT_MSG_ADDON then f.scripts.OnUpdate(f, 1) end end end
local function Box()
    for _, box in ipairs(CenturionEditModeOverlays.children) do if box.sys and box.sys.key == "ContextWindow" then return box end end
end
local function Check(ok, what) assert(ok, what) CHECKED = (CHECKED or 0) + 1 end
"""

FIRST = HELP + r"""
Look()                                              -- a picture before the login is through
FireEvent("PLAYER_LOGIN")
bar = CenturionContextWindow
Check(bar and not bar:IsShown(), "hidden at login")
NEAR = true
Look()
Check(not bar:IsShown(), "off by default, also beside the arena")
NEAR = false

CenturionEditMode_Open()
local box = Box()
Check(box and box:IsVisible() and box.label:GetText() == "Context Window", "its box is there while it is off")
Check(not bar:IsShown(), "and only its box")
local _, bottom = box:ScreenRect()
local _, _, _, top = CenturionEditModeManager:ScreenRect()
Check(bottom >= top, "the window of Edit Mode does not cover it")
box.scripts.OnMouseDown(box, "LeftButton")
box.scripts.OnMouseUp(box, "LeftButton")
local page = CenturionEditModeSettings.pages.ContextWindow
local switch, size = page.controls[1], page.controls[2]
Check(#page.controls == 2 and not switch:GetChecked() and size.def.label == "Size", "a switch and a size, no second switch")
switch:SetChecked(true)
switch.scripts.OnClick(switch)
Check(GetCVar("contextWindow") == "1" and bar:IsShown() and bar.title:GetText() == "Context Window", "turned on far from the arena: there to be moved")

local x, y, x2, y2 = box:ScreenRect()
MOCK.cursorX, MOCK.cursorY = (x + x2) / 2, (y + y2) / 2
box.scripts.OnMouseDown(box, "LeftButton")
MOCK.cursorX, MOCK.cursorY = MOCK.cursorX - 600, MOCK.cursorY - 420
box.scripts.OnUpdate(box, 0.016)
box.scripts.OnMouseUp(box, "LeftButton")
local nx, ny = bar:ScreenRect()
Check(math.abs(nx - x + 600) <= 8 and math.abs(ny - y + 420) <= 8, "it goes where it is dragged")   -- it may snap to the grid
size:SetValue(150)
Check(math.abs(bar:GetScale() - 1.5) < 0.001, "and grows")
CenturionEditModeSave.scripts.OnClick(CenturionEditModeSave)
PressPopup(next(MOCK.popups), 1, "Mine")
CenturionEditModeManager:Hide()
Check(not bar:IsShown(), "gone again after Edit Mode: nobody is near the arena")
NEAR = true
Look()
Check(bar:IsShown() and bar.title:GetText() == "Context Window", "beside the arena with nothing on")
ITEM = { 60, "A video", "Somebody", false, false }
Look()
Check(bar.title:GetText() == "A video" and bar.line:GetText():find("from Somebody", 1, true), "it says what is on")
SetCVar("arenaScreen", 0)
Look()
Check(not bar:IsShown(), "no big screen, no Context Window")
Check(not bar.movable, "it only moves in Edit Mode")

local saved = CENTURION_EDIT_MODE.layouts.Mine.ContextWindow
Check(saved and saved.point and saved.scale == 1.5, "saved with the layout")
LAYOUT = ("{ point = %q, x = %f, y = %f, scale = %f }"):format(saved.point, saved.x, saved.y, saved.scale)
local l, b = bar:ScreenRect()
RESULT = { LAYOUT, l, b, CHECKED }
KEEP(unpack(RESULT))
"""

AGAIN = HELP + r"""
CENTURION_EDIT_MODE = { active = { ["Centurion-Tester"] = "Mine" }, layouts = { Mine = { ContextWindow = LAYOUT } } }
CVARS.contextWindow, NEAR = "1", true
FireEvent("PLAYER_LOGIN")
Look()
bar = CenturionContextWindow
local l, b = bar:ScreenRect()
Check(bar:IsShown() and math.abs(l - LEFT) < 0.2 and math.abs(b - BOTTOM) < 0.2, "the next login finds it where it was put")
CenturionEditMode_Open()
local box = Box()
box.scripts.OnMouseDown(box, "LeftButton")
box.scripts.OnMouseUp(box, "LeftButton")
CenturionEditModeResetPosition.scripts.OnClick(CenturionEditModeResetPosition)
local point, _, _, x, y = bar:GetPoint(1)
Check(point == "TOP" and x == 0 and y == -16 and bar:GetScale() == 1, "Reset to Default puts it back")
print(CHECKED + BEFORE, "checks of the Context Window passed")
"""


def main(root, wow):
    modules = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"
    parts = [CLIENT, modules / "CenturionArenaScreen.lua", modules / "CenturionEditMode.lua"]
    kept = []
    exercise(root, wow, [parts + [FIRST]], lambda *result: kept.extend(result))
    layout, left, bottom, checked = kept
    exercise(root, wow, [[f"LAYOUT, LEFT, BOTTOM, BEFORE = {layout}, {left!r}, {bottom!r}, {checked}"] + parts + [AGAIN]])


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
