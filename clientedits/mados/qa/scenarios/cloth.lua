-- Cloth and hair physics (client: clothPhysics; Engine/Source/Model2/M2Cloth.h). Run with
--   -Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -Sql cloth_setup.sql -TimeoutSeconds 420
-- and apply cloth_cleanup.sql afterwards. Open ground in Mulgore. Three outfits (a cape, a tabard, a robe with the hair
-- showing), each with the setting off, medium and full through the same run, turn, jump, turn back and stop; make_cloth_gifs.py
-- makes a GIF of each from the screenshots. The log says how far the cloth got from the animation's place. A close look at the
-- hair and a ride on a wolf come last.
local Secure = MadosQARagdollSecure or MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f CLOTH %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext = 0, 0, 0
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

local KINDS = { "cape", "robe", "tabard", "hair" }
local most = {}
local function Watch()
    if not MadosQAClothInfo then return end
    local info = { MadosQAClothInfo("player") }
    if not info[1] then return end
    for k = 1, 4 do
        most[k] = math.max(most[k] or 0, info[3 * k - 1])
        most.nodes = most.nodes or {}
        most.nodes[k] = info[3 * k - 2]
    end
end

local function Told(label, on)
    local text = {}
    for k = 1, 4 do
        if most.nodes and most.nodes[k] > 0 then
            table.insert(text, ("%s %d nodes, at most %.2f yd"):format(KINDS[k], most.nodes[k], most[k]))
        end
    end
    local ok = on == (#text > 0)
    Log(("CHECK %s %s: %s"):format(ok and "ok" or "FAIL", label, #text > 0 and table.concat(text, "; ") or "no swinging cloth"))
    most = {}
end

-- The steps run one after another; wait(seconds) in between.
local script, wake = nil, 0
local function wait(seconds)
    coroutine.yield(GetTime() + seconds)
end

local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
        if now + 1 / 12 >= burstUntil then Log(("burst ends at shot %d"):format(shotCount)) end
    end
    Watch()
    if script and now >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") else wake = at end
    end
end)

local function Course(label, value)
    SetCVar("clothPhysics", value)
    wait(1.0)
    most = {}
    Burst(label .. " " .. value, 7.6)
    wait(0.4)
    Secure("MoveForwardStart()")
    wait(1.6)
    Secure("TurnLeftStart()")
    wait(1.0)
    Secure("TurnLeftStop()")
    wait(0.5)
    Secure("JumpOrAscendStart()")
    wait(0.1)
    Secure("AscendStop()")
    wait(1.1)
    Secure("TurnLeftStart()")
    wait(1.0)
    Secure("TurnLeftStop()")
    wait(0.5)
    Secure("MoveForwardStop()")
    wait(1.5)
    Told(label .. " at " .. value, value ~= "0")
end

-- Nothing on the back over the cape, and no robe yet. In the game, not in the database: the realm fills empty slots with a
-- new field kit at the login.
local function Bare()
    for _, slot in ipairs({ 5, 16, 17 }) do
        if GetInventoryItemLink("player", slot) then
            Secure(("PickupInventoryItem(%d) PutItemInBackpack()"):format(slot))
            wait(1)
        end
        Log(("CHECK %s slot %d is empty"):format(GetInventoryItemLink("player", slot) and "FAIL" or "ok", slot))
    end
end

local errors = CreateFrame("Frame")
errors:RegisterEvent("UI_ERROR_MESSAGE")
errors:SetScript("OnEvent", function(_, _, text) Log("message: " .. tostring(text)) end)

local function Three(label)
    for _, value in ipairs({ "0", "0.5", "1" }) do Course(label, value) end
end

function ClothStart()
    Log(("clothPhysics starts at %s"):format(GetCVar("clothPhysics") or "?"))
    script = coroutine.create(function()
        CameraZoomIn(50)            -- the game remembers the last distance: from the eyes, then out
        wait(1.5)
        CameraZoomOut(5)
        Bare()
        Secure("EquipItemByName(3475)")
        ShowCloak(true)
        wait(2)
        Three("cape")
        Secure("EquipItemByName(23192)")
        ShowCloak(false)
        FlipCameraYaw(150)          -- seen from the front
        wait(2)
        Three("tabard")
        Secure("EquipItemByName(14136)")
        FlipCameraYaw(-100)         -- from the side
        wait(2)
        Three("robe")
        FlipCameraYaw(-30)          -- the hair, close
        CameraZoomIn(1.7)
        wait(1)
        Three("hair")
        -- Riding: the cape is on again.
        ShowCloak(true)
        CameraZoomOut(3)
        FlipCameraYaw(-20)
        Log(("the wolf: %s, known: %s"):format(GetSpellInfo(6653) or "?", IsSpellKnown(6653) and "yes" or "no"))
        Secure("CastSpellByName(GetSpellInfo(6653))")
        wait(5)
        Log("mounted: " .. (IsMounted() and "yes" or "no"))
        Course("ride", "1")
        -- At once, without a restart: off in the middle of a run is off.
        Secure("MoveForwardStart()")
        wait(1)
        SetCVar("clothPhysics", "0")
        wait(0.2)
        Log(("CHECK %s off takes effect at once"):format(MadosQAClothInfo("player") == nil and "ok" or "FAIL"))
        Secure("MoveForwardStop()")
        SetCVar("clothPhysics", "0.5")
        Secure("Dismount()")
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 6},
    {"run", "ClothStart()"},
    {"wait", 151},
    {"quit"},
}
