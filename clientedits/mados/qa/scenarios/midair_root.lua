-- A stun or a root that lands in mid-air (client: CMovement_C::Root). On Eternity the character drops straight down;
-- on Centurion it finishes the jump and is held when it lands. A knock-back that stuns with the same hit throws its
-- victim on both. Run with -Place '-13204,275,21.9,0' -Sql midair_root_setup.sql, afterwards midair_root_cleanup.sql.
-- The client's data decides which rule it plays: a pack with CenturionBuild.txt = 12343 in Data\patch-{.MPQ makes any
-- realm play Eternity's. MIDAIR_DEATH = true (a line put in front of this file) runs only the death trial, which
-- leaves the character dead.
-- MIDAIR_REPEAT = 8 in the same place runs the stun on the way up that many times and nothing else.
-- Log: "MID|PASS or FAIL|trial|numbers". The last line gives the place where the client has the character; after the
-- logout the realm's characters table must have the same one.
-- on the character itself: a 1 s stun, a 1.5 s root. Not a spell with the attribute 0x80 (hidden): the client gives
-- it no place in the spellbook, and CastSpellByID then does nothing at all.
local STUN, ROOT, SUICIDE = 47007, 62187, 7
local SNEEZE, KNOCKED = 31428, 68848
local FALLING, FAR, ROOTED, PENDING, DIRECTIONS = 0x1000, 0x2000, 0x800, 0x100000, 0xF
local eternity = select(2, GetBuildInfo()) == "12343"
local function L(text) table.insert(MadosSelfTestLog, "MID|" .. text) end
seterrorhandler(function(message) L("LUAERR|" .. tostring(message)) end)
local function Secure(code) MadosQASecure(code) end
local function Has(flags, bit_) return bit.band(flags, bit_) ~= 0 end

local samples, sampling = {}, false
local function Sample()
    local x, y, z, flags, fall, velocity, speed = MadosQAMovement()
    flags = flags and flags % 0x80000000            -- bit.band cannot take the top bit (status applied)
    if x and sampling then samples[#samples + 1] = { t = GetTime(), x = x, y = y, z = z, f = flags, fall = fall, v = velocity, s = speed } end
    return flags or 0
end
local function Sleep(seconds) local till = GetTime() + seconds while GetTime() < till do coroutine.yield() end end
local function Until(test, seconds)
    local till = GetTime() + seconds
    while GetTime() < till do
        if test(Sample()) then return true end
        coroutine.yield()
    end
    return false
end
local function Flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2) end

-- go: the key held down; delay: seconds from take-off to the cast; spell; throw: a QA event in place of the jump
local function Trial(name, t)
    Until(function(f) return not Has(f, FALLING + ROOTED + PENDING) end, 5)
    samples, sampling = {}, false
    if t.go then Secure(t.go .. "Start()") Sleep(0.35) end
    sampling = true
    if t.ground then
        Sample() Secure("CastSpellByID(" .. t.spell .. ")")
        Until(function(f) return Has(f, ROOTED) end, 1)
        local held = samples[#samples]
        Sleep(0.3) Sample()
        local slid = Flat(held, samples[#samples])
        L(((Has(held.f, ROOTED) and slid < 0.05) and "PASS" or "FAIL") .. "|" .. name .. ("|held=%s slid=%.2f"):format(tostring(Has(held.f, ROOTED)), slid))
    else
        if t.throw then MadosQAMovement(t.throw) else Secure("JumpOrAscendStart()") Secure("AscendStop()") end
        if not Until(function(f) return Has(f, FALLING) end, 1) then L("FAIL|" .. name .. "|never left the ground") end
        local up = #samples
        if t.spell then
            Until(function() return false end, t.delay)
            Secure("CastSpellByID(" .. t.spell .. ")")
        end
        Until(function(f) return not Has(f, FALLING) end, 3)
        local start, land, hit, top = samples[up], samples[#samples], nil, samples[up]
        for i = up, #samples do
            local s = samples[i]
            if s.z > top.z then top = s end
            if not hit and Has(s.f, PENDING) then hit = s end
        end
        local rise, still = 0, true
        if hit then
            for i = up, #samples do
                local s = samples[i]
                if s.t > hit.t and s.t < land.t then rise = math.max(rise, s.z - hit.z) still = still and not Has(s.f, DIRECTIONS) end
            end
        end
        local after = hit and Flat(hit, land) or -1
        local drops = eternity and not t.flies
        local ok
        if t.death then ok = Flat(start, land) > 4.5
        elseif not t.spell and t.throw ~= "throwstun" then ok = not hit and Flat(start, land) > (t.go == nil and not t.throw and -1 or 4.5)
        elseif not hit then ok = false
        elseif drops then ok = after < 0.05 and rise < 0.02 and still and Has(land.f, ROOTED)
        elseif t.go or t.throw then ok = after > 0.8 and Has(land.f, ROOTED)
        else ok = Has(land.f, ROOTED) end
        L(("%s|%s|air=%.2fs jump=%.2fyd top=%.2f hit=%s after_hit=%.2fyd rise_after_hit=%.2f fall_after_hit=%.2f landed_flags=%x frames=%d"):format(
            ok and "PASS" or "FAIL", name, land.t - start.t, Flat(start, land), top.z - start.z,
            hit and ("%.2fs"):format(hit.t - start.t) or "never", after, rise, hit and hit.z - land.z or 0, land.f, #samples - up))
        if t.trace then for i = up, #samples do local s = samples[i] L(("TRACE|%s|%.3f %.2f %.2f %x v=%.2f s=%.2f fall=%d"):format(name, s.t - start.t, Flat(start, s), s.z - start.z, s.f, s.v, s.s, s.fall)) end end
    end
    sampling = false
    if t.throw == "throwstun" then Sleep(0.3) MadosQAMovement("release") end
    if t.stay then return end
    if t.go and not t.death then       -- the key is still down: the character runs on when the stun ends
        local landed, last, story = GetTime(), nil, ""
        local on = Until(function(f)
            if f ~= last then story = story .. (" %.2fs:%x"):format(GetTime() - landed, f) last = f end
            return Has(f, DIRECTIONS) and not Has(f, ROOTED + PENDING)
        end, 4)
        if t.spell then L((on and "PASS" or "FAIL") .. "|" .. name .. ", then moves on|flags after landing" .. story .. (UnitDebuff("player", 1) and " still stunned" or "")) end
        if not on then                 -- a second press works only if the client let the key go (its window lost the focus)
            Secure(t.go .. "Start()")
            local again = Until(function(f) return Has(f, DIRECTIONS) end, 0.5)
            L("NOTE|" .. name .. "|" .. date("%H:%M:%S") .. (again and " the client had let the key go: its window lost the focus" or " the key was still held, and the character stood"))
        end
        Secure(t.go .. "Stop()")
    end
    Secure("TurnLeftStart()") Sleep(1.0) Secure("TurnLeftStop()") Sleep(0.3)
end

local function Main()
    Sleep(4)
    wipe(MadosSelfTestLog)                         -- a saved variable: the last run's lines are still in it
    L("BUILD|" .. tostring(select(2, GetBuildInfo())) .. (eternity and " Eternity's rule" or " stock rule"))
    for _, spell in ipairs({ STUN, ROOT, SUICIDE, MIDAIR_REPEAT and SNEEZE or STUN, MIDAIR_REPEAT and KNOCKED or STUN }) do
        if not IsSpellKnown(spell) then L("FAIL|setup|the character does not know spell " .. spell) end
    end
    if MIDAIR_DEATH then
        Trial("killed in a jump keeps the jump", { go = "MoveForward", spell = SUICIDE, delay = 0.05, death = true, trace = true })
        Sleep(1)
    elseif MIDAIR_REPEAT then
        for i = 1, MIDAIR_REPEAT do Trial("stun on the way up " .. i, { go = "MoveForward", spell = STUN, delay = 0.05 }) end
        -- Knocked down without a swing of its own to hide it: the animation (2 s) always plays, and outlasts or ties the stun.
        for i = 1, 4 do Trial("knockdown, 1 s stun " .. i, { go = "MoveForward", spell = SNEEZE, ground = true }) end
        for i = 1, 4 do Trial("knockdown, 2 s stun " .. i, { go = i % 2 == 0 and "MoveForward" or "StrafeLeft", spell = KNOCKED, ground = true }) end
        Until(function(f) return not Has(f, FALLING + ROOTED + PENDING) end, 5)
        Secure("TurnLeftStart()") Sleep(0.3) Secure("CastSpellByID(" .. SNEEZE .. ")")
        local held = Until(function(f) return Has(f, ROOTED) end, 1) and Until(function(f) return not Has(f, 0x10) end, 0.3)
        local on = Until(function(f) return Has(f, 0x10) end, 4)
        L((held and on and "PASS" or "FAIL") .. "|turn key held through a knockdown, then moves on|held=" .. tostring(held) .. " turns=" .. tostring(on))
        Secure("TurnLeftStop()") Sleep(0.5)
        Secure("MoveForwardStart()") Sleep(0.35) Secure("CastSpellByID(" .. SNEEZE .. ")")
        held = Until(function(f) return Has(f, ROOTED) end, 1) Sleep(0.3) Secure("MoveForwardStop()")
        local moved = Until(function(f) return Has(f, DIRECTIONS) end, 3)
        L((held and not moved and "PASS" or "FAIL") .. "|key let go during a knockdown, stands|held=" .. tostring(held) .. " moved=" .. tostring(moved))
    end
    if not MIDAIR_DEATH and (MIDAIR_ALL or not MIDAIR_REPEAT) then
        Trial("free jump", { go = "MoveForward" })
        Trial("stun on the way up", { go = "MoveForward", spell = STUN, delay = 0.05, trace = true })
        Trial("stun on the way down", { go = "MoveForward", spell = STUN, delay = 0.45 })
        Trial("root on the way up", { go = "MoveForward", spell = ROOT, delay = 0.05 })
        Trial("stun in a strafe jump", { go = "StrafeLeft", spell = STUN, delay = 0.05 })
        Trial("stun in a standing jump", { spell = STUN, delay = 0.05 })
        Trial("stun on the ground", { go = "MoveForward", spell = STUN, ground = true })
        Trial("knock-back", { throw = "throw" })
        Trial("knock-back that stuns", { throw = "throwstun", flies = true })
        Trial("stun during a knock-back", { throw = "throw", spell = STUN, delay = 0.2 })
        Trial("last drop", { go = "MoveForward", spell = ROOT, delay = 0.05, stay = true })
    end
    Sleep(0.7)
    local x, y, z, flags = MadosQAMovement()
    L(("END|%.3f %.3f %.3f %x"):format(x, y, z, flags))
    ForceQuit()
end
local main = coroutine.create(Main)
local frame = CreateFrame("Frame")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:RegisterEvent("UI_ERROR_MESSAGE")
frame:SetScript("OnEvent", function(self, event, ...)
    if event == "UI_ERROR_MESSAGE" then L("REFUSED|" .. tostring((...))) return end
    self:SetScript("OnUpdate", function()
        if coroutine.status(main) == "dead" then return end
        local ok, message = coroutine.resume(main)
        if not ok then L("LUAERR|" .. tostring(message)) ForceQuit() end
    end)
end)
MadosSelfTestScenario = { { "wait", MIDAIR_REPEAT and 320 or 90 }, { "quit" } }
