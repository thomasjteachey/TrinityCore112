-- A video on the screen over the Gurubashi Arena stays on while players fight under it; when it is over their fight takes the
-- picture. Run like arena_motion.lua, with its -Drive and -Sql, one minute.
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
    GM(".modify money 1000000")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    Secure([[TargetUnit("Flicks Reelspinner")]])
    wait(0.5)
    Secure([[InteractUnit("target")]])
    Check(Until(4, function() return select(5, Look()) end), "the goblin talks")
    CenturionArenaScreen_Add("jNQXAC9IVRw", 19, 99999999, "A video")
    Check(Until(15, function() return select(4, Look()) == "playing" end), "a video plays")
    if CenturionArenaScreenFrame then CenturionArenaScreenFrame:Hide() end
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
    local function Fights() return UnitAffectingCombat("player") end
    local limit, video, fought = GetTime() + 30, true, 0
    while select(2, Look()) > 0 and GetTime() < limit do
        Fight()
        if Fights() and select(2, Look()) > 0 then
            fought = fought + 1
            video = video and Bar() == "A video" and not Live()
            if fought == 3 then Shot("a video and a fight") end
        end
        wait(0.5)
    end
    Check(video and fought > 3, ("the video stays while they fight, looked %d times: %s"):format(fought, Bar()))
    Check(Until(8, function() if not Here() then Fight() end return Here() end), "then comes the fight: " .. Bar())
    wait(1)
    Shot("the fight")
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
