-- Gear paint (client: WorldClient/GearPainting.cpp and CenturionGearPaint.lua; server: Centurion.GearPaint.Enable).
-- Madosprobe in the desert of Tanaris on the private test realm, through gear_paint_run.sh, which puts the PART in.
--   1  the transmogrifier's menu without and with transmog, painting with the mouse, undo, eraser, turning; no token,
--      then one: the price, the picture in the world, transmog off and on, a second look at the window.
--   2  helm, shoulders, cape and weapons: each painted, what hides them, clear and undo on one alone, drawn and
--      sheathed, taken off and put on again, transmog off and on; a gallery of weapons as the window stands them up.
--   3  after a new login: the paint is still there; another player's paint (a bot: needs the throwaway server build of
--      gear_paint_run.sh), the option that hides it, washing it off
--      at the vendor, .gearpaint wipe.
-- "CHECK ok" and "CHECK FAIL" lines are the result; every screenshot is logged as "shot N ...".
local PART = 1

local VENDOR, TOKEN = "Vashti", 201448
local ARMOR = { 16865, 16863, 16864, 16867, 16862, 16861 }     -- Might: chest, hands, waist, legs, feet, wrists
local OVER = { 16866, 16868, 13340 }                            -- Might: helm, shoulders; a cape
local SWORD, OTHER_SWORD, SHIELD, BOW = 18348, 871, 12602, 17069
local GALLERY = {                                               -- item, the window's view of it, a name
    { 17066, 2, "round shield" }, { 18816, 1, "dagger" }, { 17182, 1, "two-handed mace" }, { 18842, 1, "staff" },
    { 17072, 3, "gun" }, { 18738, 3, "crossbow" },
}
local SKILLS = { 196, 197, 198, 199, 200, 201, 202, 227, 264, 266, 1180, 5011, 9116 }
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
local function Items(unit) return " " .. (select(5, MadosQAGearPaint(unit))) end
local function PieceCells() return (select(6, MadosQAGearPaint())) end
local function Numbers(what) Log(("dab %s, %d and %d cells: %s"):format(what, Cells(), PieceCells(), tostring((select(4, MadosQAGearPaint()))))) end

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
    Check(#options > 0 and not Has(options, "Paint my gear"), "transmog off: no painting in the menu")
    Shot("menu, transmog off")
    Check(Pick("Transmog display"), "turned transmog on")
    options = Menu()
    Check(Has(options, "Paint my gear"), "transmog on: painting is in the menu")
    Check(not Has(options, "Wash the paint"), "nothing to wash yet")
    Shot("menu, transmog on")
    Check(not Painted("player"), "not painted yet")

    Check(Pick("Paint my gear"), "asked the vendor to paint")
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

    Pick("Paint my gear")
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

local function Wear(item)
    if GetItemCount(item) == 0 then GM(".additem " .. item) Wait(0.3) end
    EquipItemByName(item)
    Wait(0.5)
end
local function OpenWindow()
    Check(Pick("Paint my gear"), "asked the vendor to paint")
    local open = Until(5, function() return CenturionGearPaintFrame and CenturionGearPaintFrame:IsShown() end)
    Wait(2)
    return Check(open, "the window opens")
end
local function View(at)
    CenturionGearPaintFrame.views[at]:Click()
    Wait(1)
end
local function Carries(items, ...)
    for i = 1, select("#", ...) do
        if not items:find(" " .. select(i, ...) .. " ", 1, true) then return false end
    end
    return true
end
local function Gains(what, stroke)
    local before = PieceCells()
    stroke()
    Numbers(what)
    Check(PieceCells() > before, ("paint on the %s: %d cells more"):format(what, PieceCells() - before))
end

parts[2] = function()
    for _, spell in ipairs(SKILLS) do SendChatMessage(".learn " .. spell, "SAY") Wait(0.15) end
    Wait(1)
    for _, item in ipairs(OVER) do Wear(item) end
    for _, item in ipairs({ SWORD, SHIELD, BOW }) do Wear(item) end
    for _, slot in ipairs({ 1, 3, 15, 16, 17, 18 }) do Log("slot " .. slot .. ": " .. tostring(GetInventoryItemLink("player", slot))) end
    GM(".additem " .. TOKEN .. " 3")
    GM(".npc add temp 110228")
    GM(".go xyz -7096 -3770 10 1 3.14")
    Wait(3)
    if not Has(Menu(), "Paint my gear") then Pick("Transmog display") end
    if not OpenWindow() then return end
    local window = CenturionGearPaintFrame
    View(0)
    Shot("window, all that is worn")

    Burst("painting the pieces", 14)
    CenturionGearPaintSize:SetValue(26)
    Swatch(0xF29BC1)
    Gains("helm", function() Drag("LeftButton", 0.44, 0.88, 0.56, 0.88, 0.7) Drag("LeftButton", 0.44, 0.84, 0.56, 0.84, 0.7) end)
    Swatch(0x8BC34A)
    Gains("shoulders", function() Drag("LeftButton", 0.24, 0.77, 0.42, 0.8, 0.7) end)
    Wait(0.3)
    Shot("window, helm and shoulders painted")
    Drag("RightButton", 0.2, 0.5, 0.2 + math.pi / 0.012 / 320, 0.5, 1)
    Swatch(0xF5E663)
    Gains("cape", function() Drag("LeftButton", 0.42, 0.66, 0.58, 0.3, 0.9) Drag("LeftButton", 0.58, 0.66, 0.42, 0.3, 0.9) end)
    Wait(0.5)
    Shot("window, cape painted")
    CenturionGearPaintCape:Click()
    Wait(0.7)
    Shot("window, cape put away")
    local body, pieces = Cells(), PieceCells()
    Drag("LeftButton", 0.45, 0.6, 0.55, 0.6, 0.4)
    Check(Cells() > body and PieceCells() == pieces, "without the cape the brush finds the back")
    CenturionGearPaintCape:Click()
    Drag("RightButton", 0.2 + math.pi / 0.012 / 320, 0.5, 0.2, 0.5, 0.6)
    CenturionGearPaintHelm:Click()
    CenturionGearPaintShoulders:Click()
    Wait(0.7)
    Shot("window, helm and shoulders put away")
    CenturionGearPaintHelm:Click()
    CenturionGearPaintShoulders:Click()
    Wait(0.5)

    for i, name in ipairs({ "sword", "shield", "bow" }) do
        Check(window.views[i]:IsEnabled() == 1, "there is a view of the " .. name)
        View(i)
        Shot("view, " .. name)
        Swatch(i == 1 and 0xC81E1E or i == 2 and 0x2A6FDB or 0xE8641B)
        Gains(name, function() Drag("LeftButton", 0.5, 0.95, 0.5, 0.05, 0.9) Drag("LeftButton", 0.3, 0.6, 0.7, 0.6, 0.7) end)
        Wait(0.5)
        Shot("view, " .. name .. " painted")
        Drag("RightButton", 0.2, 0.5, 0.2 + math.pi / 0.012 / 320, 0.5, 0.6)
        Wait(0.3)
        Shot("view, " .. name .. " from the other side")
    end
    -- clear and undo touch what the window shows
    View(1)
    body, pieces = Cells(), PieceCells()
    CenturionPaint_Begin()
    CenturionPaint_Clear()
    Wait(0.3)
    Check(Cells() == body and PieceCells() < pieces and PieceCells() > 0, ("clear on the sword leaves the rest: %d of %d"):format(PieceCells(), pieces))
    Shot("view, sword cleared")
    window.undo:Click()
    Wait(0.3)
    Check(PieceCells() == pieces, "undo brings it back")
    View(0)
    Shot("window, all of it")

    window.save:Click()
    Wait(0.4)
    Accept()
    Check(Told("has been painted", 20), "bought")
    CloseGossip()
    ClearTarget()
    Wait(1.5)
    Check(GetItemCount(TOKEN) >= 2, "for one token: " .. GetItemCount(TOKEN) .. " left")
    local sheathed = Items("player")
    Log("painted items, sheathed: " .. sheathed)
    Check(Carries(sheathed, "cape", 11, 5, 6), "helm, both shoulders and cape are painted in the world")
    UIParent:Hide()
    Look(180, 3.2) Shot("world, front, sheathed")
    Look(0, 3.2) Shot("world, back, sheathed")
    ToggleSheath()
    Wait(2)
    Log("painted items, drawn: " .. Items("player"))
    Check(Carries(Items("player"), 1, 0), "sword and shield painted when drawn")
    Look(180, 3.2) Shot("world, front, drawn")
    Look(120, 3.2) Shot("world, side, drawn")
    ToggleSheath()                                  -- the ranged one
    Wait(2)
    Log("painted items, ranged: " .. Items("player"))
    Shot("world, side, ranged")
    UIParent:Show()
    ToggleCharacter("PaperDollFrame")
    Wait(1.5)
    Shot("the character window")
    ToggleCharacter("PaperDollFrame")

    -- other items keep their own look, and the painted ones come back as they were
    Wear(OTHER_SWORD)
    PickupInventoryItem(1) PutItemInBackpack()
    Wait(1.5)
    local other = Items("player")
    Check(not Carries(other, 11) and Carries(other, 5, 6, "cape"), "no helm: the rest stays painted: " .. other)
    Wear(OVER[1])
    Wear(SWORD)
    Wait(1)
    Check(Carries(Items("player"), 11), "helm on again: painted again: " .. Items("player"))
    Menu()
    Pick("Transmog display")
    Check(Until(4, function() return Items("player") == " " end), "transmog off: no item has paint: " .. Items("player"))
    Wait(0.5)
    Shot("world, transmog off")
    Pick("Transmog display")
    Check(Until(4, function() return Carries(Items("player"), "cape", 11, 5, 6) end), "transmog on: all back: " .. Items("player"))

    -- how the window stands up other weapons, while it is open
    if not OpenWindow() then return end
    Check(PieceCells() == pieces, "the window opens with all of it: " .. PieceCells())
    for _, one in ipairs(GALLERY) do
        Wear(one[1])
        Wait(0.7)
        if Check(window.views[one[2]]:IsEnabled() == 1, "a view of the " .. one[3]) then
            View(one[2])
            Shot("gallery, " .. one[3])
        end
    end
    window:Hide()
    Wear(SWORD) Wear(SHIELD) Wear(BOW)
    Wait(1)
    Log("painted items at the end: " .. Items("player") .. ", textures " .. tostring((select(7, MadosQAGearPaint()))))
end

parts[3] = function()
    Check(Until(15, function() return Painted("player") end), "painted after a new login")
    Check(Until(5, function() return Carries(Items("player"), "cape", 11, 5, 6) end), "the pieces too: " .. Items("player"))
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
        Wait(1)
        Check(Items("target") ~= " ", "on what they carry too: " .. Items("target"))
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
        Check(Until(3, function() return UnitName("target") == bot and not Painted("target") and Items("target") == " " end), "the option hides it")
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
    Check(Until(4, function() return not Painted("player") and Items("player") == " " end), "washed off")
    Check(GetItemCount(TOKEN) == tokens, "washing is free")
    Check(not Has(Menu(), "Wash the paint"), "nothing left to wash")
    Pick("Paint my gear")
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
