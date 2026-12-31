"""Run with python test_match_music.py <Mados source root> [wow workspace root].

Match music (CenturionMatchMusic.lua) without a client: loads the module into Lua 5.1 (lupa), feeds it
made-up matches (scores, flags, players left) second by second and checks which level it plays and when.
Prints the timeline of a flag match and of a score match. With a workspace root it also checks that every
track's files are in the test profile's own archives.
"""

from pathlib import Path
import struct
import sys

from lupa.lua51 import LuaRuntime

MOCK = r"""
abs, max, min, tremove = math.abs, math.max, math.min, table.remove
NOW, STATES, MAP, KIND, ALLIANCE, WINNER, BUFFS, PLAYED = 1000, {}, 0, "none", true, nil, {}, {}
CVARS = { matchMusic = "1" }
function GetTime() return NOW end
function GetCVarBool(name) return CVARS[name] == "1" and 1 or nil end
function IsInInstance() return KIND ~= "none" and 1 or nil, KIND end
function GetBattlefieldArenaFaction() return ALLIANCE and 1 or nil end
function GetBattlefieldWinner() return WINNER end
function UnitBuff(unit, i)
    if BUFFS[i] then return "buff", nil, nil, 1, nil, 0, 0, nil, nil, nil, BUFFS[i] end
end
function CenturionMatchMusic_GetMap() return MAP end
function CenturionMatchMusic_GetWorldState(id) return STATES[id] or 0 end
function CenturionMatchMusic_Play(kit, why)
    PLAYED[#PLAYED + 1] = { at = NOW - START, level = why, kit = kit }
    LEVEL = why
end
local frame = { scripts = {}, events = {} }
function frame:SetScript(name, fn) self.scripts[name] = fn end
function frame:RegisterEvent(name) self.events[name] = true end
function frame:Show() self.shown = true end
function frame:Hide() self.shown = false end
function CreateFrame() return frame end
FRAME = frame

function Fire(event) assert(frame.events[event], event) frame.scripts.OnEvent(frame, event) end
-- seconds of play, in the client's own small steps
function Run(seconds)
    for _ = 1, seconds * 10 do
        NOW = NOW + 0.1
        if frame.shown then frame.scripts.OnUpdate(frame, 0.1) end
    end
end
function Enter(kind, map, alliance, states)
    KIND, MAP, ALLIANCE, WINNER, BUFFS, STATES = kind, map, alliance, nil, {}, {}
    CVARS.matchMusic = "1"
    START = NOW
    Set(states)
    Fire("PLAYER_ENTERING_WORLD")
    PLAYED, LEVEL = {}, "calm"
end
function Set(states) for id, value in pairs(states or {}) do STATES[id] = value end end
"""

CHECKS = r"""
local failures, count = {}, 0
local function check(what, got, want)
    count = count + 1
    if got ~= want then failures[#failures + 1] = ("%s: got %s, want %s"):format(what, tostring(got), tostring(want)) end
end
local TIMELINES = {}
local function Timeline(title)
    local lines = { title }
    for _, change in ipairs(PLAYED) do
        lines[#lines + 1] = ("  %3d s  %-6s  %s"):format(change.at, change.level, change.kit == 0 and "the zone's own music" or "kit " .. change.kit)
    end
    TIMELINES[#TIMELINES + 1] = table.concat(lines, "\n")
end
-- the level a match settles on
local function Settles(what, want, states, seconds) Set(states) Run(seconds or 40) check(what, LEVEL, want) end

-- a flag match, Alliance's side: 2339 = Alliance carries, 2338 = Horde carries ------------------
local WSG = { [1581] = 0, [1582] = 0, [1601] = 3, [2338] = 1, [2339] = 1 }
Enter("pvp", 489, true, WSG)
Run(60) check("wsg: nothing happens, nothing changes", #PLAYED, 0)
Set({ [2339] = 2 }) Run(2) check("wsg: not at once", LEVEL, "calm")
Run(3) check("wsg: we carry", LEVEL, "tense")
Set({ [2339] = 1 }) Run(4) Set({ [2339] = 2 }) Run(30) check("wsg: a short drop changes nothing", #PLAYED, 1)
Set({ [2339] = 1, [1581] = 1 }) Run(9) check("wsg: capture, still tense", LEVEL, "tense")
Run(3) check("wsg: then calm", LEVEL, "calm")
Set({ [2338] = 2 }) Run(40) check("wsg: only they carry", LEVEL, "calm")
Set({ [2338] = 1, [2339] = 2 }) Run(20) Set({ [2339] = 1, [1581] = 2 }) Run(40)
check("wsg: match point", LEVEL, "tense")
Set({ [2339] = 2 }) Run(5) check("wsg: carrying at match point", LEVEL, "climax")
Set({ [2339] = 1, [1581] = 3 }) WINNER = 1 Run(1) check("wsg: over, at once", LEVEL, "calm")
Run(60) check("wsg: and stays so", LEVEL, "calm")
Timeline("Warsong Gulch, made up, Alliance's side")
Fire("PLAYER_LEAVING_WORLD") check("wsg: left, frame asleep", FRAME.shown, false)

Enter("pvp", 489, false, WSG)
Settles("wsg horde: they carry", "calm", { [2339] = 2 })
Settles("wsg horde: we carry", "tense", { [2338] = 2 })
Settles("wsg horde: they carry at match point", "climax", { [1581] = 2, [2338] = 1 })
Enter("pvp", 489, true, WSG)
Settles("wsg: two all", "climax", { [1581] = 2, [1582] = 2 })
Enter("pvp", 489, true, { [1601] = 1, [2338] = 1, [2339] = 1 })
Settles("wsg to one: nothing yet", "calm", {})
Settles("wsg to one: a flag in hand", "climax", { [2338] = 2 })
Enter("pvp", 726, true, { [6100] = 3, [6110] = 1, [6111] = 1 })
Settles("twin peaks: we carry", "tense", { [6111] = 2 })

-- a race for points ------------------------------------------------------------------------
Enter("pvp", 529, true, { [1776] = 0, [1777] = 0, [1780] = 1600 })
for second = 0, 400 do
    local a, h = second * 4, second * 3.7
    if second > 330 then h = 330 * 3.7 end
    Set({ [1776] = math.floor(a / 10) * 10, [1777] = math.floor(h / 10) * 10 })
    if a >= 1600 then WINNER = 1 end
    Run(1)
end
check("ab: changes in a whole match", #PLAYED, 3)
check("ab: tense past the half", PLAYED[1].at >= 200 and PLAYED[1].at <= 206 and PLAYED[1].level, "tense")
check("ab: climax near victory", PLAYED[2].at >= 350 and PLAYED[2].at <= 356 and PLAYED[2].level, "climax")
Timeline("Arathi Basin, made up, a close match")
Enter("pvp", 529, true, { [1776] = 0, [1777] = 0, [1780] = 1600 })
Settles("ab: even at the start", "calm", { [1776] = 100, [1777] = 100 })
Settles("ab: a walkover", "calm", { [1776] = 1200, [1777] = 300 })
Settles("ab: its end", "climax", { [1777] = 310, [1776] = 1400 })
Enter("pvp", 529, true, { [1776] = 260, [1777] = 250, [1780] = 500 })
Settles("ab to 500: the goal is the server's", "tense", {})
for _, bg in ipairs({ { 761, 6202, 6203, 6204, 2000 }, { 998, 9500, 9501, 9502, 1600 }, { 1189, 9000, 9001, 9002, 30 },
    { 1230, 9100, 9101, 9102, 30 }, { 1615, 9200, 9201, 9202, 50 }, { 1620, 9300, 9301, 9302, 30 }, { 2997, 2749, 2750, 1780, 1600 } }) do
    local map, a, h, top, goal = unpack(bg)
    Enter("pvp", map, true, { [a] = 0, [h] = 0, [top] = goal })
    Settles(map .. ": start", "calm", {})
    Settles(map .. ": close", "tense", { [a] = goal * 0.6, [h] = goal * 0.55 })
    Settles(map .. ": far apart", "calm", { [h] = goal * 0.2 })
    Settles(map .. ": near the end", "climax", { [h] = goal * 0.9 })
end
for _, bg in ipairs({ { 566, 2769, 2770 }, { 2997, 2769, 2770 }, { 1615, 9203, 9204 } }) do
    Enter("pvp", bg[1], false, { [bg[2]] = 1, [bg[3]] = 1 })
    Settles(bg[1] .. ": they carry", "calm", { [bg[2]] = 2 })
    Settles(bg[1] .. ": we carry", "tense", { [bg[2]] = 1, [bg[3]] = 2 })
end

-- lives down from a goal ---------------------------------------------------------------------
Enter("pvp", 30, true, {})
Settles("av: before the first numbers", "calm", {})
Settles("av: full", "calm", { [3127] = 600, [3128] = 600 })
Settles("av: close, past the half", "tense", { [3127] = 280, [3128] = 310 })
Settles("av: nearly out", "climax", { [3127] = 70 })
Enter("pvp", 1620, true, { [9300] = 100, [9301] = 100, [9302] = 100 })
Settles("war for tanaris: both Cores whole", "calm", {})
Settles("war for tanaris: both hurt", "tense", { [9300] = 45, [9301] = 50 })
Settles("war for tanaris: one nearly gone", "climax", { [9301] = 10 })

-- Strand, Violet Hold ------------------------------------------------------------------------
Enter("pvp", 607, true, { [3849] = 1, [3638] = 1, [3564] = 1, [3559] = 9, [3560] = 3, [3561] = 0 })
Settles("sota: early", "calm", {})
Settles("sota: the last wall is gone", "tense", { [3638] = 3 })
Settles("sota: the relic's door gives", "climax", { [3849] = 2 })
Settles("sota: next round", "calm", { [3849] = 1, [3638] = 1 })
Settles("sota: the last minute", "climax", { [3559] = 0, [3560] = 5 }, 5)
Enter("pvp", 1608, true, { [9401] = 3, [9405] = 3, [9403] = 0 })
Settles("hold: before the first wave", "calm", {})
Settles("hold: a wave", "calm", { [9403] = 4 })
Settles("hold: one down", "tense", { [9401] = 2 })
Settles("hold: the last one standing", "climax", { [9401] = 1 })
Settles("hold: everybody back", "calm", { [9401] = 3 })
Settles("hold: the champion", "tense", { [9403] = 15 })
Settles("hold: the final wave", "climax", { [9403] = 25 })
Enter("pvp", 1608, true, { [9401] = 1, [9405] = 1, [9403] = 4 })
Settles("hold alone: a wave is just a wave", "calm", {})

-- arenas -------------------------------------------------------------------------------------
local function Doors(green, gold)
    Enter("arena", 559, true, { [3600] = 1, [3601] = 0 })
    BUFFS = { 21562, 32727 }
    Set({ [3601] = 1 }) Run(10) Set({ [3600] = green, [3601] = gold }) Run(20)
    check("arena " .. green .. " v " .. gold .. ": behind the gates", LEVEL, "calm")
    BUFFS = { 21562 }
    Run(20)
end
Doors(3, 3) check("3v3: gates open", LEVEL, "calm")
Set({ [3600] = 2 }) Run(4) check("3v3: one down", LEVEL, "tense")
Set({ [3600] = 1 }) Run(4) check("3v3: a level stays eight seconds", LEVEL, "tense")
Run(5) check("3v3: last one", LEVEL, "climax")
Set({ [3600] = 0 }) WINNER = 1 Run(1) check("3v3: over", LEVEL, "calm")
Doors(2, 2) Settles("2v2: a last pair", "climax", { [3600] = 1, [3601] = 1 })
Doors(5, 5) Settles("5v5: one down", "calm", { [3600] = 4 }) Settles("5v5: two down", "tense", { [3600] = 3 })
Doors(1, 1) check("1v1: tense from the gates", LEVEL, "tense") Run(60) check("1v1: no last pair", LEVEL, "tense")
Doors(4, 4) check("all-star: four lives each", LEVEL, "calm") Settles("all-star: half gone", "tense", { [3600] = 2 })
Settles("all-star: the last life", "climax", { [3600] = 1 })
Doors(3, 3) Set({ [3600] = 1 }) Run(30) BUFFS = { 32727 } Set({ [3600] = 3 }) Run(30)
check("shuffle: calm between rounds", LEVEL, "calm")
Enter("arena", 1401, true, { [9431] = 1, [9432] = 1, [9433] = 1, [9434] = 1, [9441] = 2, [9442] = 2, [9443] = 2, [9444] = 2 })
Settles("four corners: all four", "calm", {})
Settles("four corners: a squad out", "tense", { [9444] = 0 })
Settles("four corners: two whole squads", "tense", { [9443] = 0 })
Settles("four corners: a last player", "climax", { [9441] = 1 })
Enter("arena", 559, true, {}) Settles("a replay that counts nobody", "calm", {})

-- hold and option ----------------------------------------------------------------------------
Enter("pvp", 489, true, WSG)
for _ = 1, 120 do Set({ [2339] = 2 }) Run(1) Set({ [2339] = 1 }) Run(1) end
check("a flag passed to and fro every second", #PLAYED, 0)
Enter("pvp", 489, true, WSG)
for _ = 1, 30 do Set({ [2339] = 2 }) Run(12) Set({ [2339] = 1 }) Run(8) end
check("twelve seconds up, eight down, ten minutes long", #PLAYED, 1)
Enter("pvp", 489, true, WSG) Set({ [2339] = 2 }) Run(10)
CVARS.matchMusic = "0" Run(1) check("box off: the zone's music", LEVEL, "calm")
Run(30) check("box off: silent about it", #PLAYED, 2)
CVARS.matchMusic = "1" Run(10) check("box on again", LEVEL, "tense")
KIND = "none" MAP = 1 Fire("PLAYER_ENTERING_WORLD") check("home: the zone's music", LEVEL, "calm")
check("home: asleep", FRAME.shown, false)
Enter("none", 0, true, {}) check("the open world", FRAME.shown, false)
Enter("pvp", 1690, true, {}) check("Summoner's Rift keeps its own", FRAME.shown, false)
Enter("party", 489, true, WSG) check("a dungeon", FRAME.shown, false)

return count, table.concat(failures, "\n"), table.concat(TIMELINES, "\n")
"""


def tracks(source):
    """The kits in the module's own table."""
    import re
    table = source[source.index("local TRACKS"):source.index("-- Seconds.")]
    return [int(kit) for kit in re.findall(r"kit = (\d+)", table) if int(kit)]


def check_archives(kits, workspace):
    sys.path.insert(0, str(workspace / "tools" / "mpqpy"))
    from mpqread import MPQ
    data = workspace / "clients" / "centurion-qa" / "Data"
    archives = {p.name: MPQ(p) for p in [*data.glob("*.MPQ"), *(data / "enUS").glob("*.MPQ")]}
    dbc = (workspace / "clients" / "centurion-qa" / "dbc" / "SoundEntries.dbc")
    if not dbc.exists():
        dbc = workspace / "servers" / "tc-lplus" / "centurion" / "dbc" / "SoundEntries.dbc"
    raw = dbc.read_bytes()
    _, records, fields, size, _ = struct.unpack("<4s4I", raw[:20])
    strings = raw[20 + records * size:]
    text = lambda at: strings[at:strings.index(b"\0", at)].decode()
    rows = {row[0]: row for row in struct.iter_unpack("<%dI" % fields, raw[20:20 + records * size])}
    missing = 0
    for kit in kits:
        row = rows[kit]
        print(f"kit {kit} {text(row[2])}")
        for name in filter(None, map(text, row[3:13])):
            path = text(row[23]).rstrip("\\") + "\\" + name
            where = [archive for archive, mpq in archives.items() if mpq.find(path) is not None]
            missing += not where
            print(f"    {path}  in {', '.join(where) or 'NO ARCHIVE'}")
    return missing


def main():
    root = Path(sys.argv[1])
    module = root / "WoW/Source/Ui/Centurion/Gameplay/Realm/Modules/CenturionMatchMusic.lua"
    source = module.read_text(encoding="utf-8")
    lua = LuaRuntime()
    lua.execute(MOCK)
    lua.execute(source)
    count, failures, timelines = lua.execute(CHECKS)
    print(timelines)
    if failures:
        print(failures)
    print(f"{count} checks, {len(failures.splitlines())} failed")
    missing = check_archives(tracks(source), Path(sys.argv[2])) if len(sys.argv) > 2 else 0
    return 1 if failures or missing else 0


if __name__ == "__main__":
    sys.exit(main())
