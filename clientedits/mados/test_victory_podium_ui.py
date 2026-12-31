"""Run with python test_victory_podium_ui.py <Mados source root>.

CenturionVictoryPodium.lua without a client, together with CenturionPlayOfTheGame.lua: the frame mock of
test_play_of_the_game_ui.py and a stand-in for the client's CenturionPodium functions. Checks when the podium comes:

  * by itself once a match, after the play or at once when there is none, and the scores open beside it,
  * never over scores the player asked for, not when the match is about to close, and not with the option off,
  * Show Podium on the final scoreboard brings it at any time, and is there only when it can,
  * the interface is always back afterwards, and nothing is left outside,
  * what earned a place is in words, and a reason only a newer server knows leaves the name alone.
"""

from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

HERE = Path(__file__).parent
MOCK = re.search(r'MOCK = r"""(.*?)"""', (HERE / "test_play_of_the_game_ui.py").read_text(encoding="utf-8"), re.S)[1]
MORE = r"""
min, max, gsub = math.min, math.max, string.gsub
NORMAL_FONT_COLOR = { r = 1, g = 0.8, b = 0 }
local frameMeta = getmetatable(UIParent)
local get = frameMeta.__index
local more = {
    HookScript = function(self, name, f) local old = self.scripts[name]; self.scripts[name] = function(...) if old then old(...) end f(...) end end,
    GetWidth = function() return 1365 end, GetHeight = function() return 24 end,
    GetPoint = function(self) return self.point or "TOP", UIParent, "TOP", 0, -100 end,
    SetPoint = function(self, point) self.point = point end,
    SetText = function(self, text) TEXTS[self] = text or ""; get(self, "SetText")(self, text) end,
}
frameMeta.__index = function(self, key) return more[key] or get(self, key) end
WorldStateScoreFrameLeaveButton = CreateFrame("Button", nil, WorldStateScoreFrame)
function hooksecurefunc(name, f) local old = _G[name]; _G[name] = function(...) old(...) f(...) end end

CVARS, PLACES, SHOWN, EXPIRES, NOW, REASON, TEXTS = { victoryPodium = "1" }, 0, false, 60000, 0, 1, {}
function GetCVar(name) return CVARS[name] end
function GetTime() return NOW end
function GetBattlefieldInstanceExpiration() return EXPIRES end
function CenturionPodium_GetNumPlaces() return PLACES end
function CenturionPodium_GetPlace(index) if index <= PLACES then return "Winner" .. index, "DRUID", REASON, 12, TITLE and TITLE[index] end end
function CenturionPodium_Show(show) SHOWN = show end
function CenturionPodium_IsReady() return SHOWN end
function CenturionPodium_SetView(left) LEFT_EDGE = left end
function CenturionPodium_GetAnchor() if SHOWN then return 0.5, 0.5 end end
function CenturionPodium_GetHead() if SHOWN then return 0.5, 0.7 end end
function CenturionPodium_Emote() end
BOXES = {}
CenturionOptions.Section = function() return { CVarCheck = function(_, _, cvar, _, _, changed) BOXES[cvar] = changed or function() end end } end
function Option(value) CVARS.victoryPodium = value; BOXES.victoryPodium() end

local tick = Tick
function Tick(times) for _ = 1, times or 1 do NOW = NOW + 0.02; EXPIRES = EXPIRES > 0 and EXPIRES - 20 or 0; tick(1) end end
function Wait(seconds) Tick(math.floor(seconds / 0.02 + 0.5)) end
-- The match is decided, and the scores are here with what the server adds to them.
function Decided(play, places, left)
    EXPIRES, PLACES = left or 60000, places or 3
    WINNER = 0
    STOPS, LEFT, MENU, CLOCK, CLOSING, MISMATCH = 0, 0, nil, 0, nil, 0
    if play then PLAY, STATE, DARK = { "Star", 1, false, 1, 3, "Victim", 0 }, "playing", 0 end
    WorldStateScoreFrame_Update()
    Tick()
end
function Outside() PLACES = 0; Leave() end
local function visible(name) return _G[name] and _G[name]:IsVisible() and true or false end
-- "alone", "beside" the scores, only the "scores", or the "game"
function See()
    if not SHOWN and visible("CenturionVictoryPodium") then return "black" end
    if SHOWN then return UIParent:IsShown() and "beside" or "alone" end
    return UIParent:IsShown() and (WorldStateScoreFrame:IsVisible() and "scores" or "game") or "away"
end
function Offered() return visible("CenturionVictoryPodiumAgain") end
function Says(words) for _, text in pairs(TEXTS) do if text:gsub("^|c.-|r  ", "") == words then return true end end return false end
"""

passed = failed = 0


def check(name, got, want=True):
    global passed, failed
    if got == want:
        passed += 1
    else:
        failed += 1
        print(f"FAIL {name}: got {got!r}, want {want!r}")


modules = Path(sys.argv[1]) / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules"


def client(kind="pvp", order=("CenturionPlayOfTheGame", "CenturionVictoryPodium")):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(MOCK)
    lua.execute(MORE)
    for name in order:
        lua.execute((modules / (name + ".lua")).read_text(encoding="utf-8"))
    lua.execute(f'Enter("{kind}")')
    return lua


def see(lua, code=""):
    lua.execute(code)
    return lua.eval("See()"), lua.eval("Offered()")


for order in (("CenturionPlayOfTheGame", "CenturionVictoryPodium"), ("CenturionVictoryPodium", "CenturionPlayOfTheGame")):
    tag = " (podium loaded first)" if order[0] == "CenturionVictoryPodium" else ""
    # after the play, under its black
    lua = client(order=order)
    lua.execute("Decided(true); Wait(3)")
    check("the play first" + tag, lua.eval("SHOWN or CenturionVictoryPodium ~= nil"), False)
    lua.execute("Until(99)")
    seen_interface = False
    for _ in range(40):
        lua.execute("Tick()")
        seen_interface = seen_interface or lua.eval("UIParent:IsShown()")
    check("no interface between the play and the podium" + tag, seen_interface, False)
    check("the podium after the play" + tag, see(lua), ("alone", False))
    check("then the scores beside it" + tag, see(lua, "Wait(10)"), ("beside", True))
    # the scores were asked for during the play
    lua = client(order=order)
    lua.execute('Decided(true); Wait(3); Press("CenturionPlayOfTheGameSkip"); Wait(5)')
    check("after a skipped play the scores, and the button" + tag, see(lua), ("scores", True))
    check("... however often they are drawn" + tag, see(lua, "WorldStateScoreFrame_Update(); Wait(5); WorldStateScoreFrame_Update(); Wait(1)"), ("scores", True))
    check("Show Podium brings it" + tag, see(lua, 'Press("CenturionVictoryPodiumAgain"); Wait(1)'), ("alone", False))
    check("and the scores come again" + tag, see(lua, "Wait(10)"), ("beside", True))
    check("nothing is left outside" + tag, see(lua, "Outside()"), ("game", False))
    check("nor are the nameplates away" + tag, lua.eval("VISIBLE"))

for kind in ("pvp", "arena"):
    lua = client(kind)
    lua.execute("Decided(false)")
    check(kind + ": it begins at once", see(lua)[0] in ("black", "alone"))
    check(kind + ": alone", see(lua, "Wait(1)"), ("alone", False))
    check(kind + ": both buttons", lua.eval("CenturionVictoryPodiumScores:IsVisible() and CenturionVictoryPodiumLeave:IsVisible()"))
    check(kind + ": skipped", see(lua, 'Press("CenturionVictoryPodiumScores"); Wait(1)'), ("beside", True))
    check(kind + ": beside it, room for the scores", lua.eval("LEFT_EDGE > 0.3"))
    check(kind + ": once more", see(lua, 'Press("CenturionVictoryPodiumAgain"); Wait(1)'), ("alone", False))
    check(kind + ": Escape", see(lua, "ToggleGameMenu(); Wait(1)"), ("beside", True))
    lua.execute('Press("CenturionVictoryPodiumAgain"); Wait(1); Press("CenturionVictoryPodiumLeave")')
    check(kind + ": leaving", lua.eval("LEFT"), 1)
    check(kind + ": outside", see(lua, "Outside()"), ("game", False))
    lua.execute(f'Enter("{kind}"); Decided(false); Wait(1)')
    check(kind + ": the next match has its own", see(lua), ("alone", False))

for reason, says in ((0, "12 Killing Blows"), (9, "12 seconds of Hard CC"), (10, "12 Clutch Heals"), (11, "12 Interrupts"), (12, "12 Kills in a Row"),
                     (13, "12 Teammates Avenged"), (14, "Never Died"), (99, "")):
    lua = client()
    lua.execute(f"REASON = {reason}; Decided(false); Wait(12)")
    check(f"reason {reason}: the podium stands", see(lua), ("beside", True))
    check(f"reason {reason}: {says or 'only the name'}", lua.eval("Says")(says) and lua.eval("Says")("Winner1"))
    check(f"reason {reason}: and no other", any(lua.eval("Says")(other) for other in ("12 Healing", "12 Objectives")), False)

# what stands above their heads: the best is also the MVP; an older server knows of no titles, a newer one of more
for titles, says, not_there in (("{ 1, 2, 9 }", ("MVP\nPainbringer", "Main Healer", "Sole Survivor"), "MVP"),
                                ("{ 16, 12, 10 }", ("MVP\nProtector", "Siege Master", "Flag Runner"), "MVP"),
                                ("nil", ("MVP",), "Painbringer"), ("{ 0, 0, 99 }", ("MVP",), "Painbringer")):
    lua = client()
    lua.execute(f"TITLE = {titles}; Decided(false); Wait(1)")
    check(f"titles {titles}: the podium stands", see(lua), ("alone", False))
    check(f"titles {titles}", [title for title in says if not lua.eval("Says")(title)], [])
    check(f"titles {titles}: and no other", lua.eval("Says")(not_there), False)

lua = client()
lua.execute("Decided(false, 0); Wait(1)")
check("nobody named: the scores alone", see(lua), ("scores", False))

lua = client()
lua.execute('CVARS.victoryPodium = "0"; Decided(false); Wait(1)')
check("option off: the scores alone", see(lua), ("scores", False))
check("on again over the scores: only the button", see(lua, 'Option("1"); WorldStateScoreFrame_Update(); Wait(1)'), ("scores", True))
check("which brings it", see(lua, 'Press("CenturionVictoryPodiumAgain"); Wait(1)'), ("alone", False))
check("off in the middle of it", see(lua, 'Option("0"); Wait(1)'), ("scores", False))
check("with the nameplates", lua.eval("VISIBLE"))

lua = client()
lua.execute("Decided(false, 3, 6000); Wait(1)")
check("it closes in 6 s: the scores, and the button", see(lua), ("scores", True))
lua = client()
lua.execute("Decided(false, 3, 0); EXPIRES = 6000; Wait(1)")
check("... also when the time comes after the scores", see(lua), ("scores", True))
check("who asks for it then gets it", see(lua, 'Press("CenturionVictoryPodiumAgain"); Wait(1)'), ("alone", False))
lua = client()
lua.execute("Decided(false, 3, 0); Wait(1)")
check("no time at all from the server: it comes", see(lua), ("alone", False))

print(f"{passed} passed, {failed} failed")
sys.exit(1 if failed else 0)
