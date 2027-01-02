"""python test_play_of_the_game_scenario.py: qa/scenarios/play_of_the_game.lua against a pretend client, in a few seconds.

A good client has to pass every check of all nine kinds of match, each kind of bad one has to fail one of them, and the
scenario has to quit by itself whatever happens: a run on the shared client is too dear to find that out there.
"""

from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r'''
T, CV, SHOTS, UPD, EV, QUITS = 0, { playOfTheGame = "1" }, 0, {}, {}, 0
MATCHES, MATCH = { "keyoff", "watch", "escape", "leave", "late", "off", "combat", "cancel", "empty" }, 0
MadosSelfTestLog = {}
MAX_BATTLEFIELD_QUEUES = 2
function GetTime() return T end
function seterrorhandler() end
FIGHT = false
function InCombatLockdown() return FIGHT and 1 or nil end
function issecurevariable() return BAD == "nottouched" and 1 or nil end
function SendChatMessage(text) if text:find("combatstop") then FIGHT = false end end
function tostringall(...) local t = { ... } for i = 1, select("#", ...) do t[i] = tostring(t[i]) end return unpack(t, 1, select("#", ...)) end
ActionStatus = { UnregisterAllEvents = function() end }
function SetCVar(k, v) CV[k] = v end  function GetCVar(k) return CV[k] end  function GetCVarDefault() return "1" end
function Screenshot() SHOTS = SHOTS + 1 end
function CreateFrame() return { RegisterEvent = function() end, SetScript = function(_, k, f) if k == "OnUpdate" then table.insert(UPD, f) else table.insert(EV, f) end end } end
local function Frame(up) return { IsShown = up, IsVisible = up, Click = function() end } end
ONCE, AGAIN = nil, nil
KIND, WINNER, QUEUED, SINCE, OVERAT, ACTED, UI, SCORES, MENU, ARENA = "none", nil, nil, 0, nil, nil, true, false, false, false
UIParent = Frame(function() return UI end)
GameMenuFrame = Frame(function() return MENU end)
WorldStateScoreFrame = Frame(function() return SCORES and UI end)
WorldStateScoreFrameLeaveButton = Frame(function() return SCORES and UI end)
ArenaFrame = Frame(function() return ARENA end)
PVPParentFrameTab2 = Frame(function() return true end)
CenturionPlayOfTheGameCheck = { GetChecked = function() return CV.playOfTheGame == "1" end, IsVisible = function() return PAGE ~= nil end }
function CenturionPlayOfTheGameCheck.GetParent() return { GetParent = function() return BAD ~= "nopage" and { name = "Display", GetParent = UIParent } or nil end } end
CenturionOptions = { Open = function(page) PAGE = page end }
function Out() if BAD == "stuck" then return end PODIUM, ONCE, AGAIN = nil, nil, nil KIND, WINNER, QUEUED, PLAYING, SCORES, UI = "none", nil, nil, nil, false, BAD ~= "uilost" end
WorldStateScoreFrameLeaveButton.Click = Out
function IsInInstance() return KIND ~= "none" and 1 or nil, KIND end
function GetInstanceInfo() return "Somewhere" end
function GetBattlefieldWinner() return WINNER end
function GetBattlegroundInfo(n) return ({ "Warsong Gulch", "Arathi Basin" })[n] end
function ShowUIPanel() end  HideUIPanel = ShowUIPanel  RequestBattlegroundInstanceInfo = ShowUIPanel  StaticPopup_Hide = ShowUIPanel  CameraZoomOut = ShowUIPanel
function GetGossipOptions() return nil end
function GetBattlefieldStatus(n) return n == 1 and QUEUED and T > QUEUED + 3 and KIND == "none" and BAD ~= "noqueue" and "confirm" or "none" end
function MadosQASecure(t)
    if t:find("INTERACTTARGET") then ARENA = true
    elseif t:find("AttackTarget") then FIGHT = BAD ~= "nofight"
    elseif t:find("^TargetNearestEnemy") or t:find('^TargetUnit%("Star') then if BAD == "tab" then TARGET = "Star" end
    elseif t:find("JoinBattlefield") then QUEUED, NEXT, MATCH = T, t:find("2") and "arena" or "pvp", MATCH + 1; ARENA = false
    elseif t:find("LeaveBattlefield") then Out()
    elseif t:find("AcceptBattlefieldPort") then KIND, SINCE = NEXT, T
    elseif t:find("ToggleGameMenu") then if BAD == "menu" then MENU = true else UI, SCORES, OVERAT = true, true, T + 0.8 end end
end
function MadosQAMovement() return BAD == "falls" and PLAYING and -T or 0, 0, 0 end
-- The podium in the world: nine seconds for itself after a play, then the scores beside it.
if BAD:find("^podium") then
    function CenturionAfterPlayOfTheGame() end
    function CenturionPodium_GetNumPlaces() return BAD == "podiumnone" and 0 or 3 end
    CenturionVictoryPodium = Frame(function() return PODIUM ~= nil end)
    function MadosQAPodiumAnimation() return PODIUM and (BAD == "podiumhovers" and 193 or 0) or nil end
end
-- Once there has been a play: black at once, then the same again, then what was there before.
local function Edge(name, at) return function() return at end end
WorldStateScoreFrame.GetRight = Edge("right", 900)
CenturionPlayOfTheGameAgain = Frame(function() return SCORES and UI and ONCE and BAD ~= "noreplay" and true or false end)
for name, at in pairs({ GetLeft = 500, GetRight = BAD == "outofit" and 800 or 680, GetBottom = 100, GetTop = 122, GetWidth = 180 }) do CenturionPlayOfTheGameAgain[name] = Edge(name, at) end
function CenturionPlayOfTheGameAgain.GetFontString() return { GetStringWidth = function() return 150 end } end
function CenturionPlayOfTheGameAgain.Click() AGAIN, PODIUM = PODIUM or 0, nil PLAYING, UI = T - 0.31, false end
CenturionPlayOfTheGameFrame = Frame(function() return PLAYING ~= nil end)
CenturionPlayOfTheGameSkip = Frame(function() return PLAYING ~= nil and BAD ~= "nobuttons" end)
CenturionPlayOfTheGameLeave = Frame(function() return PLAYING ~= nil end)
CenturionPlayOfTheGameLeave.Click = function() Out() end
function CenturionPlayOfTheGame(command)
    if command == "play" then return "Star", 1, true, 1, 2, "Victim", 0 end
    if not PLAYING then return CV.playOfTheGame == "1" and "idle" or "off", 0 end
    local up = T - PLAYING
    return "playing", up < 0.3 and up / 0.3 or up < 1.8 and 1 or up < 7 and math.max(0, 1 - (up - 1.8) / 0.3) or math.min(1, (up - 7) / 0.3)
end
TARGET = nil
function UnitExists() return TARGET end  function UnitName() return TARGET end  function UnitGUID() end
function MadosQAPlayOfTheGame(command)
    if command then LATE = command == "late" end
    local up, off = PLAYING and T - PLAYING or 0, BAD == "camera" and 40 or 6
    if not PLAYING then return LATE and "came too late" or "over", 0, 0, 0, BAD == "leftover" and 900 or 0, 0, 0, 0, BAD == "leftover" and 5 or 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, CV.playOfTheGame == "1" and 1 or 0, 300 end
    return "playing", up * 1000, 2000, 7000, 9000, 50, up > 6 and BAD ~= "packets" and 50 or 10, 5, (BAD == "missing" or BAD == "summoned" and up < 4) and 3 or 5, 400, (BAD == "missing" or BAD == "summoned") and 2 or 0, off, 0, 0, 0, 0, 0, 3, 0, 0, 1, BAD == "slow" and 1400 or 300, false, FIGHT
end
function ForceQuit() QUITS = QUITS + 1 end
'''
PLAY = r'''
for i = 1, 60000 do
    T = T + 0.05
    local left = MATCHES[MATCH] == "cancel" or MATCHES[MATCH] == "empty"
    if KIND ~= "none" and not WINNER and T > SINCE + 20 and BAD ~= "endless" and (not left or BAD == "tooearly") then
        WINNER, SCORES, OVERAT = 0, BAD ~= "noscores", nil
        if (CV.playOfTheGame == "1" or BAD == "notoff") and BAD ~= "noplay" and (MATCHES[MATCH] ~= "keyoff" or BAD == "keyignored") then PLAYING, UI = T, BAD == "oldclient" and FIGHT end
        if PLAYING and BAD == "log" then for _, f in ipairs(EV) do f(nil, "COMBAT_LOG_EVENT_UNFILTERED", T, "UNIT_DIED", "0xF000000000000101", "Star", 0, "0x0", "", 0) end end
    end
    if PLAYING and (OVERAT and T > OVERAT or T > PLAYING + 7.8 or LATE and BAD ~= "waits" and T > PLAYING + 1.5) and BAD ~= "endlessplay" then
        if CenturionAfterPlayOfTheGame and BAD ~= "podiumnone" and CV.victoryPodium == "1" and (not OVERAT or BAD == "podiumcovers") then PODIUM = T end
        ONCE = true
        if AGAIN then PODIUM, AGAIN = AGAIN ~= 0 and BAD ~= "podiumlost" and AGAIN or nil, nil end
        PLAYING, UI, OVERAT = nil, not PODIUM or BAD == "podiumflash" or BAD == "podiumcovers", nil
    end
    if PLAYING and AGAIN and BAD == "arena" then for _, f in ipairs(EV) do f(nil, "ARENA_OPPONENT_UPDATE", "arenapet1", "unseen") end end
    if PODIUM and T > PODIUM + 10 then UI = BAD ~= "podiumstays" elseif PODIUM and BAD == "podiumflash" and T > PODIUM + 0.3 then UI = false end
    for _, f in ipairs(UPD) do f(nil, 0.05) end
    if QUITS > 0 then break end
end
'''
BAD = {     # what is wrong with the client, and what the scenario has to say about it
    "": None, "noplay": "a play came", "notoff": "nothing plays", "noscores": "the final scores", "menu": "no game menu", "nobuttons": "both buttons",
    "tab": "can be targeted", "slow": "the clip was whole", "waits": "only the card",
    "missing": "stand-ins came", "summoned": None, "arena": "nor the arena frames", "camera": "the camera stayed", "packets": "packets were played", "falls": "the player stood still",
    "log": "combat log", "leftover": "nothing of it is left", "uilost": "the interface is there", "endlessplay": "it ended",
    "keyignored": "FAIL keyoff: nothing plays", "tooearly": "still under way when we left",
    "oldclient": "FAIL combat: the interface is away", "nofight": "FAIL combat: in combat", "nottouched": "an addon has touched",
    "noreplay": "is on the scoreboard", "outofit": "inside the scoreboard", "podiumhovers": "stands on the podium", "podiumlost": "what was there before",
    "podium": None, "podiumnone": None, "podiumflash": "nothing between them", "podiumcovers": "no podium over the scores",
    "podiumstays": "then the final scores", "nopage": "on the page that opened", "noqueue": "quit: never invited", "endless": "quit: the match never ended", "stuck": "quit: never got out",
}


def run(bad):
    source = (Path(__file__).parent / "qa/scenarios/play_of_the_game.lua").read_text(encoding="utf-8")
    lua = LuaRuntime()
    lua.globals().BAD = bad
    lua.execute(MOCK)
    lua.execute(source)
    lua.execute("PlayRun()")
    lua.execute(PLAY)
    log = list(lua.globals().MadosSelfTestLog.values())
    wrong = [line for line in log if "CHECK FAIL" in line or "ERROR" in line or ("quit: " in line and "quit: done" not in line)]
    good = sum("CHECK ok" in line for line in log)
    problem = None
    if not lua.globals().QUITS:
        problem = "did not quit"
    elif any("ERROR" in line for line in log):
        problem = next(line for line in log if "ERROR" in line)
    elif BAD[bad] is None and wrong:
        problem = "\n     ".join(["a good client fails"] + wrong)
    elif BAD[bad] is None and good < 25:
        problem = f"only {good} checks"
    elif BAD[bad] and not any(BAD[bad] in line for line in wrong):
        problem = "\n     ".join([f"not noticed: {BAD[bad]}"] + wrong)
    return f"{'FAIL' if problem else 'ok'}   {bad or 'a good client'}: " + (problem or f"{good} checks ok, {len(wrong)} not, {lua.globals().T:.0f} s"), not problem


if __name__ == "__main__":
    with ProcessPoolExecutor(4) as pool:
        results = list(pool.map(run, BAD))
    print("\n".join(text for text, _ in results))
    sys.exit(0 if all(good for _, good in results) else 1)
