-- A moonkin flaps its wings (Fly, 135) for the whole of every jump and of Feral Charge - Moonkin, in the druid's body and
-- in the owlkin's (Empowered Moonkin). Run with -Place '-13204,275,21.9,0' as Madosprobe; about 75 s.
-- The test account is a GM on the dev realm: the form comes from .aura, the owlkin's body from .morph (or, on a realm whose
-- server has it, from the talent: the "talent" lines). A leap along the server's parabola, as playerbots do it, is
-- Varian Leap (55054) at a dummy. Pictures: a jump and a charge in each body.
-- Log: "FLAP|PASS or FAIL|trial|numbers"; body/arms = share of the time in the air that each of them played Fly.
local MOONKIN, CHARGE, LEAP, TALENT, DUMMY = 24858, 83111, 55054, 81514, 32666
local FLY, CAST, FALLING = 135, 53, 0x1000
local function L(text) table.insert(MadosSelfTestLog, "FLAP|" .. text) end
seterrorhandler(function(message) L("LUAERR|" .. tostring(message)) end)
local function Say(text) SendChatMessage(text, "SAY") end
local function Secure(code) MadosQASecure(code) end
local function Sleep(seconds) local till = GetTime() + seconds while GetTime() < till do coroutine.yield() end end
local function Falling() local flags = select(4, MadosQAMovement()) return flags and bit.band(flags % 0x80000000, FALLING) ~= 0 end
local function Height() return (select(3, MadosQAMovement())) end
local function Form() return (select(3, MadosQAAnimation("player"))) end
local function Until(test, seconds)
    local till = GetTime() + seconds
    while GetTime() < till do if test() then return true end coroutine.yield() end
    return false
end

-- want: true = flaps from take-off to landing, false = never. start: takes off. air: something done in mid-air (after
-- `delay`), which may take the arms for a moment but not the body. spline: no falling flag, so it is judged by height.
local function Trial(name, want, start, t)
    t = t or {}
    Until(function() return not Falling() end, 4) Sleep(0.4)
    if t.before then t.before() end
    local ground = Height()
    local up = t.spline and function() return Height() > ground + 0.3 end or Falling
    start()
    if not Until(up, 3) then L("FAIL|" .. name .. "|never left the ground") return end
    local began, frames, body, arms, seen, shot, done = GetTime(), 0, 0, 0, {}, false, false
    while up() and GetTime() - began < 5 do
        local base, torso = MadosQAAnimation("player")
        frames = frames + 1
        if base == FLY then body = body + 1 end
        if base == FLY and (torso == -1 or torso == FLY) then arms = arms + 1 end
        local key = tostring(base) .. "/" .. tostring(torso)
        seen[key] = (seen[key] or 0) + 1
        if t.air and not done and GetTime() - began > (t.delay or 0.2) then done = true t.air() end
        if t.shot and not shot and GetTime() - began > t.shot then shot = true Screenshot() end
        coroutine.yield()
    end
    local lasted = GetTime() - began
    Sleep(0.25)
    local after = MadosQAAnimation("player")
    local list = {}
    for key, count in pairs(seen) do list[#list + 1] = key .. "x" .. count end
    -- the frame of the take-off itself may still show what was playing before
    local ok
    if want == "after" then ok = body < frames            -- leaves the form on the way: checked by its own line
    elseif want then ok = body >= frames - 2 and (t.air or arms >= frames - 2) and after ~= FLY
    else ok = body == 0 end
    L(("%s|%s|air=%.2fs frames=%d body=%d%% arms=%d%% landed=%s seen %s"):format(ok and "PASS" or "FAIL", name, lasted, frames,
        body * 100 / math.max(frames, 1), arms * 100 / math.max(frames, 1), tostring(after), table.concat(list, " ")))
end
local function Jump() Secure("JumpOrAscendStart()") Secure("AscendStop()") end
local function Charge() Secure("TargetUnit('player')") Say(".cast " .. CHARGE .. " triggered") end
local function Body(name)
    Trial(name .. ": standing jump", true, Jump, { shot = 0.35 })
    Trial(name .. ": running jump", true, function() Secure("MoveForwardStart()") Sleep(0.4) Jump() end)
    Secure("MoveForwardStop()")
    Trial(name .. ": Feral Charge", true, Charge, { shot = 1.0 })
end

local function Main()
    Sleep(4)
    wipe(MadosSelfTestLog)
    SetCVar("cameraDistanceMax", 15) CameraZoomIn(50) CameraZoomOut(9)
    Say(".gm on") Say(".unaura " .. TALENT) Say(".demorph") Sleep(1)
    Trial("no form: a jump is a jump", false, Jump)
    Say(".aura " .. MOONKIN)
    if not Until(function() return Form() == 31 end, 5) then L("FAIL|setup|no moonkin form") end
    Sleep(1)
    Body("druid")
    Trial("jump out of a cast pose", true, Jump, { before = function() MadosQAAnimation("player", CAST) end })
    Trial("keys pressed in the air", true, Jump, { air = function() Secure("StrafeLeftStart()") Sleep(0.1) Secure("StrafeLeftStop()") end })
    Trial("a cast in the air", true, Charge, { delay = 0.8, air = function() MadosQAAnimation("player", CAST) end })
    Trial("knocked back", false, function() MadosQAMovement("throw") end)
    Say(".npc add temp " .. DUMMY) Sleep(1)
    Secure("MoveBackwardStart()") Sleep(3.2) Secure("MoveBackwardStop()")
    Secure("TargetNearestEnemy()") if not UnitExists("target") then Secure("TargetNearest()") end
    L("NOTE|leap at|" .. tostring(UnitName("target")))
    Trial("leap along the server's parabola", true, function() Say(".cast " .. LEAP .. " triggered") end, { spline = true })
    Say(".morph 12237") Sleep(1.5)
    Body("owlkin")
    Trial("leaves the form in the air", "after", Charge, { delay = 0.5, air = function() Say(".unaura " .. MOONKIN) end })
    Say(".demorph") Sleep(1)
    -- The talent, on a server that has it: picture 5 is the druid's body, 6 the owlkin's (learned in the form).
    Say(".aura " .. MOONKIN) Sleep(1.5) Screenshot() Sleep(0.5)
    Say(".aura " .. TALENT) Sleep(1.5) Screenshot() Sleep(0.5)
    Trial("talent: standing jump", true, Jump)
    Say(".unaura " .. TALENT) Sleep(1.5) Screenshot() Sleep(0.5)
    Say(".unaura " .. MOONKIN) Say(".gm off") Sleep(1)
    L("END")
    ForceQuit()
end
local main = coroutine.create(Main)
local frame = CreateFrame("Frame")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:SetScript("OnEvent", function(self)
    self:SetScript("OnUpdate", function()
        if coroutine.status(main) == "dead" then return end
        local ok, message = coroutine.resume(main)
        if not ok then L("LUAERR|" .. tostring(message)) ForceQuit() end
    end)
end)
MadosSelfTestScenario = { { "wait", 110 }, { "quit" } }
