-- The Context Window, which says what is on the big screen nearby: off for everybody, turned on and moved in Edit Mode, its
-- switch in Options > Interface > Display, and no text of it names the arena.
-- Half a minute, run like arena_screen.lua, but with -Drive arena_screen_idle_drive.sh (nothing on the screen).
local Look = CenturionArenaScreen_GetState

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SCREEN %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()

local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        wait(0)
    end
    return true
end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end

local CVAR = "contextWindow"
local script = coroutine.create(function()
    wait(4)
    Log("START")
    local bar = CenturionContextWindow
    Check(GetCVarDefault(CVAR) == "0", "off is the default")
    SetCVar(CVAR, 0)
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    Check(not bar:IsShown(), "beside the arena there is no Context Window")
    Shot("off")

    CenturionEditMode_Open()
    wait(0.3)
    local box
    for _, one in ipairs({ CenturionEditModeOverlays:GetChildren() }) do
        if one.sys and one.sys.key == "ContextWindow" then box = one end
    end
    Check(box and box:IsVisible() and box.label:GetText() == "Context Window", "Edit Mode has its box, while it is off")
    Check(box:GetBottom() >= CenturionEditModeManager:GetTop(), "the window of Edit Mode does not cover it")
    box:GetScript("OnMouseDown")(box, "LeftButton")
    box:GetScript("OnMouseUp")(box, "LeftButton")
    local page = CenturionEditModeSettings.pages.ContextWindow
    Check(page and page:IsVisible() and not page.controls[1]:GetChecked(), "its page has the switch, off")
    Shot("edit mode, off")
    page.controls[1]:Click()
    Check(GetCVar(CVAR) == "1" and bar:IsVisible(), "turned on there")

    -- no mouse in a test: the box is told where the cursor is
    local Cursor, scale = GetCursorPosition, UIParent:GetEffectiveScale()
    local x, y = box:GetCenter()
    local cx, cy = x * scale, y * scale
    GetCursorPosition = function() return cx, cy end
    box:GetScript("OnMouseDown")(box, "LeftButton")
    cx, cy = (x - 300) * scale, (y - 260) * scale
    wait(0.2)
    box:GetScript("OnMouseUp")(box, "LeftButton")
    GetCursorPosition = Cursor
    local nx, ny = box:GetCenter()
    Check(math.abs(nx - x + 300) < 12 and math.abs(ny - y + 260) < 12, ("dragged by %.0f, %.0f"):format(nx - x, ny - y))
    page.controls[2]:SetValue(130)
    wait(0.2)
    Check(math.abs(bar:GetScale() - 1.3) < 0.01, "and made bigger")
    nx, ny = box:GetCenter()                        -- it grows from its anchor, so its middle has moved
    Shot("edit mode, on and moved")
    CenturionEditModeSave:Click()
    wait(0.2)
    for i = 1, STATICPOPUP_NUMDIALOGS do
        local popup = _G["StaticPopup" .. i]
        if popup:IsShown() and tostring(popup.which):find("EDITMODE") then
            _G[popup:GetName() .. "EditBox"]:SetText("ContextTest")
            _G[popup:GetName() .. "Button1"]:Click()
        end
    end
    wait(0.2)
    CenturionEditModeManager:Hide()
    wait(0.5)
    local saved = CENTURION_EDIT_MODE.layouts.ContextTest
    Check(saved and saved.ContextWindow and saved.ContextWindow.point, "saved with the layout")
    local bx, by = bar:GetCenter()
    Check(bar:IsVisible() and math.abs(bx * 1.3 - nx) < 2 and math.abs(by * 1.3 - ny) < 2, "it stays there after Edit Mode")
    Check(bar.title:GetText() == "Context Window", "and says: " .. tostring(bar.title:GetText()) .. " / " .. tostring(bar.line:GetText()))
    bar:GetScript("OnEnter")(bar)
    local said = { bar.title:GetText(), bar.line:GetText() }
    for i = 1, GameTooltip:NumLines() do table.insert(said, _G["GameTooltipTextLeft" .. i]:GetText()) end
    said = table.concat(said, " / ")
    Check(not said:lower():find("arena"), "it names no place: " .. said)
    Shot("in play")
    bar:GetScript("OnLeave")(bar)
    bar:Click()
    Check(CenturionArenaScreenFrame and CenturionArenaScreenFrame:IsShown(), "a click opens the list")
    CenturionArenaScreenFrame:Hide()

    InterfaceOptionsFrame_OpenToCategory(InterfaceOptionsDisplayPanel)
    wait(0.5)
    local check = CenturionContextWindowCheck
    Check(check and check:IsVisible() and check:GetChecked(), "the options page has the switch, and it is on")
    local lowest = check:GetBottom()
    for _, section in pairs(InterfaceOptionsDisplayPanel.sections) do lowest = math.min(lowest, section:GetBottom()) end
    Check(lowest > InterfaceOptionsDisplayPanel:GetBottom(), "and the page still fits")
    Shot("the options page")
    check:Click()
    wait(0.3)
    Check(GetCVar(CVAR) == "0" and not bar:IsShown(), "turned off there")
    InterfaceOptionsFrame:Hide()

    for character, layout in pairs(CENTURION_EDIT_MODE.active) do
        if layout == "ContextTest" then CENTURION_EDIT_MODE.active[character] = nil end
    end
    CENTURION_EDIT_MODE.layouts.ContextTest = nil
    Log("DONE")
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 120}, {"quit"} }
