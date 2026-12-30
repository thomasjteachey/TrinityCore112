"""Run with python test_cooldown_viewer.py <Mados source root> [wow workspace root].

Loads the Cooldown Viewer's Lua (CenturionCooldownViewerArt/Data/Viewer/Settings.lua) into
Lua 5.1 (lupa) on the Edit Mode frame mock, first alone and then with the real
CenturionEditMode.lua, and runs test_cooldown_viewer.lua. The client side
(Ui/CooldownViewer.cpp) is stood in for by a small category table here. No running client or
realm required.
"""

from contextlib import ExitStack
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

# What the client and the stock UI give the module.
CLIENT = """
    local region = getmetatable(UIParent).__index
    function region:GetFrameStrata() return self.strata or "MEDIUM" end
    function region:SetFrameStrata(v) self.strata = v end
    function region:GetFrameLevel() return self.level or (self.parent and self.parent:GetFrameLevel()+1) or 0 end
    function region:SetFrameLevel(v) self.level = v end
    function region:GetChildren() return unpack(self.children) end
    function region:SetTexture(a, b, c, d) self.texture = a; self.solid = b and { a, b, c, d } or nil end
    function region:GetTexture() return self.texture end
    function region:SetTexCoord(l, r, t, b) self.coords = { l, r, t, b } end
    function region:SetVertexColor(r, g, b) self.color = { r, g, b } end
    function region:SetDesaturated(on) self.desaturated = on and true or false end
    function region:SetCooldown(start, duration) self.cdStart, self.cdDuration = start, duration; self.shown = true end
    function region:SetReverse(on) self.reverse = on end
    function region:IsMouseOver() return MOCK.over == self end
    function region:HasFocus() return false end
    for _, name in ipairs({ "SetBlendMode", "SetAutoFocus", "SetMaxLetters", "SetScrollChild", "SetVerticalScroll",
            "ClearFocus", "Click", "SetWordWrap" }) do
        region[name] = function() end
    end
    function region:SetTextColor(r, g, b) self.textColor = { r, g, b } end
    function region:SetFormattedText(fmt, ...) self.text = string.format(fmt, ...) end
    function securecall(fn, ...) return fn(...) end
    function region:Click() if self.scripts.OnClick then self.scripts.OnClick(self, "LeftButton") end end

    local realCreate = CreateFrame
    local plain = { InputBoxTemplate = true, UIPanelScrollFrameTemplate = true, CooldownFrameTemplate = true }
    function CreateFrame(kind, name, parent, template)
        if template and plain[template] then template = nil end
        return realCreate(kind, name, parent, template)
    end

    GameTooltip = { lines = {} }
    function GameTooltip:SetOwner() self.lines = {} end
    function GameTooltip:SetText(text) self.lines = { text } end
    function GameTooltip:AddLine(text) table.insert(self.lines, text) end
    function GameTooltip:SetHyperlink(link) self.lines = { link } end
    function GameTooltip:SetInventoryItem(unit, slot) self.lines = { "item " .. slot } return true end
    function GameTooltip:Show() end
    function GameTooltip:Hide() end
    GameTooltipTextLeft1 = { GetText = function() return GameTooltip.lines[1] end }
    function EasyMenu(menu) MOCK.easyMenu = menu end
    function InterfaceOptions_AddCategory(panel) MOCK.optionsPanel = panel end
    function RegisterForSavePerCharacter(name) MOCK.savedPerCharacter = name end
    YES, NO, OKAY = "Yes", "No", "Okay"
    HIGHLIGHT_FONT_COLOR, GRAY_FONT_COLOR, NORMAL_FONT_COLOR = { r = 1, g = 1, b = 1 }, {}, {}
    RED_FONT_COLOR = { r = 1, g = 0.1, b = 0.1 }
    strlen, strlower, strsub = strlen or string.len, strlower or string.lower, strsub or string.sub
    -- keep each drop-down's builder, so a test can open the menu again (and its second level)
    local initialize = UIDropDownMenu_Initialize
    function UIDropDownMenu_Initialize(f, build) f.initialize = build; initialize(f, build) end
    function OpenMenu(f, level)
        f.menu, MOCK.currentMenu = {}, f
        f.initialize(f, level or 1)
        MOCK.currentMenu = nil
        return f.menu
    end

    -- the game state the tests steer
    CV = { cvars = { cooldownViewerEnabled = "0", cooldownViewerShowUnlearned = "0" }, now = 1000, combat = false,
        cooldowns = {}, auras = { player = {}, target = {} }, usable = {}, range = {}, sounds = {}, target = false,
        totems = {}, itemCooldown = {} }
    function GetCVar(name) return CV.cvars[name] end
    function SetCVar(name, value) CV.cvars[name] = tostring(value) end
    function GetTime() return CV.now end
    function UnitClass() return "Mage", "MAGE" end
    function UnitAffectingCombat() return CV.combat end
    function UnitExists(unit) return unit == "player" or (unit == "target" and CV.target) end
    function PlaySoundFile(file) table.insert(CV.sounds, file) end

    -- spells: id -> { name, known }
    CV.spells = {
        [1001] = { "Strike", true }, [1002] = { "Blast", true }, [1003] = { "Blast", true },
        [1004] = { "Meteor", false }, [1005] = { "Shield", true }, [1006] = { "Blink", true },
        [1007] = { "Evasive", true }, [1008] = { "Focus", true }, [1009] = { "Clearcast", false },
        [1010] = { "Rend", true }, [1011] = { "Fire Totem", true }, [1012] = { "Fortitude", true },
        [1013] = { "Brilliance", false },
    }
    function GetSpellInfo(id)
        local spell = CV.spells[id]
        if spell then return spell[1], "", "icon" .. id end
    end
    function GetSpellCooldown(id)
        local cooldown = CV.cooldowns[id]
        if cooldown then return cooldown[1], cooldown[2], 1 end
        return 0, 0, 1
    end
    function IsUsableSpell(name)
        local state = CV.usable[name]
        if state == "nomana" then return nil, 1 end
        if state == "no" then return nil, nil end
        return 1, nil
    end
    function IsSpellInRange(name) return CV.range[name] end
    function UnitAura(unit, index, filter)
        local list = {}
        for _, aura in ipairs(CV.auras[unit] or {}) do
            if (aura.harmful and filter == "HARMFUL|PLAYER") or (not aura.harmful and filter == "HELPFUL|PLAYER") then
                table.insert(list, aura)
            end
        end
        local aura = list[index]
        if aura then
            return aura.name, "", aura.icon or "auraicon", aura.count or 0, nil, aura.duration, aura.expires, "player",
                nil, nil, aura.id
        end
    end
    function GetTotemInfo(slot)
        local totem = CV.totems[slot]
        if totem then return true, totem.name, totem.start, totem.duration, "totemicon" end
        return false, "", 0, 0, nil
    end
    function GetInventoryItemTexture(unit, slot) return slot == 13 and "trinketicon" or nil end
    function GetInventoryItemCooldown(unit, slot)
        local cooldown = CV.itemCooldown[slot]
        if cooldown then return cooldown[1], cooldown[2], 1 end
        return 0, 0, 1
    end
    function GetInventoryItemLink(unit, slot) return slot == 13 and "item:1" or nil end
    function GetItemInfo(link) return "Lucky Charm" end

    -- the category table: what Ui/CooldownViewer.cpp serves
    -- id, spell, category, flags, linked, extra
    CV.rows = {
        { id = 101, spell = 1001, category = 0, flags = 0 },
        { id = 102, spell = 1002, category = 0, flags = 4, linked = { 1003 }, override = 1003 },
        { id = 103, spell = 1004, category = 0, flags = 0 },
        { id = 104, spell = 1005, category = 1, flags = 0, selfAura = true, hasAura = true },
        { id = 105, spell = 1006, category = 1, flags = 1, selfAura = true, hasAura = true },
        { id = 106, spell = 1007, category = 1, flags = 2 },
        { id = 201, spell = 1008, category = 2, flags = 0, linked = { 1009 }, hasAura = true },
        { id = 202, spell = 1010, category = 2, flags = 2, hasAura = true },
        { id = 203, spell = 1011, category = 2, flags = 0 },
        { id = 301, equipSlot = 12, category = 7, flags = 0 },
        { id = 401, spell = 1012, category = 4, flags = 0 },
        { id = 402, spell = 1013, category = 4, flags = 0 },
    }
    local function Known(row)
        if row.equipSlot then return true end
        return CV.spells[row.spell][2]
    end
    function CenturionCooldownViewer_GetCategorySet(category, allowUnlearned)
        local ids = {}
        for _, row in ipairs(CV.rows) do
            if row.category == category and (allowUnlearned or Known(row)) then table.insert(ids, row.id) end
        end
        return ids
    end
    function CenturionCooldownViewer_GetCooldownInfo(id)
        for _, row in ipairs(CV.rows) do
            if row.id == id then
                return { cooldownID = id, spellID = row.spell, overrideSpellID = row.override, equipSlot = row.equipSlot,
                    linkedSpellIDs = row.linked or {}, selfAura = row.selfAura or false, hasAura = row.hasAura or false,
                    charges = false, isKnown = Known(row), isInvisible = false, flags = row.flags, category = row.category,
                    label = row.label }
            end
        end
    end
    function CenturionCooldownViewer_GetGroupBuffItems()
        local items = {}
        for _, row in ipairs(CV.rows) do
            if row.category == 4 then
                table.insert(items, { cooldownID = row.id, spellID = row.spell, displaySpellID = row.spell,
                    flags = row.flags, isKnown = Known(row) })
            end
        end
        return items
    end
    function CenturionCooldownViewer_GetValidAlertTypes(id)
        for _, row in ipairs(CV.rows) do
            if row.id == id then return { 1, 2 } end
        end
        return {}
    end
    function CenturionCooldownViewer_IsAvailable() return CV.unavailable == nil end
"""


OPTIONS = """
    CenturionCombatOptionsPanel = CreateFrame("Frame", "CenturionCombatOptionsPanel", UIParent)
    -- the options pages (Options.lua), as far as this module needs them
    CenturionOptions = { Open = function(page) CenturionOptions.opened = page end, Close = function() end }
    function CenturionOptions.Section(page, slot, heading)
        local section = CreateFrame("Frame", nil, page)
        section.Place = function(self, region) return region end
        section.Button = function(self, name, label, width, onClick)
            local button = CreateFrame("Button", name, page)
            button:SetScript("OnClick", onClick)
            return button
        end
        section.CVarCheck = function(self, name, cvar, label, tooltip, onChange)
            local check = CreateFrame("CheckButton", name, page)
            check.cvar, check.label, check.page, check.heading = cvar, label, page, heading
            -- as Options.lua does it: ticking writes the setting, then tells the module
            check:SetScript("OnClick", function(self)
                SetCVar(cvar, self:GetChecked() and "1" or "0")
                if onChange then onChange() end
            end)
            return check
        end
        return section
    end
"""


def exercise(root, wow):
    ui = root / "WoW/Source/Ui/Centurion"
    modules = ui / "Gameplay/Realm/Modules"
    tests = wow / "clientedits/framexml/editmode_test"
    here = Path(__file__).resolve().parent
    sys.path.insert(0, str(wow / "tools/mpqpy"))
    from mpqread import MPQ

    # the stock scripts CenturionEditMode.lua leans on, from the 3.3.5 client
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
        lua.execute(OPTIONS)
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
        for name in ("Art", "Data", "", "Settings"):
            load(modules / f"CenturionCooldownViewer{name}.lua")
        if with_edit_mode:
            load(modules / "CenturionEditMode.lua")
        lua.globals().WITH_EDIT_MODE = with_edit_mode
        load(here / "test_cooldown_viewer.lua")

    run(False)
    run(True)


if __name__ == "__main__":
    exercise(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[4])
