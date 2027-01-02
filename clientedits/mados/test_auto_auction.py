"""Run with python test_auto_auction.py <Mados source root, or a CENTURION_AutoAuction.lua>.

Auto Auction without a client: loads the module into Lua 5.1 (lupa) beside a mock auction house
that answers the way the realm does (a round trip, a server tick, deposits charged in one go once
the posts go quiet, searches 300 ms apart) and checks

  * a full bag goes up quickly, every lot once and at the right price, by deposit and undercutting,
  * lots the server or the client refuses are skipped without holding the others up,
  * a run stops when the gold for deposits is gone, and never because a deposit was overestimated,
  * Stop and closing the auction house count the posts that were already sent,
  * never more posts on their way or in one second than the realm is happy with.

Add --time-only to print how long each run takes and check nothing (for comparing two versions).
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MODULE = "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CENTURION_AutoAuction.lua"

MOCK = r"""
local noop = function() end
local meta = { __index = function(self, key)
    if type(key) == "string" and string.find(key, "^[A-Z]") then return noop end
end }
DRIVER = nil
function CreateFrame(kind, name, parent, template)
    local f = setmetatable({ scripts = {} }, meta)
    f.SetScript = function(self, event, fn) self.scripts[event] = fn end
    f.CreateFontString = function() return CreateFrame() end
    f.SetText = function(self, text) self.text = text end
    f.GetText = function(self) return self.text end
    f.HasFocus = function() return false end
    f.NumLines = function() return 1 end
    f.SetBagItem = function(self, bag, slot)
        TIP.text = BAGS[bag][slot].bound and ITEM_SOULBOUND or "a sword"
    end
    if name == "CenturionAutoAuctionDriver" then DRIVER = f end
    if name then _G[name] = f end
    return f
end
TIP = { GetText = function(self) return self.text end }
CenturionAutoAuctionScanTipTextLeft1 = TIP
UIParent, GameFontHighlightSmall = {}, {}
CHAT = {}
DEFAULT_CHAT_FRAME = { AddMessage = function(self, text) table.insert(CHAT, text) end }
SlashCmdList, ITEM_QUALITY_COLORS = {}, {}
ITEM_SOULBOUND, ITEM_BIND_ON_PICKUP, ITEM_CONJURED, ITEM_BIND_QUEST = "Soulbound", "Binds when picked up", "Conjured Item", "Quest Item"
NUM_BAG_SLOTS = 4
function UnitName() return "Me" end

-- the realm
NOW, LATENCY, SERVER_TICK, SEARCH_DELAY = 0, 0.08, 0.05, 0.3
function GetTime() return NOW end
function Reset(money, realDeposit)
    BAGS, QUEUE, AUCTIONS, SENT, MARKET = {}, {}, {}, {}, {}
    for bag = 0, NUM_BAG_SLOTS do BAGS[bag] = {} end
    SERVER_MONEY, MONEY, PENDING, PENDING_AT = money, money, 0, 0
    REAL_DEPOSIT = realDeposit or 1
    CURSOR, SELL, QUERY_READY, QUERY_OUT, LIST = nil, nil, 0, false, {}
    PEAK, SEARCHES, PICKUPS = 0, 0, 0
    CHAT = {}
end
-- what: refused = the server says no, damaged = the client will not take it, bound = soulbound
function Put(bag, slot, id, name, deposit, what)
    BAGS[bag][slot] = { id = id, name = name, deposit = deposit, [what or "fine"] = true }
end
local function Later(delay, fn) table.insert(QUEUE, { at = NOW + delay, fn = fn }) end
local function NextTick(at) return math.ceil(at / SERVER_TICK) * SERVER_TICK end

function GetContainerNumSlots() return 36 end
function GetContainerItemInfo(bag, slot)
    local item = BAGS[bag][slot]
    if item then return "art", 1, (item == CURSOR or item == SELL) and 1 or nil end
end
function GetContainerItemLink(bag, slot)
    local item = BAGS[bag][slot]
    return item and ("|cff0070dd|Hitem:" .. item.id .. ":0|h[" .. item.name .. "]|h|r")
end
function GetItemInfo(link)
    return "Plain " .. string.match(link, "item:(%d+)"), link, 3, 20, 20, "Weapon", "Sword", 1, "INVTYPE_WEAPON"
end
function PickupContainerItem(bag, slot)
    PICKUPS = PICKUPS + 1
    CURSOR = BAGS[bag][slot]
end
function GetCursorInfo() return CURSOR and "item" end
function ClearCursor() CURSOR = nil end
function ClickAuctionSellItemButton()
    if CURSOR and CURSOR.damaged then return end
    CURSOR, SELL = SELL, CURSOR
end
function GetAuctionSellItemInfo()
    if SELL then return SELL.name, "art", 1 end
end
function CalculateAuctionDeposit() return SELL and SELL.deposit or 0 end
function GetMoney() return MONEY end

function StartAuction(bid, buyout, duration, count, stacks)
    local item = SELL
    SELL = nil
    item.onWay = true
    table.insert(SENT, NOW)
    local out = 0
    for bag = 0, NUM_BAG_SLOTS do
        for _, other in pairs(BAGS[bag]) do if other.onWay then out = out + 1 end end
    end
    PEAK = math.max(PEAK, out)

    Later(NextTick(NOW + LATENCY / 2) - NOW, function()
        local real = math.floor(item.deposit * REAL_DEPOSIT)
        if item.refused or SERVER_MONEY < PENDING + real then
            Later(LATENCY / 2, function() item.onWay = nil end)
            return
        end
        PENDING, PENDING_AT = PENDING + real, NOW
        assert(not item.sold, "the same lot was sold twice")
        item.sold = true
        table.insert(AUCTIONS, { id = item.id, name = item.name, bid = bid, buyout = buyout, duration = duration })
        Later(LATENCY / 2, function()
            for bag = 0, NUM_BAG_SLOTS do
                for slot, other in pairs(BAGS[bag]) do if other == item then BAGS[bag][slot] = nil end end
            end
        end)
    end)
end

function SortAuctionClearSort() end
function CanSendAuctionQuery() return not QUERY_OUT and NOW >= QUERY_READY end
function QueryAuctionItems(name)
    assert(CanSendAuctionQuery(), "searched too early")
    QUERY_OUT, SEARCHES = true, SEARCHES + 1
    Later(NextTick(NOW + LATENCY / 2) - NOW + LATENCY / 2, function()
        QUERY_OUT, QUERY_READY = false, NOW + SEARCH_DELAY
        LIST = MARKET[name] or {}
        DRIVER.scripts.OnEvent(DRIVER, "AUCTION_ITEM_LIST_UPDATE")
    end)
end
function GetNumAuctionItems() return #LIST, #LIST end
function GetAuctionItemInfo(kind, i)
    local row = LIST[i]
    return row.name, "art", 1, 3, 1, 20, 1, 1, row.buyout, 0, nil, row.owner
end

function Advance(seconds)
    local stop = NOW + seconds
    while NOW < stop do
        NOW = NOW + 1 / 60
        local due = {}
        for i = #QUEUE, 1, -1 do
            if QUEUE[i].at <= NOW then table.insert(due, 1, table.remove(QUEUE, i)) end
        end
        for _, event in ipairs(due) do event.fn() end
        if PENDING > 0 and NOW - PENDING_AT > 0.5 then
            SERVER_MONEY = SERVER_MONEY - PENDING
            PENDING = 0
            MONEY = SERVER_MONEY
        end
        DRIVER.scripts.OnUpdate(DRIVER, 1 / 60)
    end
end
function Event(name, arg) DRIVER.scripts.OnEvent(DRIVER, name, arg) end
function Slash(text) SlashCmdList["CENTURIONAUTOAUCTION"](text) end
function LastChat() return CHAT[#CHAT] or "" end
function Finished() return string.find(LastChat(), "Posted %d+ auction") ~= nil end
function RunOut(limit)
    local start = NOW
    while not Finished() and NOW - start < limit do Advance(1 / 60) end
    return NOW - start
end
function PeakPerSecond()
    local peak = 0
    for i = 1, #SENT do
        local n = 0
        for j = i, #SENT do if SENT[j] - SENT[i] < 1 then n = n + 1 end end
        peak = math.max(peak, n)
    end
    return peak
end
function FillBags(count, what)
    local slot = 0
    for bag = 0, NUM_BAG_SLOTS do
        for s = 1, 36 do
            if slot < count then
                slot = slot + 1
                Put(bag, s, 1000 + slot, "Sword " .. slot .. " of the Monkey", 1000, what)
            end
        end
    end
end
"""


def boot(source):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    lua.globals().Reset(0)
    lua.execute(source)
    lua.execute('Event("VARIABLES_LOADED"); Event("PLAYER_LOGIN"); Event("AUCTION_HOUSE_SHOW")')
    return lua


def main():
    target = Path(sys.argv[1])
    source = (target if target.suffix == ".lua" else target / MODULE).read_text(encoding="utf-8")
    time_only = "--time-only" in sys.argv
    failures = []

    def check(ok, what):
        if time_only:
            return
        print(("ok    " if ok else "FAIL  ") + what)
        if not ok:
            failures.append(what)

    def run(setup, command="sell", limit=400):
        lua = boot(source)
        lua.execute(setup)
        lua.globals().Slash(command)
        return lua, lua.globals().RunOut(limit)

    # a full bag by deposit
    lua, took = run("Reset(100000000); FillBags(80)")
    g = lua.globals()
    print(f"80 items by deposit:       {took:6.1f} s")
    check(len(g.AUCTIONS) == 80 and "Posted 80 auctions" in g.LastChat(), "all 80 went up, and the count says so")
    check(all(a.buyout == 10000 and a.bid == 5000 for a in g.AUCTIONS.values()), "priced at 10x and 5x the deposit")
    check(took < 8, "a full bag takes less than 8 s")
    check(g.PEAK <= 10 and g.PeakPerSecond() <= 21, f"{g.PEAK} on their way at once, {g.PeakPerSecond()} in a second")

    # a full bag, undercutting
    lua, took = run("""Reset(100000000); FillBags(80); Slash("undercut on")
        for i = 1, 80 do local n = "Sword " .. i .. " of the Monkey"
            MARKET[n] = { { name = n, buyout = 50000 + i, owner = "Them" }, { name = n, buyout = 20000, owner = "Me" },
                { name = n .. "s", buyout = 15000, owner = "Them" } } end
        MARKET["Sword 7 of the Monkey"] = {}""")
    g = lua.globals()
    print(f"80 items undercutting:     {took:6.1f} s")
    right = all(a.buyout == (10000 if a.id == 1007 else 50000 + a.id - 1000 - 1) for a in g.AUCTIONS.values())
    check(len(g.AUCTIONS) == 80 and right, "each one copper under the cheapest rival, by deposit without one")
    check(g.SEARCHES == 80 and took < 45, "one search each, and posting adds nothing to the searching")

    # stacks of one thing need one search
    lua, took = run("""Reset(100000000); Slash("undercut on")
        for s = 1, 20 do Put(0, s, 77, "Same Sword", 1000) end
        MARKET["Same Sword"] = { { name = "Same Sword", buyout = 30000, owner = "Them" } }""")
    g = lua.globals()
    print(f"20 of one item, undercut:  {took:6.1f} s")
    check(len(g.AUCTIONS) == 20 and g.SEARCHES == 1, "twenty of one item, one search")

    # refusals
    lua, took = run("""Reset(100000000); FillBags(30)
        BAGS[0][3].refused, BAGS[0][9].refused, BAGS[0][15].damaged, BAGS[0][20].bound = true, true, true, true""")
    g = lua.globals()
    print(f"30 items, 4 unsellable:    {took:6.1f} s")
    check(len(g.AUCTIONS) == 26 and "Posted 26 auctions, skipped 4 items" in g.LastChat(), "the other 26 go up, 4 skipped")
    check(took < 4, "a refusal does not hold the run up")

    lua, took = run("Reset(100000000); FillBags(30, 'refused')")
    g = lua.globals()
    print(f"30 items, all refused:     {took:6.1f} s")
    check("listings in a row were refused" in g.LastChat() or "in a row were refused" in "".join(g.CHAT.values()),
          "a run where nothing lands gives up")
    check(len(g.AUCTIONS) == 0 and took < 15, "nothing posted, nothing claimed")

    # gold
    lua, took = run("Reset(10500); FillBags(30)")
    g = lua.globals()
    print(f"gold for 10 of 30:         {took:6.1f} s")
    check(len(g.AUCTIONS) == 10 and "Out of gold" in "".join(g.CHAT.values()) and "Posted 10 auctions" in g.LastChat(),
          "posts the ten it can pay for, then says why it stopped")
    check(g.PICKUPS <= 14, "and does not fidget with the next item while it waits")
    lua, took = run("Reset(10500, 0.1); FillBags(30)")
    g = lua.globals()
    print(f"deposits a tenth as big:   {took:6.1f} s")
    check(len(g.AUCTIONS) == 30, "a realm that charges less than the client thinks still gets all 30")

    # ending early
    for what, action in (("Stop", 'Slash("stop")'), ("closing the auction house", 'Event("AUCTION_HOUSE_CLOSED")')):
        lua = boot(source)
        lua.execute('Reset(100000000); FillBags(80); Slash("sell"); Advance(1); ' + action)
        lua.globals().RunOut(10)
        g = lua.globals()
        n = len(g.AUCTIONS)
        g.Advance(3)
        check(0 < n < 80 and len(g.AUCTIONS) == n and f"Posted {n} auctions" in g.LastChat(),
              f"{what} ends the run, and every post sent is counted ({n})")
        if what == "Stop":
            lua.execute('Slash("sell")')
            g.Advance(0.5)
            g.RunOut(60)
            check(len(g.AUCTIONS) == 80, "and a second run sells the rest")

    if failures:
        sys.exit(f"{len(failures)} failed")
    if not time_only:
        print("all passed")


main()
