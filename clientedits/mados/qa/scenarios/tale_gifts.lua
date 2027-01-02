-- The odd things the tales leave behind. On the private test realm, with the rows of tools/tales/keepsakes.py in its world database:
--   tools/tanaris/realm/rts-qa.ps1 -Scenario ...\tale_gifts.lua -Drive ...\tale_gifts_drive.sh -Map 1 -Place '-7426.87,1005.31,1.13,2.97'
-- First every one of them: that it arrives with its name, icon and signature, and does something when it is used. Then how they are come by:
-- helping somebody, a letter, a fight won, and the purse for winning it again. TALE_GIFTS_PART = "things" or "tales" runs only that half,
-- TALE_GIFTS_ONLY = { mimic = true } only those things and the tales of that name.
local THINGS = {       -- tale, item, name, whether using it says anything
    { "rhymer", 306000, "The Unfinished Limerick", true },
    { "scorekeeper", 306001, "Page Four Hundred and Twelve", true },
    { "coward", 306002, "White Flag, Hardly Used", true },
    { "herald", 306003, "Herald's Speaking Horn", true },
    { "preacher", 306004, "Box of Scarlet Matches", true },
    { "collector", 306005, "Empty Hook", true },
    { "mimic", 306006, "Second-Hand Face", false },
    { "twins", 306007, "Half a Locket", true },
    { "deathless", 306008, "Return Ticket", true },
    { "duelist", 306009, "One White Glove", true },
    { "drunk", 306010, "Mug with a Hole in It", true },
    { "seer", 306011, "Cracked Scrying Bowl", true },
    { "cultist", 306012, "Unanswered Bell", true },
    { "sellsword", 306013, "Invoice, Unpaid", true },
    { "whisperer", 306014, "Whispering Shell", true },
    { "beastmaster", 306015, "Well-Chewed Stick", true },
    { "berserker", 306016, "Stone with One Word on It", true },
    { "friend", 306017, "Friendship Bracelet", true },
    { "duel", 306018, "The Last Word", true },
    { "laststand", 306019, "The Satchel", false },
    { "captive", 306020, "Short Length of Rope", true },
    { "deserter", 306021, "Marching Orders, Folded Small", true },
    { "blooddebt", 306022, "The Empty Stool", false },
    { "lastwords", 306023, "Coat Button", true },
    { "grave", 306024, "The Third Cup", true },
    { "stranger", 306025, "The Other Answer", true },
    { "traveller", 306026, "Bandage, Washed and Ironed", true },
    { "marked", 306027, "Two Branches", true },
    { "hunters", 306028, "An Extremely Good Drawing", true },
    { "homeward", 306029, "The Way Home, from Memory", true },
    { "census", 306030, "Certificate of Death", true },
    { "statue", 306031, "Silver That Did Not Move", true },
    { "house", 306032, "Door Handle", true },
    { "double", 306033, "Your Card", true },
    { "funeral", 306034, "Order of Service, for a Fish", true },
    { "auction", 306035, "Deed to a Hole", true },
    { "countdown", 306036, "The Watch from the Mine", true },
    { "tomorrow", 306037, "Receipt, Dated Next Spring", true },
    { "unseen", 306038, "Sheet with Two Holes", true },
    { "apprentice", 306039, "How to Stab People, Volume One", true },
    { "blade", 306040, "Sword That Has Stopped Talking", true },
    { "toll", 306041, "One Copper, Refunded", true },
    { "verdict", 306042, "The Deciding Vote", false },
    { "challenge", 306043, "The Forty-Second Page", true },
    { "crate", 306044, "The Crate", true },
    { "kingpin", 306045, "Gold-Plated Bath Plug", true },
    { "standoff", 306046, "A Third of a Map", true },
    { "quickdraw", 306047, "Tin Star", true },
    { "wiseguys", 306048, "The Punchline", true },
    { "father", 306049, "Heavy Breathing Mask", true },
    { "protector", 306050, "Pocket from After", true },
    { "flesh", 306051, "The Other Arm", true },
    { "agents", 306052, "The Little Light", true },
    { "trophy", 306053, "Rope Ladder, Bottom Half", true },
    { "sisters", 306054, "Two Skipping Ropes, Tied Together", true },
    { "wits", 306055, "Both Cups", false },
    { "pills", 306056, "The Green One", false },
    { "master", 306057, "Stick of Nine Hundred Years", true },
    { "race", 306058, "First Place Ribbon", true },
    { "favour", 306059, "One Favour, Folded", true },
    { "gentleman", 306060, "Two Coins for the Boat", true },
}

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f GIFT %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end        -- the login screen's, in every test of this realm
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
local Secure = MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.7) end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 1) end
local function First(name) return tostring(name or ""):match("^%S+") or "" end
local ME = First(UnitName("player"))

local heard, setOut, speaker = {}
local function Wanted(tale) return not TALE_GIFTS_ONLY or TALE_GIFTS_ONLY[tale] end
local bots = {}                 -- the realm has two or three, told to us by the other half of this test
local ears = CreateFrame("Frame")
for _, event in ipairs({ "SAY", "YELL", "EMOTE", "TEXT_EMOTE", "SYSTEM", "LOOT" }) do ears:RegisterEvent("CHAT_MSG_" .. event) end
ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:SetScript("OnEvent", function(_, event, text, who)
    if text:find("^[.]%a") then return end
    if text:find("QABOT", 1, true) then
        bots = {}
        for name in text:match("QABOT (.*)"):gmatch("%S+") do table.insert(bots, name) end
        return
    end
    if text:find("It has set out", 1, true) then setOut = true end
    if event ~= "CHAT_MSG_SYSTEM" and event ~= "CHAT_MSG_LOOT" and First(who) ~= "" and First(who) ~= ME then speaker = speaker or First(who) end
    table.insert(heard, { event = event, text = text, who = First(who) })
    Log(event .. " " .. tostring(who) .. ": " .. tostring(text):gsub("|", "!"))
end)

local function Where(item)
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do if GetContainerItemID(bag, slot) == item then return bag, slot end end end
end
local function Destroy(item)
    local bag, slot = Where(item)
    if not bag then return end
    ClearCursor() PickupContainerItem(bag, slot) DeleteCursorItem() ClearCursor() wait(0.3)
end
local function Tip(bag, slot)
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:ClearAllPoints() GameTooltip:SetPoint("CENTER") GameTooltip:SetBagItem(bag, slot) GameTooltip:Show()
    local lines = {}
    for i = 1, GameTooltip:NumLines() do table.insert(lines, _G["GameTooltipTextLeft" .. i]:GetText() or "") end
    return table.concat(lines, " / ")
end
local PICTURES = { rhymer = true, crate = true, marked = true, unseen = true, verdict = true, laststand = true, blooddebt = true, sisters = true, pills = true }

-- The mug is used last of all: whoever has drunk from it slurs, and a slurred command is no command.
local function Things(drunk)
    GM(".cooldown")         -- the orb's is half an hour long, and lasts from one run to the next
    for _, thing in ipairs(THINGS) do Destroy(thing[2]) end
    for _, thing in ipairs(THINGS) do if (thing[1] == "drunk") == (drunk or false) and Wanted(thing[1]) then
        local tale, item, name, speaks = unpack(thing)
        GM(".tales gift " .. tale .. " " .. ME, 0.5)
        local bag, slot
        for _ = 1, 8 do bag, slot = Where(item) if bag then break end wait(0.25) end
        if Check(bag, tale .. ": arrives") then
            local texture
            for _ = 1, 8 do texture = GetContainerItemInfo(bag, slot) if texture and not texture:find("QuestionMark") then break end wait(0.25) end
            Check(texture and not texture:find("QuestionMark"), tale .. ": has an icon (" .. tostring(texture) .. ")")
            local tip = Tip(bag, slot)
            for _ = 1, 8 do if tip:find("Made by " .. ME, 1, true) then break end wait(0.25) tip = Tip(bag, slot) end
            Check(tip:find(name, 1, true) and tip:find("Made by " .. ME, 1, true), tale .. ": " .. tip)
            if PICTURES[tale] then Shot(tale .. " tooltip") end
            GameTooltip:Hide()
            heard = {}
            local before = UnitAura("player", 1)
            Secure(("UseContainerItem(%d, %d)"):format(bag, slot))
            wait(speaks and 0.8 or 1)
            local said, wrong
            for _ = 1, speaks and 5 or 1 do
                said, wrong = 0
                for _, line in ipairs(heard) do
                    if line.event == "UI_ERROR_MESSAGE" then wrong = line.text
                    elseif line.event == "CHAT_MSG_SYSTEM" or line.who == ME then said = said + 1 end
                end
                if said > 0 or wrong then break end
                wait(0.5)
            end
            Check(not wrong, tale .. ": can be used" .. (wrong and " (" .. wrong .. ")" or ""))
            if speaks then Check(said > 0, tale .. ": says something") end
            if PICTURES[tale] then wait(1.5) Shot(tale .. " used") end
            for _ = 1, 30 do if not UnitCastingInfo("player") and not UnitChannelInfo("player") then break end wait(0.5) end
            local start, length = GetContainerItemCooldown(bag, slot)
            Check((length or 0) >= 10, tale .. ": has to wait after (" .. tostring(length) .. " s)")
            if tale == "crate" or tale == "marked" then GM(".damage 1", 0.5) end
            local auras = {}
            for i = 1, 40 do local aura = UnitAura("player", i) if aura then table.insert(auras, aura) end end
            Log(tale .. " auras: " .. table.concat(auras, ", "))
            if tale == "verdict" or tale == "pills" or tale == "wits" or tale == "mimic" or tale == "sisters" or tale == "unseen" then GM(".unaura all", 0.5) end
            Destroy(item)
        end
    end end
    if not drunk then wait(5) Shot("themselves again") end
end

local ITEM = {}
for _, thing in ipairs(THINGS) do ITEM[thing[1]] = thing[2] end
-- One tale, sent for until somebody is free to play it. act is called every second with whoever spoke first.
local function Tale(tale, seconds, act, done)
    setOut, speaker = nil
    for _ = 1, 12 do
        for _, name in ipairs(bots) do GM(".revive " .. name, 0.3) GM(".combatstop " .. name, 0.3) GM(".summon " .. name, 0.6) end
        -- With War Mode on they are at our throat before anybody can ask them anything.
        local war = UnitIsPVPFreeForAll("player")
        if war then for _, name in ipairs(bots) do GM(".freeze " .. name, 0.3) end wait(0.5) for _, name in ipairs(bots) do GM(".combatstop " .. name, 0.3) end end
        GM(".tales force " .. tale .. " " .. ME .. " near", 1)
        if war then for _, name in ipairs(bots) do GM(".unfreeze " .. name, 0.3) end end
        if setOut then break end
        wait(2)
    end
    if not Check(setOut, tale .. ": somebody plays it") then return end
    local till = GetTime() + seconds
    while GetTime() < till do
        if done() then return true end
        if speaker then act(speaker) end
        wait(1)
    end
    return done()
end
local function Nod() ClearTarget() DoEmote("NOD") wait(2) end
-- It only counts at war, and then it starts by itself. A bot that has been one character stays that one, and of the realm's own this is
-- the only one that fights.
local function Slay(who)
    Secure(('TargetUnit("%s")'):format(who)) wait(0.5)
    if First(UnitName("target")) == who and UnitAffectingCombat("target") and not UnitIsDeadOrGhost("target") then
        wait(1) Log("fighting " .. who) GM(".die", 1)
    end
end
local function WarMode(on)
    local function Is() return (UnitIsPVPFreeForAll("player") and true or false) == on end
    for _, name in ipairs(bots) do GM(".freeze " .. name, 0.5) end
    for _ = 1, 5 do
        if Is() then break end
        GM(".unaura all", 0.5)
        GM(".npc add temp 900201", 1.5)
        Secure('TargetUnit("Grix Warbrand")') wait(0.5)
        Secure('InteractUnit("target")') wait(1.5)
        local options = { GetGossipOptions() }
        for i = 1, #options, 2 do if options[i]:find(on and "^Flag me" or "^Remove my") then SelectGossipOption((i + 1) / 2) break end end
        wait(1) CloseGossip()
        Secure('TargetUnit("Grix Warbrand")') wait(0.3) GM(".npc delete", 1.5)
        for _ = 1, 6 do if Is() then break end wait(0.5) end
    end
    Check(Is(), "War Mode is " .. (on and "on" or "off"))
    for _, name in ipairs(bots) do GM(".unfreeze " .. name, 0.5) end
end
-- First, because nobody starts a fight with somebody who is away, and five minutes without a key pressed is away.
local function Fight()
    local has = function() return Where(ITEM.scorekeeper) end
    WarMode(true)
    Check(Tale("scorekeeper", 75, Slay, has), "scorekeeper: winning brings its page")
    local bag, slot = has()
    if bag then Log("signed: " .. Tip(bag, slot)) GameTooltip:Hide() end
    wait(3) GM(".tales stop", 2)
    local money = GetMoney()
    Check(Tale("scorekeeper", 75, Slay, function() return GetMoney() > money end), "scorekeeper: winning again brings a purse (" .. GetMoney() - money .. " copper)")
    local pages = 0
    for bag = 0, 4 do for slot = 1, GetContainerNumSlots(bag) do if GetContainerItemID(bag, slot) == ITEM.scorekeeper then pages = pages + 1 end end end
    Check(pages == 1, "scorekeeper: and not a second page")
    wait(3) GM(".tales stop", 2)
    WarMode(false)
end
local function Tales()
    for _, thing in ipairs(THINGS) do Destroy(thing[2]) end
    if Wanted("scorekeeper") then Fight() end
    local has = function(tale) return function() return Where(ITEM[tale]) end end
    if Wanted("tomorrow") then Check(Tale("tomorrow", 100, Nod, has("tomorrow")), "tomorrow: nodding at it brings the receipt") end
    if Wanted("traveller") then Check(Tale("traveller", 100, Nod, has("traveller")), "traveller: helping brings the bandage") end
    GM(".tales stop", 2)
    if Wanted("double") then
        Check(Tale("double", 100, Nod, function() for _, line in ipairs(heard) do if line.text:find("WROTE", 1, true) then return true end end end), "double: the card is in the letter")
    end
    for _, thing in ipairs(THINGS) do Destroy(thing[2]) end
end

local function Script()
    wait(4)
    GM(".gm off") GM(".cheat god on")
    GM(".modify drunk 0")
    for _ = 1, 20 do if #bots > 0 then break end wait(1) end
    if TALE_GIFTS_PART ~= "things" then Tales() end
    if TALE_GIFTS_PART ~= "tales" then Things() end
    if TALE_GIFTS_PART ~= "tales" then Things(true) end
end

local script = coroutine.create(function() Script() Log("done") wait(1) ForceQuit() end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at or 0 end
    end
end)
MadosSelfTestScenario = { {"wait", 760}, {"quit"} }
