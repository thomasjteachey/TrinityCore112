-- Gear paint (client: WorldClient/GearPainting.cpp and CenturionGearPaint.lua; server: Centurion.GearPaint.Enable).
-- Madosprobe in the desert of Tanaris on the private test realm, through gear_paint_run.sh, which puts the PART in.
--   1  the transmogrifier's menu without and with transmog, painting with the mouse, undo, eraser, turning; no token,
--      then one: the price, the picture in the world, transmog off and on, a second look at the window.
--   2  helm, shoulders, cape and weapons: each painted, what hides them, clear and undo on one alone, drawn and
--      sheathed, taken off and put on again, transmog off and on; a gallery of weapons as the window stands them up.
--      The one-piece choice. The same helm and breastplate once more: clean. Two axes of one look, one of them painted.
--   3  after a new login: the paint is still there; another player's paint (a bot: needs the throwaway server build of
--      gear_paint_run.sh), the option that hides it, washing it off
--      at the vendor, .gearpaint wipe.
--   4  a painted cloak through the auction house and the mail and back on; paint on a Wildforged helm.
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

-- What stands around the test's place may attack; and in a fight no addon may change the gear, this one too.
local function Calm()
    GM(".gm on")
    for _ = 1, 5 do
        if not UnitAffectingCombat("player") then return end
        GM(".combatstop")
        Wait(0.5)
    end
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
listener:RegisterEvent("UI_ERROR_MESSAGE")
listener:SetScript("OnEvent", function(_, event, a, b)
    if event == "UI_ERROR_MESSAGE" then return Log("game says: " .. tostring(a)) end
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
local function BySlot()                                         -- the open painting: cells by inventory slot
    local slots = {}
    for slot, cells in (select(8, MadosQAGearPaint())):gmatch("(%d+)=(%d+)") do slots[tonumber(slot)] = tonumber(cells) end
    return slots
end
local function Slots(unit) return " " .. (select(9, MadosQAGearPaint(unit))) end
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
    before = Cells()
    Swatch(0xC23FB0)
    CenturionGearPaintOpacity:SetValue(40)
    Check(CenturionGearPaintOpacityText:GetText() == "Opacity: 40%", CenturionGearPaintOpacityText:GetText())
    Drag("LeftButton", 0.45, 0.45, 0.44, 0.2, 1)
    Drag("LeftButton", 0.55, 0.45, 0.56, 0.2, 1)
    Check(Cells() > before, "thin paint on both legs: " .. Cells())
    Wait(0.5)
    Shot("window, thin paint on the legs")
    CenturionGearPaintFrame.undo:Click()
    CenturionGearPaintFrame.undo:Click()
    CenturionGearPaintOpacity:SetValue(100)
    Drag("LeftButton", 0.45, 0.45, 0.44, 0.2, 1)
    Drag("LeftButton", 0.55, 0.45, 0.56, 0.2, 1)
    Wait(0.5)
    Shot("window, the same in full")
    CenturionGearPaintFrame.undo:Click()
    CenturionGearPaintFrame.undo:Click()
    CenturionGearPaintOpacity:SetValue(40)
    Drag("LeftButton", 0.55, 0.45, 0.56, 0.2, 1)        -- thin, to be seen in the world too
    CenturionGearPaintOpacity:SetValue(100)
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

local function AcceptBind()
    for i = 1, STATICPOPUP_NUMDIALOGS do
        local popup = _G["StaticPopup" .. i]
        if popup:IsShown() and popup.which:find("EQUIP_BIND") then _G["StaticPopup" .. i .. "Button1"]:Click() end
    end
    Wait(0.4)
end
local function IsWorn(item)
    for slot = 1, 19 do if GetInventoryItemID("player", slot) == item then return true end end
    return false
end
local function Wear(item)
    if UnitAffectingCombat("player") then Log("in a fight") Calm() end
    if GetItemCount(item) == 0 then GM(".additem " .. item) Wait(0.3) end
    Until(3, function() return GetItemInfo(item) end)
    EquipItemByName(item)
    Wait(0.4)
    AcceptBind()
    if IsWorn(item) then return end
    Log(("not put on: %s, count %d, dead %s, fighting %s, casting %s, cursor %s"):format(item, GetItemCount(item),
        tostring(UnitIsDeadOrGhost("player")), tostring(UnitAffectingCombat("player")), tostring((UnitCastingInfo("player"))), tostring((GetCursorInfo()))))
    for i = 1, STATICPOPUP_NUMDIALOGS do local popup = _G["StaticPopup" .. i] if popup:IsShown() then Log("popup: " .. tostring(popup.which)) end end
    ClearCursor()
    for bag = 0, 4 do for s = 1, GetContainerNumSlots(bag) do
        if GetContainerItemID(bag, s) == item then
            Log(("it is in bag %d at %d, locked %s"):format(bag, s, tostring((select(3, GetContainerItemInfo(bag, s))))))
            UseContainerItem(bag, s)
            Wait(0.5)
            AcceptBind()
            Log("used from the bag: " .. tostring(IsWorn(item)))
            if not IsWorn(item) then
                PickupContainerItem(bag, s)
                Log("on the cursor: " .. tostring((GetCursorInfo())))
                AutoEquipCursorItem()
                Wait(0.5)
                AcceptBind()
                Log("from the cursor: " .. tostring(IsWorn(item)))
            end
            return
        end
    end end
end
local function Cloak()                                          -- the test character had it hidden
    Log("shows its cloak: " .. tostring(ShowingCloak()))
    if not ShowingCloak() then ShowCloak(1) Wait(1.5) end
    Check(ShowingCloak(), "the cloak shows")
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
    if GetContainerNumSlots(1) == 0 then Wear(4500) end         -- a bag: the backpack is full of what others test with
    for _, item in ipairs(OVER) do Wear(item) end
    for _, item in ipairs({ SWORD, SHIELD, BOW }) do Wear(item) end
    Cloak()
    for _, slot in ipairs({ 1, 3, 15, 16, 17, 18 }) do Log("slot " .. slot .. ": " .. tostring((GetInventoryItemLink("player", slot)))) end
    for _, slot in ipairs({ 1, 3, 15, 16, 17, 18 }) do
        local want = ({ [1] = OVER[1], [3] = OVER[2], [15] = OVER[3], [16] = SWORD, [17] = SHIELD, [18] = BOW })[slot]
        if not Check((GetInventoryItemLink("player", slot) or ""):find("item:" .. want .. ":"), "wears " .. want) then return end
    end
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
    -- one piece alone
    View(0)
    local before = BySlot()
    Check(before[1] and before[3] and before[15] and before[16] and before[17] and before[18], "each item has its own: " .. (select(8, MadosQAGearPaint())))
    window.ChooseOnly(5)
    Swatch(0x1FA39A)
    Drag("LeftButton", 0.3, 0.75, 0.7, 0.75, 0.6)
    Drag("LeftButton", 0.5, 0.92, 0.5, 0.15, 0.9)
    local after = BySlot()
    local others = true
    for _, slot in ipairs({ 1, 3, 4, 6, 7, 8, 9, 10, 15 }) do others = others and before[slot] == after[slot] end
    Check((after[5] or 0) > (before[5] or 0) and others, "only the chest took paint: " .. (select(8, MadosQAGearPaint())))
    Wait(0.7)
    Shot("window, only the chest")
    ToggleDropDownMenu(1, nil, CenturionGearPaintOnly)
    Wait(0.3)
    Shot("the list of pieces")
    CloseDropDownMenus()
    window.ChooseOnly(7)
    Drag("LeftButton", 0.5, 0.92, 0.5, 0.15, 0.9)
    CenturionPaint_Clear(7)
    Check(not BySlot()[7] and BySlot()[5] == after[5], "clear on the legs alone")
    window.ChooseOnly(nil)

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

    -- the paint is on the item: another one of the same look is clean
    Log("painted slots: " .. Slots("player"))
    for _, one in ipairs({ { OVER[1], 1, 11, "helm" }, { ARMOR[1], 5, nil, "breastplate" } }) do
        local item, slot, link, name = unpack(one)
        Check(Carries(Slots("player"), slot), "a painted " .. name)
        GM(".additem " .. item)
        Wait(0.5)
        local bag, at
        for b = 0, 1 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemID(b, s) == item then bag, at = b, s end end end
        if Check(bag, "a second " .. name) then
            local function Swap()
                PickupContainerItem(bag, at)
                EquipCursorItem(slot)
                Wait(0.4)
                for i = 1, STATICPOPUP_NUMDIALOGS do
                    local popup = _G["StaticPopup" .. i]
                    if popup:IsShown() and popup.which:find("EQUIP_BIND") then _G["StaticPopup" .. i .. "Button1"]:Click() end
                end
                Wait(1.2)
            end
            Swap()
            Check(not Carries(Slots("player"), slot) and not (link and Carries(Items("player"), link)), "the second " .. name .. " is clean: " .. Slots("player"))
            Shot("world, the same " .. name .. " without paint")
            Swap()
            Check(Carries(Slots("player"), slot) and (not link or Carries(Items("player"), link)), "the first " .. name .. " has its paint")
            Shot("world, the painted " .. name .. " again")
            PickupContainerItem(bag, at)                -- or Wear() below may take the clean one
            DeleteCursorItem()
            Wait(0.7)
        end
    end

    -- other items keep their own look, and the painted ones come back as they were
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
    -- two axes of one look: paint the right one alone
    GM(".learn 674")
    GM(".additem " .. OTHER_SWORD .. " 2")
    for _, hand in ipairs({ 16, 17 }) do
        EquipItemByName(OTHER_SWORD, hand)
        Wait(0.5)
        for i = 1, STATICPOPUP_NUMDIALOGS do
            local popup = _G["StaticPopup" .. i]
            if popup:IsShown() and popup.which:find("EQUIP_BIND") then _G["StaticPopup" .. i .. "Button1"]:Click() end
        end
        Wait(0.7)
    end
    View(1)
    Swatch(0xF29BC1)
    CenturionGearPaintSize:SetValue(60)
    for _, x in ipairs({ 0.35, 0.5, 0.65 }) do Drag("LeftButton", x, 0.95, x, 0.05, 0.5) end
    Wait(0.4)
    Shot("two axes: the right one painted")
    View(2)
    Shot("two axes: the left one is clean")
    Check((BySlot()[16] or 0) > 0 and not BySlot()[17], "only one of the two axes has paint: " .. (select(8, MadosQAGearPaint())))
    window.save:Click()
    Wait(0.4)
    Shot("the price for one axe")
    Accept()
    Check(Told("has been painted", 20), "bought")
    CloseGossip()
    ClearTarget()
    ToggleSheath()
    Wait(2)
    local axes = Items("player")
    if not Carries(axes, 1) then ToggleSheath() Wait(2) axes = Items("player") end
    Check(Carries(axes, 1) and not Carries(axes, 2), "in the world too: " .. axes)
    UIParent:Hide()
    Look(180, 3.2) Shot("world, two axes, one painted")
    UIParent:Show()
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
        Check(Carries(Items("target"), "cape", 11, 5, 6), "on what they carry too: " .. Items("target"))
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

parts[4] = function()
    local CLOAK, AUCTIONEER, WILDFORGED = 2570, 8661, 302464
    if GetContainerNumSlots(1) == 0 then Wear(4500) end
    GM(".additem " .. TOKEN .. " 2")
    GM(".modify money 100000")
    GM(".npc add temp 110228")
    GM(".go xyz -7096 -3770 10 1 3.14")
    Wait(3)
    Wear(CLOAK)
    Cloak()
    if not Has(Menu(), "Paint my gear") then Pick("Transmog display") end
    if not OpenWindow() then return end
    CenturionGearPaintFrame.ChooseOnly(15)
    Drag("RightButton", 0.2, 0.5, 0.2 + math.pi / 0.012 / 320, 0.5, 0.6)
    Swatch(0xC23FB0)
    CenturionGearPaintSize:SetValue(60)
    for _, x in ipairs({ 0.4, 0.5, 0.6 }) do Drag("LeftButton", x, 0.7, x, 0.2, 0.5) end
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Accept()
    Check(Told("has been painted", 20), "bought")
    CloseGossip()
    Wait(1)
    Check(Carries(Items("player"), "cape"), "a painted cloak")
    PickupInventoryItem(15) PutItemInBackpack()
    Wait(1)
    Check(not Carries(Slots("player"), 15), "taken off")

    GM(".npc add temp " .. AUCTIONEER)
    Wait(1)
    Secure('TargetUnit("Auctioneer Beardo")')
    Wait(0.3)
    Secure('InteractUnit("target")')
    if not Check(Until(4, function() return AuctionFrame and AuctionFrame:IsShown() end), "the auction house opens") then return end
    for b = 0, 1 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemID(b, s) == CLOAK then PickupContainerItem(b, s) end end end
    ClickAuctionSellItemButton()
    Wait(0.5)
    Secure("StartAuction(100, 200, 1, 1, 1)")
    Wait(2)
    GetOwnerAuctionItems(0)
    Wait(1.5)
    Check(GetItemCount(CLOAK) == 0 and GetNumAuctionItems("owner") > 0, "the cloak is on auction")
    for i = 1, GetNumAuctionItems("owner") do
        if GetAuctionItemInfo("owner", i) == GetItemInfo(CLOAK) then Secure(("CancelAuction(%d)"):format(i)) break end
    end
    Wait(2)
    AuctionFrame:Hide()
    GM(".mailbox")
    Wait(1)
    CheckInbox()
    Wait(2)
    for i = GetInboxNumItems(), 1, -1 do
        if GetInboxItem(i, 1) == GetItemInfo(CLOAK) then TakeInboxItem(i, 1) Wait(1.5) end
    end
    if Check(GetItemCount(CLOAK) == 1, "back from the mail") then
        Wear(CLOAK)
        Wait(1)
        Check(Carries(Items("player"), "cape") and Carries(Slots("player"), 15), "and still painted: " .. Items("player"))
        CloseMail()
        UIParent:Hide()
        Look(0, 3.2) Shot("world, the cloak after auction and mail")
        UIParent:Show()
    end

    -- a Wildforged helm from the backpack: its name and its bonuses are rolled, the paint goes on it all the same
    local bag, at
    if GetInventoryItemID("player", 1) == WILDFORGED then PickupInventoryItem(1) PutItemInBackpack() Wait(1) end
    for b = 0, 1 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemID(b, s) == WILDFORGED then bag, at = b, s end end end
    if not Check(bag, "a Wildforged helm: " .. tostring(bag and GetContainerItemLink(bag, at))) then return end
    local link = GetContainerItemLink(bag, at)
    PickupContainerItem(bag, at)
    EquipCursorItem(1)
    Wait(1.5)
    Check(GetInventoryItemLink("player", 1) == link, "put on")
    if not OpenWindow() then return end
    CenturionGearPaintFrame.ChooseOnly(1)
    Swatch(0xE8641B)
    CenturionGearPaintSize:SetValue(60)
    for _, y in ipairs({ 0.9, 0.84, 0.78 }) do Drag("LeftButton", 0.35, y, 0.65, y, 0.5) end
    Wait(0.4)
    Log("on the Wildforged helm: " .. (select(8, MadosQAGearPaint())))
    Shot("window, a Wildforged helm painted")
    told = {}
    CenturionGearPaintFrame.save:Click()
    Wait(0.4)
    Accept()
    Check(Told("has been painted", 20), "bought")
    CloseGossip()
    Wait(1)
    Check(Carries(Slots("player"), 1) and Carries(Items("player"), 11), "the Wildforged helm is painted: " .. Slots("player"))
    Check(GetInventoryItemLink("player", 1) == link, "and is the same item as before")
    PickupInventoryItem(1) PutItemInBackpack()
    Wait(1)
    Check(not Carries(Slots("player"), 1), "taken off")
    for b = 0, 1 do for s = 1, GetContainerNumSlots(b) do if GetContainerItemLink(b, s) == link then bag, at = b, s end end end
    PickupContainerItem(bag, at)
    EquipCursorItem(1)
    Wait(1.5)
    Check(Carries(Slots("player"), 1) and Carries(Items("player"), 11), "and on again, painted")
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
function GearPaintTestStart() thread = coroutine.create(function() Calm() parts[PART]() end) end

MadosSelfTestScenario = {
    { "wait", 3 },
    { "run", "GearPaintTestStart()" },
}
