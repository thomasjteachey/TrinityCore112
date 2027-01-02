"""Run with python test_play_of_the_game_ui.py <Mados source root>.

CenturionPlayOfTheGame.lua without a client: Lua 5.1 (lupa), a small frame mock and a stand-in for the client's
CenturionPlayOfTheGame function. Checks what must hold at the end of a match whatever happens on screen:

  * the interface goes away for the play and is always back afterwards, with the final scores,
  * the scores and Leave Battleground are there from the first moment, and Escape and Alt-Z do what they say,
  * when the clip is slow to arrive the card gives way to the scores by itself,
  * the mouse and its wheel reach the camera while the play is seen, and at no other time,
  * nothing of it is left after leaving, a disconnect or a second play,
  * nothing at all happens when no play comes or the option is off.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
gsub = string.gsub
RAID_CLASS_COLORS = { WARRIOR = { r = 0.78, g = 0.61, b = 0.43 }, DRUID = { r = 1, g = 0.49, b = 0.04 } }
HIGHLIGHT_FONT_COLOR = { r = 1, g = 1, b = 1 }
LEAVE_ARENA, LEAVE_BATTLEGROUND = "Leave Arena", "Leave Battleground"
format = string.format
local function noop() end
PlaySound = noop
local methods = {}
local meta = { __index = function(_, key) return methods[key] or (type(key) == "string" and key:find("^[A-Z]") and noop) or nil end }
function methods:Show() if not self.shown then self.shown = true; local f = self.scripts.OnShow; if f then f(self) end end end
function methods:Hide() if self.shown then self.shown = false; local f = self.scripts.OnHide; if f then f(self) end end end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown and (not self.parent or self.parent:IsVisible()) end
function methods:SetScript(name, f) self.scripts[name] = f end
function methods:RegisterEvent(e) self.events[e] = true end
function methods:SetText(t) self.text = t end
function methods:SetAlpha(a) assert(a >= 0 and a <= 1, "alpha " .. a); self.alpha = a end
function methods:SetTextColor(...) self.colour = { ... } end
function methods:SetFrameStrata(s) self.strata = s end
function methods:EnableMouse(on) self.mouse = on end
function CameraZoomIn(n) ZOOMED = ZOOMED - n end
function CameraZoomOut(n) ZOOMED = ZOOMED + n end
function Wheel(delta) CenturionPlayOfTheGameFrame.scripts.OnMouseWheel(CenturionPlayOfTheGameFrame, delta) end
function Hint() for _, f in ipairs(FRAMES) do if type(f.text) == "string" and f.text:find("^Drag") then return f:IsVisible() and f.parent.alpha > 0 end end end
function methods:GetFrameLevel() return 1 end
function methods:GetScale() return 0.8 end
function methods:GetFont() return "Fonts/FRIZQT__.TTF", 20 end
function methods:CreateFontString() return CreateFrame("FontString", nil, self) end
function methods:CreateTexture() return CreateFrame("Texture", nil, self) end
FRAMES = {}
function CreateFrame(_, name, parent)
    local f = setmetatable({ name = name, parent = parent, shown = true, alpha = 1, scripts = {}, events = {} }, meta)
    if name then _G[name] = f end
    table.insert(FRAMES, f)
    return f
end
WorldFrame, UIParent, GameFontNormalHuge = CreateFrame("Frame", "WorldFrame"), CreateFrame("Frame", "UIParent"), CreateFrame("Font")
WorldStateScoreFrame = CreateFrame("Frame", "WorldStateScoreFrame", UIParent)
WorldStateScoreFrame.shown = false
function Fire(event)
    for _, f in ipairs(FRAMES) do if f.events[event] then f.scripts.OnEvent(f, event) end end
end
function Tick(times)
    for _ = 1, times or 1 do
        if STATE == "playing" and SCRIPT then SCRIPT() end
        for _, f in ipairs(FRAMES) do if f:IsVisible() and f.scripts.OnUpdate then f.scripts.OnUpdate(f, 0.02) end end
        if UIParent:IsShown() ~= VISIBLE then MISMATCH = MISMATCH + 1 end       -- nameplates without the rest, or the other way round
    end
end

-- the game
KIND, WINNER, ARENA, LEFT, VISIBLE, MISMATCH = "none", nil, false, 0, true, 0
function IsInInstance() return KIND ~= "none" and 1 or nil, KIND end
function GetBattlefieldWinner() return WINNER end
function IsActiveBattlefieldArena() return ARENA end
function LeaveBattlefield() LEFT = LEFT + 1 end
function SetUIVisibility(shown) VISIBLE = shown end
-- In combat, with an addon's hands in our code (TOUCHED), the client refuses these two; the key bindings (ToggleGameMenu, ToggleUI) are its own.
TOUCHED, COMBAT, REFUSED = false, false, 0
for _, name in ipairs({ "Hide", "Show" }) do
    UIParent[name] = function(self) if TOUCHED and COMBAT then REFUSED = REFUSED + 1 else methods[name](self) end end
end
function Trusted(f) return function(...) local touched = TOUCHED; TOUCHED = false; f(...); TOUCHED = touched end end
CenturionShowInterface = Trusted(function(shown) if shown then UIParent:Show() elseif STATE == "playing" or WINNER then UIParent:Hide() end end)
function WorldStateScoreFrame_Update() if WINNER then WorldStateScoreFrame:Show() end end
function ToggleGameMenu() if not UIParent:IsShown() then UIParent:Show(); SetUIVisibility(true) else MENU = true end end
function ToggleUI() if UIParent:IsShown() then UIParent:Hide(); SetUIVisibility(false) else UIParent:Show(); SetUIVisibility(true) end end
ToggleGameMenu, ToggleUI = Trusted(ToggleGameMenu), Trusted(ToggleUI)

-- the client: 0.3 s to black, 1.5 s of card, 5 s of play, 0.3 s to black, half a second to load the player's own place
STATE, STOPS, DARK, CLOCK, CLOSING, MOVED, ZOOMED = "idle", 0, 0, 0, nil, false, 0
KEPT = false            -- the clip is here: it can be seen again
PLAY = { "Star", 1, false, 1, 3, "Victim", 0 }
function CenturionPlayOfTheGame(command, why)
    if command == "stop" then
        STOPS, WHY = STOPS + 1, why
        if STATE == "playing" and not CLOSING then
            if CLOCK < 0.3 then STATE, DARK = "idle", 0 else CLOSING = CLOCK - (DARK >= 1 and 0.3 or 0) end
        end
    elseif command == "play" then
        if STATE ~= "playing" then return end
        return unpack(PLAY)
    elseif command == "replay" and STATE == "idle" and KEPT then
        STATE, DARK, CLOCK, CLOSING = "playing", 1, 0.3, nil
    end
    return STATE, DARK, MOVED, STATE == "idle" and KEPT
end
function SCRIPT()
    CLOCK = CLOCK + 0.02
    if CLOSING then
        DARK = math.min((CLOCK - CLOSING) / 0.3, 1)
        if CLOCK > CLOSING + 0.8 then STATE, DARK = "idle", 0 end
    elseif LATE and CLOCK >= 1.5 then
        STATE, DARK = "idle", 0         -- the clip has not come
    elseif CLOCK < 1.8 then
        DARK = math.min(CLOCK / 0.3, 1)
    elseif CLOCK < 6.8 then
        DARK = math.max(1 - (CLOCK - 1.8) / 0.3, 0)
    else
        CLOSING = CLOCK
    end
end

-- the options page
BOX = {}
CenturionMatchOptionsPanel = "match page"
CenturionOptions = { home = "home", Section = function(page, key) return { CVarCheck = function(_, name, cvar) BOX = { page = page, key = key, name = name, cvar = cvar } end } end }

function Enter(kind) KIND, WINNER, ARENA = kind, nil, kind == "arena"; WorldStateScoreFrame:Hide(); Fire("PLAYER_ENTERING_WORLD"); Tick(3) end
function Leave() Fire("PLAYER_LEAVING_WORLD"); STATE, DARK, KEPT = "idle", 0, false; KIND, WINNER = "none", nil; WorldStateScoreFrame:Hide(); Fire("PLAYER_ENTERING_WORLD"); Tick(3) end
function Over(play)
    WINNER = 0; WorldStateScoreFrame:Show()
    STOPS, LEFT, MENU, CLOCK, CLOSING, MISMATCH = 0, 0, nil, 0, nil, 0
    if play then PLAY, STATE, DARK, KEPT = play, "playing", 0, not LATE end
    Tick()
end
function Until(clock) while STATE == "playing" and CLOCK < clock do Tick() end end
function Line(words, index)
    local n = 0
    for _, f in ipairs(FRAMES) do
        if f.lines then n = n + 1; if n == words then return f.lines[index].text, f.lines[index]:IsVisible() and f.alpha or 0, f end end
    end
end
function Press(name) local b = _G[name]; assert(b:IsVisible(), name .. " is not there"); b.scripts.OnClick(b) end
"""

passed = failed = 0


def check(name, got, want=True):
    global passed, failed
    if got == want:
        passed += 1
    else:
        failed += 1
        print(f"FAIL {name}: got {got!r}, want {want!r}")


def client(module, state="idle"):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    lua.globals().STATE = state
    lua.execute(module)
    return lua, lua.execute, lua.eval


def main(root):
    module = (root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionPlayOfTheGame.lua").read_text(encoding="utf-8")
    order = (root / "WoW/Source/Ui/Centurion/Gameplay/LoadOrder.txt").read_text(encoding="utf-8").split()
    names = [name.rsplit("/", 1)[-1] for name in order]
    check("it is loaded once", names.count("CenturionPlayOfTheGame.lua"), 1)

    lua, run, ev = client(module)
    here = "CenturionPlayOfTheGameFrame ~= nil and CenturionPlayOfTheGameFrame:IsVisible()"
    scores = "WorldStateScoreFrame:IsVisible()"

    def back(name):
        check(f"{name}: interface, nameplates and scores are back, nothing of ours is left", (ev("UIParent.shown"), ev("VISIBLE"), ev(scores), ev(here)), (True, True, True, False))

    check("its box is on the match page", (ev("BOX.page"), ev("BOX.key"), ev("BOX.cvar")), ("match page", "match", "playOfTheGame"))

    # Nothing comes: the end of a match is the stock one.
    run("Enter('pvp'); Over(); Tick(200)")
    check("no play: nothing is made or changed", (ev(here), ev(scores), ev("STOPS")), (False, True, 0))
    run("Leave()")

    # To its end.
    run("Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 })")
    check("it begins with the interface away", (ev(here), ev("UIParent.shown"), ev("VISIBLE")), (True, False, False))
    check("both buttons from the first moment", (ev("CenturionPlayOfTheGameSkip:IsVisible()"), ev("CenturionPlayOfTheGameLeave:IsVisible()"), ev("CenturionPlayOfTheGameLeave.text")), (True, True, "Leave Battleground"))
    run("Until(1.0)")
    check("the card", [ev(f"(Line(1, {n}))") for n in (1, 2, 3)], ["Play of the Game", "Star", "Killed 3 players"])
    check("the card is up, the caption is not", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))")), (1, 0))
    check("in the colour of the class", round(ev("Line(1, 2) and select(3, Line(1, 2)).lines[2].colour[1]"), 2), 0.78)
    run("Until(4.0)")
    check("then only the caption, over a clear picture", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))"), ev("DARK")), (0, 1, 0))
    check("the scores are not over it", ev(scores), False)
    run("Until(7.2)")
    check("to black without the card", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))"), ev("DARK")), (0, 0, 1))
    check("both buttons to the last", (ev("CenturionPlayOfTheGameSkip:IsVisible()"), ev("CenturionPlayOfTheGameLeave:IsVisible()")), (True, True))
    run("Until(99); Tick(2)")
    check("over: the interface comes back in front of the black", (ev(scores), ev(here), ev("CenturionPlayOfTheGameFrame.strata")), (True, True, "BACKGROUND"))
    run("Tick(20)")
    back("over")
    check("never the nameplates without the interface", ev("MISMATCH"), 0)
    run("Leave()")

    # The camera is the player's while the play is seen.
    mouse = "CenturionPlayOfTheGameFrame.mouse"
    run("ZOOMED = 0; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(1.0); Wheel(1)")
    check("camera: the card keeps mouse and wheel to itself", (ev(mouse), ev("ZOOMED"), ev("Hint()")), (True, 0, False))
    run("Until(4.0); Wheel(1); Wheel(-1); Wheel(-1)")
    check("camera: in the play the clicks go to the world and the wheel zooms", (ev(mouse), ev("ZOOMED"), ev("Hint()")), (False, 1, True))
    run("MOVED = true; Tick()")
    check("camera: the hint goes once it is moved, the caption stays", (ev("Hint()"), ev("(select(2, Line(2, 2)))")), (False, 1))
    run("Press('CenturionPlayOfTheGameSkip'); Wheel(1)")
    check("camera: over with Show Scoreboard", (ev(mouse), ev("ZOOMED")), (True, 1))
    run("Tick(80)")
    back("camera")
    run("Leave(); MOVED = false; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(1.0)")
    check("camera: the next card has the mouse again", ev(mouse), True)
    run("Until(4.0)")
    check("camera: and the next play its hint", (ev(mouse), ev("Hint()")), (False, True))
    run("Leave()")

    # The words for interrupts and hard crowd control.
    for reason, count, name, words in ((9, 1, "Victim", "Interrupted Victim"), (9, 3, "Victim", "Interrupted 3 casts"), (9, 1, "", "Interrupted an enemy"),
                                       (10, 1, "Victim", "Kept Victim out of the fight"), (10, 3, "Victim", "Kept 3 enemies out of the fight"),
                                       (10, 1, "", "Kept an enemy out of the fight"), (11, 860, "Victim", "Dealt 860 damage"),
                                       (11, 12345, "Victim", "Dealt 12,345 damage"), (12, 4007, "", "Healed 4,007 damage"),
                                       (13, 1, "Victim", "Vanished before Victim's big hit landed"), (13, 2, "Victim", "Vanished before 2 big hits landed"),
                                       (13, 1, "", "Vanished before a big hit landed"),
                                       (14, 0, "Victim", "Handed the flag to Victim"), (14, 1, "Victim", "Handed the flag to Victim, who scored"),
                                       (14, 0, "", "Handed the flag to a teammate"), (15, 1, "Victim", None)):
        run(f"Enter('pvp'); Over({{ 'Star', 1, false, {reason}, {count}, '{name}', 0 }}); Until(1.0)")
        check(f"the card for reason {reason}, {count} of '{name}'", ev("(Line(1, 3))") or None, words)
        run("Leave()")

    # Something else takes over the black screen (the ceremony), or does not want to.
    run("ASKED = 0; function CenturionAfterPlayOfTheGame() ASKED = ASKED + 1; TOOK = { UIParent.shown, VISIBLE, CenturionPlayOfTheGameFrame:IsVisible(), DARK }; return TAKES end")
    run("TAKES = true; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0)")
    check("handed over: not before the end", ev("ASKED"), 0)
    run("Until(99); Tick(20)")
    check("handed over: once, with the interface still away", (ev("ASKED"), ev("TOOK[1]"), ev("TOOK[2]"), ev("TOOK[3]")), (1, False, False, True))
    check("handed over: the black and the scores are the other's now", (ev(here), ev("UIParent.shown"), ev("VISIBLE"), ev(scores)), (False, False, False, False))
    run("UIParent:Show(); SetUIVisibility(true); Leave()")
    run("TAKES = false; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(99); Tick(20)")
    back("handed over to nobody")
    run("Leave(); TAKES = true; ASKED = 0; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0); Press('CenturionPlayOfTheGameSkip'); Until(99); Tick(20)")
    check("handed over: never once the player has asked for the scores", ev("ASKED"), 0)
    back("handed over after the scores were asked for")
    run("Leave(); ASKED = 0; LATE = true; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(99); Tick(20); LATE = nil")
    check("handed over: also when the clip came too late", (ev("ASKED"), ev(here), ev("UIParent.shown")), (1, False, False))
    run("UIParent:Show(); SetUIVisibility(true); Leave(); CenturionAfterPlayOfTheGame = nil")

    # Each way out, at each moment.
    moments = {"on the way to black": 0.1, "on the card": 1.0, "in the play": 4.0}
    for when, clock in moments.items():
        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until({clock}); Press('CenturionPlayOfTheGameSkip')")
        check(f"Show Scoreboard {when}: at once", (ev(scores), ev("STOPS")), (True, 1))
        run("Tick()")
        check(f"Show Scoreboard {when}: no nameplates while the stand-ins may still be there", ev("VISIBLE"), ev("STATE") != "playing")
        run("Tick(80)")
        back(f"Show Scoreboard {when}")
        run("Leave()")

        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until({clock}); ToggleGameMenu(); Tick()")
        check(f"Escape {when}: the scores, no game menu", (ev(scores), ev("MENU"), ev("STOPS") >= 1), (True, None, True))
        check(f"Escape {when}: no nameplates while the stand-ins may still be there", ev("VISIBLE"), ev("STATE") != "playing")
        run("Tick(80)")
        back(f"Escape {when}")
        run("Leave()")

        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until({clock}); ToggleUI(); Tick(80)")
        back(f"Alt-Z {when}")
        run("Leave()")

        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until({clock}); Press('CenturionPlayOfTheGameLeave')")
        check(f"Leave Battleground {when}: once", ev("LEFT"), 1)
        run("Leave()")
        check(f"Leave Battleground {when}: nothing is left outside", (ev(here), ev("UIParent.shown"), ev("VISIBLE")), (False, True, True))

        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until({clock}); Leave()")
        check(f"taken out {when}: nothing is left outside", (ev(here), ev("UIParent.shown"), ev("VISIBLE")), (False, True, True))

    # The match ends in the middle of a fight, with an addon's hands in our code: the client refuses to put the interface away the
    # usual way. It stayed up then, which looked like Escape, and the play was over before it had begun (Eternity, 2027-01-01).
    for name, ends in (("combat over at once", 0.1), ("combat over in the play", 4.0), ("combat to the end", None)):
        run("REFUSED = 0; Enter('pvp'); TOUCHED, COMBAT = true, true; Over({ 'Star', 1, false, 1, 3, 'Victim', 0 })")
        check(f"{name}: the interface is away all the same", (ev("UIParent.shown"), ev(here), ev("STOPS")), (False, True, 0))
        run(f"Until({ends or 4.0}); COMBAT = {'false' if ends else 'true'}; Until(4.0)")
        check(f"{name}: the play is seen", (ev("STATE"), ev("DARK"), ev("STOPS"), ev("UIParent.shown")), ("playing", 0, 0, False))
        run("Until(99); Tick(20)")
        back(name)
        check(f"{name}: nothing was refused", ev("REFUSED"), 0)
        run("Leave(); TOUCHED, COMBAT = false, false")
    for way, press, why in (("Escape", "ToggleGameMenu(); Tick()", "interface"), ("Show Scoreboard", "Press('CenturionPlayOfTheGameSkip')", "scores"), ("Leave Battleground", "Press('CenturionPlayOfTheGameLeave')", "leave")):
        run(f"Enter('pvp'); TOUCHED, COMBAT = true, true; Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); Until(4.0); {press}")
        check(f"{way} in combat: says why", ev("WHY"), why)
        run("Tick(80)")
        back(f"{way} in combat")
        run("Leave()")
        check(f"{way} in combat: nothing is left outside", (ev(here), ev("UIParent.shown"), ev("VISIBLE")), (False, True, True))
        run("TOUCHED, COMBAT = false, false")
    run("TOUCHED, COMBAT = true, true; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0); Leave()")
    check("taken out in combat: nothing is left outside", (ev(here), ev("UIParent.shown"), ev("VISIBLE")), (False, True, True))
    run("TOUCHED, COMBAT = false, false")

    # A slow connection: the card, then the scores, without a picture in between.
    run("LATE = true; Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(1.4)")
    check("late: the card is up meanwhile, with its buttons", (ev("(Line(1, 2))"), ev("(select(2, Line(1, 2)))"), ev("CenturionPlayOfTheGameLeave:IsVisible()")), ("Star", 1, True))
    run("Until(1.6); Tick(2)")
    check("late: the scores as soon as the card is over", (ev("STATE"), ev(scores), ev("(select(2, Line(2, 2)))")), ("idle", True, 0))
    run("Tick(20)")
    back("late")
    check("late: never the nameplates without the interface", ev("MISMATCH"), 0)
    run("LATE = nil; Leave()")

    # Nothing is asked of the client a second time, and the skip holds while the client still loads.
    run("Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0); Press('CenturionPlayOfTheGameSkip'); Tick(10)")
    check("skipped: neither card, caption nor buttons come again", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))"), ev("CenturionPlayOfTheGameSkip:IsVisible()")), (0, 0, False))
    run("Leave()")

    # The interface was put away by the player: the end of the match brings it back, for its scores and buttons.
    run("Enter('pvp'); ToggleUI(); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0)")
    check("with the interface away already it plays", (ev(here), ev("STOPS")), (True, 0))
    run("Until(99); Tick(20)")
    back("with the interface away already")
    run("Leave()")

    # The scoreboard was not open, or closed by the player.
    for way, end in (("over", "Until(99)"), ("Show Scoreboard", "Until(4.0); Press('CenturionPlayOfTheGameSkip')"), ("Escape", "Until(4.0); ToggleGameMenu()")):
        run(f"Enter('pvp'); Over({{ 'Star', 1, false, 1, 3, 'Victim', 0 }}); WorldStateScoreFrame:Hide(); {end}; Tick(80)")
        back(f"{way} with the scoreboard closed")
        run("Leave()")

    # A second match in the same session, an arena.
    run("Enter('arena'); Over({ 'Druid', 11, true, 8, 1, 'Loser', 0 }); Until(1.0)")
    check("the next match has its own", ([ev(f"(Line(1, {n}))") for n in (1, 2, 3)], ev("(select(2, Line(1, 2)))")), (["Play of the Game", "Druid", "Won the match with the last kill"], 1))
    check("in an arena the button says so", ev("CenturionPlayOfTheGameLeave.text"), "Leave Arena")
    run("Until(99); Tick(20)")
    back("arena")
    run("Leave()")

    # Once more, from the scores.
    run("Enter('pvp'); Over({ 'Star', 1, false, 1, 3, 'Victim', 0 }); Until(4.0)")
    check("again: not while it is still seen", (ev("CenturionReplayPlayOfTheGame()"), ev("CLOCK > 3.9")), (False, True))
    run("Until(99); Tick(20)")
    for way, end in (("to its end", "Until(99); Tick(20)"), ("skipped", "Until(4.0); Press('CenturionPlayOfTheGameSkip'); Tick(80)"), ("Escape on the card", "Until(1.0); ToggleGameMenu(); Tick(80)")):
        check(f"again, {way}: it begins", ev("CenturionReplayPlayOfTheGame()"), True)
        check(f"again, {way}: black in the same frame, with its card, its buttons and no interface",
              (ev(here), ev("UIParent.shown"), ev("VISIBLE"), ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))"), ev("CenturionPlayOfTheGameSkip:IsVisible()")), (True, False, False, 1, 0, True))
        run("Tick(3)")
        check(f"again, {way}: and it stays so", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))")), (1, 0))
        if "card" not in way:
            run("Until(3.9)")
            check(f"again, {way}: then the play with its caption", (ev("(select(2, Line(1, 2)))"), ev("(select(2, Line(2, 2)))"), ev(mouse)), (0, 1, False))
        run(end)
        back(f"again, {way}")
    run("Leave()")
    check("again: not outside", (ev("CenturionReplayPlayOfTheGame()"), ev(here), ev("UIParent.shown")), (False, False, True))

    # The words.
    for play, want in (
        ("1, 1, 'Victim', 0", "Killed Victim"), ("1, 1, '', 0", "Killed a player"), ("1, 4, 'Victim', 0", "Killed 4 players"),
        ("2, 1, 'Runner', 0", "Stopped the flag carrier"), ("2, 3, 'Runner', 0", "Stopped the flag carrier and killed 2 more"), ("2, 1, 'Runner', 1", "Stopped an orb carrier"),
        ("3, 0, '', 0", "Captured the flag"), ("3, 1, '', 0", "Captured the flag"), ("3, 3, '', 0", "Captured the flag with 3 enemies around"),
        ("4, 1, 'Friend', 0", "Saved Friend"), ("4, 1, '', 0", "Saved a teammate"), ("4, 2, 'Friend', 0", "Saved a teammate's life 2 times"),
        ("5, 0, '', 0", "Took a base"), ("6, 0, '', 0", "Defended a base"), ("7, 0, '', 0", "Returned the flag"), ("8, 1, 'Loser', 0", "Won the match with the last kill"),
        ("99, 1, '', 0", ""),
    ):
        run(f"Enter('pvp'); Over({{ 'Star', 99, false, {play} }}); Until(1.0)")
        check(f"words of {play}", (ev("(Line(1, 3))"), ev("(Line(2, 3))")), (want, want))
        run("Leave()")

    # Off, and a client without it.
    _, run, ev = client(module, "off")
    run("Enter('pvp'); Over(); Tick(200)")
    check("off: nothing changes", (ev(here), ev(scores), ev("STOPS")), (False, True, 0))
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK + "\nCenturionPlayOfTheGame = nil")
    lua.execute(module)
    check("a client without it loads nothing", lua.eval("BOX.cvar"), None)

    print(f"{passed} of {passed + failed} checks passed")
    return failed == 0


if __name__ == "__main__":
    sys.exit(0 if main(Path(sys.argv[1])) else 1)
