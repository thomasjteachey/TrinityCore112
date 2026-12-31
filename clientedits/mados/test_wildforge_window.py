"""python test_wildforge_window.py <Mados source root>

Loads CenturionWildforge.lua into Lua 5.1 (lupa) on a small frame mock and a stand-in for the client's functions, with bags and
worn gear, then opens it, chooses pieces and uses orbs the way a player would. No running client or realm required.
"""
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
MOCK = { now = 100, bags = {}, worn = {}, used = {}, stock = {} }
local methods = {}
local meta = { __index = function(_, key) return methods[key] or (type(key) == "string" and key:match("^%u") and function() end or nil) end }
function CreateFrame(kind, name, parent)
    local f = setmetatable({ kind = kind, name = name, parent = parent, scripts = {}, shown = true, enabled = true }, meta)
    if name then _G[name] = f end
    return f
end
function methods:SetScript(what, f) self.scripts[what] = f end
function methods:CreateTexture() return CreateFrame("Texture") end
methods.CreateFontString = methods.CreateTexture
function methods:Show() self.shown = true end
function methods:Hide() if self.shown then self.shown = false if self.scripts.OnHide then self.scripts.OnHide(self) end end end
function methods:IsShown() return self.shown end
methods.IsVisible = methods.IsShown
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:SetText(text) self.text = text end
function methods:SetTexture(texture) self.texture = texture end
function methods:SetVertexColor(...) self.color = { ... } end
function methods:SetDesaturated(on) self.gray = on end
function methods:GetID() return self.id end
function methods:GetParent() return self.parent end
UIParent = CreateFrame("Frame")
GameTooltip = CreateFrame("Frame") GameTooltip.shown = false
function GameTooltip:SetOwner(owner) self.owner, self.lines, self.what = owner, {}, nil end
function GameTooltip:GetOwner() return self.owner end
function GameTooltip:AddLine(text) table.insert(self.lines, text) end
function GameTooltip:SetHyperlink(link) self.what = link end
function GameTooltip:SetBagItem(bag, slot) self.what = "bag " .. bag .. " " .. slot end
function GameTooltip:SetInventoryItem(_, slot) self.what = "worn " .. slot end
UISpecialFrames, StaticPopupDialogs, SlashCmdList, NUM_BAG_SLOTS = {}, {}, {}, 4
tinsert, format, ACCEPT, CANCEL, ERR_NOT_IN_COMBAT = table.insert, string.format, "Accept", "Cancel", "You can't do that while in combat"
function wipe(t) for k in pairs(t) do t[k] = nil end end
function PlaySound() end
function GetTime() return MOCK.now end
function hooksecurefunc(name, f) local old = _G[name] _G[name] = function(...) old(...) f(...) end end
function StaticPopup_Show(which, what) MOCK.popup = { which = which, text = what } return MOCK.popup end
function StaticPopup_Hide() MOCK.popup = nil end
function IsModifiedClick() return MOCK.modified end
function HandleModifiedItemClick(link) MOCK.linked = link return true end
function UnitAffectingCombat() return MOCK.combat end
function UnitChannelInfo() end
function UnitCastingInfo() if MOCK.cast then return "Orb", "", "", "", MOCK.cast * 1000, MOCK.cast * 1000 + 2000 end end
function GetItemIcon(what) return "icon " .. tostring(what):match("%d+") end
function GetItemInfo(id) return "Orb " .. id, "orb link " .. id end
function GetItemSpell(id) return "Orb " .. id end
function GetWildforgedColor() return 0.1, 0.8, 0.2 end

-- pieces: { name, rarity, lock, mods = { { prefix, name, text } } } ; orbs: a number, how many in stock
local function At(bag, slot) if bag then return MOCK.bags[bag] and MOCK.bags[bag][slot] end return MOCK.worn[slot] end
MOCK.At = At
function GetContainerNumSlots(bag) return bag < 2 and 16 or 0 end
function GetContainerItemID(bag, slot) local at = At(bag, slot) return type(at) == "number" and at or at and 300000 end
local function Link(at) return type(at) == "table" and ("|cff00ff00|Hitem:300000:%s|h[%s]|h|r"):format(at.name, at.name) or at and "orb link " .. at end
function GetContainerItemLink(bag, slot) return Link(At(bag, slot)) end
function GetInventoryItemLink(_, slot) return Link(At(nil, slot)) end
function GetItemCount(id) return MOCK.stock[id] or 0 end
function CenturionWildforge_Read(bag, slot)
    local at = At(bag, slot)
    if type(at) ~= "table" or at.plain then return end
    local out = { at.rarity, 60, at.lock }
    local n = 3
    for _, mod in ipairs(at.mods) do out[n + 1], out[n + 2], out[n + 3] = mod[1], mod[2], mod[3] n = n + 3 end
    return unpack(out, 1, n)
end
function CenturionWildforge_Why(bag, slot, orb)
    local at = At(bag, slot)
    if at.lock then return "locked" end
    if at.no and at.no[orb] then return at.no[orb] end
end
function SpellIsTargeting() return MOCK.aiming ~= nil end
function SpellStopTargeting() MOCK.aiming = nil end
function CursorHasItem() return MOCK.cursor ~= nil end
function GetCursorInfo() return MOCK.cursor and "item" end
function ClearCursor() MOCK.cursor = nil end
function PickupContainerItem(bag, slot) MOCK.cursor = At(bag, slot) end
function PickupInventoryItem(slot) MOCK.cursor = At(nil, slot) end
local function On(bag, slot)
    table.insert(MOCK.used, { orb = MOCK.aiming, bag = bag, slot = slot })
    MOCK.aiming, MOCK.cast = nil, MOCK.now
end
function UseContainerItem(bag, slot)
    if MOCK.aiming then return On(bag, slot) end
    local at = At(bag, slot)
    MOCK.plainUse = at
    if type(at) == "number" and at >= 305900 and not MOCK.cannot then MOCK.aiming = at end
end
function UseInventoryItem(slot) if MOCK.aiming then return On(nil, slot) end end
function ContainerFrameItemButton_OnClick(self, button) MOCK.stockClick = button if button == "RightButton" then UseContainerItem(self:GetParent():GetID(), self:GetID()) end end
"""

TESTS = r"""
local function eq(a, b, what) if a ~= b then error((what or "") .. ": " .. tostring(a) .. " is not " .. tostring(b), 2) end end
local function P(name) return { true, name, "+1% " .. name } end
local function S(name) return { false, name, "+9 " .. name } end
local ALT, CHAOS, SCOUR, VAAL, MIRROR = 305909, 305913, 305916, 305917, 305918
local sword = { name = "Swift Sword of the Bear", rarity = 2, mods = { P("Swift"), P("Keen"), S("Bear") }, no = { [ALT] = "only green" } }
local helm = { name = "Helm", rarity = 0, mods = {} }
local ring = { name = "Ring of the Owl", rarity = 3, mods = { S("Owl") } }
MOCK.bags[0] = { sword, CHAOS, { name = "Junk", plain = true, mods = {} }, ALT, VAAL, MIRROR, SCOUR }
MOCK.bags[1] = {}
MOCK.worn[1], MOCK.worn[11] = helm, ring
MOCK.stock = { [CHAOS] = 7, [ALT] = 1, [VAAL] = 1, [MIRROR] = 1, [SCOUR] = 2 }
local bags = { [0] = { id = 0 }, { id = 1 } }
local function BagButton(bag, slot) return { GetParent = function() return { GetID = function() return bag end } end, GetID = function() return slot end } end
local function Right(bag, slot) MOCK.stockClick = nil ContainerFrameItemButton_OnClick(BagButton(bag, slot), "RightButton") return MOCK.stockClick end

-- a right click in the bags: an orb opens it, unless a merchant is there; other things stay as they are
eq(CenturionWildforgeFrame, nil)
eq(Right(0, 1), "RightButton", "a piece is put on while the window is closed")
MerchantFrame = CreateFrame("Frame")
eq(Right(0, 2), "RightButton", "sold at the merchant") MOCK.aiming = nil
MerchantFrame:Hide()
eq(Right(0, 2), nil) eq(MOCK.aiming, nil)
local window = CenturionWildforgeFrame
assert(window:IsShown())
eq(UISpecialFrames[1], "CenturionWildforgeFrame")
local function Orb(id) for _, button in ipairs(window.orbs) do if button.id == id then return button end end error("no place for " .. id) end
local function Click(button) button.scripts.OnClick(button) end
local function Tick(seconds) MOCK.now = MOCK.now + (seconds or 0.1) window.scripts.OnUpdate(window, seconds or 0.1) end
local function Event(...) EVENTS.scripts.OnEvent(EVENTS, ...) end
local function Lit(side) local n = 0 for _, row in ipairs(side) do if row.flash then n = n + 1 end end return n end

-- every orb has its one place
local places = {}
for _, button in ipairs(window.orbs) do assert(not places[button.id]) places[button.id] = true end
for id = 305900, 305918 do assert(places[id], id) end
eq(#window.orbs, 19)

-- worn first, then the bags; nothing that is not Wildforged
eq(window.cells[1].piece.slot, 1) eq(window.cells[2].piece.slot, 11) eq(window.cells[3].piece.bag, 0) eq(window.cells[4].shown, false)
eq(window.cells[1].worn.shown, true) eq(window.cells[3].worn.shown, false)
eq(window.card.shown, false) eq(window.empty.shown, true)
eq(Orb(CHAOS).count.text, 7) eq(Orb(305907).count.text, "") eq(Orb(305907).icon.gray, true) eq(Orb(CHAOS).icon.gray, false)
Click(Orb(CHAOS)) eq(#MOCK.used, 0) assert(window.result.text:find("Choose an item"))

-- the card
eq(Right(0, 1), nil, "a right click puts a piece in while the window is open")
eq(window.name.text, "Swift Sword of the Bear") eq(window.kind.text, "Blue, item level 60")
eq(window.prefixes.title.text, "Prefixes  2 / 2") eq(window.suffixes.title.text, "Suffixes  1 / 2")
eq(window.prefixes[2].name.text, "Keen") eq(window.suffixes[1].text.text, "+9 Bear") eq(window.suffixes[2].name.text, "empty")
eq(window.suffixes[3].shown, false) eq(window.plain.shown, false) eq(window.lock.text, "") eq(Lit(window.prefixes), 0)
eq(window.cells[3].chosen.shown, true) eq(window.cells[1].chosen.shown, false)

-- why not
Orb(ALT).scripts.OnEnter(Orb(ALT)) eq(GameTooltip.what, "item:" .. ALT) eq(GameTooltip.lines[1], "only green")
Click(Orb(ALT)) eq(window.result.text, "only green") eq(#MOCK.used, 0)
Click(Orb(305907)) eq(window.result.text, "You have none of those.")
MOCK.combat = true Click(Orb(CHAOS)) eq(window.result.text, ERR_NOT_IN_COMBAT) MOCK.combat = nil
MOCK.cannot = true Click(Orb(CHAOS)) eq(#MOCK.used, 0) Tick() MOCK.cannot = nil

-- a Chaos Orb on it: on the right thing, once, and what changed lights up when the realm has answered
Click(Orb(CHAOS)) eq(#MOCK.used, 1) eq(MOCK.used[1].orb, CHAOS) eq(MOCK.used[1].bag, 0) eq(MOCK.used[1].slot, 1)
Tick() eq(window.bar.shown, true)
Click(Orb(CHAOS)) Click(window.cells[1]) eq(#MOCK.used, 1, "not twice") eq(window.name.text, sword.name, "nor another piece meanwhile")
MOCK.cast = nil MOCK.stock[CHAOS] = 6 Tick() eq(window.name.text, "Swift Sword of the Bear", "spent, but not changed yet")
sword.name, sword.mods = "Swift Heavy Sword of the Wolf", { P("Swift"), P("Heavy"), S("Wolf") }
Event("BAG_UPDATE", 0) Tick()
eq(window.name.text, "Swift Heavy Sword of the Wolf") eq(Orb(CHAOS).count.text, 6) eq(window.bar.shown, false)
eq(window.prefixes[1].flash, nil) assert(window.prefixes[2].flash and window.suffixes[1].flash) assert(window.result.text:find("It was .*Swift Sword of the Bear"))
Tick(3) eq(Lit(window.prefixes), 0)

-- interrupted, or no answer at all
Click(Orb(CHAOS)) Tick() MOCK.cast = nil Event("UNIT_SPELLCAST_INTERRUPTED", "player", "Something else") Tick() Event("UNIT_SPELLCAST_INTERRUPTED", "player", "Orb " .. CHAOS)
eq(window.result.text, "Interrupted.") Click(Orb(CHAOS)) eq(#MOCK.used, 3) MOCK.cast = nil Tick(6) Click(Orb(CHAOS)) eq(#MOCK.used, 4, "it does not wait for ever") MOCK.cast = nil Tick(6)

-- worn gear; a white one
Click(window.cells[1]) eq(window.plain.shown, true) eq(window.kind.text, "White, item level 60, worn") eq(window.prefixes[1].shown, false)
Click(window.cells[2]) Click(Orb(CHAOS)) eq(MOCK.used[5].bag, nil) eq(MOCK.used[5].slot, 11)
MOCK.cast = nil ring.name = "Ring of the Fox" ring.mods = { S("Fox") } Event("UNIT_INVENTORY_CHANGED", "player") Tick() eq(window.name.text, "Ring of the Fox")

-- taken off: it stays the chosen one
MOCK.worn[11], MOCK.bags[1][5] = nil, ring Event("BAG_UPDATE", 1) Tick() eq(window.name.text, "Ring of the Fox") eq(window.kind.text, "Purple, item level 60")

-- asked first: Scouring from purple up, Vaal and the Mirror always
Click(Orb(SCOUR)) eq(#MOCK.used, 5) assert(MOCK.popup.text:find("make it white")) MOCK.popup = nil
Click(Orb(MIRROR)) assert(MOCK.popup.text:find("copy")) eq(#MOCK.used, 5)
StaticPopupDialogs.CENTURION_WILDFORGE.OnAccept(MOCK.popup, MOCK.popup.data) eq(MOCK.used[6].orb, MIRROR) eq(MOCK.used[6].bag, 1) eq(MOCK.used[6].slot, 5)
MOCK.cast = nil MOCK.stock[MIRROR] = 0 Tick() assert(window.result.text:find("copy"))
Click(Orb(VAAL)) assert(MOCK.popup.text:find("Corrupt")) StaticPopupDialogs.CENTURION_WILDFORGE.OnAccept(MOCK.popup, MOCK.popup.data)
MOCK.cast = nil ring.lock = "Corrupted" MOCK.stock[VAAL] = 0 Tick()
eq(window.result.text, "Corrupted. It stayed as it was.") eq(window.lock.text, "Corrupted: nothing can change it") eq(Orb(CHAOS).why, "locked")
Click(window.cells[2]) eq(window.name.text, sword.name) Click(Orb(SCOUR)) eq(MOCK.used[8].orb, SCOUR, "a blue one is not asked about") MOCK.cast = nil Tick(6)

-- dropped in, from the bags and from the body; something else
PickupContainerItem(1, 5) window.scripts.OnReceiveDrag(window) eq(window.name.text, "Ring of the Fox") eq(MOCK.cursor, nil)
PickupInventoryItem(1) window.scripts.OnMouseUp(window) eq(window.name.text, "Helm")
PickupContainerItem(0, 3) window.scripts.OnReceiveDrag(window) assert(window.result.text:find("Only Wildforged")) eq(window.name.text, "Helm")

-- sold: nothing chosen; many pieces: rows to turn
MOCK.worn[1] = nil Event("UNIT_INVENTORY_CHANGED", "player") Tick() eq(window.card.shown, false) eq(window.empty.shown, true)
for i = 1, 16 do MOCK.bags[1][i] = { name = "Belt " .. i, rarity = 1, mods = {} } MOCK.bags[0][i] = { name = "Boots " .. i, rarity = 1, mods = {} } end
for i = 2, 9 do MOCK.worn[i] = { name = "Cloak " .. i, rarity = 1, mods = {} } end
Event("BAG_UPDATE", 1) Tick() eq(window.up.shown, true) eq(window.up.enabled, false) eq(window.down.enabled, true)
for i = 1, 5 do window.down.scripts.OnClick(window.down) end eq(window.down.enabled, false) eq(window.up.enabled, true)
eq(window.cells[1].piece.link:match("%[(.-)%]"), "Boots 1") eq(window.cells[32].piece.link:match("%[(.-)%]"), "Belt 16")

-- closed: by the command, and on the way to another map
SlashCmdList.CENTURIONWILDFORGE() assert(not window:IsShown()) SlashCmdList.CENTURIONWILDFORGE() assert(window:IsShown())
Event("PLAYER_LEAVING_WORLD") assert(not window:IsShown()) Event("BAG_UPDATE", 0)
"""

module = Path(sys.argv[1]) / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionWildforge.lua"
lua = LuaRuntime()
lua.execute(MOCK)
lua.execute('local make = CreateFrame function CreateFrame(kind, name, parent) local f = make(kind, name, parent) '
            'if kind == "Frame" and not name and not parent then EVENTS = f end return f end')
lua.execute(module.read_text(encoding="utf-8"), name="@CenturionWildforge.lua")
lua.execute("local events = EVENTS local make = CreateFrame function CreateFrame(...) local f = make(...) EVENTS = events return f end")
lua.execute(TESTS, name="@tests")
print("OK")
