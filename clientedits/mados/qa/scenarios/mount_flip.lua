-- Acrobatics (94301) on a mount: one mounted jump in 256 turns the mount over with its rider, none without the aura.
-- MadosQAMountFlipOdds makes that one in 1 or in 3 here, after 12 jumps at the real odds.
-- Run with -Place '-13204,275,21.9,0' as Madosprobe ; about 60 s. The test account is a GM on
-- the dev realm: the aura comes from .aura, the mounts from .modify mount. Pictures: the first flip on each mount.
-- Log: "MFLIP|PASS or FAIL|trial|numbers". turn = how far round the mount got (0 to 1) in its flips.
local ACROBATICS, FALLING = 94301, 0x1000
local WOLF, KODO, GRYPHON = 14573, 14578, 17759
local function L(text) table.insert(MadosSelfTestLog, "MFLIP|" .. text) end
seterrorhandler(function(message) L("LUAERR|" .. tostring(message)) end)
local function Say(text) SendChatMessage(text, "SAY") end
local function Secure(code) MadosQASecure(code) end
local function Sleep(seconds) local till = GetTime() + seconds while GetTime() < till do coroutine.yield() end end
local function Falling() local flags = select(4, MadosQAMovement()) return flags and bit.band(flags % 0x80000000, FALLING) ~= 0 end
local function Turn() return (select(4, MadosQAAnimation("player"))) or 0 end
local function Until(test, seconds)
    local till = GetTime() + seconds
    while GetTime() < till do if test() then return true end coroutine.yield() end
    return false
end

-- One jump. Returns whether it left the ground, how far round it went, the turn left on landing, the time in the air.
local function Jump(pictures, midair)
    Secure("JumpOrAscendStart()") Secure("AscendStop()")
    if not Until(Falling, 1) then return false, 0, 0, 0 end
    local began, most, last, shot = GetTime(), 0, 0, 0
    while Falling() and GetTime() - began < 3 do
        last = Turn()
        if last > most then most = last end
        if pictures and last > 0 and GetTime() - shot > 0.09 then shot = GetTime() Screenshot() end
        if midair and last > 0.3 then midair() midair = nil end
        coroutine.yield()
    end
    local air = GetTime() - began
    Sleep(0.12)
    return true, most, last, air
end

-- want: flips expected or not. Stops early once `enough` flips were seen.
local function Trial(name, want, jumps, enough, pictures, midair)
    local made, flips, short, late, air = 0, 0, 0, 0, 0
    for _ = 1, jumps do
        local ok, most, last, time = Jump(pictures and flips == 0, midair)
        if ok then
            made = made + 1 air = air + time
            if most > 0 then
                flips = flips + 1
                if most < 0.9 then short = short + 1 end
                if last > 0 and last < 0.97 then late = late + 1 end
            end
        end
        if enough and flips >= enough then break end
    end
    local good = made > 0 and (want and flips > 0 and (enough or flips < made) or not want and flips == 0)
    if not midair then good = good and short == 0 and late == 0 end
    L(("%s|%s|jumps=%d flips=%d short=%d unfinished=%d air=%.2fs mounted=%s"):format(good and "PASS" or "FAIL", name, made, flips,
        short, late, air / math.max(made, 1), tostring(IsMounted())))
end
local function Mount(display) Say(".modify mount " .. display .. " 1") Sleep(1.5) end

local function Main()
    Sleep(4)
    wipe(MadosSelfTestLog)
    SetCVar("cameraDistanceMax", 15) SetCVar("UnitNameOwn", 1) SetCVar("cameraSmoothStyle", 0) CameraZoomIn(50) CameraZoomOut(9)
    MoveViewRightStart(1) Sleep(0.5) MoveViewRightStop()      -- from the side
    Say(".gm on") Say(".unaura " .. ACROBATICS) Sleep(0.5)
    Mount(WOLF)
    -- In a circle: a standing mount rears up instead of jumping.
    Secure("MoveForwardStart()") Secure("TurnLeftStart()") Sleep(0.3)
    MadosQAMountFlipOdds(1)
    Trial("wolf, no Acrobatics", false, 5)
    MadosQAMountFlipOdds(256)
    Say(".aura " .. ACROBATICS) Sleep(1)
    Trial("wolf, real odds (a flip here is a 1 in 20 fluke)", false, 12)
    MadosQAMountFlipOdds(3)
    Trial("wolf, one in three", true, 14, nil, true)
    MadosQAMountFlipOdds(1)
    Mount(KODO)
    Trial("kodo", true, 3, 1, true)
    Mount(GRYPHON)
    Trial("gryphon", true, 3, 1, true)
    Trial("dismounted in the flip", true, 3, 1, false, function() Say(".dismount") Dismount() end)
    Secure("TurnLeftStop()") Secure("MoveForwardStop()") Sleep(1)
    L((Turn() == 0 and "PASS" or "FAIL") .. "|on foot again|turn=" .. Turn() .. " mounted=" .. tostring(IsMounted()))
    Screenshot() Sleep(0.3)
    Say(".unaura " .. ACROBATICS) Say(".gm off") Sleep(1)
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
MadosSelfTestScenario = { { "wait", 170 }, { "quit" } }
