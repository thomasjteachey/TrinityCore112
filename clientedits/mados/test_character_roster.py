"""python test_character_roster.py <centurion-mados checkout> [wow workspace root]

The character screens without a client: the group's script (CenturionCharacterRoster.h) against stand-ins for the glue
API: a click on somebody else selects them, a drag that ends on them does not, the name follows the pointer, and every
place has its light and sound; the fight's script (CenturionCharacterFight.h): the loading picture and the names; and the
options page (CenturionCharacterScreen.lua) on the mock of
test_centurion_options.py: it fits, and reads and writes its settings.
"""
from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

import test_centurion_options as options

STUBS = r"""
strupper, RaceLights, CharModelGlowInfo = string.upper, {}, {}
GlueAmbienceTracks = {ORC = "orc", NIGHTELF = "elf"}
calls, at, cursor = {}, nil, 0
local function Region()
    local r = {scripts = {}}
    function r:Show() self.shown = true end
    function r:Hide() self.shown = false end
    function r:SetText(t) self.text = t end
    function r:SetPoint(...) self.point = {...} end
    function r:ClearAllPoints() self.point = nil end
    function r:SetScript(k, f) self.scripts[k] = f end
    function r:SetWidth() end
    function r:SetTexture() end
    function r:SetAllPoints() end
    function r:SetAlpha(a) self.alpha = a end
    function r:SetTextColor(...) self.colour = {...} end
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
function GetCursorPosition() return cursor, 0 end
function CharacterGroupAt() if at then return at, 0.25, 0.5 end end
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
    source = (header.parent / "CharacterRoster.cpp").read_text(encoding="utf-8")
    rooms = re.findall(r'\{"(\w+)", "Interface', source)
    assert len(rooms) == 8 and all(room.endswith(("Alliance", "Horde")) for room in rooms)
    for room in rooms:
        assert g.RaceLights[room.upper()] and g.CharModelGlowInfo[room.upper()] and g.GlueAmbienceTracks[room.upper()], room
    print("character group script: ok")
    fight(header.parent / "CenturionCharacterFight.h", lua)
    options_page(Path(sys.argv[1]) / "WoW/Source/Ui/Centurion",
                 Path(sys.argv[2]) if len(sys.argv) > 2 else Path("C:/Projects/Gamedev/wow"))


def fight(header, lua):
    script = re.search(r'R"lua\((.*?)\)lua"', header.read_text(encoding="utf-8"), re.S).group(1)
    lua.execute("""
        local made = CharacterSelectUI
        function CharacterSelect_OnShow() calls[#calls + 1] = "show" end
        function CharacterSelect:CreateFontString(n) return made.CreateFontString(made, n) end
        function CharacterSelect:CreateTexture(n) return made.CreateFontString(made, n) end
        function CharacterSelect:GetRect() return 0, 0, 1000, 500 end
        -- the loading picture's frame: only what is shown matters, any other call does nothing
        local stock = CreateFrame
        function CreateFrame(kind, name)
            local frame = stock(kind, name)
            local function Child(_, n)
                local child = made.CreateFontString(made, n)
                return setmetatable(child, { __index = function() return function() end end })
            end
            frame.CreateTexture, frame.CreateFontString = Child, Child
            return frame
        end
        fight, loading = {}, {}
        function CharacterFight() return unpack(fight) end
        function CharacterFightLoading() return unpack(loading) end
    """)
    lua.execute(script)
    lua.execute("""
        CharacterSelect_OnShow()
        assert(calls[#calls] == "show" and not CharacterFightCover.shown and not CharacterFightLoadingScreen.shown, "nothing without a fight")
        fight, loading = { 1 }, { 0.5, "Arathi Basin", "picture", 4 / 3 }
        CharacterSelect_OnShow()
        assert(CharacterFightCover.shown and CharacterFightCover.alpha == 1, "black while it is read")
        assert(CharacterFightLoadingScreen.shown and CharacterFightLoadingScreen.alpha == 1 and CharacterFightPlace.text == "Arathi Basin", "under the place's picture")
        fight = { 0.25, 3, 8, 0.5, 0.5, 1, 11, 0.1, 0.9 }
        CharacterSelectFrame_OnUpdate()
        assert(CharacterFightCover.alpha == 0.25 and CharacterFightLoadingScreen.alpha == 0.25, "both fade together")
        assert(CharacterFightName1.text == "Name3" and CharacterFightName1.alpha == 0.75 and CharacterFightName1.colour[1] == 0.41)
        assert(CharacterFightName1.point[4] == 500 and CharacterFightName1.point[5] == 250)
        assert(CharacterFightName2.text == "Name1" and CharacterFightName2.shown)
        fight = { 0, 1, 99, 0.1, 0.9 }
        CharacterSelectFrame_OnUpdate()
        assert(not CharacterFightCover.shown and not CharacterFightLoadingScreen.shown and CharacterFightName1.text == "Name1" and not CharacterFightName2.shown)
        fight = {}
        CharacterSelectFrame_OnUpdate()
        assert(not CharacterFightName1.shown)
    """)
    print("character fight script: ok")


def options_page(ui, wow):
    lua = LuaRuntime()
    options.start_client(lua, wow)
    lua.execute("""
        CVARS.characterGroup, CVARS.characterPlace, CVARS.characterFight = "1", "0", "0"
        function UIDropDownMenu_EnableDropDown(frame) frame.enabled = true end
        function UIDropDownMenu_DisableDropDown(frame) frame.enabled = false end
    """)
    for path in (ui / "Options.lua", ui / "Gameplay/Realm/Modules/CenturionCharacterScreen.lua"):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + path.name)
    lua.execute("FireEvent('PLAYER_LOGIN')")
    lua.execute("CenturionOptions.Open('CenturionCharacterScreenOptionsPanel')")
    lua.execute("""
        local page = CenturionCharacterScreenOptionsPanel
        local show, place, field = CenturionCharacterScreenDropDown, CenturionCharacterPlaceDropDown, CenturionCharacterFightDropDown
        assert(InterfaceOptionsFramePanelContainer.displayedPanel == page and page:IsShown())
        assert(show.dropText == "Battleground" and place.dropText == "Random" and place.enabled)
        for value, text in pairs({ ["0"] = "Classic", ["1"] = "Battleground", ["2"] = "Battleground fight" }) do
            assert(ChooseDropDown(show, value) and CVARS.characterGroup == value and show.dropText == text)
            assert(place.enabled == (value == "1"), "the place is only for the group")
            assert(field.enabled == (value == "2"), "the field is only for the fight")
        end
        ChooseDropDown(show, "1")
        for value, text in ipairs({ "Warsong Gulch", "Arathi Basin", "Battle for Gilneas", "Twin Peaks" }) do
            assert(ChooseDropDown(place, tostring(value)) and CVARS.characterPlace == tostring(value) and place.dropText == text)
        end
        ChooseDropDown(show, "2")
        for value, text in ipairs({ "Arathi Basin", "Warsong Gulch", "Arenas" }) do
            assert(ChooseDropDown(field, tostring(value)) and CVARS.characterFight == tostring(value) and field.dropText == text)
        end
        CVARS.characterGroup, CVARS.characterPlace, CVARS.characterFight = "7", "", ""
        page:Hide() page:Show()
        assert(show.dropText == "Battleground fight" and place.dropText == "Random" and field.dropText == "Random", "anything else reads as the usual")
        for _, key in ipairs({ "screen", "battleground", "fight" }) do
            local section = page.sections[key]
            local _, _, _, x, y = section:GetPoint(1)
            assert(y - section.used > -412 and x >= 16)
        end
    """)
    print("character screen options: ok")


main()
