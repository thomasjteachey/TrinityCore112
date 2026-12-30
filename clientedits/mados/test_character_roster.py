"""python test_character_roster.py <centurion-mados checkout>

The character group's script (CenturionCharacterRoster.h) against stand-ins for the glue API: a click on somebody else
selects them, a drag that ends on them does not, the name follows the pointer, and the button is there only when there
is a choice.
"""
from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

STUBS = r"""
strupper, RaceLights, CharModelGlowInfo = string.upper, {}, {}
GlueAmbienceTracks = {ORC = "orc", NIGHTELF = "elf"}
calls, at, cursor = {}, nil, 0
choice, group, count = true, true, 3
local function Region()
    local r = {scripts = {}}
    function r:Show() self.shown = true end
    function r:Hide() self.shown = false end
    function r:SetText(t) self.text = t end
    function r:SetPoint(...) self.point = {...} end
    function r:ClearAllPoints() self.point = nil end
    function r:SetScript(k, f) self.scripts[k] = f end
    function r:SetWidth() end
    function r:SetHeight() end
    function r:GetLeft() return 0 end
    function r:GetBottom() return 0 end
    function r:GetRight() return 1000 end
    function r:GetTop() return 500 end
    return r
end
CharacterSelectUI = Region()
function CharacterSelectUI:CreateFontString(n) _G[n] = Region() return _G[n] end
function CreateFrame(_, n) _G[n] = Region() return _G[n] end
CharacterSelect = {selectedIndex = 1}
function CharacterSelectFrame_OnMouseDown() calls[#calls + 1] = "down" end
function CharacterSelectFrame_OnMouseUp() calls[#calls + 1] = "up" end
function CharacterSelectFrame_OnUpdate() end
function CharacterSelect_SelectCharacter(i) CharacterSelect.selectedIndex = i calls[#calls + 1] = "select " .. i end
function UpdateCharacterList() end
function GetCursorPosition() return cursor, 0 end
function CharacterGroupAt() if at then return at, 0.25, 0.5 end end
function GetCharacterGroup() return choice, group, count end
function SetCharacterGroup(on) group = on end
function GetCharacterInfo(i) return "Name" .. i, "race" end
function PlaySound() end
"""


def main():
    header = Path(sys.argv[1]) / "WoW/Source/Glue/CenturionCharacterRoster.h"
    script = re.search(r'R"lua\((.*?)\)lua"', header.read_text(encoding="utf-8"), re.S).group(1)
    lua = LuaRuntime()
    lua.execute(STUBS)
    lua.execute(script)
    g = lua.globals()

    def press(first, last, moved=0):
        g.at, g.cursor = first, 100
        g.CharacterSelectFrame_OnMouseDown("LeftButton")
        g.at, g.cursor = last, 100 + moved
        g.CharacterSelectFrame_OnMouseUp("LeftButton")
        return g.CharacterSelect.selectedIndex

    assert press(3, 3) == 3, "a click selects"
    assert press(2, 2, 30) == 3, "a drag turns, and does not select"
    assert press(2, 1) == 3 and press(None, 2) == 3, "nor does a press that began elsewhere"
    assert press(3, 3) == 3 and list(g.calls.values()).count("select 3") == 1, "the selected one is not selected again"
    g.at = 2
    g.CharacterSelectFrame_OnUpdate()
    assert g.CharacterGroupName.shown and g.CharacterGroupName.text == "Name2"
    assert g.CharacterGroupName.point[4] == 250 and g.CharacterGroupName.point[5] == 254
    for nobody in (3, None):
        g.at = nobody
        g.CharacterSelectFrame_OnUpdate()
        assert not g.CharacterGroupName.shown, "no name for the selected one or for nobody"
    g.UpdateCharacterList()
    button = g.CharacterGroupButton
    assert button.shown and button.text == "Show One"
    button.scripts.OnClick()
    assert button.text == "Show All" and not g.group and list(g.calls.values())[-1] == "select 3"
    button.scripts.OnClick()
    assert button.text == "Show One" and g.group
    g.choice = False
    g.UpdateCharacterList()
    assert not button.shown
    print("character group script: ok")


main()
