-- The gamepad's left stick on a possessed unit. Run with
--   -Character Madoshunt -Map 1 -Place '-5588.8,-3752.2,-58.0,4.2' -Sql scenarios\pad_possessed_setup.sql
-- (the Shimmering Flats: flat and open). MadosQAPad(leftX, leftY, rightX, rightY) stands in for a pad.
-- A  your own character runs where the stick points on the screen
-- The hunter's pet is dismissed first: with a pet out, Wraith Possession (89786) takes the pet instead.
-- B  Shadow Wraith cast with the stick held: the wraith takes over without letting go of the stick,
--    turns with it, and your own character arrives where it went and steers again
-- C  Eye of Kilrogg, steering your own character only (how it was): the stick strafes, nothing turns the eye
-- D  Eye of Kilrogg: runs where the stick points, also after the camera has turned
-- E  a vehicle keeps the stock controls: the stick strafes and does not turn it
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local EYE, WRAITH, CONSTRUCT, DISMISS = 126, 89784, 49990, 2641
local FORWARD, BACKWARD, STRAFE_LEFT, STRAFE_RIGHT = 0x1, 0x2, 0x4, 0x8

local function Log(text) table.insert(MadosSelfTestLog, "PP " .. text) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(what, ok, detail)
    Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(detail)))
end
local function Wrap(angle) return math.atan2(math.sin(angle), math.cos(angle)) end
local function Degrees(angle) return ("%.0f"):format(math.deg(angle)) end

local succeeded = {}
local errors = CreateFrame("Frame")
errors:RegisterEvent("UI_ERROR_MESSAGE")
errors:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED")
errors:RegisterEvent("UNIT_SPELLCAST_FAILED")
errors:SetScript("OnEvent", function(_, event, a, b)
    if event == "UNIT_SPELLCAST_SUCCEEDED" and a == "player" and b then succeeded[b] = GetTime() end
    Log(("%.2f %s %s %s"):format(GetTime(), event, tostring(a), tostring(b)))
end)

-- every frame while recording
local frames, recording, stickX, stickY = {}, false, 0, 0
local recorder = CreateFrame("Frame")
recorder:SetScript("OnUpdate", function()
    if not recording then return end
    local who, facing, yaw, x, y, flags, neutral = MadosQAPadState()
    -- the top bit only marks the active mover, and bit.band does not take a number that large
    table.insert(frames, { t = GetTime(), who = who, facing = facing, yaw = yaw, x = x, y = y, flags = flags and flags % 0x80000000, neutral = neutral,
        stick = math.atan2(-stickX, stickY),
        want = yaw and (stickX ~= 0 or stickY ~= 0) and yaw + math.atan2(-stickX, stickY) })
end)

function PPStick(x, y, lookX)
    stickX, stickY = x, y
    MadosQAPad(x, y, lookX or 0, 0)
end
function PPRecord() frames, recording = {}, true end
function PPCast(id)
    Log(("%.2f cast %d, mana %d"):format(GetTime(), id, UnitPower("player")))
    if id == CONSTRUCT then
        PetMoveTo("aim", id)   -- a hidden spell: not in the spellbook, where CastSpellByID looks
    else
        MadosQASecure(("CastSpellByID(%d)"):format(id))
    end
end
function PPNoPet() Check("no pet is out", not UnitExists("pet"), tostring(UnitName("pet"))) end
function PPWho(tag, want, spell)
    local who = MadosQAPadState()
    Check(tag .. " controls", who == want, ("%s, pet %s"):format(who, tostring(UnitName("pet"))))
    if spell then
        local at = succeeded[(GetSpellInfo(spell))]
        Check(tag .. " was cast", at and GetTime() - at < 5, at and ("%.1f s ago"):format(GetTime() - at) or "no")
    end
end
function PPCancel(spell) MadosQASecure(("CancelUnitBuff('player', %q)"):format((GetSpellInfo(spell)))) end

-- the last half second of the recording: facing against the stick's direction, and the way it went
local function Tail()
    local last = frames[#frames]
    local first = last
    for index = #frames, 1, -1 do
        if last.t - frames[index].t > 0.5 or frames[index].who ~= last.who then break end
        first = frames[index]
    end
    local dx, dy = last.x - first.x, last.y - first.y
    return last, math.sqrt(dx * dx + dy * dy), math.atan2(dy, dx)
end

-- it faces and runs where the stick points
function PPSteered(tag)
    recording = false
    local last, distance, direction = Tail()
    local off, wentOff = Wrap(last.facing - last.want), Wrap(direction - last.want)
    local detail = ("%s, facing off by %s deg, went %.1f yd off by %s deg, flags %x"):format(last.who, Degrees(off), distance, Degrees(wentOff), last.flags)
    Check(tag .. " faces the stick", math.abs(off) < 0.1, detail)
    Check(tag .. " goes there", distance > 1 and math.abs(wentOff) < 0.2 and bit.band(last.flags, FORWARD) ~= 0, detail)
end

-- it strafes instead, and its facing does not change
function PPStrafed(tag, wantFlag)
    recording = false
    local last, distance, direction = Tail()
    local turned = Wrap(last.facing - frames[1].facing)
    local detail = ("%s, turned %s deg, facing off the stick by %s deg, went %.1f yd, flags %x"):format(last.who, Degrees(turned),
        Degrees(Wrap(last.facing - last.want)), distance, last.flags)
    Check(tag .. " does not turn", math.abs(turned) < 0.05, detail)
    Check(tag .. " strafes", bit.band(last.flags, wantFlag or STRAFE_RIGHT) ~= 0, detail)
    Log(("%s: went off the stick by %s deg"):format(tag, Degrees(Wrap(direction - last.want))))
end

function PPTurnedCamera(tag)
    recording = false
    Log(("%s: camera turned %s deg, unit turned %s deg"):format(tag, Degrees(Wrap(frames[#frames].yaw - frames[1].yaw)),
        Degrees(Wrap(frames[#frames].facing - frames[1].facing))))
end

function PPWraith()
    recording = false
    local since, first, lastOn, landed, aligned, released, waits, count, previous
    waits, count = 0, 0
    for _, f in ipairs(frames) do
        if f.who ~= previous then
            Log(("%.2f mover %s -> %s"):format(f.t, tostring(previous), f.who))
            if f.who == "possessed" then since, first = f.t, f end
            if previous == "possessed" then released, landed = f.t, f end
            previous = f.who
        end
        if f.who == "possessed" then
            count, lastOn = count + 1, f
            if f.neutral then waits = waits + 1 end
            if not aligned and f.want and math.abs(Wrap(f.facing - f.want)) < 0.1 and bit.band(f.flags, FORWARD) ~= 0 then aligned = f.t end
        end
    end
    local lasted = since and (released or frames[#frames].t) - since or 0
    Check("B the wraith was controlled for its 2.5 s", lasted > 2 and lasted < 3.2, ("%d frames, %.2f s, first facing off by %s deg"):format(count, lasted, first and Degrees(Wrap(first.facing - first.want)) or "?"))
    if not since then return end
    Check("B it did not wait for the stick to be let go", waits == 0, waits .. " frames waiting")
    Check("B it steered at once", aligned and aligned - since < 0.25, aligned and ("%.2f s after the switch"):format(aligned - since) or "never")
    -- each of the two stick directions, judged at its last frame on the wraith
    local best = {}
    for _, f in ipairs(frames) do
        if f.who == "possessed" and f.want then best[f.stick] = f end
    end
    local held = 0
    for stick, f in pairs(best) do
        held = held + 1
        Check("B wraith faces the stick at " .. Degrees(stick) .. " deg", math.abs(Wrap(f.facing - f.want)) < 0.1 and bit.band(f.flags, FORWARD) ~= 0,
            ("off by %s deg, flags %x"):format(Degrees(Wrap(f.facing - f.want)), f.flags))
    end
    Check("B both stick directions were seen", held == 2, held)
    Check("B control came back", released ~= nil and frames[#frames].who == "own", frames[#frames].who)
    if landed and landed.x then
        -- the teleport comes a moment after control does
        local best
        for _, f in ipairs(frames) do
            if f.t >= released and f.t < released + 1 and f.x then
                local gap = math.sqrt((f.x - lastOn.x) ^ 2 + (f.y - lastOn.y) ^ 2)
                best = math.min(best or gap, gap)
            end
        end
        local ran = math.sqrt((first.x - lastOn.x) ^ 2 + (first.y - lastOn.y) ^ 2)
        Check("B own character arrives where the wraith went", best < 3, ("%.1f yd from it, the wraith went %.1f yd"):format(best, ran))
    end
end

MadosSelfTestScenario = {
    {"wait", 8},
    {"cvar", "gamepadEnabled", "1"}, {"cvar", "gamepadFaceMovement", "1"},
    {"run", "MadosQAPad('own', false) PPStick(0, 0)"}, {"wait", 1},
    {"run", "PPWho('A own character', 'own')"},

    {"run", "PPCast(" .. DISMISS .. ")"}, {"wait", 6}, {"run", "PPNoPet()"},

    -- A
    {"run", "PPRecord() PPStick(1, 0)"}, {"wait", 1}, {"run", "PPSteered('A own character, stick right')"},
    {"run", "PPStick(0, 0)"}, {"wait", 1},

    -- B
    {"run", "PPStick(-1, 0)"}, {"wait", 0.5},
    {"run", "PPRecord() PPCast(" .. WRAITH .. ")"}, {"wait", 1.2},
    {"run", "PPWho('B wraith', 'possessed', " .. WRAITH .. ")"},
    {"run", "PPStick(0, -1)"}, {"wait", 3},
    {"run", "PPWraith()"},
    {"run", "PPRecord() PPStick(1, 0)"}, {"wait", 1}, {"run", "PPSteered('B own character afterwards')"},
    {"run", "PPStick(0, 0)"}, {"wait", 1.5},

    -- C
    {"run", "PPCast(" .. EYE .. ")"}, {"wait", 6.5},
    {"run", "PPWho('C eye', 'possessed', " .. EYE .. ")"},
    {"run", "MadosQAPad('own', true) PPRecord() PPStick(-1, 0)"}, {"wait", 1}, {"run", "PPStrafed('C before the change, stick left', 0x4)"},
    {"run", "PPRecord() PPStick(0, 0, 1)"}, {"wait", 0.5}, {"run", "PPTurnedCamera('C right stick')"},

    -- D
    {"run", "MadosQAPad('own', false) PPRecord() PPStick(1, 0)"}, {"wait", 1}, {"run", "PPSteered('D eye, stick right')"},
    {"run", "PPRecord() PPStick(0, -1)"}, {"wait", 1}, {"run", "PPSteered('D eye, stick down')"},
    {"shot", "D the eye"},
    {"run", "PPRecord() PPStick(0, 0, 1)"}, {"wait", 0.5}, {"run", "PPTurnedCamera('D right stick')"},
    {"run", "PPRecord() PPStick(0, 1)"}, {"wait", 1}, {"run", "PPSteered('D eye, camera turned, stick up')"},
    {"run", "PPStick(0, 0) PPCancel(" .. EYE .. ")"}, {"wait", 2.5},
    {"run", "PPWho('D own character after the eye', 'own')"},

    -- E
    {"run", "PPCast(" .. CONSTRUCT .. ")"}, {"wait", 4},
    {"run", "PPWho('E construct', 'vehicle', " .. CONSTRUCT .. ")"},
    {"run", "PPRecord() PPStick(1, 0)"}, {"wait", 1}, {"run", "PPStrafed('E vehicle, stick right')"},
    {"shot", "E the construct"},
    {"run", "PPStick(0, 0) MadosQASecure('VehicleExit()')"}, {"wait", 1},
    {"run", "MadosQAPad()"}, {"cvar", "gamepadEnabled", "0"}, {"wait", 0.5},
    {"quit"},
}
