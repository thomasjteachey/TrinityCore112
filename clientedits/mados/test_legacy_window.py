"""Run with python test_legacy_window.py <Mados source root> [wow workspace root].

Loads the Legacy window and the Hardcore death dialog into Lua 5.1 (lupa) on the Edit Mode frame
mock, feeds them the records of D:\\mados-forever\\protocol\\legacy.md and runs
test_legacy_window.lua. No running client or realm required.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MODULES = ["CenturionLegacyArt", "CenturionLegacyData", "CenturionLegacyWindow", "CenturionLegacyChallenges",
           "CenturionLegacyTrees", "CenturionLegacyHooks", "CenturionHardcoreDeath"]

# What the client and the stock interface give the modules, on top of the shared mock.
CLIENT = r"""
    bit = { band = function(a, b)
        local r, p = 0, 1
        while a > 0 and b > 0 do
            if a % 2 == 1 and b % 2 == 1 then r = r + p end
            a, b, p = math.floor(a / 2), math.floor(b / 2), p * 2
        end
        return r
    end }
    LG = { sent = {}, tracked = {}, sounds = {}, now = 100, links = {} }
    local region = getmetatable(UIParent).__index
    for _, name in ipairs({ "SetFont", "SetShadowOffset", "SetGradientAlpha", "EnableMouseWheel", "SetOrientation",
            "SetTextInsets", "SetAutoFocus", "SetMaxLetters", "SetBlendMode", "ClearFocus", "SetOwner",
            "SetHighlightTexture", "SetNormalTexture", "SetPushedTexture", "SetDisabledTexture" }) do
        region[name] = function() end
    end
    function region:SetTexture(t) self.texture = t return 1 end
    function region:SetTexCoord(l, r, t, b)
        assert(l >= 0 and r <= 1 and t >= 0 and b <= 1 and l ~= r and t ~= b, "bad texture coordinates")
        self.coords = { l, r, t, b }
    end
    function region:SetDesaturated(on) self.grey = on and true or false end
    function region:SetTextColor(r, g, b) self.color = { r, g, b } end
    function region:SetButtonState(s) self.state = s end
    function region:GetFrameLevel() return self.level or 1 end
    function region:SetFrameLevel(v) self.level = v end
    function region:SetScrollChild(c) self.scrollChild = c end
    function region:SetVerticalScroll(v) self.scroll = v end
    function region:SetThumbTexture(t) self.thumb = self:CreateTexture() end
    function region:GetThumbTexture() return self.thumb end
    function region:IsMouseOver() return self.over or false end
    -- an edit box tells its script about a new text, as the client does
    local setText = region.SetText
    function region:SetText(t)
        setText(self, t)
        if self.kind == "EditBox" and self.scripts.OnTextChanged then self.scripts.OnTextChanged(self) end
    end
    local getText = region.GetText
    function region:GetText() return getText(self) or (self.kind == "EditBox" and "" or nil) end
    -- a text is as high as its lines
    local getHeight = region.GetHeight
    function region:GetHeight()
        if self.kind == "FontString" and self.h == 0 then
            return 13 * math.max(1, math.ceil(#(self.text or "") / 60))
        end
        return getHeight(self)
    end
    -- showing a frame shows its children, so their scripts run too
    local function Cascade(frame, script)
        for _, child in ipairs(frame.children) do
            if child.shown then
                if child.scripts[script] then child.scripts[script](child) end
                Cascade(child, script)
            end
        end
    end
    function region:Show()
        if not self.shown then
            self.shown = true
            if self:IsVisible() then
                if self.scripts.OnShow then self.scripts.OnShow(self) end
                Cascade(self, "OnShow")
            end
        end
    end
    function region:Hide()
        if self.shown then
            local visible = self:IsVisible()
            self.shown = false
            if visible then
                if self.scripts.OnHide then self.scripts.OnHide(self) end
                Cascade(self, "OnHide")
            end
        end
    end

    local create = CreateFrame
    local plain = { GameTooltipTemplate = true, MainMenuBarMicroButton = true, UICheckButtonTemplate = true }
    function CreateFrame(kind, name, parent, template)
        local frame = create(kind, name, parent, not plain[template] and template or nil)
        if template == "UICheckButtonTemplate" then
            _G[name .. "Text"] = frame:CreateFontString()
        end
        return frame
    end

    function region:ClearLines() self.lines = {} end
    function region:AddLine(t) self.lines[#self.lines + 1] = t end
    function region:SetHyperlink(l)
        self.lines = { l, "What " .. l .. " does" }
        for i, line in ipairs(self.lines) do
            _G[self.name .. "TextLeft" .. i] = { GetText = function() return line end }
        end
    end
    function region:NumLines() return self.lines and #self.lines or 0 end
    function region:IsOwned(f) return self.owner == f and self:IsShown() end
    GameTooltip = CreateFrame("GameTooltip", "GameTooltip", UIParent)
    GameTooltip:Hide()
    function GameTooltip:SetOwner(f) self.owner, self.lines = f, {} end
    function GameTooltip:SetText(t) self.lines = { t } self:Show() end
    function GameTooltip:SetHyperlink(l) self.lines = { l } end
    function GameTooltip:Text() return table.concat(self.lines, "\n") end

    UIPanelWindows = {}
    GameFontHighlightSmall, GameFontNormalSmall, GameFontNormal = {}, {}, {}
    SEARCH, FILTER, RESET, TRACK_ACHIEVEMENT = "Search", "Filter", "Reset", "Track"
    ACHIEVEMENTFRAME_FILTER_COMPLETED, ACHIEVEMENTFRAME_FILTER_INCOMPLETE = "Earned", "Incomplete"
    TOOLTIP_TALENT_RANK, TOOLTIP_TALENT_NEXT_RANK = "Rank %d/%d", "Next rank:"
    ACHIEVEMENT_WATCH_TOO_MANY, WATCHFRAME_MAXACHIEVEMENTS = "At most %d.", 10
    ERR_ACHIEVEMENT_WATCH_COMPLETED = "Already done."
    DEATH_RELEASE = "Release Spirit"
    SHOW_TALENT_LEVEL, MAX_ACHIEVEMENT_ALERTS = 10, 2
    TalentMicroButton.minLevel = 10
    F = nil
    CreateFrame("Frame", "VehicleMenuBarArtFrame", UIParent)

    function GetTime() return LG.now end
    function PlaySound(s) LG.sounds[#LG.sounds + 1] = s end
    function SendAddonMessage(prefix, text, kind, name)
        assert(prefix == "CCGAMEREQ" and kind == "WHISPER" and name == "Tester")
        LG.sent[#LG.sent + 1] = text
    end
    function RegisterForSavePerCharacter(name) LG.saved = name end
    function UpdateMicroButtons() LG.updates = (LG.updates or 0) + 1 end
    LG.bindings = { "HEADER_MOVEMENT", "JUMP", "HEADER_CENTURIONLEGACY", "TOGGLELEGACYSYSTEM", "HEADER_ADDON", "ADDONKEY" }
    function GetNumBindings() return #LG.bindings end
    function GetBinding(i) return LG.bindings[i], "KEY" .. i end
    function MicroButtonTooltipText(text) return text end
    function IsModifiedClick(what) return LG.modified == what end
    function IsShiftKeyDown() return LG.shift or false end
    function ChatEdit_GetActiveWindow() return LG.chat end
    function ChatEdit_InsertLink(l) LG.links[#LG.links + 1] = l end
    function SetPortraitToTexture(t, path) assert(type(t) == "table" and path) t.portrait = path end
    function GetSpellInfo(id) if id > 0 then return "Spell" .. id, "", "icon" .. id end end
    function GetSpellLink(id) return "[Spell" .. id .. "]" end
    function GetItemIcon(id) return "item" .. id end
    function GetItemInfo(id) if not LG.noItems then return "Item" .. id, "[Item" .. id .. "]" end end
    function GetCoinTextureString(n) return n .. "c" end
    function ToggleDropDownMenu() end
    function CloseAllWindows() CenturionLegacyFrame:Hide() end
    function UnitIsDead() return LG.isDead end
    function Logout() LG.loggedOut = true end
    function RepopMe() LG.released = true end
    -- popups with their buttons, found by name as the stock ones are
    function StaticPopup_Show(which)
        local info = StaticPopupDialogs[which]
        local dialog = CreateFrame("Frame", "Popup" .. which, UIParent)
        dialog.which, dialog.info = which, info
        dialog.button1 = CreateFrame("Button", nil, dialog)
        dialog.editBox = CreateFrame("EditBox", nil, dialog)
        dialog.editBox:SetScript("OnTextChanged", info.EditBoxOnTextChanged)
        if info.OnShow then info.OnShow(dialog) end
        MOCK.popups[which] = dialog
        return dialog
    end
    function StaticPopup_Visible(which) return MOCK.popups[which] and "Popup" .. which or nil end
    function SetTaxiCostPercent(p) LG.fare = p end
    function date(_, t) return "day" .. t end
    StaticPopupDialogs.DEATH = {}

    -- achievements: category 1 is ordinary, 10 has the children 11 and 12, 15582 is the rogue's own
    LG.categories = { [1] = { "General", -1 }, [10] = { "Trades", -1 }, [11] = { "Fishing", 10 }, [12] = { "Cooking", 10 },
        [15568] = { "Classes", -1 }, [15582] = { "Rogue", 15568 } }
    LG.achievements = {
        [100] = { 1, "Ordinary", "Nothing of ours" },
        [201] = { 11, "Angler", "Catch fish", 0, 5 }, [202] = { 11, "Patient", "Wait for it", 0, 1 },
        [203] = { 12, "Baker", "Bake bread with a very long story about flour, water and salt, and about an oven that never gets hot enough for it, however long the fire burns", 3, 10 },
        [204] = { 15582, "Knife", "Stab (100%)", 0, 1 }, [205] = { 15582, "Knife", "Hardcore characters only.", 0, 1 } }
    function GetCategoryList() return { 1, 15568, 15582, 10, 12, 11 } end
    function GetCategoryInfo(id) local c = LG.categories[id] return c[1], c[2] end
    local function In(category)
        local ids = {}
        for id, a in pairs(LG.achievements) do if a[1] == category then ids[#ids + 1] = id end end
        table.sort(ids)
        return ids
    end
    function GetCategoryNumAchievements(category) return #In(category) end
    function GetAchievementInfo(id, index)
        if index then id = In(id)[index] end
        local a = LG.achievements[id]
        if a then return id, a[2], 0, false, nil, nil, nil, a[3], 0, "icon" .. id, "" end
    end
    function GetAchievementCategory(id) return LG.achievements[id] and LG.achievements[id][1] end
    function GetAchievementNumCriteria(id) return LG.achievements[id][5] and 1 or 0 end
    function GetAchievementCriteriaInfo(id) local a = LG.achievements[id] return a[3], 0, false, a[4], a[5], "", 0 end
    function GetAchievementLink(id) return "[ach" .. id .. "]" end
    function GetTrackedAchievements() return unpack(LG.tracked) end
    function GetNumTrackedAchievements() return #LG.tracked end
    function AddTrackedAchievement(id) LG.tracked[#LG.tracked + 1] = id end
    function RemoveTrackedAchievement(id)
        for i, t in ipairs(LG.tracked) do if t == id then table.remove(LG.tracked, i) return end end
    end
    function WatchFrame_Update() LG.watch = (LG.watch or 0) + 1 end

    function WatchFrameLinkButtonTemplate_OnLeftClick() LG.stock = "link" end
    function WatchFrame_OpenAchievementFrame() LG.stock = "menu" end
    function AchievementAlertFrame_OnClick() LG.stock = "toast" end
    function AchievementAlertFrame_ShowAlert(id)
        AchievementAlertFrame1 = AchievementAlertFrame1 or CreateFrame("Button", "AchievementAlertFrame1", UIParent)
        AchievementAlertFrame1.id = id
        AchievementAlertFrame1Shield = { points = {}, icon = UIParent:CreateTexture() }
    end
    function AchievementShield_SetPoints(n, text) text.shown = n end
"""


def main():
    root = Path(sys.argv[1])
    wow = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(r"C:\Projects\Gamedev\wow")
    modules = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"
    order = (modules.parent.parent / "LoadOrder.txt").read_text().split()
    places = [order.index(f"Realm/Modules/{name}.lua") for name in MODULES]
    assert places == sorted(places) and places[-1] < order.index("Realm/Modules/CenturionEditMode.lua"), "load order"

    lua = LuaRuntime()

    def load(path):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))

    lua.execute("table.unpack = unpack; math.type = function() return 'number' end")
    load(wow / "clientedits/framexml/editmode_test/mock_wow.lua")
    lua.execute(CLIENT)
    for name in MODULES:
        load(modules / f"{name}.lua")
    load(Path(__file__).with_suffix(".lua"))


if __name__ == "__main__":
    main()
