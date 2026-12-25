-- Click Cast Bindings, part 2: a new login, then a click on each kind of unit frame. Run right
-- after click_cast.lua, which saves the bindings, with
--   -Character Madoshunt -Sql scenarios\click_cast_setup.sql -Place '1770.4,346.6,-62.2,6.09'
-- and run click_cast_teardown.sql when done.
-- H  the saved profile is there after the login
-- I  focus frame (casts with no target), target frame, player frame, pet frame
-- J  party frame and raid pull-out, pointed at the player: no second character is online to group with
-- K  Centurion's squad frame, fed a roster line, casting at a unit it knows by name only; a pet ability
-- L  Reset To Default, and plain clicks target and open the menu again
-- Clicks are the frames' own click handlers run as the client's code, with the modifier keys
-- stood in for: they prove everything after the mouse press, not the press or hover itself.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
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

function CCExpected()
    return (CCPetSpell and ("ALT-LeftButton=" .. CCPetSpell .. "(4), ") or "")
        .. "Button4=Target(3), Button5=macro CCQA(2), CTRL-LeftButton=Mend Pet(1), LeftButton=Hunter's Mark(1), "
        .. "MiddleButton=Lesser Heal(1), RightButton=Menu(3), SHIFT-RightButton=Serpent Sting(1)"
end


function CCLogin()
    CCPetSpell = nil
    for _, info in ipairs(C_ClickBindings.GetProfileInfo()) do
        if info.type == 4 then CCPetSpell = GetSpellInfo(info.actionID) end
    end
    CCLog(("level %s, mana %s, pet %s"):format(tostring(UnitLevel("player")), tostring(UnitPower("player")), tostring(UnitName("pet"))))
    CCCheck("H saved profile after the login", CCProfile(), CCExpected())
    CCCheck("H tutorial still seen", C_ClickBindings.GetTutorialShown() and 1 or 0, 1)
    for _, name in ipairs({ "PlayerFrame", "PetFrame", "TargetFrame", "FocusFrame", "PartyMemberFrame1" }) do
        CCCheck("H click handler on " .. name, _G[name]:GetScript("OnClick") == CenturionClickBindings.UnitFrameClick and 1 or 0, 1)
    end
end

function CCMenu() return DropDownList1:IsShown() and 1 or 0 end
function CCCloseMenu() S("CloseDropDownMenus()") end
function CCTarget() return tostring(UnitName("target")) end
function CCClick(frame, button, mods)
    CCMark()
    S(("CCQA.Click(%s, %q, %d)"):format(frame, button, mods or 0))
end

-- What the pet last cast (it answers an order when it gets there).
CCPetCast = "nothing"
local petListener = CreateFrame("Frame")
petListener:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED")
petListener:SetScript("OnEvent", function(_, _, unit, spell) if unit == "pet" then CCPetCast = spell end end)

-- The dev realm may add to the character's name, so ask the client for it.
function CCMe(text) return (text or "") .. tostring(UnitName("player")) end

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "S(CCPrelude)"},
    {"run", "CCLogin()"},

    -- I: focus, nothing targeted
    {"run", ("S([[TargetUnit(\"%s\") FocusUnit('target') ClearTarget()]])"):format(DUMMY)}, {"wait", 1},
    {"run", "CCClick('FocusFrame', 'LeftButton')"}, {"wait", 2},
    {"run", ("CCCheck('I focus frame, left', CCSent(), \"Hunter's Mark -> %s\")"):format(DUMMY)},
    {"run", "CCCheck('I the click did not target', CCTarget(), 'nil')"},
    {"shot", "I cast at the focus with no target"},
    {"run", "CCClick('FocusFrame', 'Button4')"}, {"wait", 1},
    {"run", ("CCCheck('I focus frame, button 4 targets', CCTarget(), \"%s\")"):format(DUMMY)},
    {"run", "CCCheck('I and casts nothing', CCSent(), 'nothing')"},

    -- I: target
    {"run", "CCClick('TargetFrame', 'RightButton', 1)"}, {"wait", 2},
    {"run", ("CCCheck('I target frame, Shift-right', CCSent(), \"Serpent Sting -> %s\")"):format(DUMMY)},
    {"run", "CCCheck('I no menu from Shift-right', CCMenu(), 0)"},
    {"shot", "I Serpent Sting from the target frame"},
    {"run", "S('StopAttack()')"},
    {"run", "CCClick('TargetFrame', 'RightButton')"}, {"wait", 1},
    {"run", "CCCheck('I target frame, right opens the menu', CCMenu(), 1)"},
    {"shot", "I target menu"},
    {"run", "CCCloseMenu() S('ClearTarget()')"}, {"wait", 1},

    -- I: player
    {"run", "CCClick('PlayerFrame', 'MiddleButton')"}, {"wait", 4},
    {"run", "CCCheck('I player frame, middle', CCSent(), CCMe('Lesser Heal -> '))"},
    {"run", "CCMacroBefore = CCQA_MacroRan or 0 CCClick('PlayerFrame', 'Button5')"}, {"wait", 4},
    {"run", "CCCheck('I player frame, button 5 runs the macro', (CCQA_MacroRan or 0) - CCMacroBefore, 1)"},
    {"run", "CCCheck('I the macro cast', CCSent(), CCMe('Lesser Heal -> '))"},
    {"run", "CCClick('PlayerFrame', 'RightButton')"}, {"wait", 1},
    {"run", "CCCheck('I player frame, right opens the menu', CCMenu(), 1)"},
    {"run", "CCCloseMenu()"},
    {"run", "CCClick('PlayerFrame', 'Button4')"}, {"wait", 1},
    {"run", "CCCheck('I player frame, button 4 targets', CCTarget(), CCMe())"},
    {"run", "S('ClearTarget()')"}, {"wait", 1},

    -- I: pet
    {"run", "CCCheck('I pet frame shown', PetFrame:IsShown() and 1 or 0, 1)"},
    {"run", "CCClick('PetFrame', 'LeftButton', 2)"}, {"wait", 2},
    -- Mend Pet finds the pet by itself, so the client names no target for it.
    {"run", "CCCheck('I pet frame, Ctrl-left', CCSent(), 'Mend Pet -> ')"},
    {"shot", "I Mend Pet from the pet frame"},
    {"run", "CCClick('PetFrame', 'MiddleButton')"}, {"wait", 4},
    {"run", "CCCheck('I pet frame, middle', CCSent(), 'Lesser Heal -> ' .. tostring(UnitName('pet')))"},

    -- J
    {"run", "S([[PartyMemberFrame1:SetAttribute('unit', 'player')]])"},
    {"run", "CCClick('PartyMemberFrame1', 'MiddleButton')"}, {"wait", 4},
    {"run", "CCCheck('J party frame, middle', CCSent(), CCMe('Lesser Heal -> '))"},
    {"run", "CCClick('PartyMemberFrame1', 'Button4')"}, {"wait", 1},
    {"run", "CCCheck('J party frame, button 4 targets', CCTarget(), CCMe())"},
    {"run", "S([[PartyMemberFrame1:SetAttribute('unit', 'party1') ClearTarget()]])"},
    {"run", "CCClick('PartyMemberFrame1', 'MiddleButton')"}, {"wait", 2},
    {"run", "CCCheck('J party frame with nobody in it casts nothing', CCSent(), 'nothing')"},

    -- J: a raid pull-out's button, pointed at the player the same way
    {"run", "S([[RaidFrame_LoadUI() CreateFrame('Frame', 'CCPull', UIParent, 'RaidPulloutButtonTemplate') SecureUnitButton_OnLoad(CCPullClearButton, 'player', RaidPulloutButton_ShowMenu)]])"},
    {"run", "CCCheck('J click handler on a raid pull-out', CCPullClearButton:GetScript('OnClick') == CenturionClickBindings.UnitFrameClick and 1 or 0, 1)"},
    {"run", "CCClick('CCPullClearButton', 'MiddleButton')"}, {"wait", 4},
    {"run", "CCCheck('J raid pull-out, middle', CCSent(), CCMe('Lesser Heal -> '))"},
    {"run", "CCClick('CCPullClearButton', 'Button4')"}, {"wait", 1},
    {"run", "CCCheck('J raid pull-out, button 4 targets', CCTarget(), CCMe())"},
    {"run", "S('ClearTarget()')"},

    -- K
    {"run", ("S([[CenturionSquadFrames_OnLine('SQ:0:2') CenturionSquadFrames_OnLine(\"SQR:1:Test:%s,1\")]])"):format(DUMMY)}, {"wait", 1},
    {"run", "CCCheck('K squad frame shown', CenturionSquadFrame1Member1:IsVisible() and 1 or 0, 1)"},
    {"run", "CCClick('CenturionSquadFrame1Member1', 'LeftButton')"}, {"wait", 2},
    {"run", ("CCCheck('K squad frame, left', CCSent(), \"Hunter's Mark -> %s\")"):format(DUMMY)},
    {"run", "CCCheck('K the click did not target', CCTarget(), 'nil')"},
    {"shot", "K cast from a squad frame"},
    {"run", "CCClick('CenturionSquadFrame1Member1', 'Button4')"}, {"wait", 1},
    {"run", ("CCCheck('K squad frame, button 4 targets', CCTarget(), \"%s\")"):format(DUMMY)},
    {"run", "S([[ClearTarget() CenturionSquadFrames_OnLine('SQ:-')]])"}, {"wait", 1},

    -- K: the pet's own ability, on the target frame. The pet has to stand at the dummy, and must
    -- not use the ability by itself (autocast off).
    {"run", ("S([[TargetUnit(\"%s\")]])"):format(DUMMY)}, {"wait", 1},
    {"run", "S(('DisableSpellAutocast(%q) PetAttack()'):format(CCPetSpell))"}, {"wait", 5},
    {"run", "CCPetCast = 'nothing'"}, {"wait", 4},
    {"run", "CCCheck('K the pet does not use it by itself', CCPetCast, 'nothing')"},
    {"run", "CCClick('TargetFrame', 'LeftButton', 4)"}, {"wait", 3},
    {"run", "CCCheck('K target frame, Alt-left orders the pet', CCPetCast, CCPetSpell)"},
    {"shot", "K the pet bites the dummy"},
    {"run", "S([[PetFollow() ClearTarget()]])"}, {"wait", 1},

    -- L
    {"run", "S('SlashCmdList.CLICKCASTING(\"\")')"}, {"wait", 2},
    {"shot", "L saved rows after the login"},
    {"run", "S('ClickBindingFrameResetButton:Click()')"}, {"wait", 1},
    {"run", "CCCheck('L reset asks first', StaticPopup_Visible('CONFIRM_RESET_CLICK_BINDINGS') and 1 or 0, 1)"},
    {"run", "S('StaticPopup1Button1:Click()')"}, {"wait", 1},
    {"run", "CCCheck('L profile is the default', CCProfile(), 'LeftButton=Target(3), RightButton=Menu(3)')"},
    {"run", "CCCheck('L own actions stay listed', CCRow('Serpent Sting'), 'Not bound - point here and click to bind')"},
    {"shot", "L after Reset To Default"},
    {"run", "S('ClickBindingFrameCloseButton:Click()')"}, {"wait", 1},
    {"run", "CCClick('PlayerFrame', 'LeftButton')"}, {"wait", 1},
    {"run", "CCCheck('L plain left click targets again', CCTarget(), CCMe())"},
    {"run", "CCCheck('L and casts nothing', CCSent(), 'nothing')"},
    {"run", "CCClick('TargetFrame', 'RightButton')"}, {"wait", 1},
    {"run", "CCCheck('L plain right click opens the menu', CCMenu(), 1)"},
    {"run", "CCCloseMenu() S([[ClearTarget() ClearFocus()]])"}, {"wait", 1},
    {"quit"},
}
