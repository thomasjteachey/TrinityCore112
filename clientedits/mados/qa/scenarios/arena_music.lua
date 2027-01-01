-- The game's music makes room for a video on the screen over the Gurubashi Arena, and the screen can be turned off in
-- Options > Interface > PvP (client: WorldClient/ArenaScreen.cpp, CenturionArenaScreen.lua). One minute, run like arena_screen.lua.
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
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.7) end
local shots = 0
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end

local function Music() return select(6, Look()) end
local function State() return select(4, Look()) end
local function Full() return math.abs(Music() - tonumber(GetCVar("Sound_MusicVolume"))) < 0.01 end
local function Tell(ok, text) Check(ok, ("%s (music %.2f, video %s)"):format(text, Music(), State())) end

local script = coroutine.create(function()
    wait(4)
    Log("START")
    SetCVar("contextWindow", 1)             -- off for everybody until it is turned on
    Check(Until(25, function() return (Look()) end), "the realm told where the screen is")
    local sound = {}
    for name, value in pairs({ Sound_EnableAllSound = 1, Sound_EnableMusic = 1, Sound_MusicVolume = 0.6 }) do
        sound[name] = GetCVar(name)
        SetCVar(name, value)
    end
    GM(".revive")
    GM(".gm off")
    GM(".modify money 1000000")
    GM(".go xyz -13217.9 229 33.5 0 1.2", 2)
    SetView(2)
    Tell(Music() > 0.5 and Full(), "before: the music is as loud as the slider says")
    MadosQASecure([[TargetUnit("Flicks Reelspinner")]])
    wait(0.5)
    MadosQASecure([[InteractUnit("target")]])
    Check(Until(4, function() return select(5, Look()) end), "the goblin talks")
    CenturionArenaScreen_Add("jNQXAC9IVRw", 19, 99999999, "First")
    wait(0.5)
    CenturionArenaScreen_Add("jNQXAC9IVRw", 19, 99999999, "Second")
    if CenturionArenaScreenFrame then CenturionArenaScreenFrame:Hide() end
    Check(Until(20, function() return State() == "playing" end), "a video plays")
    Tell(Until(3, function() return Music() == 0 end), "the music is quiet")
    SetCVar("Sound_MusicVolume", 0.5)
    wait(0.3)
    Tell(Music() == 0, "and stays so when its slider moves")
    Shot("a video")

    InterfaceOptionsFrame_OpenToCategory(CenturionMatchOptionsPanel)
    wait(0.5)
    local check = CenturionArenaScreenCheck
    Check(check and check:IsVisible() and check:GetChecked(), "the page has the switch, and it is on")
    Shot("the page")
    check:Click()
    Tell(Until(3, function() return State() == "idle" and Full() end), "turned off: no video, and the music is back")
    Check(GetCVar("arenaScreen") == "0", "it is remembered")
    wait(0.3)
    Check(not CenturionContextWindow:IsShown(), "the bar is gone too")
    InterfaceOptionsFrame:Hide()
    Shot("turned off")
    InterfaceOptionsFrame_OpenToCategory(CenturionMatchOptionsPanel)
    wait(0.3)
    check:Click()
    InterfaceOptionsFrame:Hide()
    Tell(Until(15, function() return State() == "playing" and Music() == 0 end), "turned on again: the video runs, the music is quiet")
    Check(CenturionContextWindow:IsShown(), "the bar is back")
    Tell(Until(50, function() return select(2, Look()) == 0 end), "the queue is empty")
    Tell(Until(4, Full), "the music is back after the last video")
    for name, value in pairs(sound) do SetCVar(name, value) end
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
