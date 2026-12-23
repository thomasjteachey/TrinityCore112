"""Run with python test_combined_bags.py <Mados source root>.

Loads CenturionCombinedBagsArt.lua and CenturionCombinedBags.lua under Lua 5.1
(lupa) with a small mocked 3.3.5 API and a simulated bag server (swap, stack
merge and special-bag rules as TrinityCore's Player::SwapItem applies them,
items locked until the round trip ends). Checks the frame layout against
Forever's numbers, the bag-function routing, and that Clean Up merges stacks,
puts every item where the sort says and never loses or duplicates one.
No running client or realm required.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r'''
MOCK = { frames = {}, sounds = {}, now = 0 }
local Object = {}
local function noop() end
Object.__index = function(t, k)
    local v = rawget(Object, k)
    if v ~= nil then return v end
    if type(k) == "string" and k:match("^%u") then return noop end  -- unmodelled API methods
    return nil
end
local function New(kind, name, parent)
    local o = setmetatable({ kind = kind, name = name, parent = parent, points = {}, scripts = {},
        shown = true, w = 0, h = 0, children = {}, id = 0, level = parent and (parent.level or 0) + 1 or 0,
        scale = 1, alpha = 1 }, Object)
    if parent then table.insert(parent.children, o) end
    if name then _G[name] = o end
    table.insert(MOCK.frames, o)
    return o
end
function Object:GetName() return self.name end
function Object:SetWidth(w) self.w = w end
function Object:SetHeight(h) self.h = h end
function Object:SetSize(w, h) self.w, self.h = w, h end
function Object:GetWidth() return self.w end
function Object:GetHeight() return self.h end
function Object:SetPoint(p, rel, rp, x, y)
    if type(rel) == "number" then rel, rp, x, y = nil, p, rel, rp end
    self.points[p] = { p, rel or self.parent, rp or p, x or 0, y or 0 }
    self.firstPoint = self.firstPoint or p
end
function Object:ClearAllPoints() self.points = {}; self.firstPoint = nil end
function Object:GetPoint(i)
    local pt = self.points[self.firstPoint]
    if pt then return pt[1], pt[2], pt[3], pt[4], pt[5] end
end
function Object:SetAllPoints(rel) self.points.ALL = { "ALL", rel or self.parent } end
function Object:Show()
    if not self.shown then
        self.shown = true
        if self.scripts.OnShow then self.scripts.OnShow(self) end
    end
end
function Object:Hide()
    if self.shown then
        self.shown = false
        if self.scripts.OnHide then self.scripts.OnHide(self) end
    end
end
function Object:IsShown() return self.shown end
function Object:IsVisible()
    local o = self
    while o do if not o.shown then return false end o = o.parent end
    return true
end
function Object:SetScript(k, f) self.scripts[k] = f end
function Object:GetScript(k) return self.scripts[k] end
function Object:HookScript(k, f)
    local old = self.scripts[k]
    self.scripts[k] = function(...) if old then old(...) end f(...) end
end
function Object:SetParent(p) self.parent = p end
function Object:GetParent() return self.parent end
function Object:SetID(id) self.id = id end
function Object:GetID() return self.id end
function Object:SetFrameLevel(l) self.level = l end
function Object:Raise() self.level = 50; MOCK.raised = (MOCK.raised or 0) + 1 end
function Object:GetFrameLevel() return self.level end
function Object:SetScale(s) self.scale = s end
function Object:GetScale() return self.scale end
function Object:GetEffectiveScale() return self.scale * (self.parent and self.parent:GetEffectiveScale() or 1) end
function Object:SetText(t) self.text = t end
function Object:GetText() return self.text or "" end
function Object:GetStringWidth() return #(tostring(self.text or "")) * 6 end
function Object:SetTexture(t, ...) self.texture = t end
function Object:SetTexCoord(...) self.coords = { ... } end
function Object:SetChecked(c) self.checked = c end
function Object:IsOwned() return false end
function Object:RegisterEvent(e) self.events = self.events or {}; self.events[e] = true end
function Object:UnregisterEvent(e) if self.events then self.events[e] = nil end end
function Object:CreateTexture(name) return New("Texture", name, self) end
function Object:CreateFontString(name) return New("FontString", name, self) end
for _, k in ipairs({ "Normal", "Pushed", "Disabled", "Highlight" }) do
    local field = "tex" .. k
    Object["Set" .. k .. "Texture"] = function(self, t) self[field] = self[field] or New("Texture", nil, self) end
    Object["Get" .. k .. "Texture"] = function(self) return self[field] end
end

function CreateFrame(kind, name, parent, template)
    local f = New(kind, name, parent)
    if template == "ContainerFrameItemButtonTemplate" then
        for _, child in ipairs({ "IconTexture", "IconQuestTexture", "Cooldown", "Count" }) do
            New("Texture", name .. child, f)
        end
        f.w, f.h = 37, 37
    elseif template == "SmallMoneyFrameTemplate" then
        f.h = 13
    end
    return f
end

UIParent = New("Frame", "UIParent"); UIParent.w, UIParent.h = 1920, 1080
GameTooltip = New("GameTooltip", "GameTooltip")
function GameTooltip:GetOwner() return nil end
UISpecialFrames = {}
NUM_BAG_FRAMES, NUM_CONTAINER_FRAMES, NUM_BANKBAGSLOTS = 4, 13, 7
CONTAINER_OFFSET_X, CONTAINER_OFFSET_Y, CONTAINER_SPACING = 0, 70, 0
NORMAL_FONT_COLOR, HIGHLIGHT_FONT_COLOR = { r = 1, g = 0.82, b = 0 }, { r = 1, g = 1, b = 1 }
NORMAL_FONT_COLOR_CODE, FONT_COLOR_CODE_CLOSE = "|cffffd200", "|r"
ITEM_QUALITY_COLORS = { [0] = { r = .6, g = .6, b = .6 }, { r = 1, g = 1, b = 1 }, { r = 0, g = 1, b = 0 }, { r = 0, g = .4, b = 1 }, { r = .6, g = 0, b = 1 } }
TEXTURE_ITEM_QUEST_BANG, TEXTURE_ITEM_QUEST_BORDER = "bang", "border"
SEARCH, BACKPACK_TOOLTIP = "Search", "Backpack"
GameFontHighlightSmall = {}
strlower, strfind, strmatch, format, tinsert = string.lower, string.find, string.match, string.format, table.insert
bit = { band = function(a, b)
    local r, p = 0, 1
    while a > 0 and b > 0 do
        if a % 2 == 1 and b % 2 == 1 then r = r + p end
        a, b, p = math.floor(a / 2), math.floor(b / 2), p * 2
    end
    return r
end }
function hooksecurefunc(name, f)
    local old = _G[name]
    _G[name] = function(...) local r = { old(...) } f(...) return unpack(r) end
end
function PlaySound(s) table.insert(MOCK.sounds, s) end
function PlaySoundFile(s) table.insert(MOCK.sounds, s) end
function SetPortraitToTexture(t, p) t.texture = p end
function MoneyFrame_SetType() end
function MoneyFrame_UpdateMoney() end
function UIDropDownMenu_Initialize(f, init) f.init = init end
function UIDropDownMenu_CreateInfo() return {} end
function UIDropDownMenu_AddButton(info, level) table.insert(MOCK.menu, { info = info, level = level or 1 }) end
function ToggleDropDownMenu(level, value, menu) MOCK.menu = {}; UIDROPDOWNMENU_MENU_VALUE = value; menu.init(menu, level) end
function CloseDropDownMenus() end
function GetBindingKey() return "B" end
function IsOptionFrameOpen() return false end
function CanOpenPanels() return true end
function UnitIsDead() return false end
function CursorHasItem() return MOCK.cursor ~= nil end
function ClearCursor() MOCK.cursor = nil end
function SetItemButtonCount(b, c) b.count = c end
function SetItemButtonDesaturated(b, d) b.desaturated = d end
function ContainerFrame_UpdateCooldown() end
function ContainerFrameItemButton_OnEnter() end
function GetBackpackCurrencyInfo(i) return MOCK.tokens and MOCK.tokens[i] and unpack(MOCK.tokens[i]) end
function GetAuctionItemClasses() return "Weapon", "Armor", "Container", "Consumable", "Glyph", "Trade Goods", "Projectile", "Quiver", "Recipe", "Gem", "Miscellaneous", "Quest" end
function GetAuctionItemSubClasses(i) return "Sub A", "Sub B" end

-- The stock bag functions, recording what they were asked.
MOCK.calls = {}
for _, n in ipairs({ "ToggleBackpack", "ToggleBag", "OpenBag", "CloseBag", "OpenBackpack", "CloseBackpack", "IsBagOpen", "OpenAllBags" }) do
    _G[n] = function(...) table.insert(MOCK.calls, n) end
end
function ContainerFrame_GenerateFrame() end
function updateContainerFrameAnchors() end
ContainerFrame1 = New("Frame", "ContainerFrame1", UIParent); ContainerFrame1.bags = {}
MerchantFrame = New("Frame", "MerchantFrame", UIParent); MerchantFrame.shown = false
BankFrame = New("Frame", "BankFrame", UIParent); BankFrame.shown = false

-- ------------------------------------------------------------ bag server
-- MOCK.items[id] = { name, quality, level, class, subclass, maxStack, equipLoc, family, price }
-- MOCK.bags[bag] = { size, family, slots = { [slot] = { id, count, locked } } }
MOCK.items, MOCK.bags = {}, {}
local function Link(id) return "|Hitem:" .. id .. ":0:0:0:0:0:0:0|h[x]|h" end
local function Slot(bag, slot) local b = MOCK.bags[bag]; return b and b.slots[slot] end
function GetContainerNumSlots(bag) return MOCK.bags[bag] and MOCK.bags[bag].size or 0 end
function GetContainerNumFreeSlots(bag)
    local b = MOCK.bags[bag]; if not b then return 0, 0 end
    local free = 0; for s = 1, b.size do if not b.slots[s] then free = free + 1 end end
    return free, b.family
end
function GetContainerItemLink(bag, slot) local s = Slot(bag, slot); return s and Link(s.id) end
function GetContainerItemInfo(bag, slot)
    local s = Slot(bag, slot); if not s then return nil end
    return "Interface\\Icons\\" .. s.id, s.count, s.locked, MOCK.items[s.id][2], nil
end
function GetContainerItemQuestInfo() return nil end
function GetItemInfo(link)
    local id = tonumber(string.match(link, "item:(%d+)")); local i = MOCK.items[id]
    return i[1], link, i[2], i[3], 1, i[4], i[5], i[6], i[7], "", i[9] or 1
end
function GetItemFamily(link) return MOCK.items[tonumber(string.match(link, "item:(%d+)"))][8] or 0 end
local function Fits(id, bag) local f = MOCK.bags[bag].family; return f == 0 or bit.band(MOCK.items[id][8] or 0, f) ~= 0 end
function PickupContainerItem(bag, slot)
    local b = MOCK.bags[bag]; local s = b.slots[slot]
    if not MOCK.cursor then
        if s and not s.locked then MOCK.cursor = { bag = bag, slot = slot }; s.locked = true end
        return
    end
    local from = MOCK.cursor; MOCK.cursor = nil
    local src = MOCK.bags[from.bag].slots[from.slot]
    if from.bag == bag and from.slot == slot then src.locked = nil; return end
    if s and s.locked then src.locked = nil; return end
    MOCK.moves = (MOCK.moves or 0) + 1
    -- Player::SwapItem: same item and room -> merge (remainder stays), else swap.
    if s and s.id == src.id and s.count < MOCK.items[s.id][6] then
        local room = MOCK.items[s.id][6] - s.count
        local moved = math.min(room, src.count)
        s.count = s.count + moved; src.count = src.count - moved
        if src.count == 0 then MOCK.bags[from.bag].slots[from.slot] = nil end
        s.locked = true
        return
    end
    if not Fits(src.id, bag) or (s and not Fits(s.id, from.bag)) then
        src.locked = nil; MOCK.refused = (MOCK.refused or 0) + 1; return
    end
    b.slots[slot], MOCK.bags[from.bag].slots[from.slot] = src, s
    src.locked = true; if s then s.locked = true end
end
-- The server answers: every lock clears.
function MOCK.Answer()
    for _, b in pairs(MOCK.bags) do for _, s in pairs(b.slots) do s.locked = nil end end
end
function MOCK.Tick(dt)
    for _, f in ipairs(MOCK.frames) do
        if f.shown and f.scripts.OnUpdate then f.scripts.OnUpdate(f, dt) end
    end
end
'''

TEST = r'''
local frame = ContainerFrameCombinedBags
local function check(cond, msg) if not cond then error(msg, 2) end end

-- items: id -> { name, quality, level, class, subclass, maxStack, equipLoc, family, price }
MOCK.items = {
    [1] = { "Potion", 1, 10, "Consumable", "Sub A", 5, "", 0 },
    [2] = { "Sword", 3, 60, "Weapon", "Sub A", 1, "INVTYPE_WEAPON", 0 },
    [3] = { "Helm", 2, 50, "Armor", "Sub B", 1, "INVTYPE_HEAD", 0 },
    [4] = { "Cloth", 1, 20, "Trade Goods", "Sub A", 20, "", 0 },
    [5] = { "Grey Fang", 0, 5, "Miscellaneous", "Sub A", 10, "", 0, 3 },
    [6] = { "Soul Shard", 1, 1, "Miscellaneous", "Sub B", 1, "", 4 },
    [7] = { "Quest Doodad", 1, 1, "Quest", "Sub A", 1, "", 0 },
    [8] = { "Arrow", 1, 1, "Projectile", "Sub A", 200, "", 1 },
}
MOCK.bags = {
    [0] = { size = 16, family = 0, slots = {} },
    [1] = { size = 10, family = 0, slots = {} },
    [2] = { size = 12, family = 4, slots = {} },   -- soul bag
    [3] = { size = 14, family = 0, slots = {} },
    [4] = { size = 0, family = 0, slots = {} },    -- no bag
}
local start = {
    { 0, 1, 1, 2 }, { 0, 3, 4, 7 }, { 0, 5, 1, 3 }, { 0, 9, 6, 1 }, { 0, 16, 5, 4 },
    { 1, 2, 4, 12 }, { 1, 3, 2, 1 }, { 1, 7, 5, 9 }, { 1, 10, 6, 1 },
    { 3, 1, 3, 1 }, { 3, 4, 1, 4 }, { 3, 8, 7, 1 }, { 3, 14, 4, 20 }, { 3, 9, 8, 150 }, { 3, 10, 8, 120 },
}
for _, s in ipairs(start) do MOCK.bags[s[1]].slots[s[2]] = { id = s[3], count = s[4] } end
local function Totals()
    local t = {}
    for _, b in pairs(MOCK.bags) do for _, s in pairs(b.slots) do t[s.id] = (t[s.id] or 0) + s.count end end
    return t
end
local before = Totals()

-- Opening: B routes to the combined frame, not the stock frames.
MOCK.calls = {}
ToggleBackpack()
check(frame:IsShown(), "ToggleBackpack did not show the combined frame")
check(#MOCK.calls == 0, "combined mode still called a stock bag function: " .. tostring(MOCK.calls[1]))
check(IsBagOpen(0) and IsBagOpen(3), "IsBagOpen should report held bags open")
check(MOCK.raised == 1, "first open must raise the frame above the minimap buttons")

-- Forever's geometry: 430 wide; 52 slots -> 6 rows -> 6*37 + 5*5 + 75 + 13 + 12.
check(frame:GetWidth() == 430, "width " .. frame:GetWidth())
check(frame:GetHeight() == 6 * 37 + 5 * 5 + 75 + 13 + 12, "height " .. frame:GetHeight())
local first = ContainerFrameCombinedBagsItem1
check(first.bag == 3 and first:GetID() == 14, "first grid cell should be the last bag's last slot")
local p = first.points.BOTTOMRIGHT
check(p[2] == ContainerFrameCombinedBagsMoneyFrame and p[4] == 0 and p[5] == 4, "first cell anchor")
local last = ContainerFrameCombinedBagsItem52
check(last.bag == 0 and last:GetID() == 1, "last grid cell should be the backpack's first slot")
check(last.points.BOTTOMRIGHT[4] == -42 and last.points.BOTTOMRIGHT[5] == 4 + 5 * 42, "last cell anchor")
check(last:GetParent():GetID() == 0, "holder carries the bag ID")
check(ContainerFrameCombinedBagsItem53 == nil, "one button per slot")
check(ContainerFrameCombinedBagsItem11:GetParent():GetID() == 3, "bag 3 holder")
check(BagItemAutoSortButton.points.TOPRIGHT[4] == -9 and BagItemAutoSortButton.points.TOPRIGHT[5] == -34, "sort button anchor")
check(ContainerFrameCombinedBagsSearchBox.points.TOPLEFT[4] == 62, "search box anchor")

-- Second B closes; merchants reopen and only close what they opened.
ToggleBackpack()
check(not frame:IsShown(), "second ToggleBackpack should hide")
OpenBackpack(); check(frame:IsShown(), "OpenBackpack shows")
CloseBackpack(); check(not frame:IsShown(), "CloseBackpack closes what OpenBackpack opened")
ToggleBackpack(); OpenBackpack(); CloseBackpack()
check(frame:IsShown(), "CloseBackpack must leave bags the player opened")
ToggleBag(2); check(not frame:IsShown(), "a bag-bar bag toggles the combined frame")
OpenAllBags(); check(frame:IsShown(), "OpenAllBags opens"); OpenAllBags(); check(not frame:IsShown(), "OpenAllBags toggles")
OpenAllBags();

-- Search dims what does not match.
ContainerFrameCombinedBagsSearchBox:SetText("sword")
ContainerFrameCombinedBagsSearchBox.scripts.OnTextChanged(ContainerFrameCombinedBagsSearchBox)
local dim = 0
for i = 1, 52 do local b = _G["ContainerFrameCombinedBagsItem" .. i]; if b.searchOverlay.shown then dim = dim + 1 end end
check(dim == 14, "search should dim the 14 items that are not the sword (empty slots stay lit), got " .. dim)
ContainerFrameCombinedBagsSearchBox:SetText("")
ContainerFrameCombinedBagsSearchBox.scripts.OnTextChanged(ContainerFrameCombinedBagsSearchBox)

-- Menu: Sorting title, five bags, the mode switch.
ContainerFrameCombinedBagsPortraitButton.scripts.OnClick(ContainerFrameCombinedBagsPortraitButton)
check(MOCK.menu[1].info.text == "Sorting" and MOCK.menu[2].info.text == "Backpack", "menu head")
check(MOCK.menu[#MOCK.menu].info.text == "Convert to separate bags", "menu mode switch")
ToggleDropDownMenu(2, 3, ContainerFrameCombinedBagsMenu)
check(MOCK.menu[1].info.text == "Assign to Bag:", "bag submenu assign title")
-- Assign Equipment to bag 3.
MOCK.menu[2].info.func()
check(CENTURION_COMBINED_BAGS_CHAR.assign.equipment == 3, "assign equipment to bag 3")

-- Clean Up.
BagItemAutoSortButton.scripts.OnClick(BagItemAutoSortButton)
for i = 1, 400 do MOCK.Answer(); MOCK.Tick(0.1) end
local after = Totals()
for id, n in pairs(before) do check(after[id] == n, "item " .. id .. " count changed: " .. n .. " -> " .. tostring(after[id])) end
for id, n in pairs(after) do check(before[id] == n, "item " .. id .. " appeared") end
-- Stacks merged: at most one partial stack per item.
local partial = {}
for _, b in pairs(MOCK.bags) do for _, s in pairs(b.slots) do
    if s.count < MOCK.items[s.id][6] then partial[s.id] = (partial[s.id] or 0) + 1 end
end end
for id, n in pairs(partial) do check(n <= 1, "item " .. id .. " left " .. n .. " partial stacks") end
-- Soul shards in the soul bag, nothing else in it.
for slot, s in pairs(MOCK.bags[2].slots) do check(s.id == 6, "non-shard in the soul bag") end
check(MOCK.bags[2].slots[12] and MOCK.bags[2].slots[11], "both shards fill the soul bag from its last slot")
-- Equipment (assigned) fills bag 3 from its last slot: Sword then Helm.
check(MOCK.bags[3].slots[14].id == 2 and MOCK.bags[3].slots[13].id == 3, "assigned bag holds the gear first")
-- The rest go to the unassigned bags, last bag's last slot first, junk last.
local order = {}
for _, bag in ipairs({ 1, 0 }) do
    for slot = MOCK.bags[bag].size, 1, -1 do
        local s = MOCK.bags[bag].slots[slot]
        if s and not (bag == 3 and slot >= 13) then table.insert(order, s.id) end
    end
end
for slot = 1, 12 do check(not MOCK.bags[3].slots[slot], "unassigned item left in the assigned bag") end
local want = { 1, 1, 7, 4, 4, 8, 8, 5, 5 }   -- potions, quest, cloth, arrows, junk
check(#order == #want, "item count in general bags " .. #order)
for i, id in ipairs(want) do check(order[i] == id, "position " .. i .. ": want " .. id .. " got " .. tostring(order[i])) end
-- Everything is packed: no gap before the last item.
local gap, seen = false, 0
for _, bag in ipairs({ 1, 0 }) do
    for slot = MOCK.bags[bag].size, 1, -1 do
        local s = MOCK.bags[bag].slots[slot]
        if s then check(not gap, "gap inside the sorted run"); seen = seen + 1 elseif seen > 0 then gap = true end
    end
end
check(MOCK.cursor == nil, "cursor left holding an item")
check((MOCK.refused or 0) == 0, "server refused " .. tostring(MOCK.refused) .. " moves")
print("moves: " .. MOCK.moves)

-- Ignored bags are left alone.
CENTURION_COMBINED_BAGS_CHAR.ignore[1] = true
MOCK.bags[1].slots = { [1] = { id = 2, count = 1 }, [9] = { id = 1, count = 1 } }
local snapshot = {}
for s, v in pairs(MOCK.bags[1].slots) do snapshot[s] = v.id end
BagItemAutoSortButton.scripts.OnClick(BagItemAutoSortButton)
for i = 1, 200 do MOCK.Answer(); MOCK.Tick(0.1) end
for s, id in pairs(snapshot) do check(MOCK.bags[1].slots[s] and MOCK.bags[1].slots[s].id == id, "ignored bag changed") end

-- Separate mode: the stock functions come back.
ContainerFrameCombinedBagsPortraitButton.scripts.OnClick(ContainerFrameCombinedBagsPortraitButton)
MOCK.menu[#MOCK.menu].info.func()
check(CENTURION_COMBINED_BAGS.separate, "mode switch saved")
check(not frame:IsShown(), "combined frame hidden in separate mode")
MOCK.calls = {}
ToggleBackpack()
check(MOCK.calls[1] == "ToggleBackpack", "separate mode uses the stock ToggleBackpack")
print("combined bags: all checks passed")
'''


def main(root):
    modules = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"
    lua = LuaRuntime()
    lua.execute(MOCK)
    for name in ("CenturionCombinedBagsArt.lua", "CenturionCombinedBags.lua"):
        path = modules / name
        lua.execute(path.read_text(encoding="utf-8"), name="@" + name)
    lua.execute(TEST)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
