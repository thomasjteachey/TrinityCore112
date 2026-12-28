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
function strsplit(sep, text)
    local out = {}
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
function SpellIsTargeting() return nil end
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
    g.Tell("OFF")
    check("the console goes with the war", not console.IsShown(console))
    print(f"ok: {checks} checks")


main()
