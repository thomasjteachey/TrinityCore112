-- The end of a saved arena match on the screen over the Gurubashi Arena, and the goblin's list of them: as arena_replay.lua, but
-- with arena_replay_end_drive.sh, which lets only the last fifteen seconds of a match come on by themselves. A minute.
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

local Live = CenturionArenaScreen_GetLive
local function Saved() return select(3, Live()) end
local function Front() GM(".go xyz -13225 234.4 43 0 1.0974", 2) end         -- all of the side that faces the Warchief

local said
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:RegisterEvent("CHAT_MSG_SYSTEM")
listener:SetScript("OnEvent", function(_, event, prefix, message)
    if event == "CHAT_MSG_SYSTEM" then
        Log("system: " .. prefix)
    elseif prefix == "CCGAME" and message:find("^SCREEN:") then
        said = message:match("^SCREEN:(.*)$")
        Log("realm: " .. message)
    end
end)
local script = coroutine.create(function()
    wait(4)
    Log("START")
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    GM(".revive")
    GM(".gm off")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    MadosQASecure([[TargetUnit("Flicks Reelspinner")]])
    wait(0.5)
    MadosQASecure([[InteractUnit("target")]])
    Check(Until(4, function() return CenturionArenaScreenFrame and CenturionArenaScreenFrame:IsShown() end), "talking to the goblin opens the window")
    local window = CenturionArenaScreenFrame
    window.match:Click()
    Check(Until(4, function() return window.rows[2]:IsShown() and window.rows[2].match end), "it lists the saved matches")
    window.rows[2]:Click()
    window.rows[2]:GetScript("OnEnter")(window.rows[2])
    wait(0.5)
    Shot("the list")
    GameTooltip:Hide()
    window:Hide()
    GM(".arenascreen replay")
    GM(".gm fly on")
    SetCVar("cameraDistanceMaxFactor", "1")
    Front()
    CameraZoomIn(50)
    for round = 1, 2 do
        Check(Until(30, Saved), "on: " .. tostring(Live()))
        local title = Live()
        for n = 1, 9 do
            if not Live() or Live() ~= title then break end
            Shot(("match %d, %d"):format(round, n))
            wait(1.7)
        end
        Until(12, function() return Live() ~= title end)
    end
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
MadosSelfTestScenario = { {"wait", 120}, {"quit"} }
