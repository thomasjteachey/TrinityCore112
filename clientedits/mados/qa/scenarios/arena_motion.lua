-- How fighters move on the screen over the Gurubashi Arena: a saved match in quick pictures, and then a fight with bots
-- in the ring, which must take its place. Run like arena_replay.lua, with -Drive arena_motion_drive.sh and -Sql
-- arena_motion.sql, one minute.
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
local function Burst(label, count)
    Log("takes " .. tostring((select(2, Live()))))
    for n = 1, count do
        Log(("shot %s %d"):format(label, n))
        Screenshot()
        wait(0.1)
    end
    Log("takes " .. tostring((select(2, Live()))))
end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    SetCVar("contextWindow", 1)             -- off for everybody until it is turned on
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    GM(".arenascreen replay")
    Front()
    CameraZoomIn(50)
    Check(Until(40, Saved), "a saved match is on: " .. Bar())
    wait(3)
    Burst("replay", 12)
    -- On the sand, where everybody can be attacked, with the eyes on the screen. Whoever leaves the ring by magic dies of it.
    GM(".cheat god on")
    GM(".gm fly off")
    GM(".go xyz -13219 237 30 0 1.13", 2)
    CameraZoomIn(50)
    wait(0.5)
    MoveViewUpStart(0.5)
    wait(0.5)
    MoveViewUpStop()
    local function Fight()
        for _, name in ipairs({ "Aeradan", "Haladan", "Corbrith", "Yorgorn", "Zargorn", "Ulhild" }) do     -- the first six on the test realm
            Secure(("ClearTarget() TargetUnit('%s')"):format(name))
            if UnitExists("target") and UnitCanAttack("player", "target") and not UnitIsDead("target") then
                GM(".cast 133 triggered", 0.2)
                Secure("StartAttack()")
                return
            end
        end
    end
    local function Here() return Live() and not Saved() and Bar():find("Gurubashi Arena") end
    local limit = GetTime() + 35
    while not Here() and GetTime() < limit do Fight() wait(0.5) end
    Check(Here(), "the fight under the screen takes its place: " .. Bar() .. ", target " .. tostring(UnitName("target")))
    wait(2)
    local stays = true
    for _ = 1, 3 do
        Fight()
        Burst("below", 8)
        stays = stays and Here()
    end
    Check(stays, "and stays: " .. Bar())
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
