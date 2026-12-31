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
-- places, in each frame's own units: a hidden popup has none, as in the game
function methods:GetEffectiveScale() return self.scale or 1 end
function methods:ClearAllPoints() self.point = nil end
function methods:SetPoint(...) self.point = { ... } end
function methods:SetWidth(w) self.w = w end
function methods:SetHeight(h) self.h = h end
function methods:GetWidth() return self.w end
function methods:GetHeight() return self.h end
local function Placed(self) return self.x and (not self.of or self.of.shown) end
function methods:GetLeft() return Placed(self) and self.x or nil end
function methods:GetBottom() return Placed(self) and self.y or nil end
function methods:GetTop() return Placed(self) and self.y + self.h or nil end
function methods:GetCenter() if Placed(self) then return self.x + self.w / 2, self.y + self.h / 2 end end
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
        local popup = POPUPS[which]
        popup.shown, popup.which = false, which
        popup.x, popup.y, popup.w, popup.h, popup.scale = 1000, 1200, 320, 80, SCALE
        for i = 1, 2 do
            local button = CreateFrame("Button", "Popup_" .. which .. "Button" .. i)
            button.of, button.scale, button.w, button.h, button.y = popup, SCALE, 128, 20, 1216
        end
    end
    return POPUPS[which]
end
FULL = false      -- four other popups are up
function StaticPopup_Show(which)
    if FULL and which == "DEATH" then return end
    local popup = Popup(which)
    popup.shown = true
    -- one button in the middle, or two around it, as StaticPopup.lua lays them out
    _G[popup.name .. "Button1"].x = STONE and 1026 or 1096
    _G[popup.name .. "Button2"].x = 1167
    _G[popup.name .. "Button2"].shown = STONE ~= nil
    return popup
end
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

    small = LuaRuntime(unpack_returned_tuples=True)
    small.execute(MOCK)
    small.execute(module.read_text(encoding="utf-8"))
    small.execute("SCALE = 0.5; Die(true); Play()")
    check("a popup of another scale", tuple(small.eval("{CenturionKillCamRelease.w, CenturionKillCamRelease.point[4], CenturionKillCamRelease.point[5]}").values()), (64, 548, 608))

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
    place = "{p.w, p.h, p.point[1], p.point[3], p.point[4], p.point[5]}"
    where = lambda button: tuple(ev(f"(function() local p = {button} return {place} end)()").values())
    check("Release Spirit lies where the popup had it", where("CenturionKillCamRelease"), (128, 20, "BOTTOMLEFT", "BOTTOMLEFT", 1096, 1216))
    run("StaticPopup_Show('DEATH'); Tick()")
    check("the game's popup does not come up over it", ev(popup), False)
    check("and does not move it", where("CenturionKillCamRelease")[4], 1096)
    run("STATE = 'done'; Tick()")
    check("over: gone", ev(cam), False)
    check("over: the popup is back", ev(popup))
    check("nothing was pressed for the player", ev("#PRESSED"), 0)

    run("Die(true); Play(); CenturionKillCamRelease.scripts.OnClick(CenturionKillCamRelease)")
    check("release: the popup's own first button, once", (ev("#PRESSED"), ev("PRESSED[1]")), (1, "DEATH1"))
    check("release: it ends", (ev(cam), ev("STATE")), (False, "done"))
    check("release: no popup left", ev(popup), False)

    run("STONE = 'Use Soulstone'; Die(true); Play()")
    check("with a soulstone, both lie on the popup's two", (where("CenturionKillCamRelease")[4], where("CenturionKillCamRise")[4]), (1026, 1167))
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
