"""Run with python test_combat_input.py <Mados source root>.

Loads CenturionCombatInput.lua (WoW Forever's cast on key press, press and hold casting and
mouseover casting) into Lua 5.1 (lupa) on a small mock of the 3.3.5 action bar API and checks
when a bound key uses its button, when a held key casts again, and which unit a cast goes to.
No running client or realm required.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
T = { cvars = { ActionButtonUseKeyDown = "1", ActionButtonUseKeyHeldSpell = "0", enableMouseoverCast = "0" },
      now = 100, clicks = {}, petCasts = {}, actions = {}, modified = "NONE", modifierHeld = false }
function GetCVar(name) return T.cvars[name] end
function GetCVarBool(name) return T.cvars[name] == "1" end
function GetTime() return T.now end

local buttons = {}
local function Button(name, action)
    local b = { name = name, action = action, state = "NORMAL", attributes = {}, visible = true }
    function b:GetButtonState() return self.state end
    function b:SetButtonState(s) self.state = s end
    function b:SetAttribute(k, v) self.attributes[k] = v end
    function b:GetAttribute(k) return self.attributes[k] end
    function b:IsVisible() return self.visible end
    _G[name] = b
    buttons[name] = b
    return b
end
for i = 1, 12 do
    Button("ActionButton" .. i, i)
    Button("BonusActionButton" .. i, 72 + i)
    Button("MultiBarBottomLeftButton" .. i, 60 + i)
    Button("MultiBarBottomRightButton" .. i, 48 + i)
    Button("MultiBarRightButton" .. i, 24 + i)
    Button("MultiBarLeftButton" .. i, 36 + i)
end
for i = 1, 6 do Button("VehicleMenuBarActionButton" .. i, 120 + i) end
for i = 1, 10 do Button("PetActionButton" .. i) end
for i = 1, 12 do Button("MultiCastActionButton" .. i, 132 + i) end
VEHICLE_MAX_ACTIONBUTTONS = 6
VehicleMenuBar = { IsShown = function() return T.vehicle end }
BonusActionBarFrame = { IsShown = function() return T.bonus end }
MultiCastFlyoutFrame = {}
function MultiCastFlyoutFrame_Hide() end
BOOKTYPE_SPELL, BOOKTYPE_PET = "spell", "pet"

function CreateFrame()
    local f = { shown = true, events = {} }
    function f:Hide() self.shown = false end
    function f:Show() self.shown = true end
    function f:SetScript(kind, fn) self[kind] = fn end
    function f:RegisterEvent(e) self.events[e] = true end
    T.frames = T.frames or {}
    table.insert(T.frames, f)
    return f
end
-- one frame of the game
function T.Tick(seconds)
    T.now = T.now + (seconds or 0.05)
    for _, f in ipairs(T.frames) do
        if f.shown and f.OnUpdate then f.OnUpdate(f, seconds or 0.05) end
    end
end

-- the stock secure templates, as far as the module calls them
function SecureButton_GetAttribute(self, name) return self.attributes[name] end
function SecureButton_GetModifiedAttribute(self, name, button) return self.attributes[name] end
function SecureButton_GetModifiedUnit(self, button)
    local unit = self.attributes.unit
    if unit then return unit end
    if self.attributes.checkselfcast and T.selfCast then return "player" end
end
function ActionButton_CalculateAction(self) return self.action end
function ActionButton_UpdateState() end
function SecureActionButton_OnClick(self, button, down)
    local unit = SecureButton_GetModifiedUnit(self, button)
    table.insert(T.clicks, { name = self.name, down = down and true or false, unit = unit })
    local action = T.actions[self.action]
    if action and action.onUse then action.onUse(action) end
end
function CastPetAction(id) table.insert(T.petCasts, id) end

-- actions: { kind, id, subType, helpful, harmful, name, ... }
function GetActionInfo(slot)
    local a = T.actions[slot]
    if a then return a.kind, a.id, a.subType end
end
function IsHelpfulSpell(id) for _, a in pairs(T.actions) do if a.id == id or a.name == id then return a.helpful end end end
function IsHarmfulSpell(id) for _, a in pairs(T.actions) do if a.id == id or a.name == id then return a.harmful end end end
function IsHelpfulItem() return nil end
function IsHarmfulItem() return nil end
function GetMacroSpell(id) return T.macroSpell end
function GetMacroItem() return nil end
function IsAttackAction(slot) return T.actions[slot].attack end
function IsAutoRepeatAction(slot) return T.actions[slot].autoRepeat end
function IsCurrentAction(slot) return T.actions[slot].current end
function IsUsableAction(slot) return not T.actions[slot].unusable end
function IsActionInRange(slot) return T.actions[slot].outOfRange and 0 or 1 end
function GetActionCooldown(slot)
    local a = T.actions[slot]
    if a.cooldownUntil and a.cooldownUntil > T.now then return T.now, a.cooldownUntil - T.now, 1 end
    return 0, 0, 1
end
function GetSpellName(id) for _, a in pairs(T.actions) do if a.id == id then return a.name end end end
function UnitBuff(unit, name) return T.buffs and T.buffs[name] end
function UnitCastingInfo() return T.castUntil and T.castUntil > T.now and "cast" or nil end
function UnitChannelInfo() return nil end
function SpellIsTargeting() return T.targeting end
function SpellStopTargeting() T.targeting = nil; T.stoppedTargeting = true end
function UnitExists(unit) return unit == "mouseover" and T.mouseover ~= nil end
function UnitIsFriend(a, unit) return T.mouseover == "friend" end
function GetModifiedClick(action) return T.modified end
function IsModifiedClick(action) return T.modified ~= "NONE" and T.modifierHeld end
function InteractUnit(unit) T.interacted = unit; return unit == "softinteract" and 1 or nil end
"""

TESTS = r"""
local failures = 0
local function check(what, got, want)
    if got ~= want then
        failures = failures + 1
        print(("FAIL %s: got %s, want %s"):format(what, tostring(got), tostring(want)))
    end
end
local function reset()
    T.clicks, T.petCasts = {}, {}
    T.castUntil, T.buffs, T.targeting, T.mouseover, T.selfCast = nil, nil, nil, nil, nil
end
local function spell(slot, name, fields)
    local a = { kind = "spell", id = 1000 + slot, subType = "spell", name = name }
    for k, v in pairs(fields or {}) do a[k] = v end
    T.actions[slot] = a
    return a
end
-- a 2 second cast: each use starts one
local function casts(a) a.onUse = function() T.castUntil = T.now + 2 end end

spell(1, "Frostbolt", { harmful = 1 })
spell(2, "Flash Heal", { helpful = 1 })
spell(3, "Stealth")
T.actions[4] = { kind = "macro", id = 7 }
T.actions[5] = { kind = "item", id = 33 }
spell(6, "Attack", { attack = 1 })

-- Forever's API names
check("Enum.SoftTargetEnableFlags.Any", Enum.SoftTargetEnableFlags.Any, 3)
check("Enum.SoftTargetEnableFlags.Gamepad", Enum.SoftTargetEnableFlags.Gamepad, 1)
check("IsHelpfulAction heal", C_ActionBar.IsHelpfulAction(2), true)
check("IsHarmfulAction heal", C_ActionBar.IsHarmfulAction(2), false)
check("IsHarmfulAction neutral, no useNeutral", C_ActionBar.IsHarmfulAction(3), false)
check("IsHarmfulAction neutral, useNeutral", C_ActionBar.IsHarmfulAction(3, true), true)
check("IsHelpfulAction neutral, useNeutral", C_ActionBar.IsHelpfulAction(3, true), true)
check("InteractUnit true", C_PlayerInteractionManager.InteractUnit("softinteract"), true)
check("InteractUnit false", C_PlayerInteractionManager.InteractUnit("anyinteract"), false)
check("every action button checks mouseover cast", MultiBarLeftButton12.attributes.checkmouseovercast, true)

-- cast on key press: the click comes with the key going down, and only then
reset()
ActionButtonDown(1)
check("key down: clicks", #T.clicks, 1)
check("key down: a down click", T.clicks[1].down, true)
check("key down: button pushed", ActionButton1.state, "PUSHED")
ActionButtonUp(1)
check("key down: nothing on release", #T.clicks, 1)
check("key down: button released", ActionButton1.state, "NORMAL")

-- ActionButtonUseKeyDown 0: on release, as 3.3.5 does
reset()
T.cvars.ActionButtonUseKeyDown = "0"
ActionButtonDown(1)
check("key up: nothing on press", #T.clicks, 0)
ActionButtonUp(1)
check("key up: clicks on release", #T.clicks, 1)
check("key up: an up click", T.clicks[1].down, false)
MultiActionButtonDown("MultiBarBottomLeft", 3)
MultiActionButtonUp("MultiBarBottomLeft", 3)
check("key up: side bar clicks on release", T.clicks[2].name, "MultiBarBottomLeftButton3")
PetActionButtonDown(2)
check("key up: pet bar waits", #T.petCasts, 0)
PetActionButtonUp(2)
check("key up: pet bar on release", T.petCasts[1], 2)

reset()
T.cvars.ActionButtonUseKeyDown = "1"
MultiActionButtonDown("MultiBarRight", 2)
check("key down: side bar clicks", T.clicks[1].name, "MultiBarRightButton2")
MultiActionButtonUp("MultiBarRight", 2)
check("key down: side bar release does nothing", #T.clicks, 1)
PetActionButtonDown(4)
check("key down: pet bar casts", T.petCasts[1], 4)
PetActionButtonUp(4)
check("key down: pet bar release does nothing", #T.petCasts, 1)
MultiCastActionButtonDown(1)
MultiCastActionButtonUp(1)
check("key down: totem bar clicks once", #T.clicks, 2)

-- the bonus bar and the vehicle bar take the main bar's keys
reset()
T.bonus = true
ActionButtonDown(2)
check("bonus bar", T.clicks[1].name, "BonusActionButton2")
ActionButtonUp(2)
T.bonus, T.vehicle = nil, true
ActionButtonDown(2)
check("vehicle bar", T.clicks[2].name, "VehicleMenuBarActionButton2")
ActionButtonUp(2)
T.vehicle = nil

-- a button can ask for its own way (Forever's useOnKeyDown attribute)
reset()
ActionButton7:SetAttribute("useOnKeyDown", false)
spell(7, "Fireball", { harmful = 1 })
ActionButtonDown(7)
check("useOnKeyDown false: nothing on press", #T.clicks, 0)
ActionButtonUp(7)
check("useOnKeyDown false: clicks on release", #T.clicks, 1)

-- press and hold: off, a held key casts once
reset()
casts(T.actions[1])
ActionButtonDown(1)
for i = 1, 100 do T.Tick() end
check("hold off: one cast", #T.clicks, 1)
ActionButtonUp(1)

-- press and hold: on, the spell goes again each time the cast before it ends
reset()
T.cvars.ActionButtonUseKeyHeldSpell = "1"
ActionButtonDown(1)
check("hold: held", CenturionCombatInput_HeldButton(), ActionButton1)
for i = 1, 30 do T.Tick() end          -- 1.5 s in: still casting
check("hold: no press during the cast", #T.clicks, 1)
for i = 1, 20 do T.Tick() end          -- 2.5 s
check("hold: second cast", #T.clicks, 2)
check("hold: repeat is a key down click", T.clicks[2].down, true)
for i = 1, 40 do T.Tick() end          -- 4.5 s
check("hold: third cast", #T.clicks, 3)
ActionButtonUp(1)
check("hold: release ends it", CenturionCombatInput_HeldButton(), nil)
for i = 1, 100 do T.Tick() end
check("hold: no cast after release", #T.clicks, 3)

-- ... an instant on the global cooldown repeats when the cooldown is over
reset()
spell(8, "Sinister Strike", { harmful = 1 })
T.actions[8].onUse = function(a) a.cooldownUntil = T.now + 1 end
ActionButtonDown(8)
for i = 1, 50 do T.Tick() end          -- 2.5 s: at 0, 1 and 2 s (0.05 s frames)
check("hold: instants follow the cooldown", #T.clicks, 3)
ActionButtonUp(8)

-- ... not while it cannot be cast
reset()
T.actions[1].outOfRange = true
ActionButtonDown(1)                    -- the press itself always goes through
T.castUntil = nil
for i = 1, 60 do T.Tick() end
check("hold: out of range does not repeat", #T.clicks, 1)
T.actions[1].outOfRange = nil
for i = 1, 10 do T.Tick() end
check("hold: back in range it does", #T.clicks, 2)
ActionButtonUp(1)

-- ... a press that does nothing (no target, facing away) backs off: 0.2, 0.4, 0.8, 1.6, 1.6 s
reset()
T.actions[1].onUse = nil
ActionButtonDown(1)
for i = 1, 100 do T.Tick() end         -- 5 s
check("hold: failed presses back off", #T.clicks, 6)
ActionButtonUp(1)
casts(T.actions[1])

-- ... never macros, items or the attack button
for _, slot in ipairs({ 4, 5, 6 }) do
    reset()
    _G["ActionButtonDown"](slot)
    for i = 1, 60 do T.Tick() end
    check("hold: slot " .. slot .. " does not repeat", #T.clicks, 1)
    check("hold: slot " .. slot .. " is dropped", CenturionCombatInput_HeldButton(), nil)
    ActionButtonUp(slot)
end

-- ... not a spell that is on: a second press would take Stealth off again
reset()
T.actions[3].onUse = function() T.buffs = { Stealth = true } end
ActionButtonDown(3)
for i = 1, 60 do T.Tick() end
check("hold: an active buff is not pressed again", #T.clicks, 1)
ActionButtonUp(3)

-- ... only with cast on key press: on key up there is nothing to hold
reset()
T.cvars.ActionButtonUseKeyDown = "0"
ActionButtonDown(1)
for i = 1, 60 do T.Tick() end
ActionButtonUp(1)
for i = 1, 60 do T.Tick() end
check("hold: needs cast on key press", #T.clicks, 1)
T.cvars.ActionButtonUseKeyDown = "1"

-- ... and a page change under the held key ends it
reset()
ActionButtonDown(1)
ActionButton1.action = 2
for i = 1, 60 do T.Tick() end
check("hold: ends when the button's action changes", CenturionCombatInput_HeldButton(), nil)
ActionButton1.action = 1
ActionButtonUp(1)
T.cvars.ActionButtonUseKeyHeldSpell = "0"

-- mouseover casting
local function unitFor(slot)
    reset_clicks = nil
    T.clicks = {}
    ActionButtonDown(slot)
    ActionButtonUp(slot)
    return T.clicks[1].unit
end
reset()
T.mouseover = "friend"
check("mouseover off: the target as ever", unitFor(2), nil)
T.cvars.enableMouseoverCast = "1"
check("mouseover: heal on a friend", unitFor(2), "mouseover")
check("mouseover: no harmful spell on a friend", unitFor(1), nil)
check("mouseover: a neutral spell goes too", unitFor(3), "mouseover")
T.mouseover = "enemy"
check("mouseover: harmful spell on an enemy", unitFor(1), "mouseover")
check("mouseover: no heal on an enemy", unitFor(2), nil)
T.mouseover = nil
check("mouseover: nothing under the mouse", unitFor(1), nil)
T.mouseover = "enemy"
T.targeting = true
unitFor(1)
check("mouseover: a pending targeting circle is dropped", T.stoppedTargeting, true)
T.modified = "ALT"
check("mouseover key: not held", unitFor(1), nil)
T.modifierHeld = true
check("mouseover key: held", unitFor(1), "mouseover")
T.modified, T.modifierHeld = "NONE", false
ActionButton1:SetAttribute("unit", "focus")
check("mouseover: a button with its own unit keeps it", unitFor(1), "focus")
ActionButton1:SetAttribute("unit", nil)
T.selfCast = true
ActionButton2:SetAttribute("checkselfcast", true)
T.mouseover = nil
check("self cast still works", unitFor(2), "player")
T.mouseover = "friend"
check("mouseover goes before self cast", unitFor(2), "mouseover")

return failures
"""


def exercise(root):
    module = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionCombatInput.lua"
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    lua.execute(module.read_text(encoding="utf-8"))
    failures = lua.execute(TESTS)
    if failures:
        raise SystemExit(f"{failures} check(s) failed")
    print("combat input: all checks passed")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    exercise(Path(sys.argv[1]))
