"""python test_wildforged_pane.py <Mados source root>

Loads the character window's Wildforged.lua into Lua 5.1 (lupa) with stand-ins for the stock window's functions: the rows of the
"Wildforged" stat category and of the Forever window's section, the lines in the other stats' tooltips. No client or realm needed.
"""
from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
format, HIGHLIGHT_FONT_COLOR_CODE, FONT_COLOR_CODE_CLOSE = string.format, "", ""
NORMAL_FONT_COLOR = { r = 1, g = 1, b = 0 }
PLAYERSTAT_DROPDOWN_OPTIONS = { "PLAYERSTAT_BASE_STATS" }
bonus, updates, visible = {}, 0, true
function GetWildforgedBonuses() local out = {} for k, v in pairs(bonus) do out[k] = v end return out end
function hooksecurefunc(name, f) local old = _G[name] _G[name] = function(...) old(...) f(...) end end
local function Text(name) _G[name] = { SetText = function(self, text) self.text = text end } end
function CreateFrame(_, name)
    local f = { scripts = {}, events = {} }
    function f:GetName() return name end
    function f:RegisterEvent(e) self.events[e] = true end
    function f:UnregisterAllEvents() self.events = {} end
    function f:SetScript(what, fn) self.scripts[what] = fn end
    if name then _G[name] = f Text(name .. "Label") Text(name .. "StatText") end
    made = f
    return f
end
for _, prefix in ipairs({ "Row", "PlayerStatFrameLeft", "PlayerStatFrameRight" }) do for i = 1, 6 do CreateFrame("Frame", prefix .. i) end end
cvars, class = { playerStatLeftDropdown = "PLAYERSTAT_BASE_STATS", playerStatRightDropdown = "PLAYERSTAT_MELEE_COMBAT" }, "WARRIOR"
function GetCVar(name) return cvars[name] end
function UnitClass() return "", class end
PLAYERSTAT_BASE_STATS, PLAYERSTAT_MELEE_COMBAT, PLAYERSTAT_SPELL_COMBAT, PLAYERSTAT_RANGED_COMBAT = "Base Stats", "Melee", "Spell", "Ranged"
for _, side in ipairs({ "Left", "Right" }) do
    _G["PlayerStatFrame" .. side .. "DropDown"] = { HookScript = function(self, _, f) self.show = f end }
end
function UIDropDownMenu_SetText(frame, text) frame.text = text end
PaperDollFrame = { IsVisible = function() return visible end }
function PaperDollFrame_UpdateStats()
    updates = updates + 1
    UpdatePaperdollStats("PlayerStatFrameLeft", cvars.playerStatLeftDropdown)
    UpdatePaperdollStats("PlayerStatFrameRight", cvars.playerStatRightDropdown)
end
-- As the stock functions do: tooltips made anew every time, but Speed leaves tooltip2 alone and a missing ranged weapon only clears tooltip
function UpdatePaperdollStats(prefix, index)
    shown = shown or {} shown[prefix] = index
    if index == "PLAYERSTAT_WILDFORGED" then return end
    for i = 1, 6 do
        local row, speed = _G[prefix .. i], index == "PLAYERSTAT_BASE_STATS" and i == 6
        row.tooltip = "stat"
        if index == "PLAYERSTAT_RANGED_COMBAT" and i == 2 and noRanged then row.tooltip = nil
        elseif not speed then row.tooltip2 = "stock" end
        if speed then row:RegisterEvent("UNIT_AURA") row:SetScript("OnUpdate", function() end) row:SetScript("OnEvent", function() end) end
    end
end
GameTooltip = { lines = {}, AddLine = function(self, text) table.insert(self.lines, text) end, Show = function() end }
function CharacterSpellBonusDamage_OnEnter() end
"""

TESTS = r"""
local function eq(a, b, what) if a ~= b then error((what or "") .. ": " .. tostring(a) .. " is not " .. tostring(b), 2) end end
local W, CAT = BCS.Wildforged, "PLAYERSTAT_WILDFORGED"
local function Row(i) return _G["Row" .. i .. "Label"].text .. " " .. _G["Row" .. i .. "StatText"].text end
local function By(label) for _, row in ipairs(W.Rows()) do if row.label == label then return row end end end
local function count(text, what) return select(2, text:gsub(what, "")) end

if CENTURION_FOREVER_ITEM_STATS then
    eq(#PLAYERSTAT_DROPDOWN_OPTIONS, 1, "Eternity has no such entry")
    UpdatePaperdollStats("Row", "PLAYERSTAT_BASE_STATS")
    eq(Row1.tooltip2, "stock", "nor any line")
    return "eternity"
end
eq(_G[CAT], "Wildforged")

-- nothing worn
eq(#W.Rows(), 0) eq(W.CritNote(), nil)
UpdatePaperdollStats("Row", "PLAYERSTAT_BASE_STATS")
eq(Row1.tooltip2, "stock") eq(Row6.tooltip2, nil)
local left, right = PlayerStatFrameLeftDropDown, PlayerStatFrameRightDropDown
PaperDollFrame_UpdateStats() eq(#PLAYERSTAT_DROPDOWN_OPTIONS, 1, "no entry without the gear") eq(left.text, nil, "a name of the stock's own is left alone")
cvars.playerStatLeftDropdown, cvars.playerStatRightDropdown = CAT, CAT       -- picked earlier, the gear is off now
left.show() eq(left.text, "Base Stats") eq(right.text, "Melee")
PaperDollFrame_UpdateStats() eq(shown.PlayerStatFrameLeft, "PLAYERSTAT_BASE_STATS") eq(shown.PlayerStatFrameRight, "PLAYERSTAT_MELEE_COMBAT")
class = "MAGE" PaperDollFrame_UpdateStats() eq(right.text, "Spell") class = "HUNTER" PaperDollFrame_UpdateStats() eq(right.text, "Ranged")
eq(cvars.playerStatLeftDropdown, CAT, "the choice is kept")
bonus = { strength = 5 } PaperDollFrame_UpdateStats() eq(#PLAYERSTAT_DROPDOWN_OPTIONS, 1, "nor for gear that has nothing for it")
bonus = { gold = 50 } for _ = 1, 3 do PaperDollFrame_UpdateStats() end
eq(#PLAYERSTAT_DROPDOWN_OPTIONS, 2, "one entry") eq(PLAYERSTAT_DROPDOWN_OPTIONS[2], CAT) eq(left.text, "Wildforged") eq(shown.PlayerStatFrameLeft, CAT)
eq(PlayerStatFrameLeft1Label.text, "Gold:")
bonus = {} PaperDollFrame_UpdateStats() eq(#PLAYERSTAT_DROPDOWN_OPTIONS, 1, "gone with the gear") eq(left.text, "Base Stats")
cvars.playerStatLeftDropdown, cvars.playerStatRightDropdown, updates = "PLAYERSTAT_BASE_STATS", "PLAYERSTAT_MELEE_COMBAT", 0
bonus = { gold = 50 } UpdatePaperdollStats("Row", "PLAYERSTAT_BASE_STATS") UpdatePaperdollStats("Row", CAT)
eq(Row(1), "Gold: +50%") eq(Row(2), " ") eq(Row2.tooltip, nil)
eq(next(Row6.events), nil, "the last slot stops being the Speed row") eq(Row6.scripts.OnUpdate, nil) eq(Row6.scripts.OnEvent, nil)

-- stats the other rows show give no row here
bonus = { strength = 5, allCrit = 1.5, dodge = 2, spellPower = 9, runSpeed = 2, mountSpeed = 4 }
eq(#W.Rows(), 0)

-- one number for all kinds, or the lowest and highest with every kind in the tooltip
bonus = { allDamage = 3 }
eq(By("Damage").value, "+3%")
bonus = { allDamage = 1.5, meleeDamage = 20.25 }
eq(By("Damage").value, "1.5-21.8%")
UpdatePaperdollStats("Row", CAT) eq(Row(1), "Damage: 2-22%", "whole numbers in the narrow row")
bonus = { allDamage = 2.6, meleeDamage = 0.3 } UpdatePaperdollStats("Row", CAT) eq(Row(1), "Damage: 2.6-2.9%", "but not twice the same one")
bonus = { allDamage = 1.5, meleeDamage = 20.25 }
assert(By("Damage").detail:find("Melee  +21.8%\nRanged  +1.5%\nSpell  +1.5%", 1, true), By("Damage").detail)
bonus = { debuffDone = 10.4 } UpdatePaperdollStats("Row", CAT) eq(Row(1), "My Debuffs: +10%", "whole from ten on") eq(By("Your Debuffs").value, "+10.4%")
bonus = { debuffDone = 9.6 } UpdatePaperdollStats("Row", CAT) eq(Row(1), "My Debuffs: +9.6%")
bonus = { debuffTaken = 99.7 } UpdatePaperdollStats("Row", CAT) eq(Row(1), "Debuffs: -100%")
bonus = { castHaste = 3 }
eq(By("Haste").value, "0-3%") assert(By("Haste").detail:find("Melee  0%", 1, true))
bonus = { physicalTaken = 4, spellTaken = 4 }
eq(By("Protection").value, "4%")
bonus = { allTaken = 99, spellTaken = 9 }
eq(By("Protection").value, "99-100%", "never more than all of it")
bonus = { disarm = 100 }
eq(By("Disarms on You").value, "-50%", "disarms are halved once")
bonus = { luck = 1 } eq(By("Loot Luck").value, "+1") assert(By("Loot Luck").detail:find("1 more time.", 1, true))
bonus = { luck = 3 } assert(By("Loot Luck").detail:find("3 more times.", 1, true))

-- everything at once: every row there is, the ones that do not fit behind the last
bonus = { allDamage = 1, allHaste = 1, allTaken = 1, resist = 2, debuffTaken = 3, debuffDone = 4, disarm = 50, runSpeed = 2, mountSpeed = 4,
    gold = 50, luck = 1, noWear = 1, strength = 5, dodge = 1.3, meleeCrit = 2, allCrit = 1, spellPower = 7, healing = 3, fire = 4 }
eq(#W.Rows(), ROWS, "as many rows as the Forever window has")
UpdatePaperdollStats("Row", CAT)
eq(Row(1), "Damage: +1%") eq(Row(5), "Debuffs: -3%") eq(Row(6), "More: +4")
for _, name in ipairs({ "Your Debuffs", "Disarms on You", "Gold Found", "Loot Luck" }) do
    assert(Row6.tooltip2:find(name, 1, true), name)
end
W.SetRow(Row2, W.Rows()[3]) eq(Row(2), "Protection: 1%") W.SetRow(Row2, nil) eq(Row(2), " ")

-- the other categories, updated again and again
for _ = 1, 3 do UpdatePaperdollStats("Row", "PLAYERSTAT_BASE_STATS") end
eq(Row1.tooltip2, "stock\nWildforged gear: +5") eq(Row2.tooltip2, "stock") eq(Row6.tooltip2, "Wildforged gear: +2%")
for _ = 1, 3 do UpdatePaperdollStats("Row", "PLAYERSTAT_MELEE_COMBAT") end
eq(Row5.tooltip2, "stock\nWildforged gear: +3%") eq(Row2.tooltip2, "stock\nWildforged gear: +1%")
noRanged = true
for _ = 1, 3 do UpdatePaperdollStats("Row", "PLAYERSTAT_RANGED_COMBAT") end
assert(count(Row2.tooltip2, "Wildforged") <= 1, "no line on a row that stands for nothing")
UpdatePaperdollStats("Row", "PLAYERSTAT_SPELL_COMBAT") eq(Row2.tooltip2, "stock\nWildforged gear: +10", "healing counts spell power")
UpdatePaperdollStats("Row", "PLAYERSTAT_DEFENSES") eq(Row3.tooltip2, "stock\nWildforged gear: +1.3%") eq(Row4.tooltip2, "stock")
eq(W.CritNote(), "Wildforged gear: Melee +3%, Ranged +1%, Spell +1%")
CharacterSpellBonusDamage_OnEnter() eq(GameTooltip.lines[1], "Wildforged gear: +7 all spells, +4 Fire")

-- a change of gear, or an orb used on a worn piece
made.scripts.OnEvent(made, "PLAYER_EQUIPMENT_CHANGED", 1) eq(updates, 1)
made.scripts.OnEvent(made, "UNIT_INVENTORY_CHANGED", "party1") eq(updates, 1)
made.scripts.OnEvent(made, "UNIT_INVENTORY_CHANGED", "player") eq(updates, 2)
visible = false made.scripts.OnEvent(made, "PLAYER_EQUIPMENT_CHANGED", 1) eq(updates, 2, "a closed window does nothing")
return "centurion"
"""

root = Path(sys.argv[1]) / "WoW/Source"
pane = root / "Ui/Centurion/Gameplay/CharacterPane"
source = (pane / "Wildforged.lua").read_text(encoding="ascii")
expanded = (pane / "ExpandedCharacterPane.lua").read_text(encoding="utf-8")
rows = int(re.search(r"WILDFORGED_ROWS = (\d+)", expanded).group(1))
for eternity in (False, True):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.globals().ROWS = rows
    lua.globals().CENTURION_FOREVER_ITEM_STATS = eternity or None
    lua.execute(MOCK)
    lua.execute(source)
    print("ok:", lua.execute(TESTS))
LuaRuntime().eval("loadstring")(expanded) or sys.exit("ExpandedCharacterPane.lua does not compile")

# Every name the Lua asks for is one the client gives, every stat of the table has a name, and the file is loaded.
cpp = (root / "Ui/PaperDollInfoFrame_Scripts.cpp").read_text(encoding="latin-1")
names = dict((name, stat) for stat, name in re.findall(r"\{ RolledGear::(\w+), \"(\w+)\" \}", cpp))
table = (root / "Object/RolledGearTable.h").read_text(encoding="utf-8")
stats = re.findall(r"\w+", re.search(r"enum Stat : uint8_t\s*\{(.*?)STAT_COUNT", table, re.S).group(1))
assert sorted(names.values()) == sorted(stats), set(stats) ^ set(names.values())
asked = set(re.findall(r'get\("(\w+)"\)|bonus\.(\w+)', source))
asked = {a or b for a, b in asked} | set(re.findall(r'(?:Number|Percent), "(\w+)"', source)) | set(re.findall(r'(?:Number|Percent), "\w+", "(\w+)"', source))
assert asked and not asked - set(names), asked - set(names)
order = (root / "Ui/Centurion/Gameplay/LoadOrder.txt").read_text().split()
assert order.index("CharacterPane/CharacterPane.lua") < order.index("CharacterPane/Wildforged.lua") < order.index("CharacterPane/ExpandedCharacterPane.lua")
print("ok: names", len(asked), "of", len(names))
