"""Run with python test_gamepad_radial.py <Mados source root> [wow workspace root].

Drives CenturionGamePadRadial.lua (WoW Forever's gamepad radial menu) the way
GamePad.cpp does - Start, right stick, buttons - on the Edit Mode frame mock
under Lua 5.1 (lupa). No running client or realm required.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

SCENARIO = r"""
local calls = {}
local function record(name) return function(...) tinsert(calls, name) end end
CVARS = { gamepadDualSense = "0", gamepadMenu = "0", gamepadRadial = "0" }
function GetCVar(k) return CVARS[k] end
function SetCVar(k, v) CVARS[k] = tostring(v) end
NORMAL_FONT_COLOR = { r = 1, g = 0.82, b = 0 }
GameTooltip = CreateFrame("Frame", "GameTooltip", UIParent)
function GameTooltip:SetOwner(o) self.owner = o end
function GameTooltip:IsOwned(o) return self.owner == o end
GameMenuFrame = CreateFrame("Frame", "GameMenuFrame", UIParent) GameMenuFrame:Hide()
function SpellIsTargeting() return false end
function ToggleGameMenu() tinsert(calls, "ToggleGameMenu") end
function UnitLevel() return 80 end
function IsInGuild() return false end
function IsBagOpen() return false end
ToggleBackpack = record("ToggleBackpack")
ToggleCharacter = record("ToggleCharacter")
ToggleTalentFrame = record("ToggleTalentFrame")
ToggleSpellBook = record("ToggleSpellBook")
ToggleFrame = record("ToggleFrame")
ToggleFriendsFrame = record("ToggleFriendsFrame")
ToggleLFDParentFrame = record("ToggleLFDParentFrame")
TimeManager_Toggle = record("TimeManager_Toggle")
TogglePVPFrame = record("TogglePVPFrame")
ChatFrame_OpenChat = record("ChatFrame_OpenChat")
DoEmote = function(t) tinsert(calls, "DoEmote " .. t) end
RunBinding = function(b, up) tinsert(calls, "RunBinding " .. b .. (up and " up" or "")) end
BOOKTYPE_SPELL = "spell"

local R = CenturionGamePadRadial
assert(not R:IsShown(), "starts hidden")
assert(CVARS.gamepadRadial == "0")

local function last() return calls[#calls] end
local function stick(x, y) CenturionGamePadRadial_Stick(x, y) end
local function press(b) CenturionGamePadRadial_Press(b, 1) CenturionGamePadRadial_Press(b, 0) end

-- Start with nothing open: the menu opens on the middle page, CVar set
CenturionGamePadRadial_MenuButton()
assert(R:IsShown() and CVARS.gamepadRadial == "1", "Start opens the radial")
assert(R.currentMainMenuPageIndex == 2, "middle page first")
assert(R.HeaderText:GetText() == "Main Menu")

-- push east past 0.5: Bags highlighted; back to the middle picks it and closes
stick(0.9, 0)
assert(R.currentIndex == 1, "east = segment 1, got " .. tostring(R.currentIndex))
stick(0.3, 0)
assert(R.currentIndex == 1, "between the radii keeps the highlight")
stick(0, 0)
assert(last() == "ToggleBackpack", "picking Bags toggles the backpack: " .. tostring(last()))
assert(not R:IsShown() and CVARS.gamepadRadial == "0", "a pick closes the menu")

-- north = Character; a right stick click cancels until the stick comes back
CenturionGamePadRadial_MenuButton()
stick(0, 1)
assert(R.currentIndex == 3, "north = 3")
press("RS")
assert(R.currentIndex == 0, "RS cancels")
local n = #calls
stick(0, 0)
assert(#calls == n, "cancelled: nothing runs")
stick(-0.7, -0.7)
assert(R.currentIndex == 6, "south-west = 6, got " .. R.currentIndex)
stick(0, 0)
assert(last() == "ChatFrame_OpenChat", "SW = chat")

-- paging: LB = left page, RB twice = right page; empty segments do nothing
CenturionGamePadRadial_MenuButton()
press("LB")
assert(R.currentMainMenuPageIndex == 1, "LB = previous page")
press("RB") press("RB")
assert(R.currentMainMenuPageIndex == 3, "RB = next page")
assert(not R.SegmentList[3]:IsShown(), "right page has an empty north segment")
stick(0, 1) n = #calls stick(0, 0)
assert(#calls == n and R:IsShown(), "an empty segment does nothing")
stick(-1, 0) stick(0, 0)
assert(last() == "TogglePVPFrame", "right page west = PvP")

-- guild is disabled outside a guild: an error, the menu stays
CenturionGamePadRadial_MenuButton()
press("LB")
stick(-0.7, 0.7)
assert(R.currentIndex == 4)
n = #MOCK.errors
stick(0, 0)
assert(#MOCK.errors == n + 1 and R:IsShown(), "disabled segment: error, stays open")
assert(R.SegmentList[4].SegmentDisabled:IsShown(), "disabled wedge shown")

-- D-pad up opens the emotes page (on release); B goes back, B again closes
CenturionGamePadRadial_Press("DPADUP", 1)
assert(R.HeaderText:GetText() == "Main Menu", "context runs on release")
CenturionGamePadRadial_Press("DPADUP", 0)
assert(R.HeaderText:GetText() == "Emotes" and R.currentMainMenuPageIndex == nil)
assert(not R.PageLeftPrompt:IsShown(), "no paging on the emotes page")
press("LB")
assert(R.HeaderText:GetText() == "Emotes", "LB does not page the emotes")
stick(0, 1) stick(0, 0)
assert(last() == "DoEmote WAVE", "emote north = Wave: " .. tostring(last()))
CenturionGamePadRadial_MenuButton()
CenturionGamePadRadial_Press("DPADUP", 1) CenturionGamePadRadial_Press("DPADUP", 0)
press("B")
assert(R.currentMainMenuPageIndex == 2 and R:IsShown(), "B from emotes = main page")
press("B")
assert(not R:IsShown(), "B on a main page closes")

-- D-pad down = sit / stand
CenturionGamePadRadial_MenuButton()
CenturionGamePadRadial_Press("DPADDOWN", 1) CenturionGamePadRadial_Press("DPADDOWN", 0)
assert(calls[#calls - 1] == "RunBinding SITORSTAND" and last() == "RunBinding SITORSTAND up")
press("START")
assert(not R:IsShown(), "Start closes")

-- a release seen without its press is ignored
CenturionGamePadRadial_MenuButton()
n = #calls
CenturionGamePadRadial_Press("DPADDOWN", 0)
assert(#calls == n, "stray release ignored")
CenturionGamePadRadial_MenuButton()
assert(not R:IsShown(), "Start again closes")

-- with a window open Start is the game menu key, as before
CVARS.gamepadMenu = "1"
CenturionGamePadRadial_MenuButton()
assert(not R:IsShown() and last() == "ToggleGameMenu", "window open: game menu key")
CVARS.gamepadMenu = "0"

-- the Game Menu segment opens the game menu
CenturionGamePadRadial_MenuButton()
stick(0, -1) stick(0, 0)
assert(GameMenuFrame:IsShown() and not R:IsShown(), "Game Menu segment")

-- both glyph sets and all eight baked wedges are in the art
assert(CenturionGamePadRadialArt.PSLB and CenturionGamePadRadialArt.XboxLB)
for i = 1, 8 do
	assert(CenturionGamePadRadialArt["Selected" .. i] and CenturionGamePadRadialArt["Disabled" .. i])
end
print("radial: all checks passed")
"""

INTERACT = r"""
CVARS.gamepadDualSense = "0"
WorldFrame = WorldFrame or CreateFrame("Frame", "WorldFrame", nil)
WorldFrame:SetWidth(1000) WorldFrame:SetHeight(500)
local textures = {}
local region = getmetatable(UIParent).__index
local setTexture = region.SetTexture
region.SetTexture = function(self, path) self.path = path end
region.SetVertexColor = function(self, r, g, b) self.color = { r, g, b } end
local answer
function GetGamePadInteract() if answer then return unpack(answer) end end
dofile = nil
local P = CenturionGamePadInteract
local driver
for _, f in ipairs(AllFrames()) do
	if f.scripts.OnUpdate and f ~= P and f.parent == nil and f.kind == "Frame" and not f.name then driver = f end
end
local function tick() driver.scripts.OnUpdate(driver, 0.016) end

tick()
assert(not P:IsShown(), "nothing to interact with: hidden")
answer = { "Speak", 0.5, 0.25, "RS", false }
tick()
assert(P:IsShown() and P.Icon.path == "Interface\\Cursor\\Speak", "speak icon: " .. tostring(P.Icon.path))
local point, rel, relPoint, x, y = P:GetPoint(1)
assert(rel == WorldFrame and relPoint == "BOTTOMLEFT" and x == 500 and y == 125, "placed over the target")
assert(P.Glyph:IsShown() and P.Glyph.path:find("Wheel.tga"), "RS glyph")
answer = { "LootAll", 0.1, 0.1, nil, true }
tick()
assert(P.Icon.path == "Interface\\Cursor\\UnableLootAll", "out of reach = Unable art")
assert(not P.Glyph:IsShown(), "no interact button bound: no glyph")
answer = { "Interface\\Icons\\Custom", 0.1, 0.1, "A", true }
tick()
assert(P.Icon.path == "Interface\\Icons\\Custom" and P.Icon.color[2] < 1, "custom cursor: tinted when out of reach")
answer = nil
tick()
assert(not P:IsShown(), "target gone: hidden")
print("interact: all checks passed")
"""


def exercise(root, wow):
    modules = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"
    mock = wow / "clientedits/framexml/editmode_test/mock_wow.lua"
    lua = LuaRuntime()
    lua.execute("table.unpack = unpack; math.type = function() return 'number' end")
    lua.execute(mock.read_text(encoding="utf-8-sig"), name="@" + str(mock))
    # 3.3.5 region methods the Edit Mode mock does not carry
    lua.execute("local r = getmetatable(UIParent).__index; "
                "r.SetDesaturated = function() end; r.SetTextColor = function() end")
    for name in ("CenturionGamePadRadialArt.lua", "CenturionGamePadRadial.lua", "CenturionGamePadInteract.lua"):
        path = modules / name
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))
    lua.execute(SCENARIO)
    lua.execute(INTERACT)


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
