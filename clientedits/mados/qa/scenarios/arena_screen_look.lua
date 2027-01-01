-- Photographs of the screen over the Gurubashi Arena with a video on, from where people stand: run like arena_screen.lua,
-- a minute and a half.
local Look = CenturionArenaScreen_GetState

local function Log(text) table.insert(MadosSelfTestLog, ("%.2f SCREEN %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()

local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        wait(0)
    end
    return true
end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end


local C = { x = -13205.9, y = 271.8 }
local PLACES = {
    { "the mailbox", -13249, 238, 33.5 }, { "the arena master", -13226.2, 228.6, 33.3 }, { "the south stand", -13205.7, 200.6, 43.2 },
    { "the east stand", -13154, 242, 38.2 }, { "the north stand", -13178, 326, 38.5 }, { "the west stand", -13255.4, 306, 38.2 },
    { "the goblin", -13219.5, 224, 33.5 }, { "the sand", -13206, 236, 23 },
}
local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".modify money 1000000")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    CenturionArenaScreen_Add("aqz-KE-bpKQ", 200, 99999999, "Big Buck Bunny")
    Check(Until(15, function() return select(4, Look()) == "playing" end), "it plays")
    ResetView(2)
    SetView(2)
    for i, place in ipairs(PLACES) do
        local name, x, y, z = unpack(place)
        GM((".go xyz %.1f %.1f %.1f 0 %.3f"):format(x, y, z, math.atan2(C.y - y, C.x - x) % (2 * math.pi)), 2.5)
        local px, py = GetPlayerMapPosition("player")
        Log(("%s: facing %.2f, map %.4f %.4f, %s"):format(name, GetPlayerFacing(), px, py, select(4, Look())))
        if i == #PLACES then
            MoveViewDownStart(0.12)
            wait(0.5)
            MoveViewDownStop()
            wait(0.5)
        end
        Shot(name)
    end
    GM(".arenascreen remove 1", 0.5)
    Log("DONE")
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 200}, {"quit"} }
