"""Run with python test_edit_mode.py <Mados source root> [wow workspace root].

Uses the existing Edit Mode frame mock, Lua 5.1 (lupa), and the local client's
stock combo and action-bar code. No running client or realm required.
"""

from contextlib import ExitStack
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime


def exercise(root, wow, only=None, keep=None):
    ui = root / "WoW/Source/Ui/Centurion"
    tests = wow / "clientedits/framexml/editmode_test"
    editor = ui / "Gameplay/Realm/Modules/CenturionEditMode.lua"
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
        scripts = [stock(name) for name in ("OptionsPanelTemplates", "MultiActionBars", "ComboFrame")]

    def run(*files):
        lua = LuaRuntime()

        def load(path):
            if isinstance(path, str):
                return lua.execute(path)
            lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))

        lua.globals().KEEP = keep
        lua.execute("table.unpack = unpack; math.type = function() return 'number' end")
        load(tests / "mock_wow.lua")
        for script in [*scripts, switches]:
            lua.execute(script)
        lua.execute("""
            local region = getmetatable(UIParent).__index
            function region:GetFrameStrata() return self.strata or "MEDIUM" end
            function region:SetFrameStrata(v) self.strata = v end
            function region:GetFrameLevel() return self.level or (self.parent and self.parent:GetFrameLevel()+1) or 0 end
            function region:SetFrameLevel(v) self.level = v end
            function region:GetChildren() return unpack(self.children) end
            region.SetTextColor = region.SetVertexColor
            HIGHLIGHT_FONT_COLOR, GRAY_FONT_COLOR, NORMAL_FONT_COLOR = {}, {}, {}
            function securecall(fn, ...) return fn(...) end

            -- ComboFrame.xml dimensions and relative anchors.
            local create = CreateFrame
            function CreateFrame(kind, name, parent, template)
                if template ~= "ComboPointTemplate" then return create(kind, name, parent, template) end
                local p = create(kind, name, parent)
                p:SetSize(12, 12)
                p:CreateTexture(name.."Highlight")
                p:CreateTexture(name.."Shine")
                return p
            end
            PlayerFrame.unit, MAX_COMBO_POINTS = "player", 5
            ComboFrame = CreateFrame("Frame", "ComboFrame", UIParent)
            ComboFrame:SetSize(256, 32)
            ComboFrame:SetPoint("TOPRIGHT", TargetFrame, "TOPRIGHT", -44, -9)
            ComboFrame:Hide()
            for i=1,5 do
                local p = CreateFrame("Frame", "ComboPoint"..i, ComboFrame, "ComboPointTemplate")
                if i==1 then p:SetPoint("TOPRIGHT")
                else p:SetPoint("TOP", _G["ComboPoint"..(i-1)], "BOTTOM", ({0,7,5,2,0})[i], ({0,4,2,1,1})[i]) end
                if i==5 then p:SetSize(15,18) end
            end
            function GetComboPoints() return MOCK.combo or 0 end
            function GetSpellInfo() return "Unfinished Business" end
            function GetNumTalentTabs() return 1 end
            function GetNumTalents() return 1 end
            function GetTalentInfo() return "Unfinished Business",nil,nil,nil,MOCK.rank or 0 end
            function UIFrameFadeIn(f) f:SetAlpha(1) end
            function UIFrameFade(f) f:SetAlpha(1) end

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
        load(ui / "ComboPoints.lua")
        for file in files:
            load(file)

    if only:            # another test with the same frames: lists of files, or Lua as text, each in a fresh client
        for files in only:
            run(*files)
        return
    run(editor, tests / "test_editmode.lua")
    run(editor, tests / "test_relog.lua")
    run(tests / "module_frames.lua", editor, tests / "test_modules.lua")
    run(tests / "module_frames.lua", editor, Path(__file__).with_suffix(".lua"))


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
