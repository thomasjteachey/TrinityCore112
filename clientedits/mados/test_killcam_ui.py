"""Run with python test_killcam_ui.py <Mados source root>.

CenturionKillCam.lua without a client: Lua 5.1 (lupa), a small frame mock and a stand-in for the client's
CenturionKillCam function. Checks what must hold for a dead player whatever happens on screen:

  * the usual death popup is always back when the kill cam ends and the player is still dead,
  * Release Spirit presses that popup's own button, once, and so follows the rules of the place,
  * an offer to resurrect ends it and is not covered by the death popup,
  * no release button where the game offers no release,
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
function methods:Disable() self.grey = true end
function methods:Enable() self.grey = false end
function methods:SetTextColor(...) self.colour = { ... } end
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

-- the popups
PRESSED, POPUPS = {}, {}
local function Popup(which)
    if not POPUPS[which] then
        POPUPS[which] = CreateFrame("Frame", "Popup_" .. which)
        POPUPS[which].shown, POPUPS[which].which = false, which
    end
    return POPUPS[which]
end
FULL = false      -- four other popups are up
function StaticPopup_Show(which) if FULL and which == "DEATH" then return end Popup(which).shown = true; return Popup(which) end
function StaticPopup_Hide(which) Popup(which).shown = false end
function StaticPopup_Visible(which) return Popup(which).shown and Popup(which).name or nil end
function StaticPopup_OnClick(popup, index) table.insert(PRESSED, popup.which .. index); popup.shown = false; GHOST = index == 1 end

-- the player and the client
STATE, STOPS, DEAD, GHOST, STONE = "idle", 0, false, false, nil
FALLING, OUTSIDE = nil, nil
function IsFalling() return FALLING end
function IsOutOfBounds() return OUTSIDE end
function UnitIsDead() return DEAD end
function UnitIsGhost() return GHOST end
function HasSoulstone() return STONE end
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

function Die(popup)
    DEAD, GHOST, STATE, PRESSED = true, false, "waiting", {}
    StaticPopup_Hide("RESURRECT")
    if popup then StaticPopup_Show("DEATH") else StaticPopup_Hide("DEATH") end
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

    check("its box is on the Combat page", (ev("BOX.key"), ev("BOX.cvar")), ("killCam", "killCam"))
    check("Escape closes it", ev("UISpecialFrames[1]"), "CenturionKillCamFrame")
    check("hidden at login", ev(cam), False)

    run("Die(true)")
    check("the usual popup stays until the picture begins", ev(popup))
    run("Play()")
    check("shown while it plays", ev(cam))
    check("one Release Spirit at a time", ev(popup), False)
    check("Release Spirit is there", (ev("CenturionKillCamRelease.shown"), ev("CenturionKillCamRelease.text")), (True, "Release Spirit"))
    check("no soulstone button without one", ev("CenturionKillCamRise.shown"), False)
    run("StaticPopup_Show('DEATH'); Tick()")
    check("the game's popup does not come up over it", ev(popup), False)
    run("STATE = 'done'; Tick()")
    check("over: gone", ev(cam), False)
    check("over: the popup is back", ev(popup))
    check("nothing was pressed for the player", ev("#PRESSED"), 0)

    run("Die(true); Play(); CenturionKillCamRelease.scripts.OnClick(CenturionKillCamRelease)")
    check("release: the popup's own first button, once", (ev("#PRESSED"), ev("PRESSED[1]")), (1, "DEATH1"))
    check("release: it ends", (ev(cam), ev("STATE")), (False, "done"))
    check("release: no popup left", ev(popup), False)

    run("STONE = 'Use Soulstone'; Die(true); Play()")
    check("a soulstone has its button", (ev("CenturionKillCamRise.shown"), ev("CenturionKillCamRise.text")), (True, "Use Soulstone"))
    run("CenturionKillCamRise.scripts.OnClick(CenturionKillCamRise)")
    check("soulstone: the popup's second button", ev("PRESSED[1]"), "DEATH2")
    run("STONE = nil")

    run("Die(true); Play(); StaticPopup_Show('RESURRECT'); Fire('RESURRECT_REQUEST')")
    check("an offer to resurrect ends it", (ev(cam), ev("STATE")), (False, "done"))
    check("the offer is not covered", (ev("StaticPopup_Visible('RESURRECT') ~= nil"), ev(popup)), (True, False))

    run("Die(true); StaticPopup_Show('RESURRECT'); Fire('RESURRECT_REQUEST'); Tick()")
    check("an offer before it begins keeps it away", (ev(cam), ev("STATE")), (False, "done"))

    run("Die(true); Play(); CenturionKillCamFrame:Hide()")
    check("Escape: ended, popup back", (ev("STATE"), ev(popup)), ("done", True))

    run("Die(false); Play()")
    check("no release where the game offers none", (ev(cam), ev("CenturionKillCamRelease.shown")), (True, False))
    run("STATE = 'done'; Tick()")
    check("and no popup made up afterwards", ev(popup), False)

    run("Die(true); Play(); DEAD = false; Fire('PLAYER_ALIVE')")
    check("raised: gone, no death popup", (ev(cam), ev(popup)), (False, False))

    run("CenturionHardcore = { IsOver = function() return true end }; Die(true)")
    check("a Hardcore run's end has its own questions", ev("STATE"), "done")
    run("CenturionHardcore = nil")

    run("Die(true); FALLING = 1; Play(); CenturionKillCamRelease.scripts.OnClick(CenturionKillCamRelease)")
    check("in the air: grey, and a click does nothing", (ev("CenturionKillCamRelease.grey"), ev("#PRESSED"), ev(cam)), (True, 0, True))
    run("FALLING = nil; Tick(); CenturionKillCamRelease.scripts.OnClick(CenturionKillCamRelease)")
    check("landed: it releases", (ev("CenturionKillCamRelease.grey"), ev("PRESSED[1]")), (False, "DEATH1"))
    run("Die(true); FALLING, OUTSIDE = 1, 1; Play(); CenturionKillCamRelease.scripts.OnClick(CenturionKillCamRelease)")
    check("falling out of the world: it releases", ev("PRESSED[1]"), "DEATH1")
    run("FALLING, OUTSIDE = nil, nil")

    run("Die(true); Play(); FULL = true; STATE = 'done'; Tick(); Tick()")
    check("no room for the popup yet", (ev(cam), ev(popup)), (False, False))
    run("FULL = false; Tick()")
    check("room again: the popup comes back", ev(popup))
    run("StaticPopup_Hide('DEATH'); Tick(); Tick()")
    check("and only once", ev(popup), False)

    run("STATE = 'off'; DEAD = true; StaticPopup_Show('DEATH'); Fire('PLAYER_DEAD'); Tick(); Tick()")
    check("off: nothing changes", (ev(cam), ev(popup)), (False, True))

    print(f"{passed} of {passed + failed} checks passed")
    return failed == 0


if __name__ == "__main__":
    sys.exit(0 if main(Path(sys.argv[1])) else 1)
