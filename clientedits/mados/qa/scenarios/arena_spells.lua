-- Spells and sneaking on the screen over the Gurubashi Arena: a saved match with rogues and mages, photographed for a
-- minute, in which they sneak and cast Frost Nova.
-- Run with -Drive arena_spells_drive.sh and -Sql arena_motion.sql, about a minute and a half.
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
local Secure = MadosQARagdollSecure
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end

local Live = CenturionArenaScreen_GetLive
local function Saved() return select(3, Live()) end
local function Front() GM(".go xyz -13219.5 245.1 43 0 1.0974", 2) end        -- of the side that faces the Warchief
local function Bar() return tostring(CenturionContextWindow.title:GetText()) end
local script = coroutine.create(function()
    wait(4)
    Log("START")
    SetCVar("contextWindow", 1)             -- off for everybody until it is turned on
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    GM(".arenascreen replay 11")
    Front()
    ResetView(1)
    SetView(1)                          -- through his own eyes and straight ahead; the client keeps how another test left it
    CameraZoomIn(50)
    Check(Until(40, Saved), "a saved match is on: " .. Bar())
    local function Number(what) return tonumber((select(2, Live()) or ""):match("(%d+) " .. what)) or 0 end
    -- A picture every half second and many more around the Frost Novas, whose times in the match are known, each with how long
    -- the match is on.
    local function Casts(t)
        for _, cast in ipairs({ 46, 68, 75, 78 }) do
            if t > cast - 0.7 and t < cast + 3.1 then return true end
        end
    end
    local began, veiled, seen, sparks, most = GetTime(), 0, false, 0, 0
    while GetTime() < began + 82 and Saved() do
        local hidden = Number("veiled")
        seen = seen or veiled > 0 and hidden == 0 and Number("fighters") > 2
        veiled, sparks, most = math.max(veiled, hidden), math.max(sparks, Number("of them burn out")), math.max(most, Number("lights"))
        Log(("shot t%.1f %d"):format(GetTime() - began, hidden))
        Screenshot()
        wait(Casts(GetTime() - began) and 0.07 or 1)
    end
    Check(veiled > 0, "somebody sneaks: " .. veiled)
    Check(seen, "and is seen again")
    Check(Number("sparks on the ground") > 0, "frost lies on the ground: " .. Number("sparks on the ground"))
    Check(sparks > 0, ("sparks burn out: %d, of %d effects at once"):format(sparks, most))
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
MadosSelfTestScenario = { {"wait", 380}, {"quit"} }
