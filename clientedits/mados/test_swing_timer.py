"""Run with python test_swing_timer.py <Mados source root> [wow workspace root].

Loads CenturionSwingTimer.lua (the port of WoW Forever's Blizzard_SwingTimer) into Lua 5.1
(lupa) on the Edit Mode frame mock, first alone and then with the real CenturionEditMode.lua,
and runs test_swing_timer.lua. No running client or realm required.
"""

from contextlib import ExitStack
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

# What the client (Ui/SwingTimer.cpp) and the stock UI give the module.
CLIENT = """
    local region = getmetatable(UIParent).__index
    function region:GetFrameStrata() return self.strata or "MEDIUM" end
    function region:SetFrameStrata(v) self.strata = v end
    function region:GetFrameLevel() return self.level or (self.parent and self.parent:GetFrameLevel()+1) or 0 end
    function region:SetFrameLevel(v) self.level = v end
    function region:GetChildren() return unpack(self.children) end
    function region:SetTextColor(r, g, b) self.color = { r, g, b } end
    function region:SetFormattedText(fmt, ...) self.text = string.format(fmt, ...) end
    function region:SetTexCoord(l, r, t, b) self.coords = { l, r, t, b } end
    function region:IsEventRegistered(e) return self.events and self.events[e] or false end
    HIGHLIGHT_FONT_COLOR, GRAY_FONT_COLOR, NORMAL_FONT_COLOR = { r = 1, g = 1, b = 1 }, {}, {}
    RED_FONT_COLOR = { r = 1, g = 0.1, b = 0.1 }
    function securecall(fn, ...) return fn(...) end

    SWING = { cvars = { showSwingTimer = "0" }, now = 100, mainHand = 2.6, range = {}, enabled = {} }
    function GetCVar(name) return SWING.cvars[name] end
    function GetTime() return SWING.now end
    function UnitAttackSpeed() return SWING.mainHand, SWING.offHand end
    function UnitRangedDamage() return SWING.ranged or 0 end
    function GetInventoryItemTexture(unit, slot) return slot == 18 and SWING.ranged and "bow" or nil end
    function UnitHasRelicSlot() return SWING.relic end
    function UnitAffectingCombat() return SWING.combat end
    function CenturionSwingTimer_EnableRangeCheck(swingType, enable) SWING.enabled[swingType] = enable or nil end
    function CenturionSwingTimer_IsTargetWithinSwingRange(swingType) return SWING.range[swingType] end
    function CenturionSwingTimer_GetRangedWeaponSpeed() return SWING.weaponSpeed end
    SWING.spells = {}
    function IsSpellKnown(id) return SWING.spells[id] end
    function GetUnitSpeed() return SWING.moving and 7 or 0 end
    function IsFalling() return SWING.falling end
    function UnitCastingInfo() return SWING.casting end
    function UnitChannelInfo() return nil end
    function IsAutoRepeatSpell(name) return name == "Auto Shot" and SWING.autoShot or nil end
    function GetSpellInfo(spell)
        if spell == 75 then return "Auto Shot" end
        if spell == 2643 then return "Multi-Shot" end
        if spell == "Multi-Shot" and SWING.spells[2643] then return "Multi-Shot" end
    end
"""


def exercise(root, wow):
    ui = root / "WoW/Source/Ui/Centurion"
    modules = ui / "Gameplay/Realm/Modules"
    tests = wow / "clientedits/framexml/editmode_test"
    here = Path(__file__).resolve().parent
    sys.path.insert(0, str(wow / "tools/mpqpy"))
    from mpqread import MPQ

    with ExitStack() as stack:
        archives = []
        for suffix in ("-3", "-2", ""):
            archive = MPQ(wow / f"clients/centurion/Data/enUS/patch-enUS{suffix}.MPQ")
            stack.callback(archive.f.close)
            archives.append(archive)

        def stock(name):
            for archive in archives:
                if raw := archive.extract("Interface/FrameXML/" + name + ".lua"):
                    return raw.decode("utf-8-sig").replace("\r\n", "\n")
            raise FileNotFoundError(name)

        options = stock("InterfaceOptionsPanels")
        start = options.index("function InterfaceOptions_UpdateMultiActionBars")
        switches = options[start:options.index("\nend", start) + 4]
        scripts = [stock(name) for name in ("OptionsPanelTemplates", "MultiActionBars")]

    def run(with_edit_mode):
        lua = LuaRuntime()

        def load(path):
            lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))

        lua.execute("table.unpack = unpack; math.type = function() return 'number' end")
        load(tests / "mock_wow.lua")
        lua.execute(CLIENT)
        if with_edit_mode:
            for script in [*scripts, switches]:
                lua.execute(script)
            lua.execute("""
                MainMenuBar.state, VIEWABLE_ACTION_BAR_PAGES = "player", {}
                BOTTOMLEFT_ACTIONBAR_PAGE, BOTTOMRIGHT_ACTIONBAR_PAGE, RIGHT_ACTIONBAR_PAGE, LEFT_ACTIONBAR_PAGE = 6,5,3,4
                function SetActionBarToggles(...) MOCK.toggles = {...} end
                for i, suffix in ipairs({"BottomLeft","BottomRight","Right","RightTwo"}) do
                    local f = CreateFrame("CheckButton","InterfaceOptionsActionBarsPanel"..suffix,UIParent)
                    f.uvar, f.type = "SHOW_MULTI_ACTIONBAR_"..i, CONTROLTYPE_CHECKBOX
                    function f:GetValue() return self.value or _G[self.uvar] or "0" end
                    BlizzardOptionsPanel_SetupControl(f)
                end
                InterfaceOptions_UpdateMultiActionBars()
            """)
        load(modules / "CenturionSwingTimerArt.lua")
        load(modules / "CenturionSwingTimer.lua")
        if with_edit_mode:
            load(modules / "CenturionEditMode.lua")
        lua.globals().WITH_EDIT_MODE = with_edit_mode
        load(here / "test_swing_timer.lua")

    run(False)
    run(True)


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
