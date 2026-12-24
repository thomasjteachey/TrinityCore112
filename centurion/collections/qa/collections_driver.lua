-- Account collections: the self-test that drives every route from a real client.
-- A scenario for the Mados self-test harness (centurion/eternity/tools/run_eternity_qa.ps1 on Eternity).
-- Needs a GM account (it types GM commands) and the QA client's MadosQASecure for protected calls.
--
-- It runs one of four passes: the one CollectionsQAPass names ("A1", "B", "A2", "P"; the runner puts that
-- line in front of this file), else the one that fits what the account already has:
--   A1  first character, nothing collected yet: collects a mount, a companion, a toy and two looks,
--       uses the toy from the box, transmogrifies at the NPC without the source item, and sends
--       every other request once, the refusals included.
--   B   another character of the same account: must know the companion at login, is taught the
--       mount (at login, or once it has riding), and uses the toy on its own cooldown.
--   A2  the first character again: the look, the lists and the flags must have survived the relog.
--   P   only when named: calls out one companion after the other, all that the character knows. Put the
--       pets to try into account_collection_companions first; the login teaches them.
-- Every line it logs starts with "COLQA|"; PASS and FAIL lines are the verdicts.

local MOUNT_ITEM, MOUNT_SPELL = 2414, 472           -- Pinto Bridle, riding 75
local PET_ITEM, PET_SPELL = 8485, 10673             -- Cat Carrier (Bombay): casts on use, the old kind
local TOY_ITEM, TOY_SPELL = 21540, 26265            -- Elune's Lantern: used from the bag, one day cooldown
local WORN_TOY = 13379                              -- Piccolo of the Flaming Fire: a trinket here, so it is used worn
local LOOK_SOURCE, LOOK_TARGET = 16866, 16963       -- Helm of Might (look), Helm of Wrath (worn)
local token                                         -- the realm's transmog token, read from COLX
local NPC_ENTRY, NPC_NAME = 110228, "Vashti"
local RIDING_SPELL = 33388
local NEW_PET_SPELL = 43697                         -- Toothy: summoned the 3.3.5 way (effect 28)
local SNOWBALL = 17202                              -- the three Winter Veil pets use one up each time
local TOY_NEEDS, TOY_MAKES = 7912, 21536            -- the lantern turns a Solid Stone into an Elune Stone
local OWN_HELM = 92798                              -- what the test warrior wore before the test
local SET_ID = 209                                  -- Battlegear of Might

local function L(s) table.insert(MadosSelfTestLog, "COLQA|" .. s) end
local function Sleep(t) coroutine.yield(t) end
local function Secure(code) if MadosQASecure then MadosQASecure(code) else RunScript(code) end end
local function Cmd(s) SendChatMessage(s, "SAY") end

seterrorhandler(function(msg) L("LUAERR|" .. tostring(msg)) end)

local got = {}
local watch = CreateFrame("Frame")
watch:RegisterEvent("CHAT_MSG_ADDON")
watch:RegisterEvent("CHAT_MSG_SYSTEM")
watch:RegisterEvent("UI_ERROR_MESSAGE")
watch:SetScript("OnEvent", function(self, event, a1, a2)
    if event == "CHAT_MSG_ADDON" then
        if a1 == "CCGAME" and type(a2) == "string" and a2:sub(1, 3) == "COL" then
            table.insert(got, a2)
            L("RX|" .. a2)
        end
    elseif event == "CHAT_MSG_SYSTEM" then
        L("SYS|" .. tostring(a1))
    else
        L("UIERR|" .. tostring(a1))
    end
end)

-- The client's own name carries the surname ("First Last"); GM commands want the first name.
local function Me() return (UnitName("player"):match("^%S+")) end

local function Clear() got = {} end
local function Find(text)
    for _, message in ipairs(got) do
        if message:find(text, 1, true) then return message end
    end
end
local function Count(prefix)
    local n = 0
    for _, message in ipairs(got) do
        if message:sub(1, #prefix) == prefix then n = n + 1 end
    end
    return n
end
local function Verdict(ok, label, detail) L((ok and "PASS|" or "FAIL|") .. label .. "|" .. tostring(detail or "")) end
-- Waits for something instead of sleeping a fixed time; false when it did not come.
local function Until(test, limit)
    local stop = GetTime() + (limit or 4)
    while not test() do
        if GetTime() > stop then return false end
        Sleep(0.1)
    end
    return true
end
local function Expect(label, text, limit)
    Verdict(Until(function() return Find(text) ~= nil end, limit), label, text)
end
local function ExpectNot(label, text) Verdict(Find(text) == nil, label, "no " .. text) end

-- Sends a request and waits for the line that ends its answer.
local ENDS = { SYNC = "COLE:", SETS = "COLZ:", STATE = "COLX:" }
local function Req(request, limit)
    local before = #got
    local verb = request:match("^%u+")
    L("TX|" .. request)
    SendAddonMessage("CCGAMEREQ", "COLL:" .. request, "WHISPER", UnitName("player"))
    local last = ENDS[verb] or "COLR:"
    local wanted = request == "VALID:all" and 14 or 1
    Until(function()
        local lists = 0
        for i = before + 1, #got do
            if got[i]:sub(1, #last) == last or got[i]:sub(1, 5) == "COLR:" then return true end
            if verb == "VALID" and got[i]:sub(1, 5) == "COLW:" then lists = lists + 1 end
        end
        return lists >= wanted
    end, limit or 4)
    Sleep(0.3)      -- what the server sends right after the answer
end

local function ReadToken()
    local state = Find("COLX:")
    token = state and tonumber(state:match("^COLX:%d+,(%d+),"))
    token = token or 20558      -- no answer: the stock token, so the pass can go on and say so
    L("TOKEN|" .. token)
end

local function CompanionOut(kind, spell)
    for i = 1, GetNumCompanions(kind) do
        local _, _, spellID, _, active = GetCompanionInfo(kind, i)
        if spellID == spell then return active and true or false end
    end
    return false
end

-- Leaves the character with its riding skill and without what the test put in its bags.
local function Tidy(items)
    Secure('TargetUnit("player")')
    Cmd(".setskill 762 150 150")
    Cmd(".cooldown " .. TOY_SPELL)
    for _, item in ipairs(items) do
        local held = GetItemCount(item)
        if held > 0 then Cmd(".additem " .. item .. " -" .. held) end
    end
    Sleep(1.5)
end

-- As the pet window does it.
local function CallOut(kind, spell)
    for i = 1, GetNumCompanions(kind) do
        local _, _, spellID = GetCompanionInfo(kind, i)
        if spellID == spell then
            L("CALL|" .. kind .. "|" .. i)
            Secure(string.format('CallCompanion("%s", %d)', kind, i))
            return
        end
    end
    L("CALL|" .. kind .. "|" .. spell .. " is not in the list")
end

-- Calls a companion and waits until it stands there: the client marks it active once it sees the creature.
local function ComesOut(spell, label)
    CallOut("CRITTER", spell)
    local out = Until(function() return CompanionOut("CRITTER", spell) end)
    if label then Verdict(out, label, spell) end
    return out
end

-- An id list as the protocol file describes it.
local function DecodeIds(chunk, into)
    local previous
    for token in chunk:gmatch("[^,]+") do
        local value = tonumber(token, 36)
        previous = previous and (previous + value) or value
        into[previous] = true
    end
end
local function ListOf(tag)
    local ids = {}
    for _, message in ipairs(got) do
        if message:sub(1, #tag + 1) == tag .. ":" then DecodeIds(message:sub(#tag + 2), ids) end
    end
    return ids
end

local function Known(spell)
    if IsSpellKnown and IsSpellKnown(spell) then return true end
    for _, kind in ipairs({ "CRITTER", "MOUNT" }) do
        for i = 1, GetNumCompanions(kind) do
            local _, _, spellID = GetCompanionInfo(kind, i)
            if spellID == spell then return true end
        end
    end
    return false
end

local function Use(item)
    Secure(string.format('UseItemByName(GetItemInfo(%d) or "item:%d")', item, item))
end

local function Sync()
    Sleep(2.2)      -- the server answers one SYNC in two seconds
    Clear()
    Req("SYNC", 10)
    Expect("sync begins", "COLH:1,")
    Expect("sync ends", "COLE:1")
    Expect("sync carries the transmog state", "COLX:")
    return ListOf("COLM"), ListOf("COLP"), ListOf("COLT"), ListOf("COLA")
end

local function OpenTransmogrifier()
    Secure('TargetUnit("player")')
    Cmd(".npc add temp " .. NPC_ENTRY)
    Sleep(2.5)
    Secure(string.format('TargetUnit("%s")', NPC_NAME))
    Sleep(0.5)
    L("TARGET|" .. tostring(UnitName("target")))
    Clear()
    Secure('InteractUnit("target")')
    Sleep(2)
end

local function RemoveTransmogrifier()
    if UnitName("target") == NPC_NAME then Cmd(".npc delete") end
    Sleep(1)
    Secure('ClearTarget()')
end

-- ------------------------------------------------------------------ pass A1

local function PassA1()
    L("PASS-NAME|A1")

    -- an earlier run may have left these behind
    Secure('TargetUnit("player")')
    Cmd(".collection remove " .. Me() .. " mount " .. MOUNT_SPELL)
    Cmd(".collection remove " .. Me() .. " companion " .. PET_SPELL)
    Cmd(".collection remove " .. Me() .. " toy " .. WORN_TOY)
    Cmd(".collection remove " .. Me() .. " toy " .. TOY_ITEM)
    Cmd(".unlearn " .. MOUNT_SPELL)
    Cmd(".unlearn " .. PET_SPELL)
    Cmd(".collection remove " .. Me() .. " look " .. LOOK_SOURCE)
    Cmd(".collection remove " .. Me() .. " look " .. LOOK_TARGET)
    Cmd(".additem " .. LOOK_TARGET .. " -1")
    Cmd(".cooldown " .. TOY_SPELL)
    Sleep(2)

    -- a toy that is a trinket on this realm: the client uses it only when worn, 30 s after it was
    -- put on; it goes on now and is used further down
    if GetItemCount(WORN_TOY) == 0 then Cmd(".additem " .. WORN_TOY) end
    Until(function() return GetItemCount(WORN_TOY) > 0 end)
    Secure(string.format('EquipItemByName(GetItemInfo(%d) or "item:%d", 13)', WORN_TOY, WORN_TOY))
    local wornAt = GetTime()

    -- mount: an item that teaches it
    Cmd(".setskill 762 75 75")
    Cmd(".additem " .. MOUNT_ITEM)
    Until(function() return GetItemCount(MOUNT_ITEM) > 0 end)
    Sleep(0.3)
    Clear()
    Use(MOUNT_ITEM)
    Expect("mount collected when learned", "COL+:0:" .. MOUNT_SPELL, 6)
    Sleep(0.5)
    Verdict(Known(MOUNT_SPELL), "mount is in the spellbook", MOUNT_SPELL)
    CallOut("MOUNT", MOUNT_SPELL)
    Until(IsMounted, 6)
    Verdict(IsMounted(), "the mount can be ridden", MOUNT_SPELL)
    Secure("Dismount()")
    Sleep(1)

    -- companion: an item of the old kind, which casts instead of teaching
    Cmd(".additem " .. PET_ITEM)
    Until(function() return GetItemCount(PET_ITEM) > 0 end)
    Sleep(0.3)
    Clear()
    Use(PET_ITEM)
    Expect("old-style companion item collected on first use", "COL+:1:" .. PET_SPELL)
    Sleep(0.7)
    Verdict(GetItemCount(PET_ITEM) == 0, "companion item was consumed", GetItemCount(PET_ITEM))
    Verdict(Known(PET_SPELL), "companion is in the spellbook", PET_SPELL)
    ComesOut(PET_SPELL, "the companion comes out")

    -- toy: first use puts it in the box
    Cmd(".additem " .. TOY_ITEM)
    Until(function() return GetItemCount(TOY_ITEM) > 0 end)
    Sleep(0.3)
    Clear()
    Use(TOY_ITEM)
    Expect("toy collected on first use", "COL+:2:" .. TOY_ITEM)
    Sleep(0.7)
    Verdict(GetItemCount(TOY_ITEM) == 0, "toy item was consumed", GetItemCount(TOY_ITEM))

    -- without its reagent the spell is refused, and that starts no cooldown
    local stones = GetItemCount(TOY_NEEDS)
    if stones > 0 then Cmd(".additem " .. TOY_NEEDS .. " -" .. stones) Sleep(1) end
    Clear()
    Req("TOY:" .. TOY_ITEM)
    Expect("toy without its reagent is refused", "COLR:TOY:failed:" .. TOY_ITEM .. ":")
    ExpectNot("a refused toy has no cooldown", "COLC:")
    Cmd(".additem " .. TOY_NEEDS)
    Until(function() return GetItemCount(TOY_NEEDS) > 0 end)
    local made = GetItemCount(TOY_MAKES)
    Clear()
    Req("TOY:" .. TOY_ITEM)
    Expect("toy cast from the box", "COLR:TOY:ok:" .. TOY_ITEM)
    Req("TOY:" .. TOY_ITEM)     -- 5 s cast: still going, and must not be cut short
    Expect("toy refused during a cast", "COLR:TOY:failed:" .. TOY_ITEM .. ":")
    Expect("toy went on cooldown", "COLC:" .. TOY_ITEM .. ",", 7)
    Until(function() return GetItemCount(TOY_MAKES) > made end)
    Verdict(GetItemCount(TOY_MAKES) == made + 1, "the toy did what it does", made .. " -> " .. GetItemCount(TOY_MAKES))
    Clear()
    Req("TOY:" .. TOY_ITEM)
    Expect("toy refused while cooling down", "COLR:TOY:cooldown:" .. TOY_ITEM)
    Expect("cooldown told again", "COLC:" .. TOY_ITEM .. ",")
    Clear()
    Req("TOY:1973")
    Expect("a toy the account lacks is refused", "COLR:TOY:notowned:1973")
    Req("TOY:x")
    Expect("malformed toy request", "COLR:TOY:bad")

    -- looks: two helms, both put on (gear never binds here, so wearing it is what counts);
    -- the source is destroyed, the other stays on
    Cmd(".additem " .. token .. " 5")
    Clear()
    Cmd(".collection give " .. Me() .. " " .. LOOK_SOURCE)
    Cmd(".collection give " .. Me() .. " " .. LOOK_TARGET)
    Sleep(3)
    ExpectNot("a look is not collected from the bag", "COL+:3:")
    Secure(string.format('EquipItemByName(GetItemInfo(%d) or "item:%d")', LOOK_SOURCE, LOOK_SOURCE))
    Expect("look collected when the item was worn", "COL+:3:" .. LOOK_SOURCE)
    Secure(string.format('EquipItemByName(GetItemInfo(%d) or "item:%d")', LOOK_TARGET, LOOK_TARGET))
    Expect("second look collected", "COL+:3:" .. LOOK_TARGET)
    Secure('TargetUnit("player")')
    Cmd(".additem " .. LOOK_SOURCE .. " -1")
    Sleep(2)
    Verdict(GetItemCount(LOOK_SOURCE) == 0, "source item is gone", GetItemCount(LOOK_SOURCE))
    Verdict(GetInventoryItemID("player", 1) == LOOK_TARGET, "target helm is worn", GetInventoryItemID("player", 1))

    -- before the NPC: wardrobe requests are refused
    Clear()
    Req("UI:0")
    Expect("UI flags stored", "COLR:UI:ok:0")
    Req("TMOG:0=" .. LOOK_SOURCE)
    Expect("transmogrify away from the NPC", "COLR:TMOG:far")
    Req("VALID:0")
    Expect("valid looks away from the NPC", "COLR:VALID:far")
    Req("DISPLAY:1")
    Expect("display switch away from the NPC", "COLR:DISPLAY:far")

    -- at the NPC
    OpenTransmogrifier()
    Expect("transmogrifier announced", "COLO:")
    Expect("state says at the NPC", ",1|")
    Verdict(GossipFrame:IsShown(), "gossip menu shown to a client without the frame", "")

    Clear()
    Req("VALID:0")
    local valid = {}
    for _, message in ipairs(got) do
        if message:sub(1, 7) == "COLV:0|" then DecodeIds(message:sub(8), valid) end
    end
    Verdict(valid[LOOK_SOURCE], "collected look offered without its item", LOOK_SOURCE)
    Expect("valid list closed", "COLW:0|")
    Clear()
    Req("VALID:all")
    Verdict(Count("COLW:") == 14, "valid lists for every transmog slot", Count("COLW:"))
    Req("VALID:1")
    Expect("valid looks of a slot with no look", "COLR:VALID:bad")

    local tokens = GetItemCount(token)
    Clear()
    Req("TMOG:0=" .. LOOK_SOURCE)
    Expect("look applied without the item", "COLR:TMOG:ok:1:1")
    Expect("state shows the look", "0=" .. LOOK_SOURCE)
    Verdict(GetItemCount(token) == tokens - 1, "one token taken", tokens .. " -> " .. GetItemCount(token))

    Clear()
    Req("TMOG:0=" .. LOOK_SOURCE)
    Expect("the same look again is free and changes nothing", "COLR:TMOG:ok:0:0")
    Req("TMOG:0=1234567")
    Expect("a look the account lacks", "COLR:TMOG:4:0:")
    Req("TMOG:1=" .. LOOK_SOURCE)
    Expect("a slot that carries no look", "COLR:TMOG:2:1:")
    Clear()
    Req("TMOG:4=" .. LOOK_SOURCE)
    Expect("a helm on the chest", "COLR:TMOG:")
    ExpectNot("a helm on the chest is not accepted", "COLR:TMOG:ok")
    Req("TMOG:0=5;0=6")
    Expect("a slot named twice", "COLR:TMOG:bad")

    Clear()
    Req("DISPLAY:0")
    Expect("display switched off", "COLR:DISPLAY:ok:0")
    Expect("state shows display off", "COLX:0,")
    Req("DISPLAY:1")
    Expect("display switched on", "COLR:DISPLAY:ok:1")
    Req("DISPLAY:7")
    Expect("malformed display", "COLR:DISPLAY:bad")
    Req("STATE")
    Expect("state on request", "COLX:1,")

    -- flags
    Clear()
    Req("FAV:0:" .. MOUNT_SPELL .. ":1")
    Expect("mount favourite", "COLR:FAV:ok:0:" .. MOUNT_SPELL .. ":1")
    Req("FAV:3:" .. LOOK_SOURCE .. ":1")
    Expect("look favourite", "COLR:FAV:ok:3:" .. LOOK_SOURCE .. ":1")
    Req("FAV:2:" .. TOY_ITEM .. ":1")
    Req("FAV:2:" .. TOY_ITEM .. ":0")
    Expect("toy favourite cleared", "COLR:FAV:ok:2:" .. TOY_ITEM .. ":0")
    Req("FAV:4:" .. SET_ID .. ":1")
    Expect("set favourite", "COLR:FAV:ok:4:" .. SET_ID .. ":1")
    Req("FAV:4:999999:1")
    Expect("unknown set", "COLR:FAV:notowned:4:999999")
    Req("FAV:0:999999:1")
    Expect("favourite of a mount the account lacks", "COLR:FAV:notowned:0:999999")
    Req("FAV:9:1:1")
    Expect("malformed favourite", "COLR:FAV:bad")
    Req("SEEN:1:" .. PET_SPELL)
    Expect("new flag cleared on one entry", "COLR:SEEN:ok:1:" .. PET_SPELL .. ":0")
    Req("SEEN:3:0")
    Expect("new flag cleared on a whole list", "COLR:SEEN:ok:3:0:0")
    Req("SEEN:4:" .. SET_ID)
    Expect("sets have no new flag", "COLR:SEEN:bad")

    -- sets
    Clear()
    Req("SETS", 15)
    local sets = Count("COLS:")
    Expect("sets closed with their count", "COLZ:" .. sets)
    Verdict(sets > 100, "sets sent", sets)
    Expect("Tier 1 warrior set is listed", "COLS:" .. SET_ID .. "|1|0|")

    -- a client that has the frame gets no gossip menu
    CloseGossip()
    Req("UI:1")
    Sleep(1)
    Clear()
    Secure('InteractUnit("target")')
    Sleep(2)
    Expect("transmogrifier announced again", "COLO:")
    Verdict(not GossipFrame:IsShown(), "no gossip menu for a client with the frame", "")
    Req("CLOSE")
    Expect("frame closed", "COLR:CLOSE:ok")
    Req("TMOG:0=0")
    Expect("after closing the NPC is forgotten", "COLR:TMOG:far")
    Req("UI:0")
    RemoveTransmogrifier()

    Req("NOSUCH")
    Expect("unknown request", "COLR:COLL:unknown")

    -- the trinket toy
    Verdict(GetInventoryItemID("player", 13) == WORN_TOY, "trinket toy is worn", GetInventoryItemID("player", 13))
    while GetTime() < wornAt + 31 do Sleep(0.5) end
    Clear()
    Secure("UseInventoryItem(13)")
    Expect("worn toy collected on first use", "COL+:2:" .. WORN_TOY)
    Verdict(Until(function() return not GetInventoryItemID("player", 13) end), "worn toy was consumed", GetItemCount(WORN_TOY))
    Clear()
    Req("TOY:" .. WORN_TOY)
    Expect("trinket toy cast from the box without the item", "COLR:TOY:ok:" .. WORN_TOY)
    Expect("its cooldown started", "COLC:" .. WORN_TOY .. ",")

    -- what the account holds now
    local mounts, pets, toys, looks = Sync()
    Verdict(mounts[MOUNT_SPELL], "sync lists the mount", MOUNT_SPELL)
    Verdict(pets[PET_SPELL], "sync lists the companion", PET_SPELL)
    Verdict(toys[TOY_ITEM], "sync lists the toy", TOY_ITEM)
    Verdict(looks[LOOK_SOURCE] and looks[LOOK_TARGET], "sync lists both looks", "")
    Expect("sync lists the mount favourite", "COLG:0|")
    Expect("sync lists the set favourite", "COLG:4|")
    Expect("sync shows the look on the helm", "0=" .. LOOK_SOURCE)
end

-- ------------------------------------------------------------------- pass B

local function PassB(mounts, pets, toys)
    L("PASS-NAME|B")
    Verdict(pets[PET_SPELL], "the account's companion is in this character's sync", PET_SPELL)
    Verdict(mounts[MOUNT_SPELL], "the account's mount is in this character's sync", MOUNT_SPELL)
    Verdict(toys[TOY_ITEM], "the account's toy is in this character's sync", TOY_ITEM)
    Verdict(Known(PET_SPELL), "second character knows the companion at login", PET_SPELL)

    if Known(MOUNT_SPELL) then
        Verdict(true, "second character knows the mount at login", MOUNT_SPELL)
    else
        -- it could not have learned it itself (no riding): it gets it the moment it can
        L("NOTE|no mount at login, riding skill missing; teaching riding")
        Secure('TargetUnit("player")')
        Cmd(".learn " .. RIDING_SPELL)
        Cmd(".setskill 762 75 75")
        Sleep(4)
        Verdict(Known(MOUNT_SPELL), "second character is taught the mount once it has riding", MOUNT_SPELL)
    end

    Secure('TargetUnit("player")')
    Cmd(".cooldown " .. TOY_SPELL)
    Cmd(".additem " .. TOY_NEEDS)
    Until(function() return GetItemCount(TOY_NEEDS) > 0 end)
    local made = GetItemCount(TOY_MAKES)
    Clear()
    Req("TOY:" .. TOY_ITEM)
    Expect("the toy works for the second character, on its own cooldown", "COLR:TOY:ok:" .. TOY_ITEM)
    Expect("its cooldown starts", "COLC:" .. TOY_ITEM .. ",", 7)
    Until(function() return GetItemCount(TOY_MAKES) > made end)
    Verdict(GetItemCount(TOY_MAKES) == made + 1, "the toy did what it does", made .. " -> " .. GetItemCount(TOY_MAKES))
    Tidy({ TOY_MAKES })
end

-- ------------------------------------------------------------------ pass A2

local function PassA2(mounts, pets, toys, looks)
    L("PASS-NAME|A2")
    Verdict(mounts[MOUNT_SPELL] and pets[PET_SPELL] and toys[TOY_ITEM], "lists survived the relog", "")
    Verdict(looks[LOOK_SOURCE] and looks[LOOK_TARGET], "looks survived the relog", "")
    Expect("the look on the helm survived the relog", "0=" .. LOOK_SOURCE)
    Expect("the mount favourite survived", "COLG:0|")
    Expect("the set favourite survived", "COLG:4|")
    Expect("the toy's cooldown survived", "COLC:" .. TOY_ITEM .. ",")
    Verdict(GetInventoryItemID("player", 1) == LOOK_TARGET, "the helm is still worn", GetInventoryItemID("player", 1))
    Verdict(Known(MOUNT_SPELL) and Known(PET_SPELL), "mount and companion still known", "")

    Secure('TargetUnit("player")')
    Clear()
    Cmd(".learn " .. NEW_PET_SPELL)
    Expect("a companion learned by spell is collected", "COL+:1:" .. NEW_PET_SPELL)
    Sleep(0.5)
    ComesOut(NEW_PET_SPELL, "that companion comes out")
    Cmd(".unlearn " .. NEW_PET_SPELL)
    Cmd(".collection remove " .. Me() .. " companion " .. NEW_PET_SPELL)
    Sleep(0.5)
    Verdict(Find("COL-:1:" .. NEW_PET_SPELL) ~= nil, "and is removed again", NEW_PET_SPELL)


    -- tidy: the helm gets its own look back
    OpenTransmogrifier()
    Clear()
    Req("TMOG:0=0")
    Expect("the helm's own look restored for free", "COLR:TMOG:ok:1:0")
    Req("DISPLAY:0")
    Req("CLOSE")
    RemoveTransmogrifier()

    Secure('TargetUnit("player")')
    if GetItemCount(OWN_HELM) == 0 then Cmd(".additem " .. OWN_HELM) end
    Until(function() return GetItemCount(OWN_HELM) > 0 end)
    Secure(string.format('EquipItemByName(GetItemInfo(%d) or "item:%d")', OWN_HELM, OWN_HELM))
    Until(function() return GetInventoryItemID("player", 1) == OWN_HELM end)
    Tidy({ LOOK_TARGET, TOY_MAKES, TOY_NEEDS, token })
end

-- ------------------------------------------------------------------ pass P

local function PassP(pets)
    L("PASS-NAME|P")
    Secure('TargetUnit("player")')
    Cmd(".collection remove " .. Me() .. " companion " .. PET_SPELL)
    Cmd(".unlearn " .. PET_SPELL)
    Sleep(1.5)
    pets[PET_SPELL] = nil

    -- from its item, as a player gets it
    Cmd(".additem " .. PET_ITEM)
    Until(function() return GetItemCount(PET_ITEM) > 0 end)
    Sleep(0.3)
    Clear()
    Use(PET_ITEM)
    Expect("companion item collected on first use", "COL+:1:" .. PET_SPELL)
    Sleep(0.7)
    ComesOut(PET_SPELL, "the companion from the item comes out")

    -- every other one the account has
    local snowballs = GetItemCount(SNOWBALL)
    Cmd(".additem " .. SNOWBALL .. " 3")
    Until(function() return GetItemCount(SNOWBALL) == snowballs + 3 end)
    local owned, listed, names = 0, {}, {}
    for i = 1, GetNumCompanions("CRITTER") do
        local creature, name, spell = GetCompanionInfo("CRITTER", i)
        listed[spell], names[spell] = true, tostring(name) .. ", creature " .. tostring(creature)
    end
    local order, missing, silent, called = {}, {}, {}, 0
    for spell in pairs(pets) do
        owned = owned + 1
        table.insert(listed[spell] and order or missing, spell)
    end
    table.sort(order)
    for _, spell in ipairs(order) do
        called = called + 1
        if ComesOut(spell) then L("OUT|" .. spell .. "|" .. names[spell]) else table.insert(silent, spell) end
    end
    Verdict(owned > 0 and #missing == 0, "the companion list has every pet of the account",
            owned .. " owned, missing: " .. table.concat(missing, " "))
    Verdict(called > 0 and #silent == 0, "every one of them comes out",
            (called - #silent) .. " of " .. called .. ", not: " .. table.concat(silent, " "))
    Secure('DismissCompanion("CRITTER")')
    Sleep(1)
    Verdict(#order > 0 and not CompanionOut("CRITTER", order[#order]), "the last one can be sent away", order[#order])
    local extra = GetItemCount(SNOWBALL) - snowballs
    if extra > 0 then Cmd(".additem " .. SNOWBALL .. " -" .. extra) end
    Cmd(".collection remove " .. Me() .. " companion " .. PET_SPELL)
    Cmd(".unlearn " .. PET_SPELL)
    Sleep(1)
end

local function Main()
    if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
    L(string.format("WHO|%s|%s|%s|%d", GetRealmName(), UnitName("player"), select(2, UnitClass("player")), UnitLevel("player")))

    Clear()
    Req("UI:0")
    Clear()
    Req("SYNC", 10)
    if Find("COLR:COLL:off") then
        L("FAIL|collections are off on this realm|")
        return
    end
    Expect("sync begins", "COLH:1,")
    Expect("sync ends", "COLE:1")
    ReadToken()
    local mounts, pets, toys, looks = ListOf("COLM"), ListOf("COLP"), ListOf("COLT"), ListOf("COLA")

    local pass = CollectionsQAPass
    if pass == "A1" or (not pass and not toys[TOY_ITEM]) then
        PassA1()
    elseif pass == "A2" or (not pass and Known(PET_SPELL) and GetInventoryItemID("player", 1) == LOOK_TARGET) then
        PassA2(mounts, pets, toys, looks)
    elseif pass == "P" then
        PassP(pets)
    else
        PassB(mounts, pets, toys)
    end
    L("DONE")
end

local co, due = nil, 0
local pump = CreateFrame("Frame")
function CollectionsQAStart()
    co = coroutine.create(Main)
    pump:SetScript("OnUpdate", function()
        if GetTime() < due then return end
        local ok, wait = coroutine.resume(co)
        if not ok then L("LUAERR|driver: " .. tostring(wait)) end
        if not ok or coroutine.status(co) == "dead" then
            pump:SetScript("OnUpdate", nil)
            ForceQuit()
            return
        end
        due = GetTime() + (wait or 0)
    end)
end

MadosSelfTestScenario = { { "wait", 12 }, { "run", "CollectionsQAStart()" } }
