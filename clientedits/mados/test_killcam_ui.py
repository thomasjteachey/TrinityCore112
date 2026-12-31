"""Run with python test_killcam_ui.py <Mados source root>.

CenturionKillCam.lua without a client: Lua 5.1 (lupa), a small frame mock and a stand-in for the client's
CenturionKillCam function. Checks what must hold for a dead player whatever happens on screen:

  * the usual death popup stays up, where it is, and nothing here presses or hides it,
  * a release does not end it (the client ends it once the released player moves), and the words say so,
  * an offer to resurrect and Escape end it,
  * the words keep clear of the popups in the upper part of the screen,
  * nothing at all happens with the option off.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
tinsert = table.insert
UISpecialFrames, StaticPopupDialogs, RAID_CLASS_COLORS = {}, {}, { MAGE = { r = 0.4, g = 0.8, b = 0.9 } }
DEATH_RELEASE = "Release Spirit"
local function noop() end
PlaySound = noop
local methods = {}
local meta = { __index = function(_, key) return methods[key] or (type(key) == "string" and key:find("^[A-Z]") and noop) or nil end }
function methods:Show() if not self.shown then self.shown = true; local f = self.scripts.OnShow; if f then f(self) end end end
function methods:Hide() if self.shown then self.shown = false; local f = self.scripts.OnHide; if f then f(self) end end end
function methods:IsShown() return self.shown end
function methods:SetScript(name, f) self.scripts[name] = f end
function methods:RegisterEvent(e) self.events[e] = true end
function methods:SetText(t) self.text = t end
function methods:GetName() return self.name end
function methods:SetTextColor(...) self.colour = { ... } end
function methods:SetPoint(...) self.point = { ... } end
function methods:CreateFontString() return CreateFrame("FontString") end
FRAMES = {}
function CreateFrame(_, name)
    local f = setmetatable({ name = name, shown = true, scripts = {}, events = {} }, meta)
    if name then _G[name] = f end
    table.insert(FRAMES, f)
    return f
end
function Fire(event)
    for _, f in ipairs(FRAMES) do if f.events[event] then f.scripts.OnEvent(f, event) end end
end
function Tick()
    for _, f in ipairs(FRAMES) do if f.shown and f.scripts.OnUpdate then f.scripts.OnUpdate(f, 0.02) end end
end

-- the popups: whatever this file does to one is written down
TOUCHED, POPUPS = 0, {}
local function Popup(which)
    if not POPUPS[which] then
        POPUPS[which] = CreateFrame("Frame", "Popup_" .. which)
        POPUPS[which].shown = false
    end
    return POPUPS[which]
end
local function Touch() TOUCHED = TOUCHED + 1 end
function StaticPopup_Show(which) Touch(); Popup(which).shown = true; return Popup(which) end
function StaticPopup_Hide(which) Touch(); Popup(which).shown = false end
function StaticPopup_OnClick() Touch() end
function StaticPopup_Visible(which) return Popup(which).shown and Popup(which).name or nil end
function Game(which, shown) Popup(which).shown = shown end

-- the player and the client
STATE, STOPS, DEAD, GHOST = "idle", 0, false, false
function UnitIsDead() return DEAD end
function UnitIsGhost() return GHOST end
function GetPlayerInfoByGUID() return "Mage", "MAGE" end
function CenturionKillCam(command)
    if command == "stop" then
        STOPS = STOPS + 1
        if STATE == "playing" or STATE == "waiting" then STATE = "done" end
    end
    return STATE, "Somebody", "0x0000000000000001"
end

-- the options page
BOX = {}
CenturionCombatOptionsPanel = {}
CenturionOptions = { Section = function(_, key) return { CVarCheck = function(_, name, cvar) BOX = { key = key, name = name, cvar = cvar } end } end }

function Die()
    DEAD, GHOST, STATE, TOUCHED = true, false, "waiting", 0
    Game("RESURRECT", false); Game("DEATH", true)
    Fire("PLAYER_DEAD"); Tick(); Tick()
end
function Play() STATE = "playing"; Tick(); Tick() end
"""

passed = failed = 0


def check(name, got, want=True):
    global passed, failed
    if got == want:
        passed += 1
    else:
        failed += 1
        print(f"FAIL {name}: got {got!r}, want {want!r}")


def main(root):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    module = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionKillCam.lua"
    lua.execute(module.read_text(encoding="utf-8"))
    run, ev = lua.execute, lua.eval
    cam = "CenturionKillCamFrame.shown"
    popup = "StaticPopup_Visible('DEATH') ~= nil"

    words = 'table.concat({(function() local t = {} for _, f in ipairs(FRAMES) do if f.text then t[#t + 1] = f.text end end return unpack(t) end)()}, "|")'

    check("its box is on the Combat page", (ev("BOX.key"), ev("BOX.cvar")), ("killCam", "killCam"))
    check("Escape closes it", ev("UISpecialFrames[1]"), "CenturionKillCamFrame")
    check("hidden at login", ev(cam), False)
    check("no buttons of its own", (ev("CenturionKillCamRelease"), ev("CenturionKillCamRise")), (None, None))
    check("the words hang from the bottom of the screen", ev("FRAMES[2].point[1]"), "BOTTOM")

    run("Die()")
    check("not there before the picture", ev(cam), False)
    run("Play()")
    check("shown while it plays", ev(cam))
    check("the usual popup is up all the while", ev(popup))
    check("the words before a release", ev(words), "Somebody|Kill Cam|Release and move to end the kill cam")
    check("the killer in the colour of the class", ev("FRAMES[2].colour[1]"), 0.4)

    run("GHOST, DEAD = true, false; Game('DEATH', false); Fire('PLAYER_ALIVE'); Tick()")
    check("released: it goes on", (ev(cam), ev("STATE"), ev("STOPS")), (True, "playing", 0))
    check("released: the words say what ends it now", ev(words), "Somebody|Kill Cam|Move to end the kill cam")
    run("STATE = 'done'; Tick()")
    check("moved, or over: gone", ev(cam), False)
    check("the popups were left alone", ev("TOUCHED"), 0)

    run("Die(); Play(); STATE = 'done'; Tick(); Tick()")
    check("over without a release: gone, the popup still up", (ev(cam), ev(popup), ev("TOUCHED")), (False, True, 0))
    check("the next death says release again", ev(words), "Somebody|Kill Cam|Release and move to end the kill cam")

    run("Die(); Play(); Game('RESURRECT', true); Fire('RESURRECT_REQUEST')")
    check("an offer to resurrect ends it", (ev(cam), ev("STATE")), (False, "done"))
    check("both popups are the game's own", (ev("StaticPopup_Visible('RESURRECT') ~= nil"), ev(popup), ev("TOUCHED")), (True, True, 0))

    run("Die(); Fire('RESURRECT_REQUEST'); Tick()")
    check("an offer before it begins keeps it away", (ev(cam), ev("STATE")), (False, "done"))

    run("Die(); Play(); CenturionKillCamFrame:Hide()")
    check("Escape: ended, the popup still up", (ev("STATE"), ev(popup), ev("TOUCHED")), ("done", True, 0))

    run("Die(); Play(); Fire('PLAYER_LEAVING_WORLD')")
    check("leaving the world ends it", (ev(cam), ev("STATE")), (False, "done"))

    run("CenturionHardcore = { IsOver = function() return true end }; Die()")
    check("a Hardcore run's end has its own questions", ev("STATE"), "done")
    run("CenturionHardcore = nil")

    run("DEAD, STATE, TOUCHED = true, 'off', 0; Game('DEATH', true); Fire('PLAYER_DEAD'); Tick(); Tick()")
    check("off: nothing changes", (ev(cam), ev(popup), ev("TOUCHED")), (False, True, 0))

    print(f"{passed} of {passed + failed} checks passed")
    return failed == 0


if __name__ == "__main__":
    sys.exit(0 if main(Path(sys.argv[1])) else 1)
