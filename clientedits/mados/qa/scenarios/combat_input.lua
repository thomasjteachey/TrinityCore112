-- WoW Forever's combat input options on the hunter. Run with
--   -Character Madoshunt -Sql scenarios\combat_input_setup.sql -Place '1770.4,346.6,-62.2,6.09'
-- (Undercity War Quarter, 14 yd in front of the Expert's Training Dummy, facing it; Derek the
-- Undying, a friendly trainer, stands 14 yd to the right.)
-- A  cast on key press: the cast is sent when the key goes down
-- B  ActionButtonUseKeyDown 0: it is sent when the key comes up
-- C  press and hold casting: a held key keeps casting, and stops when released
-- D  mouseover casting: a harmful spell (Hunter's Mark) goes to the enemy under the cursor without a target, a
--    heal to the friend under the cursor; not a harmful spell to a friend; the Mouseover Cast Key
-- E  action targeting (softTargetEnemy 3): the enemy in front becomes a loose target, a cast
--    locks it, nothing in range clears it
-- F  the options: Forever's defaults, the checkboxes drive the cvars, screenshots of the pages
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local DUMMY = "Expert's Training Dummy"
local FRIEND = "Derek the Undying"
local SHOT_SLOT, HEAL_SLOT, MARK_SLOT = 9, 10, 11

local function Log(text)
    table.insert(MadosSelfTestLog, "CI " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function CICheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

-- every cast the client sent: { spell, target }
local sent, mark = {}, 0
local listener = CreateFrame("Frame")
for _, event in ipairs({ "UNIT_SPELLCAST_SENT", "UNIT_SPELLCAST_START", "UNIT_SPELLCAST_SUCCEEDED", "UNIT_SPELLCAST_FAILED",
    "PLAYER_TARGET_CHANGED", "PLAYER_SOFT_ENEMY_CHANGED", "UI_ERROR_MESSAGE" }) do
    listener:RegisterEvent(event)
end
listener:SetScript("OnEvent", function(_, event, a, b, c, d)
    if event == "UNIT_SPELLCAST_SENT" then
        -- Auto Shot is the client's own repeat, started by any shot: not a key press
        if a == "player" and b ~= "Auto Shot" then
            table.insert(sent, { spell = b, target = d })
            Log(("%.2f SENT %s -> %s"):format(GetTime(), tostring(b), tostring(d)))
        end
    elseif event == "PLAYER_TARGET_CHANGED" then
        Log(("%.2f target %s loose %s"):format(GetTime(), tostring(UnitName("target")), tostring(IsTargetLoose and IsTargetLoose())))
    elseif event == "PLAYER_SOFT_ENEMY_CHANGED" then
        Log(("%.2f soft enemy %s -> %s (%s)"):format(GetTime(), tostring(a), tostring(b), tostring(UnitName("softenemy"))))
    elseif (a == "player" and b ~= "Auto Shot") or event == "UI_ERROR_MESSAGE" then
        Log(("%.2f %s %s"):format(GetTime(), event, tostring(event == "UI_ERROR_MESSAGE" and a or b)))
    end
end)

function CIMark() mark = #sent end
function CISent() return #sent - mark end
function CILastTarget() return sent[#sent] and #sent > mark and sent[#sent].target or nil end

local function BookIndex(name)
    for index = 1, 300 do
        local spell = GetSpellName(index, BOOKTYPE_SPELL)
        if not spell then return nil end
        if spell == name then
            -- the highest rank is the last of its name
            while GetSpellName(index + 1, BOOKTYPE_SPELL) == name do index = index + 1 end
            return index
        end
    end
end

-- The spell to hold: one with a cast time if the hunter has it, else an instant.
local shot
function CISetup()
    for _, name in ipairs({ "Steady Shot", "Arcane Shot" }) do
        if not shot and BookIndex(name) then shot = name end
    end
    Log(("level %s %s, hold spell %s, heal %s, mana %s"):format(tostring(UnitLevel("player")), tostring(select(2, UnitClass("player"))),
        tostring(shot), tostring(BookIndex("Lesser Heal")), tostring(UnitPower("player"))))
    local heal = BookIndex("Lesser Heal")
    MadosQASecure(("PickupSpell(%d, 'spell') PlaceAction(%d) ClearCursor()"):format(BookIndex(shot), SHOT_SLOT))
    if heal then
        MadosQASecure(("PickupSpell(%d, 'spell') PlaceAction(%d) ClearCursor()"):format(heal, HEAL_SLOT))
    end
    -- a harmful spell that starts no attack: a shot with no target takes the nearest enemy as
    -- its target by itself, as it always did, which would hide what mouseover casting does
    MadosQASecure(("PickupSpell(%d, 'spell') PlaceAction(%d) ClearCursor()"):format(BookIndex("Hunter's Mark"), MARK_SLOT))
    CICheck("setup: the mark is on the bar", (GetActionInfo(MARK_SLOT)), "spell")
    Log(("ammo %s"):format(tostring(GetInventoryItemCount("player", 0))))
    CICheck("setup: the shot is on the bar", (GetActionInfo(SHOT_SLOT)), "spell")
    CICheck("setup: the heal is on the bar", (GetActionInfo(HEAL_SLOT)), "spell")
    CICheck("setup: script functions", type(IsTargetLoose) .. type(CenturionSoftTarget_GetInfo) .. type(TryUseActionButton), "functionfunctionfunction")
end

function CIKey(slot, up)
    MadosQASecure(("RunBinding('ACTIONBUTTON%d'%s)"):format(slot, up and ", 'up'" or ""))
end

-- the unit counts as under the mouse (nil: nothing does)
function CIHover(name)
    if name then
        MadosQASecure(('TargetUnit("%s")'):format(name))
        CenturionCombatInput_Qa("hover", "target")
        MadosQASecure("ClearTarget()")
    else
        CenturionCombatInput_Qa("hover")
    end
end

function CIState(tag)
    Log(("%s: target %s, loose %s, soft enemy %s, mouseover %s, held %s, casting %s"):format(tag, tostring(UnitName("target")),
        tostring(IsTargetLoose()), tostring(UnitName("softenemy")), tostring(UnitName("mouseover")),
        tostring(CenturionCombatInput_HeldButton() and CenturionCombatInput_HeldButton():GetName()), tostring((UnitCastingInfo("player")))))
end

-- what mouseover casting sees for an action button
function CIDiag(slot)
    local button = _G["ActionButton" .. slot]
    Log(("slot %d: helpful %s, harmful %s, mouseover %s (friend %s, attackable %s), unit the button would use %s, targeting %s"):format(slot,
        tostring(C_ActionBar.IsHelpfulAction(slot, true)), tostring(C_ActionBar.IsHarmfulAction(slot, true)),
        tostring(UnitName("mouseover")), tostring(UnitIsFriend("player", "mouseover")), tostring(UnitCanAttack("player", "mouseover")),
        tostring(SecureButton_GetModifiedUnit(button, "LeftButton")), tostring(SpellIsTargeting())))
end

function CIDefaults()
    for cvar, want in pairs({ ActionButtonUseKeyDown = "1", ActionButtonUseKeyHeldSpell = "0", enableMouseoverCast = "0",
        interactOnLeftClick = "1", SoftTargetEnemy = "1", SoftTargetInteract = "1", SoftTargetInteractArc = "0",
        SoftTargetInteractRange = "10", SoftTargetIconInteract = "1", SoftTargetIconGameObject = "0",
        softTargettingInteractKeySound = "0", SoftTargetForce = "1" }) do
        CICheck("default of " .. cvar, GetCVarDefault(cvar), want)
    end
    CICheck("MOUSEOVERCAST modified click", GetModifiedClick("MOUSEOVERCAST"), "NONE")
end

local function Checked(box) return box and box:GetChecked() and 1 or 0 end

function CIOptions()
    CICheck("F mouseover box follows the cvar", Checked(CenturionMouseoverCastCheck), tonumber(GetCVar("enableMouseoverCast")))
    CICheck("F hold box off", Checked(CenturionPressAndHoldCastingCheck), 0)
    CenturionPressAndHoldCastingCheck:Click()
    CICheck("F hold box sets the cvar", GetCVar("ActionButtonUseKeyHeldSpell"), "1")
    CenturionPressAndHoldCastingCheck:Click()
    CICheck("F hold box clears the cvar", GetCVar("ActionButtonUseKeyHeldSpell"), "0")
    CenturionActionTargetingCheck:Click()
    CICheck("F action targeting box sets softTargetEnemy", GetCVar("softTargetEnemy"), "3")
    CenturionActionTargetingCheck:Click()
    CICheck("F action targeting box back to gamepad only", GetCVar("softTargetEnemy"), "1")
    CICheck("F mouseover box label", CenturionMouseoverCastCheckText:GetText(), "Mouseover Cast")
    CICheck("F hold box label", CenturionPressAndHoldCastingCheckText:GetText(), "Press and Hold Casting")
    CICheck("F action targeting label", CenturionActionTargetingCheckText:GetText(), "Enable Action Targeting")
end

function CIControlsOptions()
    CICheck("F left click box on", Checked(CenturionInteractOnLeftClickCheck), 1)
    CenturionEnableInteractKeyCheck:Click()
    CICheck("F interact key box sets softTargetInteract", GetCVar("softTargetInteract"), "3")
    CenturionEnableInteractKeyCheck:Click()
    CICheck("F interact key box back to gamepad only", GetCVar("softTargetInteract"), "1")
    CICheck("F interact key label", CenturionEnableInteractKeyCheckText:GetText(), "Enable Interact Key")
    CICheck("F key button", CenturionInteractKeyButton1:GetText(), GetBindingKey("INTERACTTARGET") and GetBindingText(GetBindingKey("INTERACTTARGET"), "KEY_") or NOT_BOUND)
end

function CIAccessOptions()
    CenturionTargetTooltipCheck:Click()
    CICheck("F target tooltip box sets both cvars", GetCVar("SoftTargetTooltipEnemy") .. GetCVar("SoftTargetTooltipInteract"), "11")
    CenturionTargetTooltipCheck:Click()
    CICheck("F target tooltip box clears both", GetCVar("SoftTargetTooltipEnemy") .. GetCVar("SoftTargetTooltipInteract"), "00")
    CICheck("F icons dropdown shows the default", UIDropDownMenu_GetText(CenturionInteractIconsDropDown), "NPCs Only (Default)")
end

local TARGET = "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"
local CLEAR = "MadosQASecure('SpellStopCasting() SpellStopTargeting() StopAttack() ClearTarget()')"

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "CIDefaults()"},
    {"cvar", "ActionButtonUseKeyDown", "1"}, {"cvar", "ActionButtonUseKeyHeldSpell", "0"},
    {"cvar", "enableMouseoverCast", "0"}, {"cvar", "softTargetEnemy", "1"}, {"cvar", "autoSelfCast", "0"},
    {"run", "CISetup()"}, {"wait", 1},

    -- A
    {"run", TARGET}, {"wait", 1},
    {"run", "CIMark() CIKey(9)"}, {"wait", 0.4},
    {"run", "CICheck('A sent on key down', CISent(), 1)"},
    {"run", "CIKey(9, true)"}, {"wait", 4},
    {"run", "CICheck('A nothing more on release or while held off', CISent(), 1)"},
    {"run", CLEAR}, {"wait", 7},

    -- B
    {"cvar", "ActionButtonUseKeyDown", "0"},
    {"run", TARGET}, {"wait", 1},
    {"run", "CIMark() CIKey(9)"}, {"wait", 1},
    {"run", "CICheck('B nothing on key down', CISent(), 0)"},
    {"run", "CIKey(9, true)"}, {"wait", 0.4},
    {"run", "CICheck('B sent on key up', CISent(), 1)"},
    {"run", CLEAR}, {"wait", 7},
    {"cvar", "ActionButtonUseKeyDown", "1"},

    -- C
    {"cvar", "ActionButtonUseKeyHeldSpell", "1"},
    {"run", TARGET}, {"wait", 1},
    {"run", "CIMark() CIKey(9)"}, {"wait", 9},
    {"run", "CIState('C held for 9 s')"},
    {"run", "CICheck('C a held key cast again', CISent() >= 2 and 1 or 0, 1)"},
    {"shot", "C press and hold casting"},
    {"run", "CIHeld = CISent() CIKey(9, true)"}, {"wait", 8},
    {"run", "CICheck('C no cast after release', CISent(), CIHeld)"},
    {"run", "CICheck('C nothing held', CenturionCombatInput_HeldButton(), nil)"},
    {"run", CLEAR},
    {"cvar", "ActionButtonUseKeyHeldSpell", "0"}, {"wait", 7},

    -- D
    {"cvar", "enableMouseoverCast", "1"},
    {"run", "CIHover(DUMMY_NAME)"}, {"wait", 0.5},
    {"run", "CICheck('D enemy under the mouse', UnitName('mouseover'), DUMMY_NAME)"},
    {"run", "CICheck('D no target', UnitExists('target'), nil)"},
    {"run", "CIDiag(11)"},
    {"run", "CIMark() CIKey(11) CIKey(11, true)"}, {"wait", 0.5},
    {"run", "CICheck('D harmful spell sent', CISent(), 1)"},
    {"run", "CICheck('D to the enemy under the mouse', CILastTarget(), DUMMY_NAME)"},
    {"run", "CICheck('D still no target', UnitExists('target'), nil)"},
    {"wait", 4}, {"run", CLEAR}, {"wait", 5},

    {"run", "CIHover(FRIEND_NAME)"}, {"wait", 0.5},
    {"run", "CICheck('D friend under the mouse', UnitName('mouseover'), FRIEND_NAME)"},
    {"run", "CIDiag(10)"},
    {"run", "CICheck('D a heal would go to the friend', SecureButton_GetModifiedUnit(ActionButton10, 'LeftButton'), 'mouseover')"},
    {"run", "CICheck('D a harmful spell would not', SecureButton_GetModifiedUnit(ActionButton11, 'LeftButton') == 'mouseover', false)"},
    {"run", "CIMark() CIKey(11) CIKey(11, true)"}, {"wait", 0.5},
    {"run", "CICheck('D harmful spell does not go to the friend', CILastTarget() ~= FRIEND_NAME and 1 or 0, 1)"},
    {"wait", 3}, {"run", CLEAR}, {"wait", 5},

    -- the server lets nobody heal that NPC, so the cast itself is checked on the hunter, under
    -- the mouse (Auto Self Cast is off: without mouseover casting the heal waits for a click)
    {"run", "CenturionCombatInput_Qa('hover', 'player')"}, {"wait", 0.5},
    {"run", "CICheck('D yourself under the mouse', UnitName('mouseover'), UnitName('player'))"},
    {"run", "CIDiag(10)"},
    {"run", "CIMark() CIKey(10) CIKey(10, true)"}, {"wait", 0.5},
    {"run", "CICheck('D heal sent', CISent(), 1)"},
    {"run", "CICheck('D to the friend under the mouse', CILastTarget(), UnitName('player'))"},
    {"run", "CICheck('D heal: still no target', UnitExists('target'), nil)"},
    {"wait", 3}, {"run", CLEAR}, {"wait", 2},

    -- the Mouseover Cast Key: with ALT asked for and not held, the heal waits for a click
    {"run", "MadosQASecure([[SetModifiedClick('MOUSEOVERCAST', 'ALT')]])"},
    {"run", "CICheck('D key set', GetModifiedClick('MOUSEOVERCAST'), 'ALT')"},
    {"run", "CIMark() CIKey(10) CIKey(10, true)"}, {"wait", 0.5},
    {"run", "CICheck('D key not held: heal not sent', CISent(), 0)"},
    {"run", "CICheck('D key not held: the spell waits for a target', SpellIsTargeting(), 1)"},
    {"run", CLEAR},
    {"run", "MadosQASecure([[SetModifiedClick('MOUSEOVERCAST', 'NONE')]])"},
    -- and with the option off
    {"cvar", "enableMouseoverCast", "0"},
    {"run", "CIMark() CIKey(10) CIKey(10, true)"}, {"wait", 0.5},
    {"run", "CICheck('D option off: heal not sent', CISent(), 0)"},
    {"run", CLEAR}, {"run", "CIHover()"}, {"wait", 3},

    -- E
    {"cvar", "softTargetEnemy", "3"}, {"wait", 1},
    {"run", "CIState('E action targeting on')"},
    {"run", "CICheck('E the enemy in front is targeted', UnitName('target'), DUMMY_NAME)"},
    {"run", "CICheck('E as a loose target', IsTargetLoose(), true)"},
    {"run", "CICheck('E softenemy', UnitName('softenemy'), DUMMY_NAME)"},
    {"shot", "E action targeting"},
    {"run", "CIMark() CIKey(9) CIKey(9, true)"}, {"wait", 0.5},
    {"run", "CICheck('E cast at it', CILastTarget(), DUMMY_NAME)"},
    {"run", "CICheck('E the cast locked it', IsTargetLoose(), false)"},
    {"wait", 3},
    {"cvar", "SoftTargetEnemyRange", "2"}, {"wait", 1},
    {"run", "CICheck('E a locked target stays', UnitName('target'), DUMMY_NAME)"},
    {"run", CLEAR}, {"wait", 1},
    {"run", "CICheck('E nothing in range: no target', UnitExists('target'), nil)"},
    {"cvar", "SoftTargetEnemyRange", "45"}, {"wait", 1},
    {"run", "CICheck('E back in range: targeted again', UnitName('target'), DUMMY_NAME)"},
    {"run", "CICheck('E loose again', IsTargetLoose(), true)"},
    {"cvar", "SoftTargetEnemyRange", "2"}, {"wait", 1},
    {"run", "CICheck('E a loose target is dropped', UnitExists('target'), nil)"},
    {"cvar", "SoftTargetEnemyRange", "45"}, {"wait", 1},
    {"run", TARGET}, {"wait", 0.5},
    {"run", "CICheck('E picking it yourself locks it', IsTargetLoose(), false)"},
    {"cvar", "softTargetEnemy", "1"}, {"wait", 1},
    {"run", "CICheck('E off: the target stays', UnitName('target'), DUMMY_NAME)"},
    {"run", CLEAR}, {"wait", 1},
    {"run", "CICheck('E off: nothing targets by itself', UnitExists('target'), nil)"},

    -- F
    {"run", "InterfaceOptionsFrame_OpenToCategory(InterfaceOptionsCombatPanel)"}, {"wait", 1},
    {"run", "CIOptions()"},
    {"shot", "F Interface > Combat"},
    {"run", "InterfaceOptionsFrame_OpenToCategory(InterfaceOptionsControlsPanel)"}, {"wait", 1},
    {"run", "CIControlsOptions()"},
    {"shot", "F Interface > Controls"},
    {"run", "InterfaceOptionsFrame_OpenToCategory(CenturionAccessibilityOptionsPanel)"}, {"wait", 1},
    {"run", "CIAccessOptions()"},
    {"shot", "F Interface > Accessibility"},
    {"run", "InterfaceOptionsFrame:Hide()"},

    {"wait", 1},
    {"quit"},
}
DUMMY_NAME, FRIEND_NAME = DUMMY, FRIEND
