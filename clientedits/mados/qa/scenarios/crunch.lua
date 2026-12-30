-- "Crunch": what a big hit does to the picture, and what it must leave alone (client: UnitCrunch.cpp, M2PoseHold.h).
-- Run it with run_crunch.ps1 -Exe <exe>, which sets Madosprobe up, prints the verdict and makes the GIFs. One login:
-- timing: at the Expert's Training Dummy in Undercity, real swings that always crit, at 0, 40 and 100%. The server's
--   swings, the moment each one lands, the swing timer, an ability and a step pressed in the middle of a freeze must all
--   come out the same at every setting; the pose may stand still and catch up, but never run backwards or jump.
-- moving: the same swings while he strafes to and fro, as himself and in the shape of a cat (.morph: the test account is a
--   GM on CenturionDev). His swing freezes and his legs run on; a cat has no upper body of its own and freezes whole.
-- options: the slider, while the hearthstone takes the warrior to a Scarlet camp in Tirisfal.
-- show: Captain Melrache takes him for one of his own (Scarlet Illusion, without its face). Rounds made up on this client,
--   the same ones at each setting, filmed as fast as the client can: make_crunch_gifs.py.
-- taken: without the illusion they attack: real blocks and parries of the player's, and a crit between two others.
-- "CHECK ok/FAIL" lines are the verdict. CRUNCH_ONLY = "moving" (run_crunch.ps1 -Only moving) plays that act alone.
local SETTINGS = { "0", "0.4", "1" }
local HOLD = { ["0"] = 0, ["0.4"] = 49, ["1"] = 100 }           -- ms
local DUMMY, CAPTAIN, GUARD = "Expert's Training Dummy", "Captain Melrache", "Scarlet Bodyguard"
local ILLUSION = 17961
local CAT = 892                           -- a night elf druid's
local AXE = 12798                         -- crunch_setup.sql: the realm hands out joints of meat, which do not spark
local AURAS = { 29338, 38688, 3238, 3639, 29061, ILLUSION }     -- crunch_setup.sql

local function Log(text) table.insert(MadosSelfTestLog, ("%.3f CRUNCH %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
local function Secure(code) MadosQASecure(code) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

-- strength, rounds, contactAt, contacts, holds, holdMs, kicks, kick, part, sparks, spark
local function Tally()
    local t = {}
    t.strength, t.rounds, t.contactAt, t.contacts, t.holds, t.holdMs, t.kicks, t.kick, t.part, t.sparks, t.spark = MadosQACrunch()
    return t
end

local function Mean(list)
    local sum, least, most = 0, math.huge, -math.huge
    for _, v in ipairs(list) do sum, least, most = sum + v, math.min(least, v), math.max(most, v) end
    return #list > 0 and sum / #list or 0, least, most
end

-- ---------------------------------------------------------------- pictures
local shotCount, refused, burstUntil, burstNext = 0, 0, 0, 0
local failed = CreateFrame("Frame")
failed:RegisterEvent("SCREENSHOT_FAILED")
failed:SetScript("OnEvent", function() refused = refused + 1 end)
local function Shoot()
    local before = refused
    Screenshot()
    if refused == before then           -- the client keeps four at most and refuses the rest
        shotCount = shotCount + 1
        return true
    end
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end
local function BurstUpdate(now)
    if now < burstUntil and now >= burstNext and Shoot() then
        burstNext = math.max(burstNext + 1 / 30, now)
        Log(("shot %d lag %d"):format(shotCount, MadosQACrunchPose("player") or 0))
    end
end

-- ---------------------------------------------------------------- the pose, every frame
local poses
local function WatchPose(unit)
    local lag, now, root, torso = MadosQACrunchPose(unit)
    if not lag then return end
    local pose = poses[unit]
    local drawn = now - lag
    if pose.now then
        local passed, step = now - pose.now, torso - pose.torso
        local frame = math.max(passed, pose.passed or 0)
        pose.frames = pose.frames + 1
        pose.most = math.max(pose.most, lag)
        if drawn < pose.drawn then pose.back = pose.back + 1 end
        if drawn - pose.drawn > 1.8 * passed + 2 then pose.jump = pose.jump + 1 end
        -- The bones: a step back that is not a new animation, or one longer than catching up explains.
        -- A torso whose own animation ended goes on with the root's, wherever that is.
        local joined = torso == root and pose.torso ~= pose.root
        local back, jump = step < 0 and torso > 2 * frame + 5, step > 2 * frame + 5
        if (back or jump) and not joined then
            pose.torsoBack, pose.torsoJump = pose.torsoBack + (back and 1 or 0), pose.torsoJump + (jump and 1 or 0)
        end
        if back or jump then
            Log(("%s's torso went from %d to %d, its root from %d to %d, in %d ms (%d before), %d ms behind (%d before)%s"):format(unit, pose.torso, torso,
                pose.root, root, passed, pose.passed or 0, lag, pose.lag, joined and ": it joined the root" or ""))
        end
        if lag > 0 and step == 0 then pose.still = pose.still + passed end
        if lag > 0 and GetUnitSpeed(unit) > 0 then
            if step == 0 then pose.running = pose.running + passed end
            if root == pose.root then pose.legs = pose.legs + passed end
        end
        pose.passed = passed
    end
    pose.now, pose.drawn, pose.torso, pose.root, pose.lag = now, drawn, torso, root, lag
end
local function NewPoses()
    poses = {}
    for _, unit in ipairs({ "player", "target" }) do
        poses[unit] = { frames = 0, most = 0, back = 0, jump = 0, torsoBack = 0, torsoJump = 0, still = 0, running = 0, legs = 0 }
    end
end

-- ---------------------------------------------------------------- the fight
local swings, crits, answers, blows = {}, 0, {}, {}
local barWorst, sentAt = 0, nil
local watcher = CreateFrame("Frame")
for _, event in ipairs({ "PLAYER_SWING", "UNIT_SPELLCAST_SENT", "UNIT_SPELLCAST_SUCCEEDED", "COMBAT_LOG_EVENT_UNFILTERED" }) do
    watcher:RegisterEvent(event)
end
watcher:SetScript("OnEvent", function(_, event, ...)
    if event == "PLAYER_SWING" then
        local duration, kind = ...
        if kind == 0 then
            table.insert(swings, { at = GetTime(), duration = duration })
        end
    elseif event == "UNIT_SPELLCAST_SENT" then
        if ... == "player" then sentAt = GetTime() end
    elseif event == "UNIT_SPELLCAST_SUCCEEDED" then
        local unit, name = ...
        if unit == "player" then answers[name] = GetTime() end
    else
        local _, sub, source, _, _, victim = ...
        local me = UnitGUID("player")
        if source == me and (sub == "SWING_DAMAGE" and select(15, ...) or sub == "SPELL_DAMAGE" and select(18, ...)) then
            crits = crits + 1
        elseif victim == me and (sub == "SWING_DAMAGE" or sub == "SWING_MISSED") then
            local what = sub == "SWING_MISSED" and select(9, ...) or (select(13, ...) or 0) > 0 and "BLOCKED" or "HIT"
            blows[what] = (blows[what] or 0) + 1
        end
    end
end)

local script, wake = nil, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function waitFor(test, seconds)
    local till = GetTime() + seconds
    while not test() do
        if GetTime() > till then return false end
        coroutine.yield(0)
    end
    return true
end

local bar, lastElapsed = nil, 0
watcher:SetScript("OnUpdate", function(_, elapsed)
    local now = GetTime()
    BurstUpdate(now)
    if poses then
        WatchPose("player")
        WatchPose("target")
    end
    local swing = swings[#swings]
    if bar and swing and now > swing.at and now < swing.at + swing.duration - 0.05 then
        -- it may not have had its turn in this frame yet
        barWorst = math.max(barWorst, math.abs(bar:GetValue() - (now - swing.at) / swing.duration) * swing.duration - elapsed - lastElapsed)
    end
    lastElapsed = elapsed
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") else wake = at end
    end
end)

-- ---------------------------------------------------------------- timing
local function Swings(setting)
    SetCVar("crunch", setting)
    wait(0.3)
    local before = Tally()
    local result = { contacts = {}, intervals = {}, speeds = {} }
    swings, crits, barWorst = {}, 0, 0
    NewPoses()
    for i = 1, 8 do
        local rounds = Tally().rounds
        if not waitFor(function() return Tally().rounds > rounds end, 6) then
            Check(false, ("swing %d never landed at %s"):format(i, setting))
            break
        end
        local tally, swing = Tally(), swings[#swings]
        if swing then
            table.insert(result.contacts, tally.contactAt - swing.at * 1000)
        end
        if i == 3 then                  -- an ability in the middle of the freeze
            waitFor(function() return setting == "0" or MadosQACrunchPose("player") > 5 end, 0.2)
            result.shoutLag = MadosQACrunchPose("player")
            sentAt = nil
            local pressed = GetTime()
            Secure("CastSpellByName('Battle Shout')")
            result.sent = sentAt and (sentAt - pressed) * 1000
            if waitFor(function() return (answers["Battle Shout"] or 0) >= pressed end, 1.5) then
                result.answer = (answers["Battle Shout"] - pressed) * 1000
            end
        elseif i == 5 then              -- and a step to the side
            waitFor(function() return setting == "0" or MadosQACrunchPose("player") > 5 end, 0.2)
            result.stepLag = MadosQACrunchPose("player")
            local pressed = GetTime()
            Secure("StrafeLeftStart()")
            waitFor(function() return GetUnitSpeed("player") > 0 end, 0.5)
            result.moved = (GetTime() - pressed) * 1000
            wait(0.2)
            Secure("StrafeLeftStop() StrafeRightStart()")
            wait(0.2)
            Secure("StrafeRightStop()")
        elseif i == 6 then
            Secure("CastSpellByName('Heroic Strike')")
        end
    end
    wait(0.5)
    for i = 2, #swings do table.insert(result.intervals, (swings[i].at - swings[i - 1].at) * 1000) end
    for _, swing in ipairs(swings) do table.insert(result.speeds, swing.duration * 1000) end
    local after = Tally()
    result.holds, result.kicks, result.sparks = after.holds - before.holds, after.kicks - before.kicks, after.sparks - before.sparks
    result.crits, result.bar, result.poses = crits, barWorst * 1000, poses
    result.kick, result.part, result.holdMs = after.kick, after.part, after.holdMs
    poses = nil
    return result
end

local function Timing()
    Log(("the dummy has %d health, the player %d"):format(UnitHealthMax("target"), UnitHealthMax("player")))
    UIParent:Show()                     -- a hidden bar does not run
    SetCVar("showSwingTimer", "1")
    wait(0.5)
    bar = SwingTimerMainHandFrame:GetStatusBar()
    Secure("AttackTarget()")
    wait(1)
    local base
    for _, setting in ipairs(SETTINGS) do
        local r = Swings(setting)
        base = base or r
        local name = ("at %d%%"):format(setting * 100)
        local interval, least, most = Mean(r.intervals)
        local interval0 = Mean(base.intervals)
        Check(#r.intervals >= 6 and math.abs(interval - interval0) < 25, ("%s: a swing every %.0f ms (%.0f to %.0f), without crunch %.0f")
            :format(name, interval, least, most, interval0))
        local speed, slow, fast = Mean(r.speeds)
        Check(math.abs(speed - Mean(base.speeds)) < 1, ("%s: the client expects the next one after %.0f ms (%.0f to %.0f)"):format(name, speed, slow, fast))
        local contact, early, late = Mean(r.contacts)
        Check(math.abs(contact - Mean(base.contacts)) < 20, ("%s: a swing lands %.0f ms after the server's word (%.0f to %.0f), without crunch %.0f")
            :format(name, contact, early, late, (Mean(base.contacts))))
        Check(r.bar < 10, ("%s: the swing timer is at most %.1f ms off, without crunch %.1f"):format(name, r.bar, base.bar))
        Check(r.sent and r.sent < 3 and r.answer, ("%s: Battle Shout pressed with the pose %d ms behind went out %.0f ms later, answered after %s ms")
            :format(name, r.shoutLag, r.sent or -1, r.answer and ("%.0f"):format(r.answer) or "no"))
        Check(r.moved and r.moved < 60, ("%s: a step pressed with the pose %d ms behind began %.0f ms later"):format(name, r.stepLag or -1, r.moved or -1))
        Check(r.crits >= 4, ("%s: %d crits"):format(name, r.crits))
        if setting == "0" then
            Check(r.holds == 0 and r.kicks == 0 and r.sparks == 0, ("%s: nothing at all: %d holds, %d kicks, %d sparks"):format(name, r.holds, r.kicks, r.sparks))
        else
            Check(r.holds == 2 * r.crits, ("%s: %d holds of %d ms, two a crit"):format(name, r.holds, r.holdMs))
            Check(r.kicks > 0, ("%s: %d kicks, the last %.3f yd for %.1f%% of the health"):format(name, r.kicks, r.kick, r.part * 100))
        end
        for unit, p in pairs(r.poses) do
            local want = HOLD[setting]
            Check(p.back == 0 and p.jump == 0 and p.torsoBack == 0 and p.most <= want + 1 and p.most >= want * 0.7,
                ("%s: %s's pose over %d frames: %d ms behind at most, %d steps back and %d jumps; the torso %d back, %d jumps, stood still for %d ms in all")
                :format(name, unit, p.frames, p.most, p.back, p.jump, p.torsoBack, p.torsoJump, p.still))
        end
    end
    Secure("StopAttack()")
end

-- ---------------------------------------------------------------- moving
local function Strafing(setting, shape)
    SetCVar("crunch", setting)
    wait(0.3)
    local before, last, landed, onTheRun = Tally(), Tally().rounds, 0, 0
    swings, crits = {}, 0
    NewPoses()
    Secure("StrafeLeftStart()")
    local left, turnAt, till = true, GetTime() + 0.2, GetTime() + 12
    while landed < 5 and GetTime() < till do
        if GetTime() >= turnAt then
            Secure(left and "StrafeLeftStop() StrafeRightStart()" or "StrafeRightStop() StrafeLeftStart()")
            left, turnAt = not left, turnAt + 0.4
        end
        coroutine.yield(0)
        local rounds = Tally().rounds
        if rounds > last then
            last, landed = rounds, landed + 1
            onTheRun = onTheRun + (GetUnitSpeed("player") > 0 and 1 or 0)
        end
    end
    wait(0.4)                           -- he keeps running until the last freeze is over
    Secure("StrafeLeftStop() StrafeRightStop()")
    wait(0.5)
    local after, p, intervals = Tally(), poses.player, {}
    poses = nil
    for i = 2, #swings do table.insert(intervals, (swings[i].at - swings[i - 1].at) * 1000) end
    local name = ("%s strafing at %d%%"):format(shape, setting * 100)
    local want = HOLD[setting] * crits
    local interval, least, most = Mean(intervals)
    Check(landed >= 5 and onTheRun == landed, ("%s: %d swings landed, %d of them on the run"):format(name, landed, onTheRun))
    Check(#intervals >= 3 and math.abs(interval - swings[1].duration * 1000) < 40, ("%s: a swing every %.0f ms (%.0f to %.0f), the client expects %.0f")
        :format(name, interval, least, most, swings[1] and swings[1].duration * 1000 or 0))
    Check(crits > 0 and after.holds - before.holds == 2 * crits, ("%s: %d holds for %d crits"):format(name, after.holds - before.holds, crits))
    Check(after.kicks - before.kicks >= crits, ("%s: %d kicks, the last %.3f yd"):format(name, after.kicks - before.kicks, after.kick))
    local cat = shape == "a cat"
    Check(p.running >= 0.5 * want and (cat and p.legs >= 0.5 * want or not cat and p.legs == 0),
        ("%s: on the run his swing stood still for %d ms and his legs for %d, of %d ms held; %d ms behind at most"):format(name, p.running, p.legs, want, p.most))
    Check(p.back == 0 and p.jump == 0 and p.torsoBack == 0, ("%s: %d steps back and %d jumps of the pose, the torso %d and %d")
        :format(name, p.back, p.jump, p.torsoBack, p.torsoJump))
end

local function Moving()
    Secure("AttackTarget()")
    wait(1)
    Strafing("0.4", "he")
    Strafing("1", "he")
    SendChatMessage(".morph " .. CAT, "SAY")
    wait(1.5)
    Strafing("1", "a cat")
    if Shoot() then Log(("the cat is shot %d"):format(shotCount)) end
    SendChatMessage(".demorph", "SAY")
    wait(1)
    Secure("StopAttack()")
end

-- ---------------------------------------------------------------- show
-- part: of the health a kick is measured against, the victim's own or half of the player's.
local function Round(attacker, victim, kind, part, crit)
    local own = UnitHealthMax(victim)
    MadosQACrunchRound(attacker, victim, kind, (part or 0) * math.max(own, UnitHealthMax("player") / 2) / own, crit)
end

local function Show()
    local reaction = UnitReaction("player", "target")
    Check(reaction and reaction >= 5, ("%s takes us for a friend: %d health, reaction %s"):format(UnitName("target"), UnitHealthMax("target"), tostring(reaction)))
    SetCVar("showSwingTimer", "0")
    Secure("FocusUnit('target') ClearTarget()")         -- no ring, no outline, no name in the picture
    UIParent:Hide()
    CameraZoomIn(50)
    wait(1)
    CameraZoomOut(5)
    FlipCameraYaw(75)
    wait(2.5)                           -- the camp is still loading
    for _, setting in ipairs(SETTINGS) do
        SetCVar("crunch", setting)
        wait(1.2)
        local before = Tally()
        Burst("fight " .. setting, 4.6)
        wait(0.3)
        Round("player", "focus", "hit", 0.2, true)
        wait(1.4)
        Round("focus", "player", "block")
        wait(1.3)
        Round("player", "focus", "parry")
        wait(1.3)
        local after = Tally()
        Log(("at %s: %d holds, %d kicks (the last %.3f yd), %d sparks, the last %s"):format(setting, after.holds - before.holds,
            after.kicks - before.kicks, after.kick, after.sparks - before.sparks, after.spark))
        if setting == "0" then
            Check(after.holds == before.holds and after.kicks == before.kicks and after.sparks == before.sparks, "nothing at all at 0%")
        else
            Check(after.holds - before.holds == 2 and after.kicks - before.kicks == 1 and after.sparks - before.sparks == 3,
                "a crit, a block and a parry: one freeze of two, one kick, three showers")
        end
        wait(1)
    end
    -- The same crit on the run.
    for _, setting in ipairs(SETTINGS) do
        SetCVar("crunch", setting)
        wait(0.6)
        local before = Tally()
        Burst("run " .. setting, 1.8)
        wait(0.1)
        Secure("StrafeLeftStart()")
        wait(0.1)
        Round("player", "focus", "hit", 0.2, true)
        wait(0.25)
        Secure("StrafeLeftStop() StrafeRightStart()")
        local speed
        waitFor(function() speed = GetUnitSpeed("player") return Tally().rounds > before.rounds end, 0.45)
        wait(0.45)
        Secure("StrafeRightStop() StrafeLeftStart()")
        wait(0.2)
        Secure("StrafeLeftStop()")
        wait(0.6)
        local after = Tally()
        local some = setting == "0" and 0 or 1
        Check(speed > 0 and after.holds - before.holds == 2 * some and after.kicks - before.kicks == some and after.sparks - before.sparks == some,
            ("a crit at %.1f yd/s at %s: %d holds, %d kicks, %d showers"):format(speed, setting, after.holds - before.holds, after.kicks - before.kicks,
                after.sparks - before.sparks))
    end
    -- The sparks from close by.
    CameraZoomIn(2)
    wait(0.8)
    Burst("close", 4.4)
    wait(0.2)
    Round("player", "focus", "hit", 0.3, true)
    wait(1.4)
    Round("focus", "player", "block")
    wait(1.3)
    Round("player", "focus", "parry")
    wait(1.6)
    -- Both hit each other for a fifth of their health at the same moment.
    local before = Tally()
    Round("player", "focus", "hit", 0.2, true)
    Round("focus", "player", "hit", 0.2, true)
    wait(1.2)
    local after = Tally()
    Check(after.kicks - before.kicks == 1, ("two big hits at once: %d kick"):format(after.kicks - before.kicks))
    -- A scratch.
    before = after
    Round("player", "focus", "hit", 0.02, false)
    wait(1.2)
    after = Tally()
    Check(after.kicks == before.kicks and after.holds == before.holds and after.sparks - before.sparks == 1, "a scratch: sparks on the armor and no more")
    -- Two others: they freeze, and the camera does not care.
    Secure(("TargetUnit(\"%s\")"):format(GUARD))
    wait(0.3)
    before = Tally()
    Round("focus", "target", "hit", 0.5, true)
    wait(1.2)
    after = Tally()
    Check(after.kicks == before.kicks and after.holds - before.holds == 2, ("%s's crit on %s: %d held, %d kicks"):format(tostring(UnitName("focus")),
        tostring(UnitName("target")), after.holds - before.holds, after.kicks - before.kicks))
end

-- ---------------------------------------------------------------- taken
local function Taken()
    SetCVar("crunch", "1")
    local before = Tally()
    local kinds = {}
    blows = {}
    Secure(("CancelUnitBuff('player', \"%s\")"):format(GetSpellInfo(ILLUSION)))
    wait(0.5)
    Secure("StrafeLeftStart()")         -- they look at who moves
    wait(0.1)
    Secure("StrafeLeftStop() StrafeRightStart()")
    wait(0.1)
    Secure("StrafeRightStop()")
    wait(1)
    Burst("taken", 3)
    waitFor(function()
        local now = Tally()
        if now.sparks > before.sparks then kinds[now.spark] = true end
        return kinds.P and kinds.S
    end, 20)
    local after = Tally()
    local text = {}
    for what, count in pairs(blows) do table.insert(text, what .. " " .. count) end
    Log("blows taken: " .. table.concat(text, ", "))
    Check(after.sparks > before.sparks and kinds.P and kinds.S, ("%d showers, parries %s, blocks %s"):format(after.sparks - before.sparks,
        tostring(kinds.P), tostring(kinds.S)))
    Check(after.kicks == before.kicks, ("scratches do not kick: %d kicks"):format(after.kicks - before.kicks))
end

-- ----------------------------------------------------------------
local function Target(name, seconds)
    return waitFor(function()
        Secure(("TargetUnit(\"%s\")"):format(name))
        return UnitName("target") == name
    end, seconds)
end

local function Options()
    CenturionOptions.Open(CenturionCombatOptionsPanel)
    wait(0.7)
    local slider = CenturionCrunchSlider
    SetCVar("crunch", "0.4")
    CenturionCombatOptionsPanel:Hide()
    CenturionCombatOptionsPanel:Show()
    wait(0.2)
    Check(slider and slider:IsVisible() and slider:GetValue() == 40, "the slider shows 40")
    if Shoot() then Log(("the options page is shot %d"):format(shotCount)) end
    wait(0.5)
    slider:SetValue(0)
    Check(tonumber(GetCVar("crunch")) == 0 and Tally().strength == 0, "the slider at Off turns it off: " .. GetCVar("crunch"))
    slider:SetValue(100)
    Check(tonumber(GetCVar("crunch")) == 1 and Tally().strength == 1, "the slider at the end is the most: " .. GetCVar("crunch"))
    InterfaceOptionsFrame:Hide()
end

function CrunchStart()
    Log(("crunch starts at %s"):format(GetCVar("crunch") or "?"))
    script = coroutine.create(function()
        Check(tonumber(GetCVarDefault("crunch")) == 0.4, "on by default, at " .. tostring(GetCVarDefault("crunch")))
        local auras = 0
        for i = 1, 40 do
            local id = select(11, UnitAura("player", i))
            for _, wanted in ipairs(AURAS) do auras = auras + (id == wanted and 1 or 0) end
        end
        Check(auras == #AURAS, ("%d of the setup's %d buffs are on"):format(auras, #AURAS))
        local old = GetInventoryItemLink("player", 16)
        Secure(("EquipItemByName(%d)"):format(AXE))
        wait(2)
        Check((GetInventoryItemLink("player", 16) or ""):find("item:" .. AXE .. ":"), "the axe is in the hand")
        if not Target(DUMMY, 5) then
            Check(false, "no dummy here")
        else
            if not CRUNCH_ONLY then Timing() end
            Moving()
        end
        if not CRUNCH_ONLY then
            Secure("ClearTarget() UseItemByName('Hearthstone')")
            wait(0.5)
            Log("on the way: " .. tostring(UnitCastingInfo("player")))
            Options()
        end
        if CRUNCH_ONLY then
            Log("only " .. CRUNCH_ONLY)
        elseif Target(CAPTAIN, 25) then
            Show()
            Taken()
        else
            Check(false, "the hearthstone did not bring us to " .. CAPTAIN)
        end
        SetCVar("crunch", "0.4")
        SetCVar("showSwingTimer", "0")
        Secure("StopAttack() ClearTarget()")
        for _, id in ipairs(AURAS) do
            Secure(("CancelUnitBuff('player', \"%s\")"):format(GetSpellInfo(id)))
        end
        waitFor(function() return not UnitAffectingCombat("player") end, 1)
        Secure(old and ("EquipItemByName(\"%s\")"):format(old:match("item:%d+")) or "")
        wait(1)
        for bag = 0, 4 do
            for slot = 1, GetContainerNumSlots(bag) do
                if (GetContainerItemLink(bag, slot) or ""):find("item:" .. AXE .. ":") then
                    Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot))
                end
            end
        end
        wait(0.5)
        Log("leaving")
        ForceQuit()
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"cvar", "nameplateShowEnemies", "0"}, {"cvar", "UnitNameNPC", "0"}, {"wait", 6},
    {"run", "CrunchStart()"},
    {"wait", 260},
    {"quit"},
}
