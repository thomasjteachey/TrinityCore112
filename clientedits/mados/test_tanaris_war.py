"""Run with python test_tanaris_war.py <Mados source root>.

The console of the War for Tanaris without a client: its files, in LoadOrder.txt's order, in Lua 5.1
(lupa) on a frame mock. A match is started with the server's own lines, and what a click sends back
is checked. An unknown widget method is an error only if its name is not in the 3.3.5 list below.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
local function noop() end
SENT, FRAMES, ERRORS, NOW = {}, {}, {}, 100
PlaySound, GameTooltip_Hide, SetMapToCurrentZone = noop, noop, noop
function GetTime() return NOW end
function UnitName() return "Probe" end
function SendAddonMessage(prefix, text) assert(prefix == "CCGAMEREQ" and #prefix + #text < 255, text); table.insert(SENT, text) end
function strsplit(sep, text, most)
    local out = {}
    while most and #out < most - 1 and string.find(text, sep, 1, true) do
        local at = string.find(text, sep, 1, true)
        table.insert(out, string.sub(text, 1, at - 1)); text = string.sub(text, at + 1)
    end
    if most then table.insert(out, text); return unpack(out) end
    for part in string.gmatch(text .. sep, "(.-)" .. sep) do table.insert(out, part) end
    return unpack(out)
end
function wipe(t) for k in pairs(t) do t[k] = nil end return t end
SHIFT, CTRL, CURSOR = nil, nil, { 0, 0 }
function IsShiftKeyDown() return SHIFT end
function IsControlKeyDown() return CTRL end
function IsAltKeyDown() return nil end
function IsMouseButtonDown() return nil end
function GetCursorPosition() return CURSOR[1], CURSOR[2] end
CASTING, PREVIEW, REFUSED, TARGET, FILTER = nil, nil, nil, nil, nil
function SpellIsTargeting() return CASTING end
function SpellStopTargeting() CASTING, PREVIEW = nil, nil end
function CastSpellByID(id) CASTING = id; PREVIEW = { id, -9000.04, -3000, true } end
function CenturionPlacement(refused) if refused ~= nil then REFUSED = refused elseif PREVIEW then return unpack(PREVIEW) end end
function UnitGUID() return TARGET end
function UnitIsPlayer() return nil end
function UnitExists() return TARGET ~= nil end
function UnitIsFriend() return 1 end
function GetSpellInfo(id) return id == 95500 and "Build Barracks" or "Spell " .. id end
function ChatFrame_AddMessageEventFilter(event, filter) FILTER = filter end
ERR_LEARN_SPELL_S, ERR_LEARN_ABILITY_S, ERR_SPELL_UNLEARNED_S = "You have learned a new spell: %s.", "You have learned a new ability: %s.", "You have unlearned %s."
function GetMapInfo() return "TanarisBG" end
function GetPlayerMapPosition(unit) return 0.4, 0.5 end
function GetPlayerFacing() return 1 end
function GetNumRaidMembers() return 0 end
function UnitIsUnit(a, b) return a == b end
function UnitIsDeadOrGhost() return nil end
function IsInInstance() return 1, "pvp" end
function debugstack() return "" end
RAID_CLASS_COLORS = setmetatable({}, { __index = function() return { r = 1, g = 1, b = 1 } end })

local methods = {}
local known = {}
for name in string.gmatch([[SetAllPoints SetFrameStrata SetHitRectInsets EnableMouse SetTexture SetTexCoord SetJustifyH SetJustifyV SetFont
    SetTextColor SetVertexColor SetBlendMode SetDesaturated SetHighlightTexture SetStatusBarTexture SetStatusBarColor SetMinMaxValues SetValue
    SetRotation RegisterEvent UnregisterEvent RegisterForClicks RegisterForDrag SetAlpha SetOwner AddLine EnableMouseWheel EnableKeyboard
    SetToplevel SetClampedToScreen SetBackdrop SetBackdropColor SetBackdropBorderColor SetPushedTexture SetNormalTexture SetShadowOffset
    SetHorizontalScroll SetVerticalScroll SetScrollChild UpdateScrollChildRect SetWordWrap SetNonSpaceWrap SetGradientAlpha Raise Lower
    SetDrawLayer SetScale SetUnit SetID SetNormalFontObject SetHighlightFontObject SetFontObject SetAutoFocus AddMessage Enable Disable
    LockHighlight UnlockHighlight SetPropagateKeyboardInput]], "%S+") do known[name] = true end
local meta = { __index = function(self, key)
    if methods[key] then return methods[key] end
    if known[key] then return noop end
    if type(key) == "string" and string.find(key, "^[A-Z]") then error("no such method in the mock: " .. key, 2) end
end }
local function New(kind, name, parent)
    local f = setmetatable({ kind = kind, name = name, up = parent, scripts = {}, shown = true, points = {}, w = 0, h = 0, level = parent and parent.level or 0 }, meta)
    table.insert(FRAMES, f)
    if name then _G[name] = f end
    return f
end
function CreateFrame(kind, name, parent) return New(kind, name, parent) end
function methods:CreateTexture() return New("Texture", nil, self) end
function methods:CreateFontString() return New("FontString", nil, self) end
function methods:GetName() return self.name end
function methods:GetParent() return self.up end
function methods:SetParent(parent) self.up = parent end
function methods:SetScript(key, fn) self.scripts[key] = fn end
function methods:GetScript(key) return self.scripts[key] end
function methods:HookScript(key, fn) local old = self.scripts[key]; self.scripts[key] = old and function(...) old(...) fn(...) end or fn end
function methods:Show() local was = self.shown; self.shown = true; if not was and self.scripts.OnShow then self.scripts.OnShow(self) end end
function methods:Hide() local was = self.shown; self.shown = false; if was and self.scripts.OnHide then self.scripts.OnHide(self) end end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown and (not self.up or self.up:IsVisible()) end
function methods:SetText(text) self.text = tostring(text) end
function methods:SetFormattedText(...) self.text = string.format(...) end
function methods:GetText() return self.text end
function methods:GetStringWidth() return #(self.text or "") * 6 end
function methods:SetWidth(w) assert(type(w) == "number"); self.w = w end
function methods:SetHeight(h) assert(type(h) == "number"); self.h = h end
function methods:GetWidth() return self.w end
function methods:GetHeight() return self.h end
function methods:SetFrameLevel(level) self.level = level end
function methods:GetFrameLevel() return self.level end
function methods:GetEffectiveScale() return 1 end
function methods:ClearAllPoints() self.points = {} end
function methods:SetPoint(...) table.insert(self.points, { ... }) end
function methods:GetLeft() return self.left or 0 end
function methods:GetTop() return self.top or 0 end
function methods:GetBottom() return self:GetTop() - self.h end
function methods:GetRight() return self:GetLeft() + self.w end
function methods:GetCenter() return (self:GetLeft() + self:GetRight()) / 2, (self:GetTop() + self:GetBottom()) / 2 end
function methods:Click(button) if self.scripts.OnClick then self.scripts.OnClick(self, button or "LeftButton") end end
-- where the first point put it, from the anchor's own top left
function methods:At() local p = self.points[1]; return p[#p - 1], p[#p] end

UIParent = New("Frame", "UIParent"); UIParent.w, UIParent.h = 1600, 900
WorldMapFrame = New("Frame", "WorldMapFrame"); WorldMapFrame.shown = false
GameTooltip, UIErrorsFrame = New("GameTooltip", "GameTooltip"), New("Frame", "UIErrorsFrame")

function Tell(line)
    for _, f in ipairs(FRAMES) do
        if f.scripts.OnEvent then f.scripts.OnEvent(f, "CHAT_MSG_ADDON", "CCGAME", "RTS:" .. line, "WHISPER", "Probe") end
    end
end
function Pass(seconds)
    for _ = 1, math.ceil(seconds / 0.05) do
        NOW = NOW + 0.05
        for _, f in ipairs(FRAMES) do
            if f.scripts.OnUpdate and f:IsVisible() then f.scripts.OnUpdate(f, 0.05) end
        end
    end
end
"""

checks = 0


def check(what, ok, got=None):
    global checks
    checks += 1
    if not ok:
        sys.exit(f"FAILED: {what}" + (f" (got {got!r})" if got is not None else ""))


def at(g, column, row):
    """The button to be seen at that place of the card."""
    found = [f for f in g.FRAMES.values() if f.kind == "Button" and f.rim and f.IsVisible(f)
             and [round((v - 4) / 48) + 1 for v in (f.At(f)[0], -f.At(f)[1])] == [column, row]]
    check(f"one button at {column},{row} at most", len(found) <= 1, len(found))
    return found[0] if found else None


def tip(g, button):
    lines = []
    g.GameTooltip.SetText = lambda _, text, *more: lines.append(text)
    g.GameTooltip.AddLine = lambda _, text, *more: lines.append(text)
    button.scripts.OnEnter(button)
    button.scripts.OnLeave(button)
    return "\n".join(lines)


def placing(g, what, sent, question):
    g.Pass(0.2)
    check(f"{what}: the spot is asked about", sent()[0] == question)
    g.Tell("P:The ground there is too steep.")
    g.Pass(0.1)
    check(f"{what}: a refused preview is red", g.REFUSED is True and "steep" in g.CenturionTanarisWarFrame.why.text)
    g.Tell("P:")
    g.Pass(0.1)
    check(f"{what}: and green again", g.REFUSED is False)
    g.SpellStopTargeting()
    g.Pass(0.6)
    sent()


def event(lua, name, unit=""):
    lua.execute(f"for _, f in ipairs(FRAMES) do if f.scripts.OnEvent then f.scripts.OnEvent(f, '{name}', '{unit}') end end")


def press(g, column, row):
    button = at(g, column, row)
    check(f"a button at {column},{row}", button is not None)
    button.Click(button)


def first_version(g, sent):
    press(g, 2, 3)
    check("the cannon", sent() == ["RTS:CANNON"])
    press(g, 1, 3)
    check("the workshop's spell", g.CASTING == 90216)
    check("where its soldiers come from", "climb in" in tip(g, at(g, 1, 3)))
    placing(g, "workshop", sent, "RTS:CHECK:-90000:-30000")
    check("nobody is hired here", not any(at(g, column, row) for column, row in ((3, 3), (4, 3), (1, 4), (2, 4), (3, 4), (4, 4))))


def tech_tree(g, lua, sent):
    g.Tell("OFF")
    g.Tell("ON:0:90216:200:150:60:60:60:1")
    for line in ("T:2:C:1:150:15:8:0:0:Guard Cannon:Ability_X:It fires on enemies.", "T:3:B:1:150:30:4:95500:24:Barracks:INV_Shield_06:Trains warriors and paladins: the front.",
                 "T:5:S:2:200:40:4:95504:384:Sanctum:INV_Misc_Book_06:Mages.", "T:7:F:1:150:30:1:95508:0:Forge:Trade_BlackSmithing:Stronger.",
                 "H:3:0:60:30:Warrior:INV_Sword_27:Tough.", "H:4:0:70:30:Paladin:Ability_ThunderBolt:Armoured.", "H:7:1:75:35:Mage:INV_Staff_13:Heavy.",
                 "R:0:0:1:300:60:Second tier:INV_X:More.", "R:1:0:2:450:75:Third tier:INV_X:Still more.",
                 "S:400:120:0:0:0:0:0:20:100:100:NNNNN:NNNNN", "B:", "K:1:0:77:0:0"):
        g.Tell(line)
    g.Pass(0.2)
    sent()
    check("the learned message is kept away", g.FILTER(None, "x", "You have learned a new spell: Build Barracks.") is True)
    check("others are not", not g.FILTER(None, "x", "You have learned a new spell: Fireball."))
    # the whole base is on the main page: Core, cannon, Barracks, Sanctum, Forge
    barracks = tip(g, at(g, 3, 3))
    check("the text keeps its colon", "paladins: the front" in barracks, barracks)
    check("it says who trains there, and how", "Trains: Warrior, Paladin" in barracks and "climb in" in barracks, barracks)
    check("orders on the main page", at(g, 1, 1) and at(g, 4, 2) and at(g, 1, 4) and not at(g, 2, 4))
    check("a locked building says what it needs", "second tier" in tip(g, at(g, 4, 3)))
    press(g, 4, 3)
    check("a locked one is not placed", g.CASTING is None)
    press(g, 2, 3)
    check("the cannon", sent() == ["RTS:CANNON"])
    press(g, 3, 3)
    check("the Barracks' spell", g.CASTING == 95500)
    placing(g, "Barracks", sent, "RTS:CHECK:-90000:-30000:3")
    # it goes up; its button counts it and still places another
    g.Tell("B:B,-9000,-3000,11;C,-9100,-3010,12")
    g.Tell("W:11,40,-,0,0,0")
    check("one of them, going up", at(g, 3, 3).count.text == "1" and at(g, 3, 3).bar.shown)
    press(g, 3, 3)
    check("another", g.CASTING == 95500)
    g.SpellStopTargeting()
    # sitting in one: who waits there, and the orders still in reach; nothing hires
    g.Tell("B:B,-9000,-3000,11;B,-9200,-3000,13")
    g.Tell("W:11,100,3.4,50,0,0")
    g.TARGET = "0xF1500DBBF800000B"
    event(lua, "UNIT_ENTERED_VEHICLE", "raid3")
    check("another's ride is not yours", at(g, 4, 4) is None)
    event(lua, "UNIT_ENTERED_VEHICLE", "player")
    check("its page", at(g, 4, 4) is not None and "Barracks" in tip(g, at(g, 1, 4)))
    check("the orders stay", at(g, 1, 1) is not None and at(g, 4, 2) is not None)
    check("two wait there", lua.eval("(function() local n = 0; for _, f in ipairs(FRAMES) do for _, icon in ipairs(f.icons or {}) do n = n + (icon:IsVisible() and 1 or 0) end end return n end)()") == 2)
    for column in (1, 2, 3):
        if at(g, column, 4) and column != 2:
            press(g, column, 4)
    check("nothing here hires", sent() == [])
    g.Tell("ON:0:90216:200:150:60:60:60:1")
    check("the tables said again leave the page", at(g, 4, 4) is not None)
    event(lua, "UNIT_EXITED_VEHICLE", "player")
    check("out again, the main page", at(g, 4, 4) is None and at(g, 3, 3).count.text == "2")
    # the Core: by its button, or by targeting it
    press(g, 1, 3)
    check("its page has the tiers and no orders", at(g, 2, 1) and at(g, 3, 1) and not at(g, 4, 2))
    press(g, 4, 4)
    g.TARGET = "0xF1300DBBF800004D"
    event(lua, "PLAYER_TARGET_CHANGED")
    press(g, 2, 1)
    check("the second tier", sent() == ["RTS:TECH:0"])
    g.Tell("K:1:0:77:1:30")
    press(g, 2, 1)
    check("only once", sent() == [] and "working on it" in tip(g, at(g, 2, 1)))
    g.Tell("K:2:1:77:0:0")
    check("it is had", "Your side has it" in tip(g, at(g, 2, 1)) and at(g, 1, 1).count.text == "2")
    press(g, 4, 4)
    check("and opens the Sanctum", "tier first" not in tip(g, at(g, 4, 3)))
    # a Forge without anything to teach yet is a building like the rest; the cap says so
    g.Tell("B:F,-9000,-3000,21")
    check("one Forge is enough", "has one already" in tip(g, at(g, 1, 4)))
    g.Tell("R:2:7:1:100:40:Sharp blades:INV_X:More damage.")
    g.Tell("B:F,-9000,-3000,21")
    press(g, 1, 4)
    press(g, 2, 1)
    check("it teaches", sent() == ["RTS:TECH:2"])
    press(g, 4, 4)


def main():
    root = Path(sys.argv[1]) / "WoW/Source/Ui/Centurion/Gameplay"
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    files = [line.strip() for line in (root / "LoadOrder.txt").read_text().splitlines() if "CENTURION_TanarisWar" in line]
    check("the console's file comes first", files[0].endswith("CENTURION_TanarisWar.lua"), files)
    load = lua.eval("function(text, name) local f, why = loadstring(text, name); if not f then error(why, 0) end; f() end")
    for name in files:
        load((root / name).read_text(encoding="utf-8"), "@" + name.rsplit("/", 1)[-1])
    g = lua.globals()

    def sent():
        out = list(g.SENT.values())
        lua.execute("wipe(SENT)")
        return out

    console = g.CenturionTanarisWarFrame
    check("no war, no console", not console.IsShown(console))
    g.Tell("ON:0:90216:200:150:60:60:60")
    g.Tell("S:500:120:3:2:1:1:1:20:100:80:ONENN:NNNON")
    g.Tell("B:W,-9000,-3000;C,-9100,-3010")
    g.Tell("D:10,80;20,2200;30,600;40,700;50,1400;60,1500;70,2000")
    g.Pass(1.2)
    check("the war's console shows", console.IsShown(console))
    sent()
    # the marks still march the squads as they did
    marks = console.marks
    marks[2].Click(marks[2])
    check("the enemy Core's mark", sent() == ["RTS:ORDER:7:A:1"])
    marks[3].Click(marks[3])
    check("the first well's mark", sent() == ["RTS:ORDER:7:A:2"])
    g.Pass(0.5)
    check("the ring stands on the ordered well", marks[3].ring.IsShown(marks[3].ring) and not marks[2].ring.IsShown(marks[2].ring))
    first_version(g, sent)
    tech_tree(g, lua, sent)
    g.Tell("OFF")
    check("the console goes with the war", not console.IsShown(console))
    print(f"ok: {checks} checks")


main()
