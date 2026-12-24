-- Account collections: the self-test that drives every route from a real client.
-- A scenario for the Mados self-test harness (centurion/eternity/tools/run_eternity_qa.ps1 on Eternity).
-- Needs a GM account (it types GM commands) and the QA client's MadosQASecure for protected calls.
--
-- It looks at who logged in and what the account already has, and runs one of three passes:
--   A1  first character, nothing collected yet: collects a mount, a companion, a toy and two looks,
--       uses the toy from the box, transmogrifies at the NPC without the source item, and sends
--       every other request once, the refusals included.
--   B   another character of the same account: must know the companion at login, is taught the
--       mount (at login, or once it has riding), and uses the toy on its own cooldown.
--   A2  the first character again: the look, the lists and the flags must have survived the relog.
-- Every line it logs starts with "COLQA|"; PASS and FAIL lines are the verdicts.

local MOUNT_ITEM, MOUNT_SPELL = 2414, 472           -- Pinto Bridle, riding 75
local PET_ITEM, PET_SPELL = 8485, 10673             -- Cat Carrier (Bombay): casts on use, the old kind
local TOY_ITEM = 13379                              -- Piccolo of the Flaming Fire, 60 s cooldown
local LOOK_SOURCE, LOOK_TARGET = 16866, 16963       -- Helm of Might (look), Helm of Wrath (worn); both bind on pickup
local TOKEN = 20558
local NPC_ENTRY, NPC_NAME = 110228, "Vashti"
local RIDING_SPELL = 33388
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
local function Expect(label, text) Verdict(Find(text) ~= nil, label, text) end
local function ExpectNot(label, text) Verdict(Find(text) == nil, label, "no " .. text) end

local function Req(request, wait)
    L("TX|" .. request)
    SendAddonMessage("CCGAMEREQ", "COLL:" .. request, "WHISPER", UnitName("player"))
    Sleep(wait or 1.5)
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
    Req("SYNC", 3)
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

    -- mount: an item that teaches it
    Secure('TargetUnit("player")')
    Cmd(".setskill 762 75 75")
    Cmd(".additem " .. MOUNT_ITEM)
    Sleep(2.5)
    Clear()
    Use(MOUNT_ITEM)
    Sleep(5)
    Expect("mount collected when learned", "COL+:0:" .. MOUNT_SPELL)
    Verdict(Known(MOUNT_SPELL), "mount is in the spellbook", MOUNT_SPELL)

    -- companion: an item of the old kind, which casts instead of teaching
    Cmd(".additem " .. PET_ITEM)
    Sleep(2.5)
    Clear()
    Use(PET_ITEM)
    Sleep(3)
    Expect("old-style companion item collected on first use", "COL+:1:" .. PET_SPELL)
    Verdict(GetItemCount(PET_ITEM) == 0, "companion item was consumed", GetItemCount(PET_ITEM))
    Verdict(Known(PET_SPELL), "companion is in the spellbook", PET_SPELL)
    Secure("CastSpellByID(" .. PET_SPELL .. ")")
    Sleep(2.5)

    -- toy: first use puts it in the box
    Cmd(".additem " .. TOY_ITEM)
    Sleep(2.5)
    Clear()
    Use(TOY_ITEM)
    Sleep(3)
    Expect("toy collected on first use", "COL+:2:" .. TOY_ITEM)
    Verdict(GetItemCount(TOY_ITEM) == 0, "toy item was consumed", GetItemCount(TOY_ITEM))

    Clear()
    Req("TOY:" .. TOY_ITEM, 3)
    Expect("toy cast from the box", "COLR:TOY:ok:" .. TOY_ITEM)
    Expect("toy went on cooldown", "COLC:" .. TOY_ITEM .. ",")
    Clear()
    Req("TOY:" .. TOY_ITEM, 2)
    Expect("toy refused while cooling down", "COLR:TOY:cooldown:" .. TOY_ITEM)
    Expect("cooldown told again", "COLC:" .. TOY_ITEM .. ",")
    Clear()
    Req("TOY:1973")
    Expect("a toy the account lacks is refused", "COLR:TOY:notowned:1973")
    Req("TOY:x")
    Expect("malformed toy request", "COLR:TOY:bad")

    -- looks: two bind-on-pickup helms; the source is destroyed, the other is worn
    Cmd(".additem " .. TOKEN .. " 5")
    Clear()
    Cmd(".collection give " .. UnitName("player") .. " " .. LOOK_SOURCE)
    Cmd(".collection give " .. UnitName("player") .. " " .. LOOK_TARGET)
    Sleep(3)
    Expect("look collected when the item bound", "COL+:3:" .. LOOK_SOURCE)
    Expect("second look collected", "COL+:3:" .. LOOK_TARGET)
    Secure('TargetUnit("player")')
    Cmd(".additem " .. LOOK_SOURCE .. " -1")
    Sleep(2)
    Verdict(GetItemCount(LOOK_SOURCE) == 0, "source item is gone", GetItemCount(LOOK_SOURCE))
    Secure(string.format('EquipItemByName(GetItemInfo(%d) or "item:%d")', LOOK_TARGET, LOOK_TARGET))
    Sleep(2.5)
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
    Req("VALID:0", 2.5)
    local valid = {}
    for _, message in ipairs(got) do
        if message:sub(1, 7) == "COLV:0|" then DecodeIds(message:sub(8), valid) end
    end
    Verdict(valid[LOOK_SOURCE], "collected look offered without its item", LOOK_SOURCE)
    Expect("valid list closed", "COLW:0|")
    Clear()
    Req("VALID:all", 3)
    Verdict(Count("COLW:") == 14, "valid lists for every transmog slot", Count("COLW:"))
    Req("VALID:1")
    Expect("valid looks of a slot with no look", "COLR:VALID:bad")

    local tokens = GetItemCount(TOKEN)
    Clear()
    Req("TMOG:0=" .. LOOK_SOURCE, 2.5)
    Expect("look applied without the item", "COLR:TMOG:ok:1:1")
    Expect("state shows the look", "0=" .. LOOK_SOURCE)
    Verdict(GetItemCount(TOKEN) == tokens - 1, "one token taken", tokens .. " -> " .. GetItemCount(TOKEN))

    Clear()
    Req("TMOG:0=" .. LOOK_SOURCE)
    Expect("the same look again is free and changes nothing", "COLR:TMOG:ok:0:0")
    Req("TMOG:0=1234567")
    Expect("a look the account lacks", "COLR:TMOG:4:0:")
    Req("TMOG:1=" .. LOOK_SOURCE)
    Expect("a slot that carries no look", "COLR:TMOG:2:1:")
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
    Req("SETS", 5)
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

    Clear()
    Req("TOY:" .. TOY_ITEM, 3)
    Expect("the toy works for the second character, on its own cooldown", "COLR:TOY:ok:" .. TOY_ITEM)
    Expect("its cooldown starts", "COLC:" .. TOY_ITEM .. ",")
end

-- ------------------------------------------------------------------ pass A2

local function PassA2(mounts, pets, toys, looks)
    L("PASS-NAME|A2")
    Verdict(mounts[MOUNT_SPELL] and pets[PET_SPELL] and toys[TOY_ITEM], "lists survived the relog", "")
    Verdict(looks[LOOK_SOURCE] and looks[LOOK_TARGET], "looks survived the relog", "")
    Expect("the look on the helm survived the relog", "0=" .. LOOK_SOURCE)
    Expect("the mount favourite survived", "COLG:0|")
    Expect("the set favourite survived", "COLG:4|")
    Verdict(GetInventoryItemID("player", 1) == LOOK_TARGET, "the helm is still worn", GetInventoryItemID("player", 1))
    Verdict(Known(MOUNT_SPELL) and Known(PET_SPELL), "mount and companion still known", "")

    -- tidy: the helm gets its own look back
    OpenTransmogrifier()
    Clear()
    Req("TMOG:0=0", 2.5)
    Expect("the helm's own look restored for free", "COLR:TMOG:ok:1:0")
    Req("CLOSE")
    RemoveTransmogrifier()
end

local function Main()
    if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
    L(string.format("WHO|%s|%s|%s|%d", GetRealmName(), UnitName("player"), select(2, UnitClass("player")), UnitLevel("player")))

    Clear()
    Req("UI:0")
    Clear()
    Req("SYNC", 3.5)
    if Find("COLR:COLL:off") then
        L("FAIL|collections are off on this realm|")
        return
    end
    Expect("sync begins", "COLH:1,")
    Expect("sync ends", "COLE:1")
    local mounts, pets, toys, looks = ListOf("COLM"), ListOf("COLP"), ListOf("COLT"), ListOf("COLA")

    if not toys[TOY_ITEM] then
        PassA1()
    elseif Known(PET_SPELL) and GetInventoryItemID("player", 1) == LOOK_TARGET then
        PassA2(mounts, pets, toys, looks)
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
