-- Blood spray (client: bloodSpray; Object/ObjectClient/UnitBloodSpray.cpp) from close up, and what must and must not bleed.
-- run_blood_spray.ps1 -Exe <exe> -Part look: Madosprobe on open grass in Mulgore, noon on this client. Everybody he meets is
-- a temporary creature he makes himself (.npc add temp; GM mode is on until the real fight and off at the end). The blows are
-- made up on this client (MadosQABloodRound), always the same, but for the real fight. Citizens are stained here as players
-- are in the game (MadosQAWearEverybody). "CHECK ok/FAIL" lines are the verdict, "burst" stretches the film: make_blood_spray_gif.py.
local X, Y, Z, O = -1777.2, -198.8, -7.6, 0.8
local GUARD, DWARF, DRAENEI, FORSAKEN, FOE = "Stormwind Guard", "Ironforge Guard", "Exodar Peacekeeper", "Deathguard Burgess", "Scarlet Avenger"
local DRY = { { 1520, "Rattlecage Soldier" }, { 36, "Harvest Golem" }, { 18103, "Arcane Guardian" } }

local function Log(text) table.insert(MadosSelfTestLog, ("%.3f SPRAY %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local Secure = MadosQARagdollSecure or MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function waitFor(test, seconds)
    local late = GetTime() + seconds
    while not test() do
        if GetTime() > late then return false end
        coroutine.yield(0)
    end
    return true
end
local function Say(command) SendChatMessage(command, "SAY") end

-- ---------------------------------------------------------------- pictures
local shots, refused, burstUntil, burstNext = 0, 0, 0, 0
local failed = CreateFrame("Frame")
failed:RegisterEvent("SCREENSHOT_FAILED")
failed:SetScript("OnEvent", function() refused = refused + 1 end)
local function Shoot(label)
    local before = refused
    Screenshot()
    if refused ~= before then return end        -- the client keeps four at most and refuses the rest
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label or ""))
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shots + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

-- ---------------------------------------------------------------- numbers
local function Spray(reset)
    local t = {}
    t.on, t.sprays, t.own, t.crits, t.refused, t.thrown, t.air, t.most, t.onPlayer, t.onVictim, t.onOthers, t.onGround, t.last, t.blood,
        t.cost, t.costMost = MadosQABloodSpray(reset)
    return t
end
-- What is on a unit: the most in front and behind, all of it, the least of any part, how much is not red, its colour.
local function Marks(unit)
    local v = { MadosQAWearMarks(unit) }
    local m = { front = 0, behind = 0, all = 0, least = 1, most = 0 }
    if not v[2] then return m end
    for part = 1, 12 do
        m.all, m.least, m.most = m.all + v[part], math.min(m.least, v[part]), math.max(m.most, v[part])
    end
    for height = 0, 2 do
        m.front, m.behind = math.max(m.front, v[4 * height + 1]), math.max(m.behind, v[4 * height + 3])
    end
    m.share, m.r, m.g, m.b = v[13], v[14], v[15], v[16]
    return m
end
local function Clean() MadosQAWear("all", 0, 0, 0, false) wait(0.15) end
-- part: of the health a blow is measured by, the victim's own or half of the player's.
local function Round(attacker, victim, part, crit)
    local own = UnitHealthMax(victim)
    Check(MadosQABloodRound(attacker, victim, part * math.max(own, UnitHealthMax("player") / 2) / own, crit), ("a blow of %s at %s"):format(
        tostring(UnitName(attacker)), tostring(UnitName(victim))))
end

-- ---------------------------------------------------------------- the stage: places along the way he looks and to his left
local function At(ahead, left) return X + ahead * math.cos(O) - left * math.sin(O), Y + ahead * math.sin(O) + left * math.cos(O) end
local function Go(ahead, left, facing)
    local x, y = At(ahead, left)
    Say((".go xyz %.2f %.2f %.2f 1 %.2f"):format(x, y, Z, facing or O))
    wait(1.5)
end
local function Make(entry, ahead, left, facing)
    Go(ahead, left, facing or (O + math.pi))
    Say(".npc add temp noloot " .. entry)
    wait(0.5)
end
local function Take(name, seconds)
    return waitFor(function()
        Secure(("TargetUnit(\"%s\")"):format(name))
        return UnitName("target") == name
    end, seconds or 4)
end
local function Focus(name)
    Check(Take(name), name .. " is there")
    Secure("FocusUnit('target') ClearTarget()")         -- no ring, no outline, no name in the picture
    wait(0.3)
end

-- A hit and a crit, filmed.
local function Film(label)
    Clean()
    Burst(label .. " hit", 1.9)
    wait(0.15)
    Round("player", "focus", 0.05, false)
    wait(1.95)
    local hit = Spray().last
    Burst(label .. " crit", 2.3)
    wait(0.15)
    Round("player", "focus", 0.25, true)
    wait(2.4)
    return hit, Spray().last
end

local function Look()
    Check(GetCVarDefault("bloodSpray") == "1", "on unless switched off")
    CenturionOptions.Open(CenturionGraphicsPacksPanel)
    wait(0.8)
    Check(CenturionBloodSprayCheck and CenturionBloodSprayCheck:IsVisible() and CenturionBloodSprayCheck:GetChecked(), "its box is on the page, ticked")
    Shoot("options page")
    CenturionBloodSprayCheck:Click()
    Check(GetCVar("bloodSpray") == "0" and Spray().on == 0, "a click turns it off at once")
    CenturionBloodSprayCheck:Click()
    Check(GetCVar("bloodSpray") == "1" and Spray().on == 1, "and on again")
    CenturionOptions.Close()
    HideUIPanel(GameMenuFrame)

    MadosQABloodClock(12, 0)
    MadosQAWearEverybody(true)
    SetCVar("battleWear", "1")
    Say(".gm on")
    wait(1)
    Make(1423, 2.2, 0)
    Make(5595, 1.8, 1.4, O + math.pi / 2)
    Make(16733, 2.4, -10)
    Make(1652, 2.2, 10)
    for i, dry in ipairs(DRY) do Make(dry[1], -8, 5 * (i - 2)) end
    Make(4493, 2.2, -22)
    Go(0, 0)
    UIParent:Hide()
    CameraZoomIn(50)
    wait(1)
    CameraZoomOut(4.4)
    FlipCameraYaw(80)
    Focus(GUARD)
    wait(1)
    Check(MadosQABloodKind("player") == 1 and MadosQABloodKind("focus") == 1, "an orc and a human have red blood")
    Check(UnitReaction("player", "focus") and not UnitIsDead("focus"), "the guard is alive")

    -- The first one, watched: the drops need their time to get to the player.
    Clean()
    Spray(true)
    Round("player", "focus", 0.25, true)
    local thrown = waitFor(function() return Spray().sprays == 1 end, 2) and GetTime()
    local wounded = Marks("focus").all > 0
    local there = waitFor(function() return Marks("player").all > 0 end, 1.5) and GetTime()
    wait(1.5)
    local now, player, victim = Spray(), Marks("player"), Marks("focus")
    Check(thrown and now.crits == 1 and now.own == 1 and now.refused == 0, "a crit sprays, once")
    Check(thrown and there and there - thrown > 0.1, ("the first drop is on the player %.2f s later"):format((there or 0) - (thrown or 0)))
    Check(wounded, "the wound itself shows at once")
    Check(now.onPlayer > 0 and now.onVictim > 0 and now.onGround > 0 and now.air == 0, ("%d drops: %d on the player, %d on the victim, %d on others, %d on the ground"):format(
        now.thrown, now.onPlayer, now.onVictim, now.onOthers, now.onGround))
    Check(player.front > player.behind, ("the player has it in front: %.2f, behind %.2f"):format(player.front, player.behind))
    Check(victim.front > victim.behind and victim.share == 0 and player.share == 0, ("so has the victim: %.2f, behind %.2f; all of it red"):format(victim.front, victim.behind))

    local hit, crit = Film("human")
    Check(crit >= 2 * hit and hit > 0, ("a hit throws %d drops, a crit %d"):format(hit, crit))
    FlipCameraYaw(-160)
    wait(0.8)
    Film("human other side")
    -- The dwarf beside him gets his share of a few more.
    Clean()
    for _ = 1, 3 do Round("player", "focus", 0.25, true) wait(1.3) end
    Secure(("TargetUnit(\"%s\")"):format(DWARF))
    wait(0.2)
    Check(UnitName("target") == DWARF and Marks("target").all > 0, ("%s beside them is stained: %.2f"):format(tostring(UnitName("target")), Marks("target").all))
    Secure("ClearTarget()")
    -- The other way: out of the player, and as most people will have it.
    SetCVar("battleWear", "0.5")
    Clean()
    Burst("player hit", 4)
    wait(0.15)
    Round("focus", "player", 0.05, false)
    wait(1.8)
    Round("focus", "player", 0.25, true)
    wait(2.2)
    player, victim = Marks("player"), Marks("focus")
    Check(player.front > 0 and victim.front > 0, ("out of the player, and on the one who struck: %.2f, %.2f"):format(player.front, victim.front))
    SetCVar("battleWear", "1")

    -- What throws none.
    local before = Spray()
    MadosQABloodRound("player", "focus", 0, false)          -- all of it absorbed
    wait(1.4)
    MadosQACrunchRound("player", "focus", "parry")
    wait(1.4)
    MadosQACrunchRound("player", "focus", "block")
    wait(1.4)
    Check(Spray().sprays == before.sprays, "absorbed, parried and blocked: none")
    for _, dry in ipairs(DRY) do
        if Take(dry[2]) then
            local mine, games = MadosQABloodKind("target")
            Check(mine == 0, ("%s has no blood (for the game: kind %d)"):format(dry[2], games))
            MadosQABloodRound("player", "target", 0.2, true)
            wait(1.2)
        else
            Check(false, dry[2] .. " is there")
        end
    end
    Check(Spray().sprays == before.sprays, "bones, machines and elementals: none")
    Secure("ClearTarget()")

    -- The switches. Off with wear on: battle wear as it was, all over and at once.
    SetCVar("bloodSpray", "0")
    Clean()
    before = Spray()
    Burst("spray off", 2.2)
    wait(0.15)
    Round("player", "focus", 0.25, true)
    victim, player = Marks("focus"), Marks("player")
    Check(victim.all > 0 and victim.most - victim.least < 0.0001 and player.all > 0 and player.most - player.least < 0.0001,
        ("spray off: the wear grows at the blow, everywhere alike: %.3f, %.3f"):format(victim.most, player.most))
    wait(2.2)
    now = Spray()
    Check(now.sprays == before.sprays and now.thrown == before.thrown and now.air == 0, "spray off: no drops")
    SetCVar("battleWear", "0")
    wait(0.3)
    Round("player", "focus", 0.25, true)
    wait(1.5)
    Check(Spray().thrown == before.thrown and Marks("focus").all == 0, "both off: nothing")
    SetCVar("bloodSpray", "1")
    wait(0.5)
    Burst("wear off", 2.2)
    wait(0.15)
    Round("player", "focus", 0.25, true)
    wait(2.2)
    now = Spray()
    Check(now.sprays == before.sprays + 1 and now.onPlayer > before.onPlayer and Marks("focus").all == 0 and Marks("player").all == 0,
        ("wear off: %d drops fly and leave nothing"):format(now.last))
    SetCVar("battleWear", "1")
    Clean()

    -- Other blood.
    Go(0, -10)
    Focus(DRAENEI)
    Check(MadosQABloodKind("focus") == 4, "a draenei's is blue")
    wait(0.8)
    Film("draenei")
    player = Marks("player")
    Check(player.all > 0 and (player.share or 0) > 0.9 and player.b > 2 * player.r, ("and blue on the player: share %.2f, %.3f %.3f %.3f"):format(
        player.share or 0, player.r or 0, player.g or 0, player.b or 0))
    Go(0, 10)
    Focus(FORSAKEN)
    Check(MadosQABloodKind("focus") == 2, "a Forsaken's is green")
    wait(0.8)
    Film("forsaken")
    player = Marks("player")
    Check(player.all > 0 and player.g > 2 * player.b, "and green on the player")
end

-- The real thing: an ability, a spell, and a fight.
local function Fight()
    Go(0, -22)
    MadosQABloodClock(12, 0)
    Check(Take(FOE), FOE .. " is there")
    Clean()
    local before = Spray()
    Say(".cast 7384 triggered")                 -- Overpower
    waitFor(function() return Spray().sprays > before.sprays end, 2)
    local now = Spray()
    Check(now.sprays == before.sprays + 1, "a physical ability sprays")
    Say(".cast 8407 triggered")                 -- Frostbolt
    wait(2.5)
    Check(Spray().sprays == now.sprays, "a Frostbolt does not")
    Say(".gm off")
    Secure("AttackTarget()")
    Spray(true)
    Burst("fight", 9)
    waitFor(function() return UnitIsDead("target") end, 14)
    wait(1.5)
    now = Spray()
    Log(("the fight: %d sprays, %d crits, %d drops, %d refused; on the player %d, on victims %d, on the ground %d; %.1f us a frame, most %.1f"):format(
        now.sprays, now.crits, now.thrown, now.refused, now.onPlayer, now.onVictim, now.onGround, now.cost, now.costMost))
    Check(now.sprays >= 3 and now.refused == 0, "real blows spray")
    Shoot("after the fight")
end

local script, act, wake = nil, 0, 0
local function Done()
    Secure("StopAttack()")
    Say(".gm on")
    wait(1)
    for _, name in ipairs({ GUARD, DWARF, DRAENEI, FORSAKEN, DRY[1][2], DRY[2][2], DRY[3][2], FOE }) do
        if Take(name, 1) and not UnitIsDead("target") then Say(".die") wait(0.4) end
    end
    Secure("ClearTarget()")
    wait(0.3)
    Say(".gm off")
    UIParent:Show()
    wait(1.5)
    Log("done")
    ForceQuit()
end
local ACTS = { Look, Fight, Done }
function BloodSprayRun() act, script = 1, coroutine.create(ACTS[1]) end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 30, now)
        Shoot()
    end
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) at = 0 end
        wake = at or 0
        if not fine or coroutine.status(script) == "dead" then       -- a broken act does not keep the last one from its cleaning up
            act = act + 1
            script = ACTS[act] and coroutine.create(ACTS[act])
            wake = now + 0.2
        end
    end
end)
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "UnitNameNPC", "0"}, {"cvar", "UnitNameOwn", "0"}, {"cvar", "maxFPS", "0"},
    {"cvar", "gxVSync", "0"}, {"cvar", "showSwingTimer", "0"}, {"wait", 5}, {"run", "BloodSprayRun()"},
}
