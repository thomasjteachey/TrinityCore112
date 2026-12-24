"""Run with python test_damage_meter.py <Mados source root> [wow workspace root].

Loads CenturionDamageMeter.lua into Lua 5.1 (lupa) on the Edit Mode frame mock with a scripted
C_DamageMeter, first alone and then with the real CenturionEditMode.lua, and runs
test_damage_meter.lua. No running client or realm required. (The counting behind C_DamageMeter is
C++: test_damage_meter.cpp.)
"""

from contextlib import ExitStack
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

# What the client (Ui/DamageMeter.cpp) and the stock UI give the module.
CLIENT = """
    local region = getmetatable(UIParent).__index
    for _, name in ipairs({ "SetFont", "SetShadowOffset", "SetShadowColor", "SetWordWrap", "SetGradientAlpha",
            "SetScrollChild", "EnableMouseWheel", "SetOrientation", "SetThumbTexture", "SetResizable",
            "SetMinResize", "SetMaxResize", "SetBackdropColor", "SetBackdropBorderColor", "SetBlendMode",
            "SetHyperlink" }) do
        region[name] = function() end
    end
    function region:GetFrameStrata() return self.strata or "MEDIUM" end
    function region:SetFrameStrata(v) self.strata = v end
    function region:GetFrameLevel() return self.level or (self.parent and self.parent:GetFrameLevel() + 1) or 0 end
    function region:SetFrameLevel(v) self.level = v end
    function region:SetTextColor(r, g, b) self.color = { r, g, b } end
    function region:GetStringWidth() return #(self.text or "") * 6 end
    function region:GetFont() return "Fonts\\\\FRIZQT__.TTF", 10, "" end
    function region:SetVerticalScroll(v) self.scroll = v end
    function region:SetStatusBarTexture(t) self.barTexture = t end
    function region:SetStatusBarColor(r, g, b) self.barColor = { r, g, b } end
    function region:IsEventRegistered(e) return self.events and self.events[e] or false end
    function region:StartSizing(corner) self.sizingFrom = corner end
    function region:StartMoving() self.dragged = true end
    function region:GetCenter()
        local l, b, w, h = self:GetRect()
        if l then return l + w / 2, b + h / 2 end
    end
    -- a texture file loads unless the test has taken the generated art away
    function region:SetTexture(a)
        if type(a) == "string" and DM.noArt and a:find("Centurion\\\\DamageMeter", 1, true) then
            return nil
        end
        self.texture = a
        return 1
    end
    function region:SetTexCoord(l, r, t, b) self.coords = { l, r, t, b } end
    function region:GetTexCoord()
        local c = self.coords or { 0, 1, 0, 1 }
        return c[1], c[3], c[1], c[4], c[2], c[3], c[2], c[4]
    end
    for _, state in ipairs({ "Normal", "Pushed", "Highlight" }) do
        region["Set"..state.."Texture"] = function(self, path)
            self["tex"..state] = self["tex"..state] or self:CreateTexture()
            self["tex"..state]:SetTexture(path)
        end
        region["Get"..state.."Texture"] = function(self) return self["tex"..state] end
    end
    function securecall(fn, ...) return fn(...) end
    HIGHLIGHT_FONT_COLOR, GRAY_FONT_COLOR, NORMAL_FONT_COLOR = { r = 1, g = 1, b = 1 }, {}, {}
    RED_FONT_COLOR = { r = 1, g = 0.1, b = 0.1 }
    function region:GetChildren() return unpack(self.children) end
    function region:SetFormattedText(fmt, ...) self.text = string.format(fmt, ...) end

    DM = { cvars = { damageMeterEnabled = "0", damageMeterResetOnNewInstance = "0" }, saved = {}, pages = {},
        available = {}, byType = {}, byID = {}, spells = {}, duration = {}, recaps = {}, names = {}, resets = 0,
        sessionCalls = 0, sourceCalls = {} }
    local EMPTY = function() return { combatSources = {}, maxAmount = 0, totalAmount = 0, durationSeconds = 0 } end
    C_DamageMeter = {
        IsDamageMeterAvailable = function() return true, "" end,
        GetAvailableCombatSessions = function() return DM.available end,
        GetCombatSessionFromType = function(sessionType, meterType)
            DM.sessionCalls = DM.sessionCalls + 1
            return DM.byType[sessionType] and DM.byType[sessionType][meterType] or EMPTY()
        end,
        GetCombatSessionFromID = function(sessionID, meterType)
            DM.sessionCalls = DM.sessionCalls + 1
            return DM.byID[sessionID] and DM.byID[sessionID][meterType] or EMPTY()
        end,
        GetCombatSessionSourceFromType = function(sessionType, meterType, guid, creature)
            tinsert(DM.sourceCalls, { "type", sessionType, meterType, guid, creature })
            return DM.spells[guid or creature]
        end,
        GetCombatSessionSourceFromID = function(sessionID, meterType, guid, creature)
            tinsert(DM.sourceCalls, { "id", sessionID, meterType, guid, creature })
            return DM.spells[guid or creature]
        end,
        GetSessionDurationSeconds = function(sessionType) return DM.duration[sessionType] or 0 end,
        ResetAllCombatSessions = function() DM.resets = DM.resets + 1 end,
    }
    C_DeathRecap = {
        GetRecapEvents = function(id) return DM.recaps[id] or {} end,
        GetRecapMaxHealth = function() return 1000 end,
        HasRecapEvents = function(id) return DM.recaps[id] ~= nil end,
    }

    function GetCVar(name) return DM.cvars[name] end
    function SetCVar(name, value) DM.cvars[name] = tostring(value) end
    function RegisterForSavePerCharacter(name) DM.saved[name] = true end
    function UnitAffectingCombat() return DM.combat end
    function GetNumRaidMembers() return DM.raid or 0 end
    function GetNumPartyMembers() return DM.party or 0 end
    function GetSpellInfo(id) local name = DM.names[id] if name then return name, nil, "icon"..id end end
    function MouseIsOver(frame) return DM.over == frame end
    function IsMouseButtonDown() return DM.mouseDown end
    function IsShiftKeyDown() return DM.shift end
    function ToggleDropDownMenu(level, value, frame, anchor) DM.menuAnchor = anchor end
    function GameTooltip_SetDefaultAnchor() end
    function InterfaceOptions_AddCategory(page) tinsert(DM.pages, page) end
    function InterfaceOptionsFrame_OpenToCategory(page) InterfaceOptionsFramePanelContainer.displayedPanel = page end
    InterfaceOptionsFramePanelContainer = {}
    InterfaceOptionsFrame = InterfaceOptionsFrame or CreateFrame("Frame", "InterfaceOptionsFrame", UIParent)
    InterfaceOptionsFrame:Hide()
    DropDownList1 = CreateFrame("Frame", "DropDownList1", UIParent)
    DropDownList1:Hide()
    GameTooltip = CreateFrame("Frame", "GameTooltip", UIParent)
    GameTooltip:Hide()
    GameFontHighlightSmall = UIParent:CreateFontString()
    UNKNOWN = "Unknown"
    ACTION_ENVIRONMENTAL_DAMAGE_FALLING = "Falling"
    LOCALIZED_CLASS_NAMES_MALE = { DEATHKNIGHT = "Death Knight", MAGE = "Mage", WARLOCK = "Warlock", HUNTER = "Hunter",
        ROGUE = "Rogue", SHAMAN = "Shaman", PALADIN = "Paladin" }
    RAID_CLASS_COLORS = { MAGE = { r = 0.41, g = 0.8, b = 0.94 }, ROGUE = { r = 1, g = 0.96, b = 0.41 },
        WARRIOR = { r = 0.78, g = 0.61, b = 0.43 }, PRIEST = { r = 1, g = 1, b = 1 },
        DEATHKNIGHT = { r = 0.77, g = 0.12, b = 0.23 }, HUNTER = { r = 0.67, g = 0.83, b = 0.45 } }
    -- Centurion/Options.lua: the Combat page and the section calls the meter makes on it
    CenturionCombatOptionsPanel = CreateFrame("Frame", "CenturionCombatOptionsPanel", UIParent)
    CenturionOptions = { Open = function(page) DM.opened = page end }
    function CenturionOptions.Section(page, slot, heading)
        DM.section = { page = page, slot = slot, heading = heading, checks = {} }
        function DM.section:CVarCheck(name, cvar, label, tooltip, onChange)
            local check = CreateFrame("CheckButton", name, page, "InterfaceOptionsCheckButtonTemplate")
            check.label, check.tooltipText = label, tooltip
            check:SetScript("OnClick", function(box)
                SetCVar(cvar, box:GetChecked() and "1" or "0")
                if onChange then onChange() end
            end)
            tinsert(self.checks, check)
            return check
        end
        return DM.section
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
            # what the real Edit Mode needs of the stock action bar options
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
        load(modules / "CenturionDamageMeterArt.lua")
        load(modules / "CenturionDamageMeter.lua")
        if with_edit_mode:
            load(modules / "CenturionEditMode.lua")
        lua.globals().WITH_EDIT_MODE = with_edit_mode
        load(here / "test_damage_meter.lua")

    run(False)
    run(True)


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
