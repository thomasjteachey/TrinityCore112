-- Click Cast Bindings, part 1: the window. Run with
--   -Character Madoshunt -Sql scenarios\click_cast_setup.sql -Place '1770.4,346.6,-62.2,6.09'
-- (Undercity War Quarter, 14 yd in front of the Expert's Training Dummy.) Part 2 is
-- click_cast_relog.lua: the saved bindings after a new login, and a click on each unit frame.
-- A  first open: the window, its About box, the spellbook to its right
-- B  a spell from the spellbook into the open slot, a mouse button on it, the row it unbinds
-- C  Add Binding, modifier keys, the macro window to the left with its buttons locked
-- D  an action dragged in on the cursor, a pet spell from the pet book
-- E  closing with changes asks first; Save stores the profile and puts the panels back
-- F  the Click Casting button in the Key Bindings window
-- G  one click on the target frame casts the bound spell
-- The harness cannot move the mouse: every click is the widget's own click handler, run as the
-- client's code (MadosQASecure), with the modifier keys stood in for. "CHECK ok/FAIL" lines
-- in MadosSelfTestLog are the verdict.
local DUMMY = "Expert's Training Dummy"

function CCLog(text)
    table.insert(MadosSelfTestLog, "CC " .. text)
end
seterrorhandler(function(message) CCLog("LUA ERROR " .. tostring(message)) end)

function CCCheck(what, got, want)
    CCLog(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

-- Runs code as the client's own (a hardware click is not add-on code either). An error in it
-- reaches the error handler above.
function S(code) MadosQASecure(code) end

local function Plain(text)
    return (tostring(text or ""):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", ""))
end

CCPrelude = [==[
CCQA = {}
local real = MakeModifiers
function MakeModifiers() return CCQA.mods or real() end
local function Plain(text)
    return (tostring(text or ""):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", ""))
end
function CCQA.Line(title)
    for _, line in ipairs(CenturionClickBindings.Lines()) do
        if line.Icon and line.row and Plain((CenturionClickBindings.RowText(line.row))) == title then return line end
    end
end
function CCQA.Slot()
    for _, line in ipairs(CenturionClickBindings.Lines()) do
        if line.row and line.row.kind == CenturionClickBindings.KIND.NewSlot then return line end
    end
end
function CCQA.Click(frame, button, mods)
    CCQA.mods = mods or 0
    frame:Click(button)
    CCQA.mods = nil
end
function CCQA.Book(name, book)
    book = book or BOOKTYPE_SPELL
    if SpellBookFrame.bookType ~= book then ToggleSpellBook(book) end
    local tabs = (book == BOOKTYPE_SPELL) and GetNumSpellTabs() or 1
    for tab = 1, tabs do
        if book == BOOKTYPE_SPELL then _G["SpellBookSkillLineTab" .. tab]:Click() end
        for page = 1, 12 do
            for index = 1, SPELLS_PER_PAGE do
                local button = _G["SpellButton" .. index]
                local slot = SpellBook_GetSpellID(button:GetID())
                if button:IsShown() and button:IsEnabled() == 1 and slot <= MAX_SPELLS and GetSpellName(slot, book) == name then return button end
            end
            if SpellBookNextPageButton:IsEnabled() ~= 1 then break end
            SpellBookNextPageButton:Click()
        end
    end
end
function CCQA.Macro(name)
    MacroFrameTab2:Click()
    for index = 1, 36 do
        local label = _G["MacroButton" .. index .. "Name"]
        if label and label:GetText() == name then return _G["MacroButton" .. index] end
    end
end
function CCQA.BookIndex(name)
    local found
    for index = 1, 400 do
        local spell = GetSpellName(index, BOOKTYPE_SPELL)
        if not spell then break end
        if spell == name then found = index end
    end
    return found
end
]==]

local sent, mark = {}, 0
local listener = CreateFrame("Frame")
for _, event in ipairs({ "UNIT_SPELLCAST_SENT", "UNIT_SPELLCAST_SUCCEEDED", "UNIT_SPELLCAST_FAILED", "UI_ERROR_MESSAGE",
    "ADDON_ACTION_BLOCKED", "ADDON_ACTION_FORBIDDEN" }) do
    listener:RegisterEvent(event)
end
listener:SetScript("OnEvent", function(_, event, a, b, c, d)
    if event == "UNIT_SPELLCAST_SENT" then
        if a == "player" and b ~= "Auto Shot" then
            table.insert(sent, { spell = b, target = d })
            CCLog(("%.2f SENT %s -> %s"):format(GetTime(), tostring(b), tostring(d)))
        end
    elseif event == "UI_ERROR_MESSAGE" or event:find("^ADDON") then
        CCLog(("%.2f %s %s %s"):format(GetTime(), event, tostring(a), tostring(b or "")))
    elseif b ~= "Auto Shot" then
        CCLog(("%.2f %s %s %s"):format(GetTime(), event, tostring(a), tostring(b)))
    end
end)
function CCMark() mark = #sent end
function CCSent() local last = sent[#sent] return #sent > mark and (last.spell .. " -> " .. tostring(last.target)) or "nothing" end

function CCRows(tag)
    local parts = {}
    for _, row in ipairs(CenturionClickBindings.Rows()) do
        local title, binding = CenturionClickBindings.RowText(row)
        parts[#parts + 1] = Plain(title) .. (row.info and (" [" .. Plain(binding) .. "]") or "")
    end
    CCLog(tag .. " rows: " .. table.concat(parts, " | "))
end

function CCRow(title)
    for _, row in ipairs(CenturionClickBindings.Rows()) do
        local name, binding = CenturionClickBindings.RowText(row)
        if row.info and Plain(name) == title then return Plain(binding) end
    end
    return "no row"
end

function CCProfile()
    local parts = {}
    for _, info in ipairs(C_ClickBindings.GetProfileInfo()) do
        local name = info.type == 2 and ("macro " .. tostring(GetMacroInfo(info.actionID)))
            or info.type == 3 and (info.actionID == 1 and "Target" or "Menu") or tostring(GetSpellInfo(info.actionID))
        parts[#parts + 1] = ("%s%s=%s(%d)"):format(info.modifiers > 0 and (GetStringFromModifiers(info.modifiers) .. "-") or "", info.button, name, info.type)
    end
    table.sort(parts)
    return table.concat(parts, ", ")
end

-- A character macro that leaves a mark when it runs and casts at a unit it names itself.
function CCMakeMacro()
    S([==[if GetMacroIndexByName("CCQA") == 0 then
        CreateMacro("CCQA", 1, "/script CCQA_MacroRan = (CCQA_MacroRan or 0) + 1\n/cast [@player] Lesser Heal", 1)
    end]==])
    CCLog("macro CCQA at index " .. tostring(GetMacroIndexByName("CCQA")))
end

function CCExpected()
    return (CCPetSpell and ("ALT-LeftButton=" .. CCPetSpell .. "(4), ") or "")
        .. "Button4=Target(3), Button5=macro CCQA(2), CTRL-LeftButton=Mend Pet(1), LeftButton=Hunter's Mark(1), "
        .. "MiddleButton=Lesser Heal(1), RightButton=Menu(3), SHIFT-RightButton=Serpent Sting(1)"
end

-- custom rows whose icon is lit because the cursor holds something to bind
function CCLit()
    local lit, custom = 0, 0
    for _, line in ipairs(CenturionClickBindings.Lines()) do
        if line.IconHighlight and line.IconHighlight:IsShown() then lit = lit + 1 end
        if line.row and line.row.kind >= CenturionClickBindings.KIND.Custom then custom = custom + 1 end
    end
    CCLog(("lit rows %d of %d custom"):format(lit, custom))
    return lit
end

-- 1 when some spell glows and no empty or passive one does
function CCGlow()
    local glowing, wrong = 0, 0
    for index = 1, SPELLS_PER_PAGE do
        local button = _G["SpellButton" .. index]
        if button.ClickBindingHighlight and button.ClickBindingHighlight:IsShown() then
            glowing = glowing + 1
            if button:IsEnabled() ~= 1 or not _G["SpellButton" .. index .. "IconTexture"]:IsShown() then wrong = wrong + 1 end
        end
    end
    CCLog(("spells glowing %d, wrongly %d"):format(glowing, wrong))
    return glowing > 0 and wrong == 0 and 1 or 0
end

local function Shown(frame) return frame and frame:IsShown() and 1 or 0 end

function CCInfo()
    CCLog(("level %s %s, mana %s, pet %s, pet spells %s, api %s, qa %s"):format(tostring(UnitLevel("player")), tostring(select(2, UnitClass("player"))),
        tostring(UnitPower("player")), tostring(UnitName("pet")), tostring(HasPetSpells()), type(C_ClickBindings), type(MadosQASecure)))
    local known = {}
    for _, name in ipairs({ "Hunter's Mark", "Serpent Sting", "Lesser Heal", "Mend Pet", "Arcane Shot" }) do
        known[#known + 1] = name .. "=" .. tostring(CCQA.BookIndex(name))
    end
    CCLog("spellbook: " .. table.concat(known, ", "))
    S("CCQA.adopted = CenturionClickBindings.AdoptUnitFrames()")
    CCLog("frames given the click handler this call: " .. tostring(CCQA.adopted))
    for _, name in ipairs({ "PlayerFrame", "PetFrame", "TargetFrame", "TargetFrameToT", "FocusFrame", "FocusFrameToT", "PartyMemberFrame1",
        "PartyMemberFrame2", "PartyMemberFrame3", "PartyMemberFrame4", "PartyMemberFrame1PetFrame", "Boss1TargetFrame" }) do
        local frame = _G[name]
        CCCheck("click handler on " .. name, frame and frame:GetScript("OnClick") == CenturionClickBindings.UnitFrameClick and 1 or 0, 1)
    end
    -- The About box opens by itself only until it has been closed once on this account.
    CCFirst = not C_ClickBindings.GetTutorialShown()
    CCLog("first time on this account: " .. tostring(CCFirst))
end

function CCFirstOpen()
    CCCheck("A window shown", Shown(ClickBindingFrame), 1)
    CCCheck("A About box shown by itself only the first time", Shown(ClickBindingFrameTutorialFrame), CCFirst and 1 or 0)
    if not CCFirst then S("ClickBindingFrameTutorialButton:Click()") end
    CCCheck("A spellbook shown", Shown(SpellBookFrame), 1)
    CCCheck("A spellbook to the right", ClickBindingFrame:GetRight() <= SpellBookFrame:GetLeft() + 20 and 1 or 0, 1)
    CCCheck("A in click binding mode", InClickBindingMode() and 1 or 0, 1)
    CCCheck("A Add Binding off while a slot is open", ClickBindingFrameAddBindingButton:IsEnabled() or 0, 0)
    CCCheck("A profile is the default", CCProfile(), "LeftButton=Target(3), RightButton=Menu(3)")
    CCCheck("A Mouseover Cast box", ClickBindingFrame.EnableMouseoverCastCheckbox.Label:GetText(), "Mouseover Cast")
    CCLog(("A window %dx%d at %d,%d; spellbook left %d; Mouseover Cast box enabled %s, cvar %s"):format(ClickBindingFrame:GetWidth(), ClickBindingFrame:GetHeight(),
        ClickBindingFrame:GetLeft(), ClickBindingFrame:GetTop(), SpellBookFrame:GetLeft(), tostring(ClickBindingFrame.EnableMouseoverCastCheckbox:IsEnabled()),
        tostring((pcall(GetCVar, "enableMouseoverCast")))))
    CCRows("A")
end

function CCKeyRow()
    local names = { "KeyBindingFrameDefaultButton", "KeyBindingFrameClickCastingButton", "KeyBindingFrameQuickKeybindButton",
        "KeyBindingFrameUnbindButton", "KeyBindingFrameOkayButton", "KeyBindingFrameCancelButton" }
    local parts, ordered, last = {}, 1, -1
    for _, name in ipairs(names) do
        local button = _G[name]
        if button then
            parts[#parts + 1] = ("%s '%s' %d..%d"):format(name:gsub("KeyBindingFrame", ""), tostring(button:GetText()), button:GetLeft(), button:GetRight())
            if button:GetLeft() < last - 1 then ordered = 0 end
            last = button:GetRight()
        else
            parts[#parts + 1] = name .. " missing"
        end
    end
    CCLog("F key bindings row: " .. table.concat(parts, "; ") .. ("; window %d..%d"):format(KeyBindingFrame:GetLeft(), KeyBindingFrame:GetRight()))
    CCCheck("F buttons left to right without overlap", ordered, 1)
    CCCheck("F Click Casting text", KeyBindingFrameClickCastingButton and KeyBindingFrameClickCastingButton:GetText(), "Click Casting")
    CCCheck("F row inside the window", last <= KeyBindingFrame:GetRight() and 1 or 0, 1)
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "S(CCPrelude)"},
    {"run", "CCInfo()"},
    {"run", "S('C_ClickBindings.ResetCurrentProfile()')"},
    {"run", "CCMakeMacro()"},
    {"wait", 1},

    -- A
    {"run", "S('SlashCmdList.CLICKCASTING(\"\")')"}, {"wait", 2},
    {"run", "CCFirstOpen()"},
    {"shot", "A first open with the About box"},
    {"run", "S('ClickBindingFrameTutorialFrameCloseButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('A About box closed', ClickBindingFrameTutorialFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCCheck('A tutorial marked seen', C_ClickBindings.GetTutorialShown() and 1 or 0, 1)"},

    -- A: the Mouseover Cast option and its key, owned by the combat input options
    {"cvar", "enableMouseoverCast", "0"},
    {"run", "S('ClickBindingFrameEnableMouseoverCastCheckbox:Click()')"}, {"wait", 1},
    {"run", "CCCheck('A the box turns the option on', GetCVar('enableMouseoverCast'), '1')"},
    {"run", "CCCheck('A key menu shown', ClickBindingFrameMouseoverCastKeyDropdown:IsShown() and 1 or 0, 1)"},
    {"run", "CCCheck('A key menu text', UIDropDownMenu_GetText(ClickBindingFrameMouseoverCastKeyDropdown), 'None')"},
    {"run", "CCCheck('A window makes room for it', math.floor(ClickBindingFrame:GetHeight() + 0.5), 645)"},
    {"run", "S('ClickBindingFrameMouseoverCastKeyDropdownButton:Click()')"}, {"wait", 1},
    {"shot", "A Mouseover Cast on, its key menu open"},
    {"run", "S('DropDownList1Button4:Click()')"},
    {"run", "CCCheck('A key picked', GetModifiedClick('MOUSEOVERCAST'), 'SHIFT')"},
    {"run", "S('ClickBindingFrameMouseoverCastKeyDropdownButton:Click() DropDownList1Button1:Click()')"},
    {"run", "CCCheck('A key back to none', GetModifiedClick('MOUSEOVERCAST'), 'NONE')"},
    {"run", "S('ClickBindingFrameEnableMouseoverCastCheckbox:Click()')"}, {"wait", 1},
    {"run", "CCCheck('A the box turns it off', GetCVar('enableMouseoverCast'), '0')"},
    {"run", "CCCheck('A window back to its height', math.floor(ClickBindingFrame:GetHeight() + 0.5), 620)"},

    -- B
    {"run", "S([[CCQA.Book(\"Hunter's Mark\")]])"}, {"wait", 1},
    {"run", "CCCheck('B only real spells glow', CCGlow(), 1)"},
    {"shot", "B open slot, spellbook marks what can be bound"},
    {"run", "S([[CCQA.Book(\"Hunter's Mark\"):Click('LeftButton')]])"}, {"wait", 1},
    {"run", "CCCheck('B slot holds the spell', CCRow(\"Hunter's Mark\"), 'Point here and press a mouse button to bind it')"},
    {"shot", "B spell in the slot"},
    {"run", "S('CCQA.Click(CCQA.Slot(), \"LeftButton\")')"}, {"wait", 1},
    {"run", "CCCheck('B bound to the left button', CCRow(\"Hunter's Mark\"), 'Left Button')"},
    {"run", "CCCheck('B Target lost the left button', CCRow('Target Unit Frame (Default)'), 'Not bound - point here and click to bind')"},
    {"run", "CCCheck('B note', ClickBindingFrame.UnboundText:GetText(), 'Target Unit Frame (Default) Unbound')"},
    {"run", "CCCheck('B Add Binding on again', ClickBindingFrameAddBindingButton:IsEnabled(), 1)"},
    {"shot", "B bound, Target unbound with its note"},

    -- C
    {"run", "S('CCQA.Click(CCQA.Line(\"Target Unit Frame (Default)\"), \"Button4\")')"},
    {"run", "CCCheck('C Target on button 4', CCRow('Target Unit Frame (Default)'), 'Button 4')"},
    {"run", "S('ClickBindingFrameAddBindingButton:Click()')"},
    {"run", "S([[CCQA.Book('Serpent Sting'):Click('LeftButton')]])"},
    {"run", "S('CCQA.Click(CCQA.Slot(), \"RightButton\", 1)')"},
    {"run", "CCCheck('C Shift-right is Serpent Sting', CCRow('Serpent Sting'), 'SHIFT-Right Button')"},
    {"run", "CCCheck('C Menu keeps the plain right button', CCRow('Open Context Menu (Default)'), 'Right Button')"},
    {"run", "S('ClickBindingFrameAddBindingButton:Click()')"},
    {"run", "S([[CCQA.Book('Lesser Heal'):Click('LeftButton')]])"},
    {"run", "S('CCQA.Click(CCQA.Slot(), \"MiddleButton\")')"},
    {"run", "CCCheck('C middle is Lesser Heal', CCRow('Lesser Heal'), 'Middle Button')"},
    {"run", "S('ClickBindingFrameAddBindingButton:Click()')"},
    {"run", "S('ClickBindingFrameMacrosPortrait:Click()')"}, {"wait", 2},
    {"run", "CCCheck('C macro window shown', MacroFrame and MacroFrame:IsShown() and 1 or 0, 1)"},
    {"run", "CCCheck('C spellbook put away', SpellBookFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCCheck('C macro window to the left', MacroFrame and MacroFrame:GetLeft() < ClickBindingFrame:GetLeft() and 1 or 0, 1)"},
    {"run", "S('CCQA.Macro(\"CCQA\")')"}, {"wait", 1},
    {"run", "CCCheck('C New/Edit/Delete locked', (MacroNewButton:IsEnabled() or 0) + (MacroDeleteButton:IsEnabled() or 0) + (MacroEditButton:IsEnabled() or 0), 0)"},
    {"shot", "C macro window to the left, buttons locked"},
    {"run", "S('CCQA.Macro(\"CCQA\"):Click(\"LeftButton\")')"}, {"wait", 1},
    {"run", "S('CCQA.Click(CCQA.Slot(), \"Button5\")')"},
    {"run", "CCCheck('C button 5 is the macro', CCRow('CCQA (Macro)'), 'Button 5')"},
    {"run", "S('ClickBindingFramePlayerSpellsPortrait:Click()')"}, {"wait", 2},
    {"run", "CCCheck('C spellbook back', SpellBookFrame:IsShown() and 1 or 0, 1)"},
    {"run", "CCCheck('C macro window put away', MacroFrame:IsShown() and 1 or 0, 0)"},

    -- D
    {"run", "S([[PickupSpell(CCQA.BookIndex('Mend Pet'), BOOKTYPE_SPELL)]])"}, {"wait", 1},
    {"run", "CCCheck('D cursor holds the spell', (GetCursorInfo()), 'spell')"},
    {"run", "CCCheck('D rows light up', CCLit(), 4)"},
    {"shot", "D action on the cursor, rows marked"},
    {"run", "S('ClickBindingFrameScrollBox:Click(\"LeftButton\")')"}, {"wait", 1},
    {"run", "CCCheck('D dropped as an unbound row', CCRow('Mend Pet'), 'Not bound - point here and click to bind')"},
    {"run", "CCCheck('D rows go dark', CCLit(), 0)"},
    {"run", "CCCheck('D cursor empty', GetCursorInfo() == nil and 1 or 0, 1)"},
    {"run", "S('CCQA.Click(CCQA.Line(\"Mend Pet\"), \"LeftButton\", 2)')"},
    {"run", "CCCheck('D Ctrl-left is Mend Pet', CCRow('Mend Pet'), 'CTRL-Left Button')"},
    {"run", "CCPetSpell = nil for _, name in ipairs({ 'Bite', 'Claw', 'Growl' }) do if not CCPetSpell and HasPetSpells() then for index = 1, HasPetSpells() do if GetSpellName(index, BOOKTYPE_PET) == name then CCPetSpell = name end end end end CCLog('pet spell to bind: ' .. tostring(CCPetSpell))"},
    {"run", "if CCPetSpell then S('ClickBindingFrameAddBindingButton:Click()') S(('CCQA.Book(%q, BOOKTYPE_PET):Click(\"LeftButton\")'):format(CCPetSpell)) S('CCQA.Click(CCQA.Slot(), \"LeftButton\", 4)') CCCheck('D Alt-left is the pet spell', CCRow(CCPetSpell), 'ALT-Left Button') end"},
    {"wait", 1},
    {"shot", "D pet book and the pet spell row"},
    {"run", "S('if SpellBookFrame.bookType ~= BOOKTYPE_SPELL then ToggleSpellBook(BOOKTYPE_SPELL) end')"},
    {"run", "CCRows('D')"},
    {"run", "S('CenturionClickBindings.ScrollBy(-1000)')"}, {"wait", 1},
    {"shot", "D all bindings, list top"},
    {"run", "S('CenturionClickBindings.ScrollBy(1000)')"}, {"wait", 1},
    {"run", "CCLog(('D scroll offset %s of %s'):format(CenturionClickBindings.Scroll()))"},
    {"shot", "D all bindings, list bottom"},

    -- E
    {"run", "CCBefore = CCProfile() CCCheck('E nothing stored before Save', CCBefore, 'LeftButton=Target(3), RightButton=Menu(3)')"},
    {"run", "S('ClickBindingFrameCloseButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('E close asks first', StaticPopup_Visible('CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS') and 1 or 0, 1)"},
    {"run", "CCCheck('E window still open', ClickBindingFrame:IsShown() and 1 or 0, 1)"},
    {"shot", "E unsaved changes question"},
    {"run", "S('StaticPopup_Hide(\"CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS\")')"},
    {"run", "S('ClickBindingFrameSaveButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('E window closed by Save', ClickBindingFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCCheck('E spellbook closed with it', SpellBookFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCCheck('E spellbook panel priority back', UIPanelWindows.SpellBookFrame.pushable, 0)"},
    {"run", "CCCheck('E macro panel priority back', UIPanelWindows.MacroFrame.pushable, 5)"},
    {"run", "CCLog('E saved profile: ' .. CCProfile())"},
    {"run", "CCCheck('E saved profile', CCProfile(), CCExpected())"},

    -- F
    {"run", "S('KeyBindingFrame_LoadUI() ShowUIPanel(KeyBindingFrame)')"}, {"wait", 2},
    {"run", "CCKeyRow()"},
    {"shot", "F key bindings window with Click Casting"},
    {"run", "S('KeyBindingFrameClickCastingButton:Click()')"}, {"wait", 2},
    {"run", "CCCheck('F key bindings closed', KeyBindingFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCCheck('F window opened from the button', ClickBindingFrame:IsShown() and 1 or 0, 1)"},
    {"run", "CCCheck('F About box stays away', ClickBindingFrameTutorialFrame:IsShown() and 1 or 0, 0)"},
    {"run", "CCRows('F')"},
    {"shot", "F opened from key bindings, saved rows"},
    {"run", "S('ClickBindingFrameTutorialButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('F help button shows the About box', ClickBindingFrameTutorialFrame:IsShown() and 1 or 0, 1)"},
    {"run", "S('ClickBindingFrameTutorialButton:Click()')"},
    {"run", "S('ClickBindingFrameCloseButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('F closes at once without changes', ClickBindingFrame:IsShown() and 1 or 0, 0)"},

    -- G
    {"run", ("S([[TargetUnit(\"%s\")]])"):format(DUMMY)}, {"wait", 1},
    {"run", "CCMark() S('CCQA.Click(TargetFrame, \"LeftButton\")')"}, {"wait", 2},
    {"run", ("CCCheck('G left click on the target frame', CCSent(), \"Hunter's Mark -> %s\")"):format(DUMMY)},
    {"shot", "G cast from the target frame"},
    {"run", "S('SpellStopCasting() ClearTarget()')"}, {"wait", 2},
    {"quit"},
}
