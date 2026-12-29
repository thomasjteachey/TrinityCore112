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
CAST, COOLDOWNS = {}, {}
function CastSpellByID(id) if id >= 95550 then return table.insert(CAST, id) end CASTING = id; PREVIEW = { id, -9000.04, -3000, true } end
function CenturionPlacement(refused) if refused ~= nil then REFUSED = refused elseif PREVIEW then return unpack(PREVIEW) end end
function UnitGUID() return TARGET end
function UnitIsPlayer() return nil end
function UnitExists() return TARGET ~= nil end
function UnitIsFriend() return 1 end
function GetSpellInfo(id) return id == 95500 and "Build Barracks" or "Spell " .. id end
function ChatFrame_AddMessageEventFilter(event, filter) FILTER = filter end
ERR_LEARN_SPELL_S, ERR_LEARN_ABILITY_S, ERR_SPELL_UNLEARNED_S = "You have learned a new spell: %s.", "You have learned a new ability: %s.", "You have unlearned %s."
function GetSpellCooldown(name) local c = COOLDOWNS[name]; return c and c[1] or 0, c and c[2] or 0, 1 end
function PickupSpell(name) PICKED_UP = name end
function GetMapInfo() return "TanarisBG" end
function GetPlayerMapPosition(unit) return 0.4, 0.5 end
function GetPlayerFacing() return 1 end
function GetNumRaidMembers() return 0 end
function UnitIsUnit(a, b) return a == b end
function UnitIsDeadOrGhost() return nil end
function IsInInstance() return 1, "pvp" end
function debugstack() return "" end
BOUND, RAN = {}, {}
GROUND, GROUND_CLICK = false, nil
function CenturionGroundOrder(on)
    if on ~= nil then GROUND = on; return end
    if GROUND_CLICK then local c = GROUND_CLICK; GROUND_CLICK, GROUND = nil, false; return false, c[1], c[2] end
    return GROUND
end
function SetOverrideBindingClick(owner, priority, key, name) assert(_G[name], name); BOUND[key] = name end
function ClearOverrideBindings() wipe(BOUND) end
function GetBindingAction(key, override) if override and BOUND[key] then return "CLICK "..BOUND[key]..":LeftButton" end return key == "S" and "MOVEBACKWARD" or "" end
function RunBinding(command, state) table.insert(RAN, command .. " " .. tostring(state)) end
CLASS_ICON_TCOORDS = setmetatable({}, { __index = function() return { 0, 0.25, 0, 0.25 } end })
RAID_CLASS_COLORS = setmetatable({}, { __index = function() return { r = 1, g = 1, b = 1 } end })

local methods = {}
local known = {}
for name in string.gmatch([[SetAllPoints SetFrameStrata SetHitRectInsets EnableMouse SetTexture SetTexCoord SetJustifyH SetJustifyV SetFont
    SetTextColor SetVertexColor SetBlendMode SetDesaturated SetHighlightTexture SetStatusBarTexture SetStatusBarColor SetMinMaxValues SetValue
    SetRotation RegisterEvent UnregisterEvent RegisterForClicks RegisterForDrag SetAlpha SetOwner AddLine EnableMouseWheel EnableKeyboard
    SetToplevel SetClampedToScreen SetBackdrop SetBackdropColor SetBackdropBorderColor SetPushedTexture SetNormalTexture SetShadowOffset
    SetHorizontalScroll SetVerticalScroll SetScrollChild UpdateScrollChildRect SetWordWrap SetNonSpaceWrap SetGradientAlpha Raise Lower
    SetDrawLayer SetScale SetUnit SetID SetNormalFontObject SetHighlightFontObject SetFontObject SetAutoFocus AddMessage Enable Disable
    SetHyperlink SetCooldown LockHighlight UnlockHighlight SetPropagateKeyboardInput]], "%S+") do known[name] = true end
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
function methods:IsMouseOver() return MOUSE_OVER == self end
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
HEAD = ""; GameTooltipTextLeft1 = { GetText = function() return HEAD end }; function methods:GetUnit() end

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
    found = [f for f in g.FRAMES.values() if f.kind == "Button" and f.rim and f.IsVisible(f) and not f.cooldown
             and [round((v - 4) / 48) + 1 for v in (f.At(f)[0], -f.At(f)[1])] == [column, row]]
    check(f"one button at {column},{row} at most", len(found) <= 1, len(found))
    return found[0] if found else None


def tip(g, button):
    lines = []
    g.GameTooltip.SetText = lambda _, text, *more: lines.append(text)
    g.GameTooltip.AddLine = lambda _, text, *more: lines.append(text)
    g.GameTooltip.AddDoubleLine = lambda _, left, right, *more: lines.append(left + " | " + right)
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


def fit(g, sent):
    """a Barracks of the first tier, sat in: one of two add-ons"""
    check("two add-ons to choose from", "Two at once" in tip(g, at(g, 2, 4)) and "takes one add-on" in tip(g, at(g, 3, 4)))
    press(g, 3, 4)
    check("the better one waits for the Core", sent() == [] and "second tier" in tip(g, at(g, 3, 4)))
    press(g, 2, 4)
    check("the first is asked for", sent() == ["RTS:FIT:11:1"])
    g.Tell("W:11,100,3.4,50,0,0,1,30")
    check("it is being added", at(g, 2, 4).bar.shown and "Being added" in tip(g, at(g, 2, 4)) and "add-on already" in tip(g, at(g, 3, 4)))
    g.Tell("W:11,100,3.4,50,0,0,1,100")
    press(g, 2, 4)
    check("and is there", sent() == [] and not at(g, 2, 4).bar.shown and "This building has it" in tip(g, at(g, 2, 4)))


def tech_tree(g, lua, sent):
    g.Tell("OFF")
    g.Tell("ON:0:90216:200:150:60:60:60:1")
    for line in ("T:0:K:1:400:60:7:95510:4096:Core:INV_X:Beside a mine.", "T:2:C:1:150:15:8:0:0:Guard Cannon:Ability_X:It fires on enemies.", "T:3:B:1:150:30:4:95500:8216:Barracks:INV_Shield_06:Trains warriors and paladins: the front.",
                 "T:5:S:2:200:40:4:95504:384:Sanctum:INV_Misc_Book_06:Mages.", "T:7:F:1:150:30:1:95508:0:Forge:Trade_BlackSmithing:Stronger.",
                 "H:3:0:60:30:0:Warrior:INV_Sword_27:Tough.", "H:4:0:70:30:0:Paladin:Ability_ThunderBolt:Armoured.", "H:7:1:75:35:0:Mage:INV_Staff_13:Heavy.", "H:12:3:50:12:0:Peon:INV_Pick_02:Digs.",
                 "H:13:0:160:45:1:Champion:INV_X:Elite.", "A:1:0:150:30:Second Yard:INV_X:Two at once.", "A:2:1:200:40:Hall of Heroes:INV_X:Trains its elite.",
                 "R:0:0:1:-:300:60:Second tier:INV_X:More.", "R:1:0:2:0:450:75:Third tier:INV_X:Still more.",
                 "S:400:120:0:0:0:0:0:20:100:100:NNNNN:NNNNN:1:1", "B:K,-9315,-3010,77", "W:", "K:1:0:77:0:0", "M:-9345,-3018,2400,O,5;-7218,-3777,3000,E,0;-9200,-3560,2500,N,0"):
        g.Tell(line)
    g.Pass(0.2)
    sent()
    check("the learned message is kept away", g.FILTER(None, "x", "You have learned a new spell: Build Barracks.") is True)
    check("others are not", not g.FILTER(None, "x", "You have learned a new spell: Fireball."))
    # the whole base is on the main page: Core, cannon, Barracks, Sanctum, Forge
    barracks = tip(g, at(g, 3, 3))
    check("the text keeps its colon", "paladins: the front" in barracks, barracks)
    check("it says who trains there, and how", "Trains: Warrior, Paladin, Champion (elite)" in barracks and "climb in" in barracks, barracks)
    check("orders on the main page", at(g, 1, 1) and at(g, 4, 2) and at(g, 1, 4) and not at(g, 2, 4))
    check("a locked building says what it needs", "second tier" in tip(g, at(g, 4, 3)))
    press(g, 4, 3)
    check("a locked one is not placed", g.CASTING is None)
    press(g, 2, 3)
    check("the cannon", sent() == ["RTS:CANNON"])
    press(g, 3, 3)
    check("the Barracks' spell", g.CASTING == 95500)
    placing(g, "Barracks", sent, "RTS:CHECK:-90000:-30000:3")
    check("prices are in gold", "150 gold" in barracks and "150 supplies" not in barracks, barracks)
    # it goes up; its button counts it and still places another
    g.Tell("B:K,-9315,-3010,77;B,-9000,-3000,11;C,-9100,-3010,12")
    g.Tell("W:11,40,-,0,0,0,0,100")
    check("one of them, going up", at(g, 3, 3).count.text == "1" and at(g, 3, 3).bar.shown)
    press(g, 3, 3)
    check("another", g.CASTING == 95500)
    g.SpellStopTargeting()
    # sitting in one: who waits there, and the orders still in reach; nothing hires
    g.Tell("B:K,-9315,-3010,77;B,-9000,-3000,11;B,-9200,-3000,13")
    g.Tell("W:11,100,3.4,50,0,0,0,100")
    g.TARGET = "0xF1500DBBF800000B"
    event(lua, "UNIT_ENTERED_VEHICLE", "raid3")
    check("another's ride is not yours", at(g, 4, 4) is None)
    event(lua, "UNIT_ENTERED_VEHICLE", "player")
    check("its page", at(g, 4, 4) is not None and "Barracks" in tip(g, at(g, 1, 4)))
    fit(g, sent)
    check("the orders stay", at(g, 1, 1) is not None and at(g, 4, 2) is not None)
    check("two wait there", lua.eval("(function() local n = 0; for _, f in ipairs(FRAMES) do for _, icon in ipairs(f.icons or {}) do n = n + (icon:IsVisible() and 1 or 0) end end return n end)()") == 2)
    press(g, 4, 1)
    sent()
    press(g, 4, 2)
    sent()
    check("nothing here hires", sent() == [])
    g.Tell("ON:0:90216:200:150:60:60:60:1")
    check("the tables said again leave the page", at(g, 4, 4) is not None)
    event(lua, "UNIT_EXITED_VEHICLE", "player")
    check("out again, the main page", at(g, 4, 4) is None and at(g, 3, 3).count.text == "2")
    # the Core: by its button, or by targeting it. The orders stay, for peons are trained there
    press(g, 1, 3)
    strip = lua.eval("(function() for _, f in ipairs(FRAMES) do if f.note and f.side and f:IsVisible() then return f.side.text .. '|' .. f.note.text end end end)()")
    check("its peons and what is left in its mine", strip == "Peons 5/8|2400 gold left", strip)
    check("its page: orders, another, the next tier and back", at(g, 1, 1) and at(g, 1, 4) and at(g, 2, 4) and not at(g, 3, 4) and at(g, 4, 4))
    press(g, 1, 4)
    check("another Core", g.CASTING == 95510)
    g.SpellStopTargeting()
    press(g, 4, 4)
    g.TARGET = "0xF1300DBBF800004D"
    event(lua, "PLAYER_TARGET_CHANGED")
    press(g, 2, 4)
    check("the second tier", sent() == ["RTS:TECH:0"])
    g.Tell("W:77,100,12.12,40,1,30,0,100")
    press(g, 2, 4)
    check("only once", sent() == [] and "working on it" in tip(g, at(g, 2, 4)))
    g.Tell("W:")
    g.Tell("K:2:1:77:0:0")
    check("then the third is offered", "Third tier" in tip(g, at(g, 2, 4)))
    g.Tell("K:3:3:77:0:0")
    check("the last one is had", "Your side has it" in tip(g, at(g, 2, 4)))
    g.Tell("K:2:1:77:0:0")
    press(g, 4, 4)
    check("and opens the Sanctum", "tier first" not in tip(g, at(g, 4, 3)))
    # a Forge without anything to teach yet is a building like the rest; the cap says so
    g.Tell("B:K,-9315,-3010,77;F,-9000,-3000,21")
    check("one Forge is enough", "has one already" in tip(g, at(g, 1, 4)))
    g.Tell("R:2:7:1:-:100:40:Sharp blades:INV_X:More damage.")
    g.Tell("B:K,-9315,-3010,77;F,-9000,-3000,21")
    press(g, 1, 4)
    press(g, 2, 1)
    check("it teaches", sent() == ["RTS:TECH:2"])
    g.Tell("R:3:7:2:2:200:40:Sharper blades:INV_X:Still more.")
    check("what follows waits for it", at(g, 3, 1) is None and "Sharp blades" in tip(g, at(g, 2, 1)))
    g.Tell("K:2:5:77:0:0")
    check("and takes its place", "Sharper blades" in tip(g, at(g, 2, 1)))
    press(g, 4, 4)
    # the Goblin Workshop trains no elite, so the add-on for one is not offered
    g.Tell("H:17:1:120:40:0:Bombardier:INV_Misc_Bomb_05:Loud.")
    g.Tell("T:8:W:2:200:40:4:95512:131072:Goblin Workshop:INV_Misc_Gear_01:Bombs.")
    g.Tell("B:K,-9315,-3010,77;W,-9000,-3000,31")
    g.Tell("W:31,100,-,0,0,0,0,100")
    g.TARGET = "0xF1500DBBF800001F"
    event(lua, "PLAYER_TARGET_CHANGED")
    check("the workshop's page has one add-on", "Second Yard" in tip(g, at(g, 2, 4)) and at(g, 3, 4) is None)
    press(g, 4, 4)


def map_and_army(g, lua, sent, console):
    war = g.CenturionTanarisWar
    # Five soldiers: 01 warrior, 02 priest (healer) and 03 hunter by the Core, 04 rogue fighting at the central well, 0A mage half dead.
    def digits(value, n):
        out = ""
        for _ in range(n):
            out, value = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[value % 36] + out, value // 36
        return out

    def figure(who, x, y, kind, cls, health, order=""):
        return who + digits((x + 9600) // 2, 2) + digits((y + 4700) // 2, 2) + digits(kind * 12 + cls, 1) + digits(round(health * 35), 1) + order

    army = [figure("01", -9250, -3010, 0, 1, 1, "F"), figure("02", -9250, -3050, 2, 5, 1, "F"), figure("03", -9210, -3010, 1, 3, 1, "F"),
            figure("04", -8420, -3740, 0, 4, 0.8, "a"), figure("0A", -9210, -3050, 1, 8, 0.5, "F")]
    g.Tell("U:12:" + "".join(army[:3]))
    g.Tell("U:22:" + "".join(army[3:]))
    check("both parts of the army arrive", len(list(war.soldiers.keys())) == 5)
    s = war.soldiers["04"]
    check("a soldier is read", (s.x, s.y, s.kind, s["class"], s.order, s.fights) == (-8420, -3740, 1, 4, "A", True), dict(s))
    g.Tell("V:11:" + figure("YA", -9100, -3000, 0, 2, 1))
    g.Tell("E:11:" + figure("0C", -8400, -3700, 0, 1, 1) + figure("YB", -7300, -3700, 0, 9, 1))
    g.Tell("G:C,-7300,-3500,77")
    g.Pass(0.2)

    # the mouse on the map: the map's top left corner is the cursor's 0, 0
    hole = console.map.hole
    lua.execute("MAP = CenturionTanarisWarFrame.map.hole; MAP.left, MAP.top = 0, 0")

    def at(x, y):
        """the cursor's place over that spot of the world, unzoomed"""
        return ((-2210 - y) / 2480 * 196, -(-7040 - x) / 2480 * 196)

    def drag(button, a, b):
        g.CURSOR[1], g.CURSOR[2] = a
        hole.scripts.OnMouseDown(hole, button)
        g.CURSOR[1], g.CURSOR[2] = b
        g.Pass(0.05)
        hole.scripts.OnMouseUp(hole, button)

    def click(button, spot):
        drag(button, spot, spot)

    def picked():
        return sorted(war.selection.keys())

    click("RightButton", at(-8800, -3300))
    order = sent()
    check("nobody selected: the whole army moves", len(order) == 1 and order[0].startswith("RTS:CMD:M:0:-8800:-3300:-:") and order[0].endswith(":010203040A"), order)
    a, b = at(-9190, -2990), at(-9270, -3070)
    drag("LeftButton", a, b)
    check("the box takes the four by the Core", picked() == ["01", "02", "03", "0A"], picked())
    click("RightButton", at(-9000, -3300))
    check("they alone move", sent()[0].endswith(":0102030A"))
    lua.execute("SHIFT = 1")
    click("LeftButton", at(-8420, -3740))
    check("Shift adds one", len(picked()) == 5)
    click("RightButton", at(-9000, -3300))
    check("Shift queues", sent()[0].startswith("RTS:CMD:M:1:"))
    lua.execute("SHIFT = nil")
    click("LeftButton", at(-8420, -3740))
    check("a click takes one", picked() == ["04"])
    click("RightButton", at(-8400, -3700))
    check("a right-click on an enemy attacks it", sent() == ["RTS:CMD:T:0:-8400:-3700:e0C:04"])
    click("RightButton", at(-7300, -3500))
    check("and on an enemy building", sent() == ["RTS:CMD:T:0:-7300:-3500:b77:04"])
    click("RightButton", at(-7246, -3761))
    check("and on the enemy Core", sent()[0].startswith("RTS:CMD:T:0:-7246:-3761:k:"))
    click("RightButton", at(-7420, -3240))
    check("a well that is not ours is attacked", sent()[0].startswith("RTS:CMD:A:0:-7420:-3240:-:"))
    click("RightButton", at(-9200, -3560))
    check("our own is walked to", sent()[0].startswith("RTS:CMD:M:0:-9200:-3560:-:"))
    drag("LeftButton", (100, -20), (140, -50))
    check("an empty box changes nothing", picked() == ["04"])

    # A, then a click
    war.SetMode("A")
    check("nothing is sent yet", sent() == [])
    click("LeftButton", at(-8000, -3300))
    check("A and a click attack-move", sent()[0].startswith("RTS:CMD:A:0:-8000:-3300:-:"))
    war.SetMode("A")
    click("LeftButton", at(-8400, -3620))
    check("beside an enemy it is still the ground", sent()[0].startswith("RTS:CMD:A:0:-8400:-3620:-:"))
    war.SetMode("A")
    click("LeftButton", at(-8400, -3700))
    check("on its dot it is that enemy", ":e0C:" in sent()[0])
    click("LeftButton", at(-8000, -3300))
    check("only once: the next click clears the selection", sent() == [] and picked() == [])

    # and on the ground in the world
    war.SetMode("A")
    check("the reticle is out", g.GROUND is True)
    lua.execute("GROUND_CLICK = { -8150, -3100 }")
    g.Pass(0.1)
    check("a click on the ground attack-moves", sent()[0].startswith("RTS:CMD:A:0:-8150:-3100:-:") and not war.mode)
    war.SetMode("A")
    lua.execute("GROUND_CLICK = { -8402, -3702 }")
    g.Pass(0.1)
    check("beside an enemy it goes for that one", ":e0C:" in sent()[0])
    war.SetMode("P")
    click("LeftButton", at(-8000, -3300))
    check("a click on the map takes the reticle back", sent()[0].startswith("RTS:CMD:P:") and g.GROUND is False)
    war.SetMode("M")
    lua.execute("GROUND = false")
    g.Pass(0.1)
    check("Escape ends it", not war.mode and sent() == [])

    # keys: only with the cursor on the console, and a key held before that keeps its own release
    check("no keys taken", len(list(g.BOUND.keys())) == 0)
    lua.execute("MOUSE_OVER = CenturionTanarisWarFrame.map")
    g.Pass(0.2)
    check("keys taken over the map", g.BOUND["S"] is not None and g.BOUND["CTRL-1"] is not None)
    lua.execute('_G[BOUND.S].scripts.OnClick(_G[BOUND.S], "LeftButton", nil)')
    check("S held to walk backwards is let go of", list(g.RAN.values()) == ["MOVEBACKWARD up"] and sent() == [])
    lua.execute('for _, down in ipairs({ 1, 0 }) do _G[BOUND.S].scripts.OnClick(_G[BOUND.S], "LeftButton", down == 1 and 1 or nil) end')
    check("S stops them, once", sent() == ["RTS:CMD:S:0:0:0:-:010203040A"] and len(list(g.RAN.values())) == 1)
    lua.execute("MOUSE_OVER = nil")
    g.Pass(0.2)
    check("and given back", len(list(g.BOUND.keys())) == 0)
    lua.execute("CLEAR = ClearOverrideBindings; ClearOverrideBindings = function() end; MOUSE_OVER = CenturionTanarisWarFrame.map")
    g.Pass(0.2)
    lua.execute("MOUSE_OVER = nil")
    g.Pass(0.2)
    lua.execute("ClearOverrideBindings = CLEAR")
    g.Pass(0.2)
    check("refused in a fight, they are given back after it", len(list(g.BOUND.keys())) == 0)

    # groups
    drag("LeftButton", a, b)
    war.SetGroup(3)
    war.Select(lua.table())
    war.SelectGroup(3)
    check("a control group", picked() == ["01", "02", "03", "0A"])

    # zoom: what is under the cursor stays there
    spot = at(-9250, -3010)
    g.CURSOR[1], g.CURSOR[2] = spot
    for _ in range(4):
        hole.scripts.OnMouseWheel(hole, 1)
    g.Pass(0.1)
    click("LeftButton", spot)
    check("zoomed in on a soldier it is still under the cursor", picked() == ["01"], picked())
    click("LeftButton", (spot[0] + 12, spot[1]))
    check("and its neighbour a few pixels on is told apart", picked() == ["02"], picked())
    for _ in range(9):
        hole.scripts.OnMouseWheel(hole, -1)

    # rally point
    g.Tell("B:W,-9000,-3000,41;C,-9100,-3010,42")
    click("LeftButton", at(-9000, -3000))
    check("a workshop is picked", war.building == "41", war.building)
    click("RightButton", at(-8800, -3300))
    check("its rally point", sent() == ["RTS:RALLY:41:-8800:-3300"])
    g.Tell("B:W,-9000,-3000,41,-8800,-3300;C,-9100,-3010,42")
    g.Pass(0.1)
    click("RightButton", at(-9000, -3000))
    check("and back to you", sent() == ["RTS:RALLY:41"])

    # the hero
    strip = war.heroStrip
    powers = [strip.powers[i] for i in range(1, 5)]
    g.Tell("X:1:40:100:0:0000:0")
    check("the hero's level", strip.bar.level.text == "Hero, level 1" and strip.bar.count.text == "40 / 100", strip.bar.count.text)
    powers[0].Click(powers[0])
    check("no point, nothing learned or cast", sent() == [] and len(list(g.CAST.values())) == 0)
    g.Tell("X:2:10:150:1:0000:0")
    check("a point lights the three", [p.lit.shown for p in powers] == [True, True, True, False])
    powers[2].Click(powers[2])
    check("a click learns", sent() == ["RTS:LEARN:2"])
    g.Tell("X:2:10:150:0:0010:0")
    powers[2].Click(powers[2])
    check("a click casts what is known", list(g.CAST.values()) == [95552] and sent() == [])
    powers[2].scripts.OnDragStart(powers[2])
    check("it can be dragged off", g.PICKED_UP == "Spell 95552")
    lua.execute("COOLDOWNS['Spell 95552'] = { 100, 60 }")
    g.Tell("X:3:0:200:1:0010:0")
    check("its cooldown runs", powers[2].cooldown.shown and not powers[0].cooldown.shown)
    check("a point can go anywhere", all(p.more.shown for p in powers[:3]) and not powers[3].more.shown and powers[0].lit.shown and not powers[2].lit.shown)
    powers[2].more.Click(powers[2].more)
    check("which learns it", sent() == ["RTS:LEARN:2"])
    g.Tell("X:5:0:0:0:1121:20")
    check("fallen", strip.bar.count.text == "Back in 20 sec", strip.bar.count.text)
    g.Pass(5.4)
    check("the seconds run", strip.bar.count.text == "Back in 15 sec", strip.bar.count.text)
    g.Tell("X:5:0:0:0:1121:0")
    check("the last level needs no more", strip.bar.level.text == "Hero, level 5" and strip.bar.count.text == "")
    powers[3].Click(powers[3])
    check("Recall", list(g.CAST.values())[-1] == 95553)
    for tip in powers + [powers[2].more, strip.bar]:
        tip.scripts.OnEnter(tip)

    # the camps
    war.Select(lua.table())
    g.Tell("N:1,-9220,-3320,1;1,-7220,-3420,1;4,-8500,-3860,0")
    g.Pass(0.1)
    check("the camps that stand are on the map", [m.shown for m in strip.camps.values()] == [True, True])
    strip.camps[1].scripts.OnEnter(strip.camps[1])
    click("RightButton", at(-7190, -3390))
    check("a camp is attacked, at its own place", sent()[0].startswith("RTS:CMD:A:0:-7220:-3420:-:"))
    g.Tell("N:1,-9220,-3320,1;1,-7220,-3420,0;4,-8500,-3860,0")
    g.Pass(0.1)
    check("a fallen one is gone", [m.shown for m in strip.camps.values()] == [True, False])
    click("RightButton", at(-7190, -3390))
    check("and its place only walked to", sent()[0].startswith("RTS:CMD:M:"))

    # the selected die
    war.Select(lua.table("04"))
    g.Tell("U:11:" + "".join(army[:3]))
    click("RightButton", at(-8800, -3300))
    check("the fallen's order is not the others'", sent() == [])
    war.Select(lua.table())
    click("RightButton", at(-8800, -3300))
    check("chosen anew, all go", sent()[0].endswith(":010203"))
    lua.execute("BIG = {} for i = 1, 40 do table.insert(BIG, string.format('%02d', i)) end")
    g.Tell("U:12:" + "".join(figure(f"{i:02d}", -9250 + i, -3010, 0, 1, 1, "F") for i in range(1, 25)))
    g.Tell("U:22:" + "".join(figure(f"{i:02d}", -9250 + i, -3010, 0, 1, 1, "F") for i in range(25, 41)))
    click("RightButton", at(-8800, -3300))
    check("forty soldiers fit into one message", len(sent()[0]) < 245)
    g.Pass(1)


def mines_and_peons(g, lua, sent, console):
    """Several Cores, gold mines and the peons between them, with the tech tree's lines."""
    war = g.CenturionTanarisWar
    marks = console.marks

    def digits(value):
        return "".join("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[d] for d in divmod(value, 36))

    def peon(who, x, y, mine, gold=False, health=1):
        return who + digits((x + 9600) // 2) + digits((y + 4700) // 2) + digits(mine + (12 if gold else 0))[1] + digits(round(health * 35))[1]

    def shown(kind):
        return [m for m in marks.values() if m.shown and m.place and m.place.kind == kind]

    def click(button, spot, shift=None, ctrl=None):
        lua.execute(f"SHIFT, CTRL = {'1' if shift else 'nil'}, {'1' if ctrl else 'nil'}")
        hole = console.map.hole
        g.CURSOR[1], g.CURSOR[2] = spot
        hole.scripts.OnMouseDown(hole, button)
        hole.scripts.OnMouseUp(hole, button)
        lua.execute("SHIFT, CTRL = nil, nil")

    def pin(mark):
        return mark.place.right, -mark.place.down

    def workers():
        return sorted(war.workers.keys())

    g.Tell("OFF")
    g.Tell("ON:0:90216:200:150:60:60:60:1")
    g.Pass(0.1)
    check("the first rules' marks", len(shown("core")) == 2 and len(shown("well")) == 5)
    mines = "M:-9346,-3018,2800,O,5;-7218,-3777,3000,E,0;-9262,-3700,2500,G,0;-8639,-2787,1200,O,1;-8527,-3853,2500,N,0;-7966,-4155,0,N,0;-7387,-3047,2500,E,0"
    g.Tell("B:K,-9315,-3010,50;K,-8610,-2790,51;B,-9200,-3000,52")
    g.Tell("C:50,100,0;51,40,1")
    g.Tell("G:")
    g.Tell(mines)
    g.Tell("Y:11:" + peon("01", -9330, -3014, 0) + peon("02", -9325, -3012, 0, True) + peon("03", -9335, -3016, 0) + peon("04", -9000, -2900, 3) + peon("05", -9300, -3090, 11))
    g.Pass(0.1)
    check("a mark for each mine", len(shown("mine")) == 7 and not shown("well"))
    cores = shown("core")
    check("both own Cores and the enemy's first", [(m.place.owner, m.place.x) for m in cores] == [("O", -9315), ("O", -8610), ("E", -7246)], [(m.place.owner, m.place.x) for m in cores])
    check("a Core's own health", round(cores[1].health.w, 1) == 9.6 and cores[1].place.taking == "E" and not cores[2].health.shown)
    by_mine = {m.place.mine: m for m in shown("mine")}
    g.Tell("N:1,-9220,-3320,1;1,-7220,-3420,1;2,-8620,-2780,0;2,-7980,-4140,1;3,-9240,-3700,1;3,-7400,-3060,1;4,-8500,-3860,1")
    g.Pass(0.1)
    spots = [(m.place.kind, m.place.right, m.place.down) for m in marks.values() if m.shown]
    spots += [("camp", (-2210 - y) / 2480 * 196, (-7040 - x) / 2480 * 196) for x, y in ((-9220, -3320), (-7220, -3420), (-7980, -4140), (-9240, -3700), (-7400, -3060), (-8500, -3860))]
    close = [(a, b) for n, a in enumerate(spots) for b in spots[:n] if "mine" in (a[0], b[0]) and abs(a[1] - b[1]) < 26 and abs(a[2] - b[2]) < 19]
    check("no mine's number lies over another mark", not close, close)
    check("what is left stands under it", [by_mine[i].gold.text for i in (1, 4, 6)] == ["2.8k", "1.2k", "empty"], [m.gold.text for m in by_mine.values()])
    for i, core in ((1, cores[0]), (4, cores[1]), (2, cores[2])):
        (ax, ay), (bx, by) = pin(by_mine[i]), pin(core)
        check(f"mine {i} beside its Core, not under it", 19 < ((ax - bx) ** 2 + (ay - by) ** 2) ** 0.5 < 35, (pin(by_mine[i]), pin(core)))
        check(f"mine {i} on the map", 10 < ax < 186 and -180 < ay < -8, (ax, ay))
    for mark in shown("mine") + cores:
        tip(g, mark)
    check("a mine's tooltip", "2800 gold left" in tip(g, by_mine[1]) and "5 of 8" in tip(g, by_mine[1]) and "camp guards" in tip(g, by_mine[3]), tip(g, by_mine[1]))

    summary = tip(g, war.supplyField)
    check("seven mine rows", summary.count(" | ") == 7, summary)
    check("home gold and workers", "Alliance's home mine | 2800 gold   Core 100%   5/8 peons" in summary, summary)
    check("the expansion under attack", "Western mine | 1200 gold" in summary and "Under attack 40%" in summary, summary)
    check("choose an expansion", "Southern mine | 2500 gold   Guarded" in summary and "Central mine | 2500 gold   Open" in summary)
    check("estimate the force before marching", "Guarded  ~7 soldiers + hero" in summary and "Dunemaul ogres" in tip(g, by_mine[3]))
    check("an open mine explains the placement ring", "26 to 40 yards" in tip(g, by_mine[5]))
    check("no more gold", "Eastern mine | Empty" in summary)
    check("an unseen Core is only a sighting", summary.count("Enemy last seen") == 2, summary)

    # picking peons and sending them
    sent()
    click("LeftButton", pin(by_mine[1]))
    check("a click on a mine takes those who dig there", workers() == ["01", "02", "03"], workers())
    click("LeftButton", ((-2210 + 2900) / 2480 * 196, -(-7040 + 9000) / 2480 * 196), shift=True)
    check("Shift adds the one on its way", workers() == ["01", "02", "03", "04"], workers())
    click("RightButton", pin(by_mine[4]))
    check("a right-click on a mine sends them", sent() == ["RTS:WORK:3:01020304"])
    click("RightButton", pin(cores[0]))
    check("and on a Core of yours, to its mine", sent() == ["RTS:WORK:0:01020304"])
    click("RightButton", (100, -20))
    war.SetMode("A")
    war.Command("S")
    check("nothing else is asked of them", sent() == [] and not war.mode)
    g.Tell("Y:11:" + peon("04", -9000, -2900, 3))
    check("the dead leave the selection", workers() == ["04"])
    g.Tell("Y:11:" + peon("05", -9300, -3090, 11))
    check("all dead: nobody until chosen anew", workers() == [] and war.fallen is True)
    g.Tell("U:11:")

    # a Core that is picked gathers nobody, a building does
    click("LeftButton", pin(cores[1]))
    check("a Core is picked", war.building == "51", war.building)
    click("RightButton", (100, -20))
    check("but has no rally point", sent() == [])
    war.Select(lua.table())
    g.Tell("U:11:010R0R1ZA")

    # home, and the enemy's
    defend = at(g, 3, 2)
    defend.Click(defend)
    check("Defend goes to the Core under attack", sent()[0].startswith("RTS:CMD:A:0:-8610:-2790:"))
    g.Tell("C:50,80,1;51,40,1")
    defend.Click(defend)
    check("two attacks, Defend follows the weaker Core", sent()[0].startswith("RTS:CMD:A:0:-8610:-2790:"))
    g.Tell("C:50,20,1;51,40,1")
    defend.Click(defend)
    check("the priority changes with health", sent()[0].startswith("RTS:CMD:A:0:-9315:-3010:"))
    g.Tell("C:50,20,0;51,40,1")
    defend.Click(defend)
    check("an attack takes priority over old damage", sent()[0].startswith("RTS:CMD:A:0:-8610:-2790:"))
    g.Pass(0.1)
    click("RightButton", pin(cores[2]))
    check("the enemy's Core unseen: they march there", sent()[0].startswith("RTS:CMD:A:0:-7246:-3761:-:"))
    g.Tell("G:K,-7246,-3761,90;K,-7370,-3070,91")
    g.Tell("C:50,100,0;51,40,0;90,70,0;91,20,2")
    g.Tell("Z:11:" + peon("0G", -7300, -3900, 1))
    g.Pass(0.1)
    enemy = [m for m in shown("core") if m.place.owner == "E"]
    check("seen: both, with their health", [(m.place.id, m.place.percent) for m in enemy] == [("90", 70), ("91", 20)])
    check("visible enemy Cores", tip(g, war.supplyField).count("Enemy Core") == 2)
    click("RightButton", pin(enemy[1]))
    check("that very Core is the target", ":b91:" in sent()[0])
    click("RightButton", ((-2210 + 3900) / 2480 * 196, -(-7040 + 7300) / 2480 * 196))
    check("a peon of theirs is hunted", ":p0G:" in sent()[0])
    g.Tell("G:")
    g.Pass(0.1)
    enemy = [m for m in shown("core") if m.place.owner == "E"]
    check("out of sight both stay where they were", [(m.place.x, m.place.id) for m in enemy] == [(-7246, None), (-7370, None)], [(m.place.x, m.place.id) for m in enemy])
    check("lost sight of both", tip(g, war.supplyField).count("Enemy last seen") == 2)
    g.Tell(mines.replace("2500,E,0", "2500,N,0"))
    g.Pass(0.1)
    check("until it is known that one is gone", len([m for m in shown("core") if m.place.owner == "E"]) == 1)
    check("a cleared enemy site can be taken again", "Northern mine | 2500 gold   Open" in tip(g, war.supplyField))
    g.Tell(mines.replace("2500,N,0", "2500,G,0"))
    check("the central camp is harder", "Guarded  ~11 soldiers + hero" in tip(g, war.supplyField))
    g.Tell("N:")
    check("a missing camp report does not open a mine", "Central mine | 2500 gold   Guarded" in tip(g, war.supplyField))
    g.Tell(mines.replace("1200,O,1", "1200,O,0"))
    g.Tell("C:50,100,0;51,10,2")
    g.Pass(0.1)
    by_mine = {m.place.mine: m for m in shown("mine")}
    check("peons must wait", "Building Core" in tip(g, war.supplyField) and "Wait for your Core" in tip(g, by_mine[4]))
    check("Defend skips construction", war.CoreToDefend() == (-9315, -3010))
    g.Tell("C:50,100,0;51,100,0")
    g.Pass(0.1)
    check("new mine needs workers", "No peons" in tip(g, war.supplyField) and "train them" in tip(g, by_mine[4]))
    g.Tell(mines.replace("1200,O,1", "0,O,0"))
    check("a depleted site still counts for victory", "Western mine | Empty   Core 100%" in tip(g, war.supplyField))
    g.Tell("OFF")
    g.Tell("ON:1:90216:200:150:60:60:60:1")
    check("no stale sites on the other side", "Western mine" not in tip(g, war.supplyField))
    g.Tell("OFF")


def top_bar(g):
    own, enemy = g.CenturionTanarisWar.ownCore, g.CenturionTanarisWar.enemyCore
    if own is None:
        return  # a console from before several Cores

    def cores(own_pct, enemy_pct, own_count, enemy_count):
        g.Tell(f"S:500:120:3:2:1:1:1:20:{own_pct}:{enemy_pct}:NNNNN:NNNNN:{own_count}:{enemy_count}:100")

    cores(100, 100, 1, 1)
    g.Pass(11)
    check("one Core each", own.name.text == "Your Core" and enemy.name.text == "Enemy Core", own.name.text)
    check("a lone Core's tooltip", "If it falls" in tip(g, own), tip(g, own))
    cores(100, 100, 2, 3)
    check("how many each side has", own.name.text == "Your Cores 2" and enemy.name.text == "Enemy Cores 3", enemy.name.text)
    check("the last one decides", "last of the 2" in tip(g, own) and "all 3" in tip(g, enemy), tip(g, enemy))
    check("nothing is under attack", own.hot <= 0, own.hot)
    cores(64, 100, 2, 3)
    check("the one under attack", own.value.text == "64%" and own.hot > 0 and enemy.hot <= 0, own.value.text)
    g.Pass(11)
    check("and quiet again", own.hot <= 0, own.hot)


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
    check("classic rules keep the supplies tooltip", tip(g, g.CenturionTanarisWar.supplyField).startswith("Supplies"))
    map_and_army(g, lua, sent, console)
    first_version(g, sent)
    mines_and_peons(g, lua, sent, console)
    tech_tree(g, lua, sent)
    top_bar(g)
    g.Tell("OFF")
    check("the console goes with the war", not console.IsShown(console))
    print(f"ok: {checks} checks")


main()
