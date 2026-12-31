-- The Pet Garden (map 1700, src/server/scripts/Custom/pet_garden.cpp) and the Random Pet box, on the private test realm:
--   tools\petgarden\qa_run.ps1 -Exe <WowClient64.exe automation build>
-- PART 1  the keeper by GamBot, the way in, the garden from all sides, petting, fruit, feeding, a race, choosing pets, the way out
-- PART 2  boxes opened, the pets in them learned and called; every one of Forever's companions beside the player, one picture each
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
    Secure(("TargetUnit(%q)"):format(name))
    Wait(0.2)
    Secure('InteractUnit("target")')
    if not Until(4, function() return GossipFrame:IsShown() and GetNumGossipOptions() > 0 end) then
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

local parts = {}
parts[1] = function()
    GM(".gm off") GM(".cheat god on")
    GM(".go xyz -13219.8 226.5 33.3 0 4.0") Wait(1)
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
    local pet = "Snowy Wolf Pup"
    menu = Talk(pet)
    Check(#menu == 7, "a pet's menu has its seven lines: " .. #menu) Shot("a pet's menu")
    Pick(menu, "Pet it") Shot("petted") Wait(0.7) Shot("petted, later")
    menu = Talk(pet) Pick(menu, "Run:") Check(Heard("eats the orange", 3), "it ate") Shot("fed")
    Pick(Options(), "Power:")
    Check(UnitName("target") == pet, "still my target")
    GameTooltip:SetOwner(UIParent, "ANCHOR_CURSOR") GameTooltip:SetUnit("target") Log("tooltip: " .. tostring(GameTooltipTextLeft1:GetText()) .. " | " .. tostring(GameTooltipTextLeft2:GetText())) GameTooltip:Hide()
    menu = Talk(pet)
    Pick(menu, "Race!")
    Go(-44, 4, 3, 0) Look(0, 9) Shot("race, line-up") Wait(3) Shot("race, countdown")
    Until(20, function() return Heard("Go!", 0.1) end)
    local go = GetTime()
    local function At(second, label) while GetTime() < go + second do Wait(0) end Shot("race, " .. second .. " s: " .. label) end
    At(1, "off") At(4, "running")
    Go(14, 27, 3, -0.6) Look(0, 9) for _, t in ipairs({ 14, 17, 20, 23, 26 }) do At(t, "the pond") end
    Go(12, -32, 14, 0.6) Look(0, 9) for _, t in ipairs({ 32, 35, 38, 41 }) do At(t, "the rocks") end
    Go(-20, -24, 3, -1.3) Look(0, 9) for _, t in ipairs({ 47, 50, 53, 56, 59 }) do At(t, "the cliff") end
    Go(-33, 0, 3, 3.0) Look(0, 9) for _, t in ipairs({ 64, 67, 70 }) do At(t, "the finish") end
    Check(Heard("The finish:", 45), "a result came") Wait(3) Shot("race, after")
    -- choosing
    menu = Talk(KEEPER) Check(#menu == 3, "the keeper inside has three lines: " .. #menu)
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
