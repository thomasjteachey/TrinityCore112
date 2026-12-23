-- Loaded last by test_edit_mode.py.
local function frame(name, parent)
    local f = CreateFrame("Frame", name, parent or UIParent)
    f:SetPoint("CENTER")
    return f
end
local dock = frame("GENERAL_CHAT_DOCK")
local second = frame("ChatFrame2")
function FCFDock_GetChatFrames() return { ChatFrame1, second } end
local xp = frame("MainMenuBarMaxLevelBar", MainMenuBar)
local keyring = frame("KeyRingButton", MainMenuBarArtFrame)
local settings = CenturionEditModeSettings
local function press(f) f.scripts.OnClick(f) end
local function pick(f, value)
    for _, item in ipairs(f.menu) do
        if item.arg1 == value then item.func(nil, value) return end
    end
    error("missing option " .. value)
end
local function center(f)
    local l,b,r,t = f:ScreenRect()
    return (l+r)/2, (b+t)/2
end
local function contains(f, x, y)
    local l,b,r,t = f:ScreenRect()
    return x >= l and x <= r and y >= b and y <= t
end

CENTURION_EDIT_MODE = {
    snap = false, active = { ["Centurion-Tester"] = "Mine" },
    layouts = { Mine = { ResTimer = { point = "TOPLEFT", x = 100, y = -200 },
        hidden = { ClassicBar = true, MainBar = true, EnergyTicker = true, MultiBarBottomLeft = true } } },
}
CENTURION_COMBO_POINTS = "target"
TargetFrame:Hide()
FireEvent("PLAYER_LOGIN")
CenturionEditMode_Open()
local boxes = {}
for _, box in ipairs(CenturionEditModeOverlays.children) do boxes[box.sys.key] = box end

local function selectBox(key)
    local o = boxes[key]
    assert(o.mouse and o:IsVisible(), key)
    if settings.sys ~= o.sys then
        o.scripts.OnMouseDown(o, "LeftButton")
        o.scripts.OnMouseUp(o, "LeftButton")
    end
    assert(settings.sys == o.sys)
    return settings.pages[key].controls
end
local function show(key, on)
    local controls = selectBox(key)
    local c = controls[#controls]
    assert(c.def.label == "Show in this layout" and (not c:GetChecked()) == on, key)
    c:SetChecked(on)
    press(c)
    assert(boxes[key]:IsVisible(), key .. " must stay selectable")
end
local function checkMain(key)
    for _, c in ipairs(selectBox(key)) do
        assert(c.def.type ~= "check" and c.def.key ~= "visibility")
    end
    assert(MainMenuBar:IsVisible() and ActionButton1:IsVisible() and ActionButton1.alpha == 1)
end
local function hitCombo(parent, pip)
    local o = boxes.ComboPoints
    local x,y = center(pip)
    assert(contains(o,x,y) and contains(boxes[parent],x,y))
    assert(o:GetFrameLevel() > boxes[parent]:GetFrameLevel())
    assert(o:GetWidth() >= 100 and o:GetHeight() >= 26)
    selectBox("ComboPoints")
end

checkMain("ClassicBar")
assert(not ComboFrame:IsShown() and not CenturionPlayerComboFrame:IsShown())
hitCombo("TargetFrame", ComboPoint3)
assert(ComboFrame:GetRight() == TargetFrame:GetRight()-44 and ComboFrame:GetTop() == TargetFrame:GetTop()-9)
TargetFrame:Show()
MOCK.combo = 3
FireEvent("UNIT_COMBO_POINTS", "player")
assert(ComboFrame:IsVisible())
show("ComboPoints", false)
CENTURION_COMBO_POINTS, MOCK.rank = "dynamic", 1
FireEvent("PLAYER_TALENT_UPDATE")
assert(CenturionPlayerComboFrame:IsShown() and not CenturionPlayerComboFrame:IsVisible())
show("ComboPoints", true)
hitCombo("PlayerFrame", CenturionPlayerComboFrame)
assert(CenturionPlayerComboFrame:IsVisible() and not ComboFrame:IsShown())
CENTURION_COMBO_POINTS = "target"
FireEvent("PLAYER_TARGET_CHANGED")
local o = boxes.ComboPoints
local x,y = center(ComboPoint3)
MOCK.cursorX, MOCK.cursorY = x,y
o.scripts.OnMouseDown(o, "LeftButton")
MOCK.cursorX, MOCK.cursorY = x+200, y-160
o.scripts.OnUpdate(o, .016)
o.scripts.OnMouseUp(o, "LeftButton")
local tx,ty = center(ComboPoint3)
assert(math.abs(tx-x-200)<0.1 and math.abs(ty-y+160)<0.1)
CENTURION_COMBO_POINTS = "character"
FireEvent("PLAYER_TARGET_CHANGED")
assert(math.abs(center(CenturionPlayerComboFrame)-tx)<0.1)
press(CenturionEditModeResetPosition)
hitCombo("PlayerFrame", CenturionPlayerComboFrame)
print("Combo point overlap, zero points, modes, drag and reset passed")

TestTicker:Show()
assert(not TestTicker:IsVisible())
show("EnergyTicker", true)
assert(TestTicker:IsVisible())
for key, group in pairs({
    PlayerFrame = {PlayerFrame}, TargetFrame = {TargetFrame}, FocusFrame = {FocusFrame},
    PartyFrames = {PartyMemberFrame1, PartyMemberFrame4}, Buffs = {BuffFrame, TemporaryEnchantFrame},
    Chat = {ChatFrame1, second, dock}, Objectives = {WatchFrame}, Minimap = {MinimapCluster},
    CastBar = {CastingBarFrame}, StanceBar = {ShapeshiftButton1}, PetBar = {PetActionButton1},
    ResTimer = {TestResTimer},
}) do
    show(key, false)
    for _, f in ipairs(group) do assert(not f:IsVisible(), key) end
    assert(CenturionPlayerComboFrame:IsVisible())
    show(key, true)
    for _, f in ipairs(group) do assert(f:IsVisible(), key) end
end
pick(selectBox("ClassicBar")[1], "modern")
checkMain("MainBar")
show("XPBar", false)
show("MicroMenu", false)
show("Bags", false)
assert(not MainMenuExpBar:IsVisible() and not xp:IsVisible() and not CharacterMicroButton:IsVisible())
assert(not MainMenuBarBackpackButton:IsVisible() and not keyring:IsVisible())
checkMain("MainBar")
press(CenturionEditModeSave)
pick(CenturionEditModeLayoutDropDown, "Classic")
assert(MainMenuExpBar:IsVisible() and CharacterMicroButton:IsVisible() and keyring:IsVisible())
pick(CenturionEditModeLayoutDropDown, "Mine")
assert(not keyring:IsVisible() and not MainMenuExpBar:IsVisible())
show("Bags", true)
press(CenturionEditModeRevert)
assert(not keyring:IsVisible())
print("Layout visibility, grouped frames, recovery and required Action Bar 1 passed")

for i, suffix in ipairs({"BottomLeft", "BottomRight", "Right", "Left"}) do
    local name = "MultiBar"..suffix
    local controls = selectBox(name)
    assert(#controls == 7 and controls[1].def.label == "Show this bar")
    local stock = _G["InterfaceOptionsActionBarsPanel"..(i == 4 and "RightTwo" or suffix)]
    for _, on in ipairs({true,false,true}) do
        controls[1]:SetChecked(on)
        press(controls[1])
        assert((not MOCK.toggles[i]) == (not on) and stock:GetValue() == (on and "1" or "0"))
        assert(_G[name]:IsVisible() == on and not MOCK.drivers[_G[name]])
    end
    assert(not CenturionEditModeSave:IsEnabled(), "bar switches must not edit the layout")
end
pick(selectBox("MultiBarLeft")[2], "combat")
assert(MOCK.drivers[MultiBarLeft])
local right = selectBox("MultiBarRight")[1]
right:SetChecked(false)
press(right)
assert(not MOCK.drivers[MultiBarLeft] and not MultiBarLeft:IsVisible())
assert(not selectBox("MultiBarLeft")[1]:IsEnabled())
checkMain("MainBar")
print("Stock action-bar toggles, settings cache and right-bar dependency passed")
