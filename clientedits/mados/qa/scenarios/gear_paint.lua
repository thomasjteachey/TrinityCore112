-- Gear paint (client: WorldClient/GearPainting.cpp and CenturionGearPaint.lua; server: Centurion.GearPaint.Enable).
-- Madosprobe in the desert of Tanaris on the private test realm, through gear_paint_run.sh, which puts the PART in.
--   1  the transmogrifier's menu without and with transmog, painting with the mouse, undo, eraser, turning; no token,
--      then one: the price, the picture in the world, transmog off and on, a second look at the window.
--   2  after a new login: the paint is still there; another player's paint (a bot: needs the throwaway server build of
--      gear_paint_run.sh), the option that hides it, washing it off
--      at the vendor, .gearpaint wipe.
-- "CHECK ok" and "CHECK FAIL" lines are the result; every screenshot is logged as "shot N ...".
local PART = 1

local VENDOR, TOKEN = "Vashti", 201448
local ARMOR = { 16865, 16863, 16864, 16867, 16862, 16861 }     -- Might: chest, hands, waist, legs, feet, wrists
local Secure = MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f PNT %s"):format(GetTime(), text))
end
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
    return ok
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()

local shotCount, burstUntil, burstNext, burstRate = 0, 0, 0, 8
local function Wait(seconds) coroutine.yield(seconds) end
local function Shot(label)
    shotCount = shotCount + 1
    Log(("shot %d %s"):format(shotCount, label))
    Screenshot()
    Wait(0.15)
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        Wait(0)
    end
    return true
end
local function GM(command)
    SendChatMessage(command, "SAY")
    Wait(0.7)
end

local told, system = {}, {}
hooksecurefunc(UIErrorsFrame, "AddMessage", function(_, text) table.insert(told, text) Log("told: " .. tostring(text)) end)
local function Told(pattern, seconds)
    return Until(seconds or 4, function()
        for _, text in ipairs(told) do if text:find(pattern) then return true end end
    end)
end
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_SYSTEM")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:SetScript("OnEvent", function(_, event, a, b)
    if event == "CHAT_MSG_SYSTEM" then
        table.insert(system, a)
        Log("system: " .. a:sub(1, 160))
    elseif a == "CCGAME" and b:find("^PAINT:") then
        Log("realm: " .. b:sub(1, 90))
    end
end)

local function Painted(unit) return (MadosQAGearPaint(unit)) and true or false end
local function Cells() return (select(2, MadosQAGearPaint())) end
local function Numbers(what) Log(("dab %s, %d cells: %s"):format(what, Cells(), tostring((select(4, MadosQAGearPaint()))))) end

-- ------------------------------------------------------------------ the camera
SetCVar("cameraViewBlendStyle", 2)
SetCVar("cameraSmoothStyle", 0)
SetCVar("cameraDistanceMoveSpeed", 50)
local flipped = 0
local function Look(yaw, distance)
    SetView(2)                                      -- the game's own: 10 degrees down, 5.55 yards
    local off = distance - 5.55
    if off > 0 then CameraZoomOut(off) else CameraZoomIn(-off) end
    FlipCameraYaw(yaw - flipped)
    flipped = yaw
    Wait(1)
end

-- ------------------------------------------------------------------ the vendor
local function Menu()
    if GossipFrame:IsShown() then CloseGossip() Wait(0.5) end
    Secure(("TargetUnit(%q)"):format(VENDOR))
    Wait(0.2)
    Secure('InteractUnit("target")')
    local options = {}
    if not Until(4, function() return GossipFrame:IsShown() and GetNumGossipOptions() > 0 end) then
        Log("no menu; target " .. tostring(UnitName("target")))
        return options
    end
    Wait(0.3)
    local all = { GetGossipOptions() }
    for i = 1, #all, 2 do options[#options + 1] = all[i] end
    return options
end
local function Has(options, words)
    for i, text in ipairs(options) do if text:find(words, 1, true) then return i end end
end
local function Pick(words)
    local at = Has(Menu(), words)
    if at then SelectGossipOption(at) Wait(1) end
    return at
end

-- ------------------------------------------------------------------ the mouse, as the window sees it
local mouse = {}
local realCursor, realButton = GetCursorPosition, IsMouseButtonDown
function GetCursorPosition() if mouse.x then return mouse.x, mouse.y end return realCursor() end
function IsMouseButtonDown(button) if mouse.x then return mouse.button == button end return realButton(button) end
local function At(x, y)                             -- 0 to 1 over the picture, from the bottom left
    -- Measured on the frame around the model: what the window itself asks the model for is part of the test.
    local around = CenturionGearPaintModel:GetParent()
    local scale = around:GetEffectiveScale()
    mouse.x = (around:GetLeft() + 5 + x * (around:GetWidth() - 10)) * scale
    mouse.y = (around:GetBottom() + 5 + y * (around:GetHeight() - 10)) * scale
end
local function Drag(button, x1, y1, x2, y2, seconds)
    local model = CenturionGearPaintModel
    mouse.button = button
    At(x1, y1)
    model:GetScript("OnMouseDown")(model, button)
    local from = GetTime()
    repeat
        Wait(0)
        local part = math.min(1, (GetTime() - from) / seconds)
        At(x1 + (x2 - x1) * part, y1 + (y2 - y1) * part)
    until part == 1
    Wait(0.05)
    model:GetScript("OnMouseUp")(model, button)
    mouse.x, mouse.button = nil, nil
end
local function Swatch(rgb)
    for _, swatch in ipairs(CenturionGearPaintFrame.swatches) do if swatch.rgb == rgb then swatch:Click() return end end
end
local function Accept()
    for i = 1, STATICPOPUP_NUMDIALOGS do
        local popup = _G["StaticPopup" .. i]
        if popup:IsShown() and popup.which == "CENTURION_GEAR_PAINT" then
            Log("asks: " .. popup.text:GetText():gsub("\n", " "))
            _G["StaticPopup" .. i .. "Button1"]:Click()
            return true
        end
    end
end

local parts = {}

parts[1] = function()
    GM(".learn 750")                                -- plate
    for _, item in ipairs(ARMOR) do
        if GetItemCount(item) == 0 then GM(".additem " .. item) end
    end
    Wait(1)
    for _, item in ipairs(ARMOR) do EquipItemByName(item) Wait(0.4) end
    GM(".npc add temp 110228")
    GM(".go xyz -7096 -3770 10 1 3.14")
    Wait(3)
    Check(GetItemCount(TOKEN) == 0, "no token to begin with")

    -- transmog off: nothing to paint
    local options = Menu()
    Check(Has(options, "Transmog display: |cffff2020OFF") or Has(options, "OFF"), "transmog begins off")
    Check(#options > 0 and not Has(options, "Paint my armor"), "transmog off: no painting in the menu")
    Shot("menu, transmog off")
    Check(Pick("Transmog display"), "turned transmog on")
    options = Menu()
    Check(Has(options, "Paint my armor"), "transmog on: painting is in the menu")
    Check(not Has(options, "Wash the paint"), "nothing to wash yet")
    Shot("menu, transmog on")
    Check(not Painted("player"), "not painted yet")

    Check(Pick("Paint my armor"), "asked the vendor to paint")
    if not Check(Until(5, function() return CenturionGearPaintFrame and CenturionGearPaintFrame:IsShown() end), "the window opens") then return end
    Wait(2.5)
    Shot("window, clean")
    Check(Cells() == 0, "it begins without paint")
    local model = CenturionGearPaintModel
    Log(("dab model %.1f x %.1f at %.1f %.1f, brush %s"):format(model:GetWidth(), model:GetHeight(), model:GetLeft(), model:GetBottom(), tostring(CenturionGearPaintSize:GetValue())))

    Burst("painting", 11)
    Swatch(0xC81E1E)
    Drag("LeftButton", 0.42, 0.68, 0.58, 0.68, 0.8)
    Numbers("red")
    Drag("LeftButton", 0.42, 0.63, 0.58, 0.63, 0.8)
    Numbers("red again")
    local red = Cells()
    Check(red > 600, "the brush leaves paint as wide as it is: " .. red .. " cells")
    Swatch(0x2A6FDB)
    Drag("LeftButton", 0.45, 0.45, 0.44, 0.2, 1)
    Drag("LeftButton", 0.41, 0.42, 0.40, 0.2, 1)
    local blue = Cells()
    Check(blue > red, "and more of it on one leg: " .. blue)
    Swatch(0xF5E663)
    CenturionGearPaintSize:SetValue(8)
    Drag("LeftButton", 0.36, 0.72, 0.48, 0.55, 0.8)
    Numbers("yellow, fine")
    CenturionGearPaintSize:SetValue(20)
    Wait(1)
    Shot("window, painted from the front")
    local before = Cells()
    Drag("LeftButton", 0.45, 0.5, 0.55, 0.5, 0.4)
    Wait(0.3)
    CenturionGearPaintFrame.undo:Click()
    Check(Cells() == before, "undo takes one stroke back")
    CenturionGearPaintEraser:Click()
    Drag("LeftButton", 0.47, 0.68, 0.53, 0.63, 0.4)
    Check(Cells() < before, "the eraser takes paint off: " .. Cells())
    Wait(0.5)
    Shot("window, erased a spot")
    CenturionGearPaintFrame.undo:Click()
    CenturionGearPaintEraser:Click()
    Drag("RightButton", 0.2, 0.5, 0.2 + math.pi / 0.012 / 320, 0.5, 1.5)
    Wait(0.7)
    Shot("window, from behind")
    Swatch(0x2F8F2F)
    Drag("LeftButton", 0.42, 0.66, 0.58, 0.6, 0.8)
    Wait(0.7)
    Shot("window, painted from behind")
    for _ = 1, 4 do CenturionGearPaintModel:GetScript("OnMouseWheel")(CenturionGearPaintModel, 1) end
    Wait(0.7)
    Shot("window, close")
    Drag("LeftButton", 0.4, 0.5, 0.6, 0.5, 0.5)
    Wait(0.7)
    Shot("window, painted close")

    -- without the price, then with it
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Shot("the price")
    Check(Accept(), "it asks before it takes the price")
    Check(Told("do not have enough", 15), "no token: refused")
    Check(CenturionGearPaintFrame:IsShown() and CenturionGearPaintFrame.save:IsEnabled() == 1, "and the window stays, ready to try again")
    GM(".additem " .. TOKEN .. " 3")
    Wait(1)
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Check(Accept(), "asks again")
    Check(Told("has been painted", 20), "bought")
    Wait(1)
    Check(GetItemCount(TOKEN) == 2, "one token gone, as for one transmogrified piece: " .. GetItemCount(TOKEN) .. " left")
    Check(not CenturionGearPaintFrame:IsShown(), "the window closes")
    Check(Until(5, function() return Painted("player") end), "painted in the world")
    CloseGossip()
    ClearTarget()
    UIParent:Hide()
    Look(180, 4)
    Shot("world, front")
    Look(0, 4)
    Shot("world, back")
    Look(180, 4)
    UIParent:Show()
    Wait(0.5)

    -- with transmog
    options = Menu()
    Check(Has(options, "Wash the paint"), "now there is something to wash")
    Pick("Transmog display")
    Check(Until(4, function() return not Painted("player") end), "transmog off: the paint is gone")
    Wait(1)
    Shot("world, transmog off")
    Pick("Transmog display")
    Check(Until(4, function() return Painted("player") end), "transmog on: it is back")

    Pick("Paint my armor")
    Wait(2)
    Check(Cells() > 0, "the window opens with the painting: " .. tostring(Cells()))
    Shot("window, second time")
    told = {}
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Accept()
    Check(Told("already looks like that", 3) and GetItemCount(TOKEN) == 2, "the same again costs nothing")
    CenturionPaint_Begin()
    CenturionPaint_Clear()
    Wait(1)
    CenturionGearPaintFrame:Hide()
    Wait(1)
    Check(Painted("player"), "closed without paying: the old paint stays")
    Shot("world, after a change that was not bought")

    -- changing armor keeps it on what is worn
    PickupInventoryItem(5) PutItemInBackpack()
    Wait(1.5)
    Shot("world, without the breastplate")
    EquipItemByName(ARMOR[1])
    Wait(1.5)
    Check(Painted("player"), "painted again with the breastplate back on")
end

parts[2] = function()
    Check(Until(15, function() return Painted("player") end), "painted after a new login")
    GM(".go xyz -7106 -3770 10 1 3.14")             -- the open sand
    Wait(1)
    SetWhoToUI(1)
    SendWho("")
    Wait(2)
    local bot
    for i = 1, GetNumWhoResults() do
        local name = GetWhoInfo(i)
        Log("who: " .. tostring(name))
        if not bot and name ~= "Madosprobe" then
            GM(".summon " .. name)
            Wait(3)
            Secure(("TargetUnit(%q)"):format(name))
            Wait(0.3)
            if UnitName("target") == name and UnitIsPlayer("target") then bot = name end
            if bot then GM(".freeze") end               -- or they walk off
        end
    end
    FriendsFrame:Hide()
    if Check(bot, "another player is here: " .. tostring(bot)) then
        Check(Until(6, function() return Painted("target") end), "their paint shows")
        Log("they wear " .. tostring(UnitRace("target")) .. " " .. tostring(UnitClass("target")))
        UIParent:Hide()
        Look(0, 0)                                  -- through my own eyes, from both sides
        for i, place in ipairs({ "-7102.5 -3770 10 1 3.14", "-7109.5 -3770 10 1 0" }) do
            GM(".go xyz " .. place)
            Wait(1.5)
            Shot("another player, painted, side " .. i)
        end
        UIParent:Show()
        SetCVar("gearPaintShowOthers", 0)
        Check(Until(3, function() return UnitName("target") == bot and not Painted("target") end), "the option hides it")
        Check(Painted("player"), "but not my own")
        Wait(0.7)
        Shot("another player, option off")
        SetCVar("gearPaintShowOthers", 1)
        Check(Until(3, function() return Painted("target") end), "and shows it again")
        GM(".unfreeze " .. bot)
    end
    ClearTarget()

    -- washed off at the vendor, for nothing; a new painting costs a token again
    GM(".go xyz -7096 -3770 10 1 3.14")
    Wait(1)
    GM(".npc add temp 110228")
    Wait(1)
    local tokens = GetItemCount(TOKEN)
    Check(Pick("Wash the paint"), "asked the vendor to wash it off")
    local sure
    for i = 1, STATICPOPUP_NUMDIALOGS do
        local popup = _G["StaticPopup" .. i]
        if popup:IsShown() and popup.which == "GOSSIP_CONFIRM" then sure = i end
    end
    if Check(sure, "it asks first") then
        Check(Painted("player"), "still painted while it asks")
        Shot("wash it off?")
        _G["StaticPopup" .. sure .. "Button1"]:Click()
    end
    Check(Until(4, function() return not Painted("player") end), "washed off")
    Check(GetItemCount(TOKEN) == tokens, "washing is free")
    Check(not Has(Menu(), "Wash the paint"), "nothing left to wash")
    Pick("Paint my armor")
    Wait(2.5)
    Check(Cells() == 0, "the window begins clean again")
    Swatch(0x2A6FDB)
    Drag("LeftButton", 0.42, 0.66, 0.58, 0.66, 0.5)
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Accept()
    Check(Until(15, function() return Painted("player") end), "painted anew")
    Wait(1)
    Check(GetItemCount(TOKEN) == tokens - 1, "for one token")
    CloseGossip()

    GM(".gearpaint wipe Madosprobe")
    Check(Until(4, function() return not Painted("player") end), "a game master wiped mine")
    Wait(0.7)
    Shot("world, wiped")
end

local thread, wakeAt = nil, 0
local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / burstRate, now)
        shotCount = shotCount + 1
        Screenshot()
    elseif burstUntil > 0 and now >= burstUntil then
        burstUntil = 0
        Log(("burst ends at shot %d"):format(shotCount))
    end
    if GearPaintTestQuit and now > GearPaintTestQuit then GearPaintTestQuit = nil ForceQuit() end
    if not thread or now < wakeAt then return end
    local ok, wait = coroutine.resume(thread)
    if not ok then Log("LUA ERROR " .. tostring(wait)) end
    if coroutine.status(thread) == "dead" then
        thread = nil
        Log(("RESULT part %d done, %d screenshots"):format(PART, shotCount))
        GearPaintTestQuit = now + 1
    else
        wakeAt = now + (wait or 0)
    end
end)
function GearPaintTestStart() thread = coroutine.create(parts[PART]) end

MadosSelfTestScenario = {
    { "wait", 3 },
    { "run", "GearPaintTestStart()" },
}
