-- WoW Forever's Interact Key (soft interact targeting) for mouse and keyboard, and Interact On
-- Left Click. Run it twice:
--   an NPC:     -Place '1773.6,337.3,-62.2,4.64'   (Undercity War Quarter, 4 yd in front of Derek
--               the Undying, a friendly trainer, facing him)
--   an object:  -Map 1 -Place '-7153.0,-3826.9,9.2,4.22'   (Gadgetzan, 3 yd behind the mailbox: open
--               ground for the camera, and nobody to talk to on the far side)
-- both with -Sql scenarios\soft_interact_setup.sql
-- A  off by default for the keyboard (softTargetInteract 1 = gamepad only): no soft target
-- B  on (3): what stands in front is the soft interact target, with its icon over it
-- C  the Interact With Target key uses it, without targeting it
-- D  turning away loses it (SoftTargetInteractArc 0 = in front); arc 2 = anywhere in range
-- E  Show Target Tooltip
-- F  Interact On Left Click: a left click interacts; with it off a left click only targets
-- G  with the Interact Key off, Interact With Target still uses the target, as it always did
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local NPC = "Derek the Undying"

local function Log(text)
    table.insert(MadosSelfTestLog, "SI " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function SICheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local count, mark, last = {}, {}, {}
local listener = CreateFrame("Frame")
for _, event in ipairs({ "PLAYER_SOFT_INTERACT_CHANGED", "PLAYER_SOFT_TARGET_INTERACTION", "GOSSIP_SHOW", "TRAINER_SHOW",
    "MAIL_SHOW", "MERCHANT_SHOW", "QUEST_GREETING", "PLAYER_TARGET_CHANGED", "UI_ERROR_MESSAGE" }) do
    listener:RegisterEvent(event)
end
listener:SetScript("OnEvent", function(_, event, a, b)
    count[event] = (count[event] or 0) + 1
    last[event] = { a, b }
    Log(("%.2f %s %s %s"):format(GetTime(), event, tostring(a), tostring(b)))
end)

function SIMark()
    for event, n in pairs(count) do mark[event] = n end
end
function SISince(event) return (count[event] or 0) - (mark[event] or 0) end
-- a window of the thing in front opened since the mark
function SIOpened()
    return (SISince("GOSSIP_SHOW") + SISince("TRAINER_SHOW") + SISince("MAIL_SHOW") + SISince("MERCHANT_SHOW") + SISince("QUEST_GREETING")) > 0 and 1 or 0
end
function SIClose()
    CloseGossip() CloseTrainer() CloseMail() CloseMerchant()
end

-- "npc" at Derek, "object" at the mailbox
function SISetup()
    MadosQASecure(('TargetUnit("%s")'):format(NPC))
    SI_MODE = UnitExists("target") and CheckInteractDistance("target", 3) and "npc" or "object"
    MadosQASecure("ClearTarget()")
    Log("mode " .. SI_MODE)
    SICheck("setup: script functions", type(UnitIsGameObject) .. type(CenturionSoftTarget_GetInfo), "functionfunction")
    SICheck("setup: Interact With Target runs Forever's command", type(C_PlayerInteractionManager and C_PlayerInteractionManager.InteractUnit), "function")
end

-- what the soft interact target is: "npc", "object" or nil
function SISoft()
    if UnitIsGameObject("softinteract") then return "object" end
    if UnitExists("softinteract") then return "npc" end
    return nil
end

function SIState(tag)
    local cursor, x, y, unable, isObject, lowPriority = CenturionSoftTarget_GetInfo("interact")
    Log(("%s: soft %s (%s), cursor %s at %.2f %.2f, unable %s, object %s, low priority %s, icon shown %s, target %s"):format(tag,
        tostring(SISoft()), tostring(UnitName("softinteract")), tostring(cursor), x or -1, y or -1, tostring(unable),
        tostring(isObject), tostring(lowPriority), tostring(CenturionSoftTargetInteractIcon:IsShown()), tostring(UnitName("target"))))
end

function SIIcon()
    return CenturionSoftTargetInteractIcon:IsShown() and 1 or 0
end

function SIInfoOnScreen()
    local cursor, x, y = CenturionSoftTarget_GetInfo("interact")
    return cursor and x > 0 and x < 1 and y > 0 and y < 1 and 1 or 0
end

local INTERACT = "MadosQASecure([[RunBinding('INTERACTTARGET')]])"
local HALF_TURN = 1.0   -- pi radians at the client's turn rate

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "softTargetInteract", "1"}, {"cvar", "SoftTargetInteractArc", "0"}, {"cvar", "interactOnLeftClick", "1"},
    {"cvar", "SoftTargetIconInteract", "1"}, {"cvar", "SoftTargetIconGameObject", "1"}, {"cvar", "SoftTargetLowPriorityIcons", "1"},
    {"cvar", "SoftTargetTooltipInteract", "0"},
    {"run", "SISetup()"}, {"wait", 1},

    -- A
    {"run", "SIState('A interact key off')"},
    {"run", "SICheck('A no soft target with the option off', SISoft(), nil)"},
    {"run", "SICheck('A no icon', SIIcon(), 0)"},

    -- B
    {"run", "SIMark()"},
    {"cvar", "softTargetInteract", "3"}, {"wait", 1},
    {"run", "SIState('B interact key on')"},
    {"run", "SICheck('B soft interact target in front', SISoft(), SI_MODE)"},
    {"run", "SICheck('B PLAYER_SOFT_INTERACT_CHANGED', SISince('PLAYER_SOFT_INTERACT_CHANGED'), 1)"},
    {"run", "SICheck('B the event names it', SI_MODE == 'object' or select(2, unpack(SILast('PLAYER_SOFT_INTERACT_CHANGED'))) == UnitGUID('softinteract'), true)"},
    {"run", "SICheck('B icon drawn', SIIcon(), 1)"},
    {"run", "SICheck('B icon on screen', SIInfoOnScreen(), 1)"},
    {"run", "SICheck('B not targeted', UnitExists('target'), nil)"},
    {"shot", "B soft interact icon"},

    -- C
    {"run", "SIMark()"}, {"run", INTERACT}, {"wait", 1.5},
    {"run", "SIState('C interact key pressed')"},
    {"run", "SICheck('C the key opened it', SIOpened(), 1)"},
    {"run", "SICheck('C PLAYER_SOFT_TARGET_INTERACTION', SISince('PLAYER_SOFT_TARGET_INTERACTION'), 1)"},
    {"run", "SICheck('C still not targeted', UnitExists('target'), nil)"},
    {"shot", "C interact key used"},
    {"run", "SIClose()"}, {"wait", 1},

    -- D
    {"run", "MadosQASecure('TurnLeftStart()')"}, {"wait", HALF_TURN}, {"run", "MadosQASecure('TurnLeftStop()')"}, {"wait", 1},
    {"run", "SIState('D turned away')"},
    {"run", "SICheck('D behind you: no soft target', SISoft(), nil)"},
    {"run", "SICheck('D no icon', SIIcon(), 0)"},
    {"run", "SIMark()"}, {"run", INTERACT}, {"wait", 1},
    {"run", "SICheck('D the key does nothing', SIOpened(), 0)"},
    {"cvar", "SoftTargetInteractArc", "2"}, {"wait", 1},
    {"run", "SICheck('D arc 2: anywhere in range', SISoft(), SI_MODE)"},
    {"cvar", "SoftTargetInteractRange", "1"}, {"wait", 1},
    {"run", "SICheck('D range 1: within reach still counts (range is not hard)', SISoft(), SI_MODE)"},
    {"cvar", "SoftTargetInteractRangeIsHard", "1"}, {"wait", 1},
    {"run", "SICheck('D hard range 1: nothing', SISoft(), nil)"},
    {"cvar", "SoftTargetInteractRangeIsHard", "0"}, {"cvar", "SoftTargetInteractRange", "10"},
    {"cvar", "SoftTargetInteractArc", "0"}, {"wait", 1},
    {"run", "SICheck('D arc 0 again: nothing', SISoft(), nil)"},
    {"run", "MadosQASecure('TurnRightStart()')"}, {"wait", HALF_TURN}, {"run", "MadosQASecure('TurnRightStop()')"}, {"wait", 1},
    {"run", "SIState('D turned back')"},
    {"run", "SICheck('D in front again', SISoft(), SI_MODE)"},

    -- E
    {"cvar", "softTargetInteract", "1"}, {"wait", 1},
    {"cvar", "SoftTargetTooltipInteract", "1"},
    {"cvar", "softTargetInteract", "3"}, {"wait", 1},
    {"run", "SICheck('E tooltip shown', GameTooltip:IsShown() and 1 or 0, 1)"},
    {"run", "SICheck('E tooltip names it', GameTooltipTextLeft1:GetText() ~= nil and 1 or 0, 1)"},
    {"shot", "E soft target tooltip"},
    {"wait", 2},
    {"run", "SICheck('E tooltip gone after SoftTargetTooltipDurationMs', GameTooltip:IsShown() and GameTooltip:GetAlpha() > 0.9 and 1 or 0, 0)"},
    {"cvar", "SoftTargetTooltipInteract", "0"},

    -- F
    {"run", "SIMark() SI_CLICKED = CenturionCombatInput_Qa('leftclick', 'softinteract')"}, {"wait", 1.5},
    {"run", "SIState('F left click, option on')"},
    {"run", "SICheck('F left click interacts', SIOpened(), 1)"},
    {"run", "SIClose() MadosQASecure('ClearTarget()')"}, {"wait", 1},
    {"cvar", "interactOnLeftClick", "0"},
    {"run", "SIMark() CenturionCombatInput_Qa('leftclick', 'softinteract')"}, {"wait", 1.5},
    {"run", "SIState('F left click, option off')"},
    {"run", "SICheck('F option off: no interaction', SIOpened(), 0)"},
    {"run", "SICheck('F option off: an NPC is only targeted', SI_MODE == 'object' or UnitName('target') == SI_NPC, true)"},
    {"cvar", "interactOnLeftClick", "1"},
    {"run", "SIClose() MadosQASecure('ClearTarget()')"}, {"wait", 1},

    -- G
    {"cvar", "softTargetInteract", "1"}, {"wait", 1},
    {"run", "SICheck('G interact key off: no soft target', SISoft(), nil)"},
    {"run", "if SI_MODE == 'npc' then MadosQASecure(('TargetUnit(\"%s\")'):format(SI_NPC)) end"}, {"wait", 0.5},
    {"run", "SIMark()"}, {"run", INTERACT}, {"wait", 1.5},
    {"run", "SICheck('G Interact With Target uses the target', SIOpened(), SI_MODE == 'npc' and 1 or 0)"},
    {"run", "SIClose() MadosQASecure('ClearTarget()')"},

    {"wait", 1},
    {"quit"},
}
SI_NPC = NPC
function SILast(event) return last[event] or {} end
