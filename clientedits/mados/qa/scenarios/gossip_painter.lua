-- Tavern gossip and the painter (custom_gossip.cpp, custom_painter.cpp), on a private test realm that has both switched on and
-- bots in the world: gossip_painter_drive.sh does that on the realm of rts-qa.ps1. -Map 0 -Place '-9462.66,15.2,57.05,0'.
-- Two bots come into the inn of Goldshire and talk about what this character did; then a painter comes to a field while it
-- fights a yeti; then the picture hangs in the inn. Everything said near by is in the log.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f INN %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    message = tostring(message)
    if message:find("CharacterRoster", 1, true) then return end      -- the harness runs it in the world; every scenario has it
    Log("CHECK FAIL LUA ERROR " .. message)
end)
ActionStatus:UnregisterAllEvents()

local said, heard = {}, {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SAY") ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("PLAYER_DEAD")
ears:SetScript("OnEvent", function(_, event, text, who)
    if event == "CHAT_MSG_SYSTEM" then
        table.insert(heard, text)
        Log("system: " .. text)
    elseif event == "CHAT_MSG_SAY" and who ~= UnitName("player") then
        table.insert(said, { who = who, text = text })
        Log(who .. " says: " .. text)
    elseif event == "PLAYER_DEAD" then
        Log("died")
    end
end)

local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        wait(0.1)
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
local function GM(text, seconds)
    wipe(heard)
    SendChatMessage(text, "SAY")
    wait(seconds or 0.7)
end
-- Where the first bot of .gossip status or .painter status stands.
local function Where(command)
    GM(command)
    for _, line in ipairs(heard) do
        local x, y, z, map = line:match("at (%-?[%d%.]+) (%-?[%d%.]+) (%-?[%d%.]+) (%d+)")
        if x then return tonumber(x), tonumber(y), tonumber(z), tonumber(map) end
    end
end
-- Beside it, looking at it.
local function LookAt(x, y, z, from, yards, drop)
    local ax, ay = x + math.cos(from) * yards, y + math.sin(from) * yards
    GM((".go xyz %.2f %.2f %.2f 0 %.3f"):format(ax, ay, z + (drop or 0.3), (from + math.pi) % (2 * math.pi)), drop and 2 or 1.2)
end

-- In front of every nail in that inn (custom_painter_walls.inl).
local SPOTS = {
    "-9463.43 10.38 57.16 0 4.5902",
    "-9462.80 4.74 57.16 0 1.4486",
    "-9466.26 5.16 57.16 0 1.4487",
    "-9459.60 4.34 57.15 0 1.4486",
}
local ME
local script = coroutine.create(function()
    wait(4)
    ME = "Madosprobe"       -- what the client shows is another name
    Log("START")
    GM(".revive") GM(".gm off") GM(".cheat god on")
    ResetView(2) SetView(2)                     -- level, from behind
    GM(".go xyz -9462.66 13.2 57.05 0 1.5708", 3)

    -- 1. Gossip, for somebody who is in the inn.
    GM(".gossip add " .. ME .. " mauled Hogger 1")
    local story = (heard[1] or ""):match("Story (%d+)")
    Check(story, "a story is kept")
    GM(".gossip now " .. ME .. " " .. (story or ""))
    Check(Until(120, function() return #said > 0 end), "two come in and talk")
    for i = 1, 3 do Shot("gossip " .. i) wait(3) end
    local x, y, z = Where(".gossip status")
    Log("they sit or stand:" .. table.concat(heard, ""):gsub(".-, (%a+)", " %1"):sub(1, 60))
    if x then
        for i = 0, 2 do LookAt(x, y, z, i * 2.1, 3.5) Shot("gossip, at the table " .. i) end
    end
    local count = #said
    Until(45, function() if #said > count then count = #said wait(8.5) return #said == count end return false end)
    Check(#said >= 3, "a whole conversation: " .. #said .. " lines")
    local first = said[1] and said[1].who
    local both = false
    for _, one in ipairs(said) do both = both or one.who ~= first end
    Check(both, "both of them speak")

    -- 2. The painter, for somebody in a field.
    wipe(said)
    GM(".go xyz -9682.4 113.5 47.5 0 0", 3)
    GM(".painter now " .. ME)
    Check(Until(100, function() return #said > 0 end), "the painter comes and speaks")
    wait(3)
    x, y, z = Where(".painter status")
    if x then
        CameraZoomIn(50)
        for i = 0, 3 do LookAt(x, y, z, i * 1.57 + 0.6, 5, 2)     -- down onto whatever slope there is
            Shot("at the easel " .. i) end
        CameraZoomOut(8)
    end
    GM(".npc add temp noloot 7459", 1)
    for i = 1, 8 do
        MadosQASecure([[TargetUnit("Ice Thistle Matriarch") if not UnitExists("target") then TargetNearestEnemy() end InteractUnit("target")]])
        if UnitAffectingCombat("player") then break end
        wait(0.5)
    end
    Shot("the fight")
    Until(25, function()
        for _, one in ipairs(said) do if one.text:find("inn at", 1, true) or one.text:find("hang it at", 1, true) then return true end end
        return false
    end)
    GM(".painter status")
    wait(6)
    Shot("he goes")

    -- 3. The picture.
    GM(".painter hang")
    GM(".painter status")
    GM(".go xyz -9462.66 13.2 57.05 0 1.5708", 4)
    Check(Until(30, function() local hang, ready = MadosQAPictures() return hang > 0 and ready == hang end), "a picture hangs in the inn and is painted")
    Log(select(3, MadosQAPictures()))
    ResetView(2) SetView(2)
    CameraZoomIn(50)
    wait(1)
    for _, spot in ipairs(SPOTS) do GM(".go xyz " .. spot, 1) Shot("the wall") end

    -- 4. What really happens is remembered: a fall, and the picture itself.
    GM(".cheat god off")
    GM(".go xyz -9682.4 113.5 150 0 0", 1)
    Check(Until(15, function() return UnitIsDeadOrGhost("player") end), "fell to death")
    wait(1.5)
    GM(".gossip status", 1)
    local all = table.concat(heard, "\n")
    Check(all:find(ME .. ", fell,", 1, true), "the fall is a story")
    Check(all:find(ME .. ", painted,", 1, true), "the picture is a story")
    GM(".revive")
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
MadosSelfTestScenario = { {"wait", 420}, {"quit"} }
