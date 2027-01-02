-- The Pet Garden (map 1700, src/server/scripts/Custom/pet_garden.cpp) and the Random Pet box, on the private test realm:
--   tools\petgarden\qa_run.ps1 -Exe <WowClient64.exe automation build>
-- PART 1  the keeper by GamBot, the way in, the garden from all sides, map and minimap, petting, fruit, feeding, choosing pets, the way out
-- PART 3  the races: every course once, two of one's own pets in one; a cup won with a pet that has been trained
-- PART 4  the battles: a cup played with the keys, a friendly one between two of one's own pets
-- PART 6  the five drills, each filmed; a pet that is worn out
-- PART 7  the addon shrine: its window, one addon woken and no second one that day, a pet given a name; three expeditions (they take no time on this realm) and all ornaments
-- PART 9  every pet of the addon shrine, eight to a picture (tools\petgarden\qa_gallery.sql puts them up)
-- PART 8  the six games: hide and seek and the barrels in the garden, the four windows played through, each with its score and its prize
-- PART 2  boxes opened, the pets in them learned and called; every one of Forever's companions beside the player, one picture each
-- PART 11  every companion there is, out at once: frames a second with a dozen, with sixty and with all
-- PART 12  several of one kind, a cat that grows, and mind control: the window, groups, sent, following (-Chars tools\petgarden\qa_grown.sql)
-- "CHECK ok" and "CHECK FAIL" lines are the result; every screenshot is logged as "shot N ...".
local PART = 1

local BOX, KEEPER, CENTRE = 204200, "Poppy Thistlewick", -266.67
-- cats, birds, turtles, murlocs, dragons (these had the dead effect) and some of Forever's
local MINE = { 10673, 10706, 23429, 10684, 10697, 24696, 13548, 28505, 1286629, 1302650, 1309420, 1318286, 1313392, 1308283 }
local FOREVER = { 104047, 104049, 1250013, 1250014, 1250015, 1250016, 1281641, 1283932, 1286629, 1290131, 1295738, 1297608, 1299341, 1302196, 1302650, 1308283, 1308870,
    1309420, 1309423, 1309545, 1309546, 1309547, 1309730, 1309736, 1309752, 1312880, 1313392, 1314120, 1315267, 1315451, 1316778, 1318286, 1320758 }
local Secure = MadosQASecure

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f PET %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local shots = 0
local function Wait(seconds) coroutine.yield(seconds) end
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    Wait(0.25)
end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        Wait(0)
    end
    return true
end
local function GM(command) SendChatMessage(command, "SAY") Wait(0.5) end

local system = {}
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_SYSTEM")
listener:RegisterEvent("CHAT_MSG_LOOT")
listener:RegisterEvent("CHAT_MSG_RAID_BOSS_EMOTE")
listener:RegisterEvent("UI_INFO_MESSAGE")
listener:RegisterEvent("UI_ERROR_MESSAGE")
listener:SetScript("OnEvent", function(_, event, text)
    table.insert(system, tostring(text))
    Log(event .. ": " .. tostring(text):sub(1, 200))
end)
local function Heard(pattern, seconds, from)
    return Until(seconds or 4, function()
        for i = from or 1, #system do if system[i]:find(pattern) then return true end end
    end)
end

SetCVar("cameraViewBlendStyle", 2)
SetCVar("cameraSmoothStyle", 0)
SetCVar("cameraDistanceMoveSpeed", 50)
pcall(SetCVar, "cameraDistanceMax", 50)
local flipped = 0
local function Look(yaw, distance)
    SetView(2)
    local off = distance - 5.55
    if off > 0 then CameraZoomOut(off) else CameraZoomIn(-off) end
    FlipCameraYaw(yaw - flipped)
    flipped = yaw
    Wait(1)
end
local function Go(x, y, z, facing) GM((".go xyz %.2f %.2f %.2f 1700 %.2f"):format(CENTRE + x, CENTRE + y, z, facing or 0)) Wait(1.5) end

local function Options()
    local options, all = {}, { GetGossipOptions() }
    for i = 1, #all, 2 do options[#options + 1] = all[i] end
    return options
end
local function Talk(name)
    if GossipFrame:IsShown() then CloseGossip() Wait(0.4) end
    local function Ask(seconds)
        Secure(("TargetUnit(%q)"):format(name))
        Wait(0.2)
        Secure('InteractUnit("target")')
        return Until(seconds, function() return GossipFrame:IsShown() and GetNumGossipOptions() > 0 end)
    end
    -- One that is far away comes when it is whistled for.
    if not Ask(1.5) then DoEmote("WHISTLE") Wait(7) Log("whistled for " .. name) end
    if not GossipFrame:IsShown() and not Ask(4) then
        Log("no menu; target " .. tostring(UnitName("target")))
        return {}
    end
    Wait(0.3)
    local options = Options()
    for i, text in ipairs(options) do Log(("  option %d %s"):format(i, text)) end
    return options
end
local function Pick(options, words)
    for i, text in ipairs(options) do if text:find(words, 1, true) then SelectGossipOption(i) Wait(1) return true end end
    Log("no option " .. words)
end

-- Two of my pets that are out today: twelve of all that are known, whoever turns up.
local function TwoOut(atLeast)
    local out, seen = {}, {}
    Pick(Talk(KEEPER), "choose which of my pets")
    for _ = 1, 6 do
        for _, text in ipairs(Options()) do
            local name = text:match("^(.-) |c%x+%(in the garden%)") name = name and (name:match("^(.-), |c") or name)    -- "Auction, Little Sjonnir": it answers to the first
            if name and not seen[name] then seen[name] = true out[#out + 1] = name end
        end
        if #out >= (atLeast or 2) or not Pick(Options(), "Next page") then break end
    end
    CloseGossip() Wait(0.4)
    Log("out today: " .. table.concat(out, ", "))
    return out[1], out[2], out
end

local parts = {}
parts[1] = function()
    GM(".gm off") GM(".cheat god on")
    GM(".go xyz -13219.8 226.5 33.3 0 4.0") Wait(1)
    if UnitIsDeadOrGhost("player") then Log("dead: up again") GM(".revive") Wait(2) end   -- the dead get no menu; an earlier test may have died in the arena
    for _, spell in ipairs(MINE) do GM(".learn " .. spell) end
    Look(0, 8) Shot("outside, at the arena")
    local menu = Talk(KEEPER)
    Check(#menu >= 2, "the keeper talks") Shot("outside, the keeper's menu")
    Pick(menu, "What is there to do") Shot("outside, how it works")
    Pick(Options(), "I see") Pick(Options(), "Take me to")
    Check(Until(40, function() return GetRealZoneText() == "Pet Garden" end), "in the Pet Garden: " .. tostring(GetRealZoneText()))
    Wait(6)
    CloseGossip()
    for yaw = 0, 270, 90 do Look(yaw, 6) Shot("arrival, camera " .. yaw) end
    Look(0, 25) Shot("arrival from far")
    Go(0, 0, 3, 0) for yaw = 0, 270, 90 do Look(yaw, 14) Shot("middle, camera " .. yaw) end
    Look(0, 45) Shot("middle from above")
    Go(6, 12, 3, 0) Look(0, 8) Shot("by the pond") Go(28, 10, 3, 0) Look(180, 10) Shot("in the pond")
    Go(20, -34, 20, 1.5) Look(0, 10) Shot("on the rocks")
    -- the pets
    Go(-15, 10, 3, 0) Wait(8) Look(0, 9) Shot("pets around") Wait(6) Shot("pets around, later")
    DoEmote("WHISTLE") Wait(8) Look(180, 18) Shot("whistled for, from the front") Look(0, 30) Shot("whistled for, from above")
    Check(GetMinimapZoneText() == "Pet Garden", "the minimap knows the place")
    -- fruit
    SetCVar("softTargetInteract", 3) SetCVar("SoftTargetInteractArc", 0)
    for i, at in ipairs({ { -22, -20 }, { 8, 27 }, { 6, -19 }, { -26, 49 }, { -46, -25 } }) do
        local far = math.sqrt(at[1] ^ 2 + at[2] ^ 2)
        Go(at[1] - 5.8 * at[1] / far, at[2] - 5.8 * at[2] / far, 4, math.atan2(at[2], at[1]))
        Wait(1) Look(25, 7)
        local before = #system + 1
        Log("soft: " .. tostring(UnitName("softinteract"))) Shot("fruit " .. i)
        Secure("RunBinding('INTERACTTARGET')")
        Check(Heard("You pick 3", 3, before), "picked three from tree " .. i)
    end
    Secure("RunBinding('INTERACTTARGET')")
    Check(Heard("Nothing is ripe", 3), "a second try finds nothing ripe")
    -- a pet's menu
    Go(-15, 10, 3, 0)
    local pet = TwoOut()
    menu = Talk(pet)
    Check(#menu == 13, "a pet's menu has its thirteen lines: " .. #menu) Shot("a pet's menu")
    Pick(menu, "Pet it") Shot("petted") Wait(0.7) Shot("petted, later")
    menu = Talk(pet) Pick(menu, "Run:") Check(Heard("eats the orange", 3), "it ate") Shot("fed")
    Pick(Options(), "Power:")
    Check(UnitName("target") == pet, "still my target")
    GameTooltip:SetOwner(UIParent, "ANCHOR_CURSOR") GameTooltip:SetUnit("target") Log("tooltip: " .. tostring(GameTooltipTextLeft1:GetText()) .. " | " .. tostring(GameTooltipTextLeft2:GetText())) GameTooltip:Hide()
    menu = Talk(pet) Pick(menu, "Race!") Check(#Options() == 7, "a cup, five courses and the way back: " .. #Options()) Shot("the races") Pick(Options(), "Back.")
    Pick(Options(), "Battle!") Check(#Options() == 3, "a cup, a friendly one and the way back: " .. #Options()) Shot("the battles") CloseGossip()
    -- the map
    Go(-20, 8, 3, 0) Look(0, 6)
    Log("minimap says " .. tostring(GetMinimapZoneText()))
    for zoom = 0, 4, 2 do Minimap:SetZoom(zoom) Wait(0.6) Shot("minimap, zoom " .. zoom) end
    Secure('ToggleFrame(WorldMapFrame)') Wait(1.5)
    SetMapToCurrentZone() Wait(0.5)
    local x, y = GetPlayerMapPosition("player")
    Check(GetMapInfo() == "PetGarden", "the map is " .. tostring(GetMapInfo()))
    -- 152 yards high, 1002:668, the middle of the garden in its middle
    local wantX, wantY = 0.5 - 8 / 228, 0.5 + 20 / 152
    Check(math.abs(x - wantX) < 0.01 and math.abs(y - wantY) < 0.01, ("I am on it at %.3f %.3f, expected %.3f %.3f"):format(x, y, wantX, wantY))
    Shot("the map") Secure('ToggleFrame(WorldMapFrame)') Wait(0.5)
    -- choosing
    menu = Talk(KEEPER) Check(#menu == 7, "the keeper inside has seven lines: " .. #menu) Shot("the keeper inside")
    Pick(menu, "choose") Shot("choosing") Pick(Options(), "Bombay") Shot("choosing, one changed")
    menu = Talk(KEEPER) Pick(menu, "Take me back")
    Check(Until(40, function() return GetRealZoneText() ~= "Pet Garden" end), "back outside: " .. tostring(GetRealZoneText()))
    Wait(5) Look(0, 9) Shot("back outside")
end

parts[2] = function()
    GM(".cheat god on")
    GM(".additem " .. BOX .. " 8") Wait(1)
    for box = 1, 8 do
        local bag, slot
        for b = 0, 4 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemID(b, s) == BOX then bag, slot = b, s end end end
        if not Check(bag, "a box is in the bags") then break end
        if box == 1 then GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER") GameTooltip:SetBagItem(bag, slot) Wait(1) Shot("the box") GameTooltip:Hide() end
        SetCVar("autoLootDefault", 0)
        Secure(("UseContainerItem(%d, %d)"):format(bag, slot))
        Check(Until(4, function() return LootFrame:IsShown() and GetNumLootItems() == 1 end), "one thing in it")
        local link = GetLootSlotLink(1)
        Log("box " .. box .. ": " .. tostring(link))
        if box < 3 then Shot("loot") end
        LootSlot(1) Wait(1)
        local id = link and tonumber(link:match("item:(%d+)"))
        for b = 0, 4 do for s = 1, GetContainerNumSlots(b) do if id and GetContainerItemID(b, s) == id then bag, slot = b, s end end end
        local before, said = GetNumCompanions("CRITTER"), #system + 1
        if box == 1 then GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER") GameTooltip:SetBagItem(bag, slot) Wait(1) Shot("the pet item") GameTooltip:Hide() end
        Secure(("UseContainerItem(%d, %d)"):format(bag, slot)) Wait(2.5)
        local known = Heard("already know", 0, said)
        Check(known or GetNumCompanions("CRITTER") == before + 1, (known and "known: " or "") .. ("%s learned, %d companions now"):format(tostring(link), GetNumCompanions("CRITTER")))
    end
    for _, spell in ipairs(FOREVER) do GM(".learn " .. spell) end
    GM(".learn 10673") GM(".learn 10706")
    Wait(1)
    local seen = {}
    for i = 1, GetNumCompanions("CRITTER") do
        local creature, name, spell, icon = GetCompanionInfo("CRITTER", i)
        seen[spell] = { i, name, icon }
    end
    table.insert(FOREVER, 10673) table.insert(FOREVER, 10706)
    Go = nil
    for _, spell in ipairs(FOREVER) do
        local pet = seen[spell]
        if Check(pet, "companion list has " .. spell) then
            Log(("  %s, %s"):format(tostring(pet[2]), tostring(pet[3])))
            Secure(('CallCompanion("CRITTER", %d)'):format(pet[1]))
            Wait(2.2)
            Secure(("TargetUnit(%q)"):format(tostring(pet[2])))
            Wait(0.3)
            Check(UnitName("target") == pet[2], "it stands here: " .. tostring(UnitName("target")))
            Look(115, 4) Shot(tostring(pet[2]))
        end
    end
    Secure('ToggleCharacter("PetPaperDollFrame")') Wait(1)
    if PetPaperDollFrameTab2 then Secure("PetPaperDollFrameTab2:Click()") Wait(1) end
    Shot("the companion page")
end

-- In the garden with these pets out, wherever the character stood before.
local function Arrive(...)
    GM(".gm off") GM(".cheat god on")
    for _, name in ipairs({ "UnitNameNPC", "UnitNameNonCombatCreatureName", "UnitNameFriendlyPetName" }) do pcall(SetCVar, name, 0) end
    for _, spell in ipairs(MINE) do GM(".learn " .. spell) end
    GM(".go xyz -13219.8 226.5 33.3 0 4.0") Wait(1)
    if UnitIsDeadOrGhost("player") then Log("dead: up again") GM(".revive") Wait(2) end   -- the dead get no menu; an earlier test may have died in the arena
    local menu = Talk(KEEPER)
    Pick(menu, "Take me to")
    Check(Until(40, function() return GetRealZoneText() == "Pet Garden" end), "in the Pet Garden")
    Wait(5)
end
local function Send(pet, first, second)
    if not Pick(Talk(pet), first) then return end
    return Pick(Options(), second)
end
local hits = {}
local ear = CreateFrame("Frame")
ear:RegisterEvent("CHAT_MSG_ADDON")
ear:SetScript("OnEvent", function(_, _, prefix, text)
    if prefix ~= "CCGAME" or not text:find("^PETG:") then return end
    hits[#hits + 1] = text
    if not text:find("^PETG:STAT") then Log(text) end
end)
local function Told(pattern, seconds, from)
    return Until(seconds, function() for i = from or 1, #hits do if hits[i]:find(pattern) then return true end end end)
end

-- The whole garden in pictures, and the fruit: full, gone, small, ripe again. Run it with $env:PETG_FRUIT = 1, a minute for each piece.
local TREES = { { -22, -20 }, { 8, 27 }, { 6, -19 }, { -26, 49 }, { -46, -25 } }
local function Under(i, out)                                        -- under the crown of tree i, or out yards from its foot, looking at the tree
    local x, y = TREES[i][1], TREES[i][2]
    local far = math.sqrt(x ^ 2 + y ^ 2)
    Go(x - (out or 5.8) * x / far, y - (out or 5.8) * y / far, 4, math.atan2(y, x))
end
parts[0] = function()
    Arrive()
    SetCVar("softTargetInteract", 3) SetCVar("SoftTargetInteractArc", 0)
    local picked = {}
    for i = 1, 5 do
        Under(i, 11) Look(0, 8) Shot("tree " .. i .. ", full")
        Under(i) Wait(1)
        local before = #system + 1
        Log("soft: " .. tostring(UnitName("softinteract")))
        Secure("RunBinding('INTERACTTARGET')")
        Check(Heard("You pick 3", 3, before), "picked three from tree " .. i)
        picked[i] = GetTime()
        if i < 3 then Under(i, 11) Wait(1.5) Shot("tree " .. i .. ", picked") end
    end
    local function Grown(i, seconds, what)
        Under(i, 11) Look(0, 8)
        while GetTime() < picked[i] + seconds do Wait(0.5) end
        Shot(("tree %d, %s after %d s"):format(i, what, GetTime() - picked[i]))
    end
    -- what was wrong on 12-31: the pond's shore, the rock in the west, the train
    Go(12, 22, 3, -1.571) Look(0, 14) Shot("the pond's shore") Look(0, 28) Shot("the pond's shore from above")
    for _, cvar in ipairs({ "hdCataSkyReflection", "hdCataReflection" }) do
        local was = GetCVar(cvar) Log(cvar .. " " .. tostring(was))
        if was and was ~= "0" then SetCVar(cvar, 0) Wait(1.5) Shot("the pond without " .. cvar) SetCVar(cvar, was) Wait(1) end
    end
    Grown(1, 40, "growing")
    Go(8, 13, 3, -2.6) Look(0, 9) Shot("the train") Look(0, 20) Shot("the train from above")
    for _, at in ipairs({ { 41, 40 }, { 12, 62 }, { -17, 61 }, { -47, 34.5 }, { -55, -4.5 }, { -41, -39.5 }, { 44, -35.5 } }) do
        Go(at[1] * .72, at[2] * .72, 14, math.atan2(at[2], at[1])) Look(0, 9) Shot(("rock at %d %d"):format(at[1], at[2]))
    end
    for turn = 0, 330, 30 do
        local a = math.rad(turn)
        Go(33 * math.cos(a), 38 * math.sin(a), 14, a) Look(0, 14) Shot("looking out, " .. turn)
    end
    Grown(2, 100, "one ripe")
    Go(0, 0, 3, 0) for turn = 0, 270, 90 do Look(turn, 45) Shot("from above, " .. turn) end
    Go(20, -34, 20, 1.5) Look(0, 14) Shot("on the ledge") Look(180, 14) Shot("on the ledge, back")
    Grown(1, 195, "ripe again")
    Under(1) Wait(1)
    local before = #system + 1
    Secure("RunBinding('INTERACTTARGET')")
    Check(Heard("You pick 3", 3, before), "three again from tree 1")
end

parts[3] = function()
    Arrive()
    local A, B = TwoOut()
    for i, course in ipairs({ "Meadow Dash", "Grand Tour" }) do    -- the shortest, and the one that goes everywhere; all five do not fit into the time a client gets
        local from = #system + 1
        Go(-28, 8, 3, 3.1) Look(0, 10)
        if Check(Send(A, "Race!", "A friendly race: " .. course), "asked for the " .. course) then
            Check(Heard("Go!", 25, from), "it starts")
            local go = GetTime()
            Wait(2) Shot(course .. ", off")
            Go(-6, 8, 6, 0) Look(180, 26)
            for shot = 1, i == 1 and 2 or 5 do Wait(9) Shot(("%s, %d s"):format(course, GetTime() - go)) end
            Check(Heard("The finish:", 160, from), ("%s is over after %d s"):format(course, GetTime() - go))
            Wait(9)
        end
    end
end

parts[5] = function()
    Arrive()
    local A, B = TwoOut()
    -- two of mine in one race
    local from = #system + 1
    Check(Send(A, "Race!", "A friendly race: Meadow Dash"), "asked for a race") Check(Send(B, "Race!", "Join the Meadow Dash"), "a second pet of mine joins")
    Check(Heard("The finish:", 90, from), "it is over") Wait(10)
    -- the cup of rank E with a trained pet
    for _, fruit in ipairs({ { -22, -20 }, { -46, -25 } }) do
        local far = math.sqrt(fruit[1] ^ 2 + fruit[2] ^ 2)
        SetCVar("softTargetInteract", 3) SetCVar("SoftTargetInteractArc", 0)
        Go(fruit[1] - 5.8 * fruit[1] / far, fruit[2] - 5.8 * fruit[2] / far, 4, math.atan2(fruit[2], fruit[1])) Wait(1)
        Secure("RunBinding('INTERACTTARGET')") Wait(0.5)
    end
    Go(-20, 8, 3, 0)
    for _ = 1, 3 do Pick(Talk(A), "Run:") Pick(Options(), "Stamina:") Wait(0.3) end
    for try = 1, 6 do
        local from = #system + 1
        Pick(Talk(A), "Pet it") Wait(1)
        if not Check(Send(A, "Race!", "The cup of rank E"), "cup, try " .. try) then break end
        Check(Heard("The finish:", 80, from), "the cup is over") Wait(1)
        if Heard("wins the race cup of rank E", 1, from) then Check(Heard("first cup of the day", 1, from), "won, and the prize of the day") Shot("the cup is won") break end
        Check(Heard("did not win this one", 1, from), "lost, and told so") Wait(9)
    end
    local menu = Talk(A) Shot("its menu after the cups") Check(menu[9]:find("rank D"), "it goes for rank D: " .. tostring(menu[9]))
end

parts[4] = function()
    Arrive()
    local A, B = TwoOut()
    local window = CenturionPetBattle
    if not Check(window, "the battle window is loaded") then return end
    local from = #hits + 1
    Go(-14, 6, 3, -1.57) Look(0, 11)
    Check(Send(A, "Battle!", "The cup of rank"), "asked for the cup")
    Go(-14, 5, 3, -1.57) Look(0, 11) Wait(1)
    Check(window:IsShown(), "the window is up") Shot("waiting for the other")
    Check(Told("^PETG:RING:3", 40, from), "the fight begins") Wait(1) Shot("the fight begins")
    -- quick moves near, by the keys
    Check(GetBindingAction("1", true) == "CLICK CenturionPetBattleMove1:LeftButton", "the key 1 is a move: " .. tostring(GetBindingAction("1", true)))
    local began, shot, stepped = GetTime(), 0, false
    while GetTime() < began + 95 and not Told("^PETG:END", 0, from) do
        CenturionPetBattleMove1:Click()
        if not stepped and GetTime() > began + 5 then CenturionPetBattleMove3:Click() stepped = true end
        Wait(1.2) shot = shot + 1
        if shot % 5 == 0 then Shot(("fighting, %d s"):format(GetTime() - began)) end
    end
    Check(Told("^PETG:END", 1, from), ("somebody won after %d s"):format(GetTime() - began)) Wait(0.5) Shot("the end")
    local landed, dodged, steps = 0, 0, 0
    for i = from, #hits do
        local damage = tonumber(hits[i]:match("^PETG:HIT:%d%^[^^]+%^(%-?%d+)$") or "")
        if damage and damage > 0 then landed = landed + 1 elseif damage == 0 then dodged = dodged + 1 elseif damage then steps = steps + 1 end
    end
    Check(landed > 5 and steps > 0, ("%d blows landed, %d dodged, %d steps"):format(landed, dodged, steps))
    Check(Told("^PETG:RING:0", 12, from), "the ring is free again") Check(not window:IsShown(), "the window is gone")
    Check(GetBindingAction("1", true) == GetBindingAction("1"), "the key 1 is mine again")
    -- two of mine
    from = #hits + 1
    Check(Send(A, "Battle!", "A friendly battle"), "a friendly battle")
    Check(Send(B, "Battle!", "Step into the ring"), "another pet of mine steps in")
    Go(-14, 5, 3, -1.57) Look(0, 11)
    Check(Told("^PETG:RING:3%^1", 40, from), "I command the first of them") Wait(6) Shot("two of mine")
    Wait(8) Shot("two of mine, left alone")
    Check(Told("^PETG:HIT:1", 15, from), "a pet without orders helps itself")
    Check(Told("^PETG:END", 95, from), "it ends") Shot("two of mine, the end")
    -- the invitation as it looks to a guest, and names that lead nowhere
    local heard = #system + 1
    Go(-41, 10, 3, 0)
    if Pick(Talk(KEEPER), "invite somebody") then
        Wait(0.5) Shot("asked for a name")
        local box = StaticPopup1EditBox
        if Check(box and box:IsVisible(), "a box for the name") then box:SetText("Nobodyatall") StaticPopup1Button1:Click() end
        Check(Heard("nobody called Nobodyatall", 4, heard), "an unknown name is refused")
    end
end

parts[6] = function()
    Arrive()
    local A, B = TwoOut()
    -- where to stand and look from, and when: on the way, and near its end
    local film = {
        { A, "Laps around the meadow", { -10, 20, 5, 1.5 }, 22, 8, 9 },
        { B, "Lengths in the pond", { 12, 10, 5, 0 }, 12, 12, 9 },
        { A, "Jump off the ledge", { -20, -16, 4, 4.2 }, 14, 9, 6 },
        { B, "Climbs up the cliff", { 8, -20, 4, 5.3 }, 12, 9, 8 },
        { A, "Walk the long way round", { -10, 25, 5, 1.0 }, 20, 9, 9 } }
    for i, drill in ipairs(film) do
        local from, at = #system + 1, drill[3]
        Go(-20, 8, 3, 0) Look(180, 9)
        Pick(Talk(drill[1]), "Pet it") Wait(1)
        local menu = Talk(drill[1])
        if i == 1 then Shot("a pet's menu") end
        Pick(menu, "Train!")
        if i < 3 then Shot("the drills") end
        if Check(Pick(Options(), drill[2]), "sent to: " .. drill[2]) then
            Go(at[1], at[2], at[3], at[4]) Look(0, drill[4])
            Wait(drill[5]) Shot(drill[2]) Wait(3) Shot(drill[2] .. ", 3 s later")
            Check(Heard("It is .+ now%.", 45, from), "it is done")
            Wait(1) Shot(drill[2] .. ", done")
        end
    end
    Go(-20, 8, 3, 0) Look(180, 9)
    local menu = Talk(A) Check(menu[7] == "Train! (worn out)", "three were enough: " .. tostring(menu[7])) Pick(menu, "Train!") Shot("worn out")
    Check(#Options() == 2, "it does not train any more")
end

parts[7] = function()
    Arrive()
    GM(".gobject target")
    local heard = #system + 1
    Go(-31.5, -14, 3, 3.9) Look(0, 7) Shot("the shrine")
    SetCVar("softTargetInteract", 3) SetCVar("SoftTargetInteractArc", 0) Wait(1)
    Log("soft: " .. tostring(UnitName("softinteract"))) Secure("RunBinding('INTERACTTARGET')") Wait(1.5)
    local window = CenturionAddonShrine
    if not Check(window and window:IsShown(), "the shrine's window opens") then return end
    local rows = {}
    for i = 1, 11 do local row = _G["CenturionAddonShrineRow" .. i] rows[i] = row:IsShown() and row.name:GetText() or "-" end
    Log("rows: " .. table.concat(rows, " | ")) Shot("the shrine's window")
    for i, addon in ipairs({ "MadosSelfTest" }) do
        local row for k = 1, 11 do local r = _G["CenturionAddonShrineRow" .. k] if r:IsShown() and r.entry and r.entry.addon == addon then row = r end end
        if Check(row, "a row for " .. addon) then
            local from = #hits + 1
            row:Click() Check(Told("^PETG:WAKES:" .. addon, 5, from), addon .. " wakes") Wait(1.6) Shot("woken: " .. addon)
        end
    end
    local from, quiet = #hits + 1, #system + 1
    CenturionAddonShrineRow6:Click() Wait(1) Check(not Told("^PETG:WAKES", 0, from), "one a day: a click on a second one does nothing")
    local used for _, region in ipairs({ window:GetRegions() }) do if region.GetText and (region:GetText() or ""):find("quiet for today") then used = true end end
    Check(used, "the window says that it is used up") Shot("used up for today")
    SendAddonMessage("CCGAMEREQ", "PETG:WAKE:Blizzard_Calendar", "WHISPER", UnitName("player")) Check(Heard("Come back tomorrow", 5, quiet), "asked all the same, the server says no") Check(not Told("^PETG:WAKES", 0, from), "and wakes nothing")
    local names = {}
    for i = 1, #hits do local name = hits[i]:match("^PETG:WAKES:[^^]+%^([^^]+)") if name then names[#names + 1] = name end end
    window:Hide() Wait(0.5) Look(0, 9) Shot("the new one beside the shrine")
    Go(-20, 8, 3, 0) DoEmote("WHISTLE") Wait(7) Look(180, 8) Shot("whistled for")
    -- its name and its menu
    local menu = Talk(names[1]) Check(#menu == 13, "its menu has thirteen lines: " .. #menu) Check(UnitName("target") == names[1], "it has its own name: " .. tostring(UnitName("target")))
    Shot("the menu of a shrine pet") Look(180, 4) Shot("a shrine pet, close")
    -- a name of its own for one that has none, here and out in the world
    -- one that can also be called by its spell
    local known, cat, others = {} for i = 1, GetNumCompanions("CRITTER") do local _, name = GetCompanionInfo("CRITTER", i) known[name] = i end
    others = select(3, TwoOut(5)) for _, name in ipairs(others) do if known[name] then cat = name end end
    for _, name in ipairs(others) do if name ~= cat and name ~= names[1] then names[#names + 1] = name end end
    Go(-20, 8, 3, 0)
    if Check(cat and Pick(Talk(cat), "Give it a name"), "it can have a name: " .. tostring(cat)) then
        local box = _G[StaticPopup_Visible("GOSSIP_ENTER_CODE") or ""]
        if Check(box and _G[box:GetName() .. "Text"]:GetText():find("What shall its name be"), "the box asks for it") then
            local edit = _G[box:GetName() .. "EditBox"] edit:SetText("Sir Purr") Shot("a name") _G[box:GetName() .. "Button1"]:Click() Wait(1)
            Secure('TargetUnit("Sir Purr")') Wait(0.6) Check(UnitName("target") == "Sir Purr", "it goes by it: " .. tostring(UnitName("target")))
            GameTooltip:SetOwner(UIParent, "ANCHOR_CURSOR") GameTooltip:SetUnit("target") Log("tooltip: " .. tostring(GameTooltipTextLeft1:GetText()) .. " | " .. tostring(GameTooltipTextLeft2:GetText())) GameTooltip:Hide()
            Look(180, 5) Shot("a pet with a name")
        end
    end
    -- away
    from = #hits + 1
    for i, place in ipairs({ "The coral shore", "The jungle hills", "The cloud isles" }) do
        Check(Pick(Talk(names[i]), "Go on an expedition"), "it could go") if i == 1 then Shot("the places") end
        Check(Pick(Options(), place), "off to " .. place) if i == 1 then Look(90, 14) Wait(1) Shot("off it goes") Look(180, 8) end
    end
    local card = CenturionPetCard
    for i = 1, 3 do
        Check(Until(30, function() return card:IsShown() end), "a card") Wait(2.2) Shot("card " .. i) CenturionPetCardWelcome:Click() Wait(0.1)
    end
    Check(Told("^PETG:CARD", 1, from), "back")
    -- everything they can find, as if it had been found
    for i, at in ipairs({ { 16.5, -9 }, { 12, 20 }, { 10, -1.5 }, { 38, 22 }, { -33, 43 }, { -16, 54 }, { -44, -17 }, { 0, 54 }, { -52, 8 }, { -40, 35 }, { 22, 46 }, { -14, 30 } }) do
        local far = math.sqrt(at[1] ^ 2 + at[2] ^ 2) local from_ = i == 1 and { 8, -14 } or i == 4 and { 27, 16 } or { at[1] - 8 * at[1] / far, at[2] - 8 * at[2] / far }
        Go(from_[1], from_[2], 6, math.atan2(at[2] - from_[2], at[1] - from_[1])) Look(20, 7) Shot("ornament " .. i)
    end
    Go(-20, 8, 3, 0) for yaw = 0, 270, 90 do Look(yaw, 20) Shot("the garden with everything, camera " .. yaw) end
    menu = Talk(KEEPER) Pick(menu, "choose") Shot("the list")
    Pick(Talk(KEEPER), "Take me back") Check(Until(40, function() return GetRealZoneText() ~= "Pet Garden" end), "outside") Wait(4)
    CallCompanion("CRITTER", known[cat] or 1) Wait(3) Secure('TargetUnit("Sir Purr")') Wait(0.5)
    Check(UnitName("target") == "Sir Purr", "out in the world it keeps its name: " .. tostring(UnitName("target"))) Look(180, 6) Shot("out in the world with its name")
end

parts[9] = function()
    GM(".gm off") GM(".cheat god on") GM(".go xyz -13205 265 22.2 0 1.571") Wait(2)
    for _, name in ipairs({ "UnitNameNPC", "UnitNameNonCombatCreatureName", "UnitNameFriendlyPetName" }) do pcall(SetCVar, name, 1) end
    Look(0, 0) CameraZoomIn(20) Wait(1) Secure("ToggleFrame(UIParent)")
    for page = 0, 27 do
        if page == 14 then GM(".go xyz -13205 265 22.2 0 4.712") Wait(1.5) end
        SendChatMessage((".modify phase %d"):format(2 ^ (page % 14 + 1)), "SAY") Wait(page == 0 and 6 or 2.2) Shot("legends " .. page)
        if page == 2 then Wait(12) Shot("the glows after a while") end
    end
    GM(".modify phase 1")
    for _, name in ipairs({ "UnitNameNPC", "UnitNameNonCombatCreatureName", "UnitNameFriendlyPetName" }) do pcall(SetCVar, name, 0) end
end

parts[8] = function()
    Arrive()
    local start = CenturionPetGamesStart
    if not Check(CenturionPetGames, "the games' window is there") then return end
    CenturionPetGames:SetPoint("CENTER", UIParent, "CENTER", 0, 40)
    local function Open(words, tag)
        local from = #hits + 1
        Pick(Talk(KEEPER), "Let us play a game") if words == "Memory" then Shot("the six games") end
        Pick(Options(), words) CloseGossip()
        return Check(Told("^PETG:GAME:" .. tag, 5, from) and CenturionPetGames:IsShown() and start:IsVisible(), words .. ": its window opens")
    end
    local function Over(tag, seconds, from)
        local ok = Check(Told("^PETG:SCORED:" .. tag, seconds, from), "game " .. tag .. " is over and counts") Wait(1) Shot("game " .. tag .. ", over") return ok
    end

    -- Memory, by somebody who remembers everything
    if Open("Memory", 3) then
        Wait(1.5) Shot("Memory, before") local from = #hits + 1 start:Click() Wait(0.5) Shot("Memory, begun")
        local cards, known, turns = {}, {}, 0
        for i = 1, 14 do cards[i] = _G["CenturionPetGamesCard" .. i] end
        local function Turn(card) if card.open or card.done then return end card:Click() known[card] = card.what Wait(0.2) end
        local function Ready() return Until(6, function() for _, c in ipairs(cards) do if c.open and not c.done then return false end end return true end) end
        while turns < 30 and not Told("^PETG:SCORED:3", 0, from) do
            turns = turns + 1
            local a, b
            for i, c in ipairs(cards) do for k = i + 1, 14 do local d = cards[k] if not c.done and not d.done and known[c] and known[c] == known[d] then a, b = c, d end end end
            if not a then for _, c in ipairs(cards) do if not c.done and not known[c] then a = c break end end end
            if not a then break end
            Turn(a)
            if turns == 3 then Shot("Memory, a card") end
            if not b then
                for _, c in ipairs(cards) do if c ~= a and not c.done and known[c] == known[a] then b = c end end
                if not b then for _, c in ipairs(cards) do if c ~= a and not c.done and not known[c] then b = c break end end end
            end
            if b then Turn(b) end
            Ready() Wait(0.1)
            -- cards on their way cannot be turned
            local waited = Until(3, function() local moving = false for _, c in ipairs(cards) do if c:GetFrameLevel() > cards[1]:GetParent():GetFrameLevel() + 4 then moving = true end end return not moving end)
            if turns == 7 then Shot("Memory, seven turns") end
        end
        Log("memory took " .. turns .. " turns") Over(3, 4, from)
    end

    -- Rock, Paper, Scissors: always the right card, if there is one
    if Open("Rock, Paper", 4) then
        Wait(1) Shot("hands, before") local from = #hits + 1 start:Click() Wait(0.6) Shot("hands, begun")
        local field, wins, last = CenturionPetGamesHand1:GetParent(), 0, 0
        local function Front()
            local best, depth for _, c in ipairs({ field:GetChildren() }) do if c.hand and c.gone and (not best or c:GetFrameLevel() > depth) then best, depth = c, c:GetFrameLevel() end end
            return best
        end
        local shot = false
        local limit = GetTime() + 34
        while GetTime() < limit and not Told("^PETG:SCORED:4", 0, from) do
            local front = Front()
            if front and front.gone == 0 then
                for i = 1, 3 do local mine = _G["CenturionPetGamesHand" .. i] if mine.hand == front.hand % 3 + 1 then mine:Click() wins = wins + 1 break end end
                if wins == 6 and not shot then shot = true Shot("hands, playing") end
            end
            Wait(0.45)
        end
        Log("hands: " .. wins) Over(4, 4, from)
    end

    -- Bounce: the spring is always under it, a little to the side
    if Open("Bounce", 5) then
        Wait(1) Shot("bounce, before") local from = #hits + 1
        CenturionPetGarden.cursor = function(g) return (g.x or 0) + (GetTime() % 4 < 2 and 9 or -9) end
        start:Click() Wait(2.4) Shot("bounce 1") Wait(4) Shot("bounce 2") Wait(12)
        CenturionPetGarden.cursor = function() return 0 end Wait(1) Shot("bounce, missed")
        if not Told("^PETG:SCORED:5", 14, from) then Log("still bouncing") end
        CenturionPetGarden.cursor = nil Over(5, 1, from)
        -- and once more, from the same window
        from = #hits + 1 start:Click() Check(Told("^PETG:GAME:5", 4, from) and Until(1, function() return not start:IsVisible() end), "again, at once") Wait(0.5) CenturionPetGames:Hide() Wait(0.3)
    end

    -- Ball: red to the left, green to the right
    if Open("Ball", 6) then
        Wait(1) Shot("ball, before") local from, aim = #hits + 1, 0
        CenturionPetGarden.cursor = function(g)
            local colour = g.held and g.held.colour or 1
            local low for column = (colour == 1 and 1 or 6), (colour == 1 and 4 or 9) do if g.columns and g.columns[column] and (not low or #g.columns[column] < #g.columns[low]) then low = column end end
            return g.left + ((low or 1) - 0.5) * 30
        end
        start:Click()
        for i = 1, 60 do Wait(0.3) CenturionPetGamesPit:Click() if i == 14 or i == 30 then Shot("ball, " .. i) end end
        CenturionPetGarden.cursor = function(g) return g.left + 4.5 * 30 end
        for i = 1, 60 do if Told("^PETG:SCORED:6", 0, from) then break end Wait(0.3) CenturionPetGamesPit:Click() end
        CenturionPetGarden.cursor = nil Over(6, 1, from) CenturionPetGames:Hide()
    end

    -- the two in the garden: pictures; the scripted players win them (visit.py)
    Go(-20, 8, 3, 0)
    local heard = #system + 1
    Pick(Talk(KEEPER), "Let us play a game") Shot("the games, played") Pick(Options(), "Three barrels") CloseGossip()
    Go(-20, 11, 3, math.pi) Look(0, 9) Shot("barrels, it hops in") Wait(1.4) Shot("barrels, they move")
    Check(Heard("Which one is it in", 20, heard), "the barrels stand still") Shot("which one")
    Secure('TargetUnit("Barrel")') Secure('InteractUnit("target")') Wait(0.7) Shot("an answer")
    Check(Heard("^Right! Once more", 1, heard) or Heard("^No, it was", 1, heard), "it was looked into")
    if Heard("^Right! Once more", 0, heard) then Wait(5) Shot("the second round") end
    Go(0, 0, 3, 0) heard = #system + 1
    Until(35, function() return Heard("You got it right", 0, heard) or Heard("bored", 0, heard) end)
    Pick(Talk(KEEPER), "Let us play a game") Pick(Options(), "Hide and seek") CloseGossip() Wait(1) Shot("hide and seek")
    local wanted
    for i = #system, 1, -1 do wanted = wanted or system[i]:match("Find ([^!]+)!") end
    Check(wanted, "one is wanted: " .. tostring(wanted))
    for i, at in ipairs({ { 9, 20 }, { -40, 30 }, { -25, -20 }, { 20, 40 } }) do Go(at[1], at[2], 3, i * 1.5) Look(0, 9) Shot("somewhere " .. i) end
    if wanted then
        Secure(("TargetUnit(%q)"):format(wanted)) Wait(0.3)
        if UnitName("target") == wanted then Secure('InteractUnit("target")') Wait(0.6) Shot("found, or not") end
    end
end

-- The field. An hour takes two seconds there, sunflowers always turn out golden and wheat one time in four (qa_realm.sh); the pets are trained (qa_farm.sh).
parts[10] = function()
    Arrive()
    Check(Heard("Poppy has a field for you", 1), "told about the field")
    SetCVar("softTargetInteract", 3) SetCVar("SoftTargetInteractArc", 0)
    for _, name in ipairs({ "softTargetNameplateInteract", "SoftTargetIconInteract" }) do pcall(SetCVar, name, 0) end
    local function Stand(tile)                                      -- 0..11, as in PlaceOf(): in front of it
        local x, y = -26 + (tile % 4 - 1.5) * 2.8, -34 + (math.floor(tile / 4) - 1) * 2.4
        SendChatMessage((".go xyz %.2f %.2f 1.7 1700 -1.571"):format(CENTRE + x, CENTRE + y + 1.1), "SAY") Wait(0.9)
    end
    local function There() return tostring(UnitName("softinteract")) end
    local function Click() Secure("RunBinding('INTERACTTARGET')") Wait(0.6) end
    local function Field(label) Go(-23.5, -27.5, 2, -1.571) Look(0, 6) Shot(label) Go(-13.5, -38, 13, 3.05) Look(0, 9) Shot(label .. ", from the ledge") end
    local function Poppy() Go(-43, 14.5, 2.5, -0.64) return Talk(KEEPER) end
    Field("the field with weeds")

    GM(".modify money 1000000")
    local money = GetMoney()
    local farm = "about my field"
    Pick(Poppy(), farm) for _, text in ipairs(Options()) do Log("  farm: " .. text) end
    Shot("the farm menu")
    for _, kind in ipairs({ "4 sunflower seeds", "4 redberries seeds", "4 pumpkin seeds", "4 moon lily seeds" }) do Pick(Options(), kind) end
    Check(money - GetMoney() == 4 * (500 + 1000 + 2000 + 3000), "paid " .. (money - GetMoney()) .. " copper for 16 seeds")
    Check(table.concat(Options(), "\n"):find("pumpkin seeds.-you have 4"), "four pumpkin seeds in the barn")
    CloseGossip()

    local tilled = 0
    for tile = 0, 11 do
        Stand(tile)
        local before = There() Click()
        if before == "Weeds" and Until(2, function() return There() == "Dry Soil" end) then tilled = tilled + 1 else Log(("tile %d: %s, then %s"):format(tile, before, There())) end
        if tile == 5 then Field("half of it is tilled") end
    end
    Check(tilled == 12, tilled .. " of 12 tiles are tilled")

    local plan = { { "Wheat", 0, 3 }, { "Sunflowers", 4, 5 }, { "Redberries", 6, 7 }, { "Pumpkins", 8, 9 }, { "Moon lilies", 10, 11 } }
    local lastPlanted = 0
    for _, what in ipairs(plan) do
        while GetTime() < lastPlanted + 16 do Wait(0.2) end         -- the next tiles get the same for 15 seconds
        for tile = what[2], what[3] do
            Stand(tile)
            local from = #system + 1
            Click()
            if tile == what[2] then
                Until(3, function() return GossipFrame:IsShown() end)
                if what[1] == "Wheat" then for _, text in ipairs(Options()) do Log("  plant: " .. text) end Shot("which seed?") end
                Check(Pick(Options(), what[1] .. ":"), "asked for " .. what[1])
            end
            Check(Heard("You plant", 3, from), "planted tile " .. tile)
        end
        lastPlanted = GetTime()
        if what[1] == "Wheat" then Field("seeds in the dry soil") end
        for tile = what[2], what[3] do
            if tile ~= 11 then Stand(tile) Click() end
        end
    end
    local from = #system + 1
    Stand(10) Click() Check(Heard("will be ripe in", 3, from), "says how long it takes")
    Field("all kinds, and one that is dry")

    local function Reap(first, last, words)
        for tile = first, last do
            Stand(tile)
            local from = #system + 1
            Click()
            Check(Heard("You harvest " .. words, 3, from), "harvested tile " .. tile)
        end
    end
    Reap(0, 3, "some wheat")
    Field("the wheat is gone")
    Field("the sunflowers are still growing")
    Stand(4) Check(Until(50, function() Click() return Heard("You harvest a sunflower, and it is made of gold", 0.5) end), "the first golden sunflower")
    Shot("gold!")
    Reap(5, 5, "a sunflower, and it is made of gold")

    -- a pet, then Poppy
    Go(-43, 14.5, 2.5, -0.64)
    local pet = TwoOut()
    from = #system + 1
    Pick(Talk(pet), "from your field") for _, text in ipairs(Options()) do Log("  feed: " .. text) end
    Shot("feeding the harvest")
    Pick(Options(), "Some wheat")
    Check(Heard("eats some wheat", 3, from), "a pet ate the wheat")
    CloseGossip()
    Pick(Poppy(), farm) for _, text in ipairs(Options()) do Log("  farm: " .. text) end
    from = #system + 1
    Pick(Options(), "Look, a golden crop")
    Check(Heard("[Dd]epleted", 4, from), "a mark for a golden crop")
    for _, text in ipairs(Options()) do Log("  farm: " .. text) end
    Check(table.concat(Options(), "\n"):find("come back tomorrow"), "one a day")
    from = #system + 1
    Pick(Options(), "Look, a golden crop")
    Check(not Heard("[Dd]epleted", 2, from), "no second one")
    money = GetMoney()
    if Pick(Options(), "Sell ") then Check(Until(3, function() return GetMoney() > money end), "sold for " .. (GetMoney() - money)) end
    CloseGossip()
    Check(Until(150, function() return Heard("waters your", 0.1) end), "a pet watered a tile")
    Field("later")
    from = #system + 1
    Stand(6) if Until(70, function() Click() return Heard("You harvest", 0.4, from) end) then Log("redberries harvested") end
    Field("at the end")
end

parts[11] = function()
    for name, value in pairs({ maxFPS = "0", maxfpsbk = "0", gxVSync = "0" }) do pcall(SetCVar, name, value) end
    local all = {}
    for spell in (PetGardenAllSpells or ""):gmatch("%d+") do all[#all + 1] = spell end
    local function Forget() for _, spell in ipairs(all) do SendChatMessage(".unlearn " .. spell, "SAY") Wait(0.05) end Wait(2) end
    Forget()
    Arrive()
    local function Frames(label)
        Go(-45, 25, 3, -0.5) Look(0, 14) Wait(3)
        local from, count = GetTime(), 0
        while GetTime() < from + 6 do count = count + 1 Wait(0) end
        Log(("FPS %s: %.0f"):format(label, count / (GetTime() - from))) Shot(label)
    end
    local learned = 0
    local function Learn(upTo) while learned < math.min(upTo, #all) do learned = learned + 1 SendChatMessage(".learn " .. all[learned], "SAY") Wait(0.06) end Wait(5) end
    Learn(12) Frames("a dozen pets") Learn(60) Frames("sixty pets") Learn(#all) Frames("all " .. #all .. " pets")
    DoEmote("WHISTLE") Wait(8) Look(180, 25) Shot("whistled for, from the front") Look(0, 40) Shot("whistled for, from above")
    Check(learned > 190, learned .. " companions learned")
    Forget()
end

-- Several of one kind, one that grows, and the window of mind control. Run it with -Chars tools\petgarden\qa_grown.sql
parts[12] = function()
    local CARRIER, CAT = 8485, "Bombay Cat"
    local function Find(item) for b = 0, 4 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemID(b, s) == item then return b, s end end end end
    GM(".learn 10673") GM(".additem " .. CARRIER .. " -20") GM(".additem " .. CARRIER .. " 4") Wait(1)
    local bag, slot = Find(CARRIER)
    if not Check(bag, "a cat carrier is in the bags") then return end
    GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER") GameTooltip:SetBagItem(bag, slot) Wait(1)
    local line for i = 1, GameTooltip:NumLines() do local text = _G["GameTooltipTextLeft" .. i]:GetText() or "" if text:find("another one moves into") then line = text end Check(text ~= ITEM_SPELL_KNOWN, "no red line: " .. text) end
    Check(line, "the tooltip says what it does: " .. tostring(line)) Shot("a carrier of a cat that is known") GameTooltip:Hide()
    Arrive()
    local window = CenturionPetControl
    if not Check(window, "the window is loaded") then return end
    local function Row(words) for i = 1, 13 do local row = _G["CenturionPetControlRow" .. i] if row:IsShown() and ((row.name:GetText() or "") .. " " .. (row.state:GetText() or "")):find(words, 1, true) then return row end end end
    local control = CenturionPetGarden.control
    local function Picked() local n = 0 for _ in pairs(control.picked) do n = n + 1 end return n end
    -- a cat grows
    Go(-20, 8, 3, 0)
    local function Cats() for _ = 1, 12 do local menu = Talk(CAT) for _, text in ipairs(menu) do if text:find("ready to grow") then return menu end end Secure("TargetNearestFriend()") Secure('InteractUnit("target")') Wait(0.8) menu = Options() for _, text in ipairs(menu) do if text:find("ready to grow") then return menu end end end end
    local menu = Cats()
    if Check(menu, "one of them is ready to grow") then
        Shot("ready to grow")
        for i, stage in ipairs({ "big", "huge", "giant" }) do
            local from = #system + 1
            if i > 1 then Secure('InteractUnit("target")') Wait(0.8) menu = Options() end
            Pick(menu, "ready to grow") Check(Heard("is " .. stage .. " now, here and wherever", 4, from), "it is " .. stage) Wait(1.5) Shot("it is " .. stage)
        end
        Secure('InteractUnit("target")') Wait(0.8) menu = Options() local more for _, text in ipairs(menu) do if text:find("grow!", 1, true) or text:find("It will be") then more = text end end Check(not more, "that is as big as it gets") Shot("the menu of a giant") Wait(6) local hearts for i = 1, 40 do local name = UnitBuff("target", i) or UnitDebuff("target", i) if name and name:find("Love") then hearts = name end end Check(not hearts, "its hearts are gone")
        -- its menu opens the window with it
        Secure('InteractUnit("target")') Wait(0.8) Pick(Options(), "Mind control!") Check(Until(3, function() return window:IsShown() end) and Picked() == 1 and control.picked["1cd9"], "its menu opens the window with it")
    end
    window:Hide() control.Pick({}) Wait(0.5)
    -- and four more move in
    for k = 2, 5 do
        local from = #system + 1
        bag, slot = Find(CARRIER) if not bag then break end
        Secure(("UseContainerItem(%d, %d)"):format(bag, slot))
        Check(Heard("You have " .. k .. " of them now", 4, from), "cat number " .. k) Wait(0.5)
    end
    Check(not Find(CARRIER), "the carriers are used up")
    -- the window, by its command
    Go(-15, 10, 3, 3.1) Look(0, 14)
    SlashCmdList["CENTURIONMINDCONTROL"]() Check(window:IsShown() and Until(4, function() return #control.pets > 12 end), "the window lists " .. #control.pets .. " pets") Wait(0.5) Shot("mind control, nobody picked")
    Check(CenturionPetControlSend:IsEnabled() ~= 1, "no orders without a pet")
    CenturionPetControlSearch:SetText("bombay") Wait(0.3) Check(#control.shown == 5, "the search finds five cats: " .. #control.shown)
    CenturionPetControlAll:Click() Check(Picked() == 5, "all of these: " .. Picked()) Shot("five cats picked")
    -- a group of them
    CenturionPetControlSave:Click() Wait(0.3)
    local box = _G[StaticPopup_Visible("CENTURION_PETGARDEN_GROUP") or ""]
    if Check(box, "it asks for a name") then _G[box:GetName() .. "EditBox"]:SetText("Army of Cats") Shot("the group's name") _G[box:GetName() .. "Button1"]:Click() end
    Check(Until(4, function() return control.groups[1] end) and control.groups[1].name == "Army of Cats" and #control.groups[1].pets == 5, "the group is there")
    CenturionPetControlSearch:SetText("") CenturionPetControlRow1:Click() Check(Picked() == 1, "a click picks one") Wait(0.3) Shot("one picked")
    CenturionPetControlGroup1:Click() Check(Picked() == 5, "the group picks five") Wait(0.3) Shot("the group picked")
    -- sent with a click on the ground
    Go(-30, 10, 3, 0) Look(0, 16)
    CenturionPetControlSend:Click() Check(control.aiming, "where to?")
    PetMoveTo("hover", CENTRE - 14, CENTRE + 10, 1) Wait(0.5) Shot("the reticle")
    PetMoveTo(CENTRE - 14, CENTRE + 10, 1) Wait(0.3) PetMoveTo("hover", CENTRE - 20, CENTRE + 4, 1) Wait(0.5) Check(control.aiming, "and the reticle is there again") Wait(1) Shot("on their way") Wait(8)
    CenturionPetControlSend:Click() PetMoveTo("hover") Check(not control.aiming, "done sending") Go(-20, 10, 3, 0) Look(0, 7) Shot("there, in ranks") Look(180, 12) Look(0, 12) Shot("there, in ranks, from further off")
    -- they follow
    window:Show() CenturionPetControlGroup1:Click() Go(-30, 12, 3, 1.3) CenturionPetControlFollow:Click() Wait(4) Look(0, 14)
    Secure("MoveForwardStart()") Wait(2) Shot("the army marches") Wait(1.5) Secure("MoveForwardStop()") Wait(2.5) Look(180, 14) Shot("the army has followed") Look(0, 14)
    Check(Row("Bombay Cat") ~= nil, "the cats are in the list")
    -- everybody
    CenturionPetControlAll:Click() Check(Picked() == #control.pets, "everybody is picked: " .. Picked()) CenturionPetControlFollow:Click() Wait(6) Look(180, 20) Shot("everybody follows") CenturionPetControlStay:Click() Wait(0.5) CenturionPetControlFree:Click()
    -- a click on one of them
    control.Pick({}) Secure('TargetUnit("player")') Wait(0.3) Secure(("TargetUnit(%q)"):format(CAT)) Wait(0.5) Check(Picked() == 1, "a pet that is my target is picked: " .. Picked())
    window:Hide() Wait(0.3)
    -- out in the world it is as big
    Pick(Talk(KEEPER), "Take me back") Check(Until(40, function() return GetRealZoneText() ~= "Pet Garden" end), "back outside") Wait(5) Check(not window:IsShown(), "no window outside")
    for i = 1, GetNumCompanions("CRITTER") do local _, name, spell = GetCompanionInfo("CRITTER", i) if spell == 10673 then Secure(('CallCompanion("CRITTER", %d)'):format(i)) end end
    Wait(3) Look(115, 9) Shot("the giant comes along")
end

local thread, wakeAt = nil, 0
local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if PetGardenTestQuit and now > PetGardenTestQuit then PetGardenTestQuit = nil ForceQuit() end
    if not thread or now < wakeAt then return end
    local ok, wait = coroutine.resume(thread)
    if not ok then Log("LUA ERROR " .. tostring(wait)) end
    if coroutine.status(thread) == "dead" then
        thread = nil
        Log(("RESULT part %d done, %d screenshots"):format(PART, shots))
        PetGardenTestQuit = now + 1
    else
        wakeAt = now + (wait or 0)
    end
end)
function PetGardenTestStart() thread = coroutine.create(parts[PART]) end

MadosSelfTestScenario = {
    { "wait", 3 },
    { "run", "PetGardenTestStart()" },
}
