-- Sprays (client: WorldClient/Sprays.cpp and CenturionSprays.lua; server: Centurion.Sprays.*). Run through
-- sprays_run.sh, which puts the PART in and moves the character about over the realm's console (sprays_drive.sh).
--   1  Madosprobe: a wall and the ground in the Ruins of Lordaeron, a corpse in Deathknell, refusals, two boxes, the
--      window and the options, the throne room of Lordaeron; then an icon out of a box on the wall outside, left there.
--   2  Madoshunt, just after it: sees that spray, puts their own beside it, watches the first run out; dies and is
--      refused; the realm switches sprays off.
--   3  Madosprobe on a realm with the key at 0: nothing of it is there.
-- "CHECK ok" and "CHECK FAIL" lines are the result; every screenshot is logged as "shot N ...".
local PART = 1
local RUN = "by hand"     -- the runner puts a stamp in: the saved log goes on over the runs, this one's lines begin at it

local BOX, ZOMBIE = 35721, "Mindless Zombie"
local Secure = MadosQASecure

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f SPR %s"):format(GetTime(), text))
end
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
    return ok
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shotCount, burstUntil, burstNext, burstRate = 0, 0, 0, 12
local function Shot(label)
    shotCount = shotCount + 1
    Log(("shot %d %s"):format(shotCount, label))
    Screenshot()
    coroutine.yield(0.15)       -- it is taken at the end of the frame
end
local function Burst(label, seconds)
    Log(("burst %s from shot %d"):format(label, shotCount + 1))
    burstNext, burstUntil = GetTime(), GetTime() + seconds
end

-- The realm's words, as the Lua side gets them.
local said = {}
local listener = CreateFrame("Frame")
listener:RegisterEvent("CHAT_MSG_ADDON")
listener:SetScript("OnEvent", function(_, _, prefix, message)
    if prefix == "CCGAME" and message:find("^SPRAY:") then
        table.insert(said, message)
        Log("realm: " .. message:sub(1, 120))
    end
end)
local function Heard(pattern)
    for _, message in ipairs(said) do
        if message:find(pattern) then return message end
    end
end

-- The test is one long thread; these wait inside it.
local thread, wakeAt = nil, 0
local function Wait(seconds) coroutine.yield(seconds) end
local function Until(seconds, test)
    local limit = GetTime() + seconds
    while not test() do
        if GetTime() > limit then return false end
        Wait(0)
    end
    return true
end
local function Hears(pattern, seconds)
    local ok = Until(seconds or 3, function() return Heard(pattern) end)
    return ok and Heard(pattern)
end

-- ------------------------------------------------------------------ the camera and the feet
SetCVar("cameraViewBlendStyle", 2)
SetCVar("cameraSmoothStyle", 0)
SetCVar("cameraDistanceMoveSpeed", 50)
local VIEWS = { [2] = { 10, 5.55 }, [3] = { 20, 5.55 }, [4] = { 30, 13.88 } }      -- the game's own: pitch, distance
local looking, flipped = "", 0
local function Look(yaw, pitch, distance)
    local view = pitch < 15 and 2 or pitch < 25 and 3 or 4
    if looking ~= view .. " " .. distance then
        looking = view .. " " .. distance
        SetView(view)
        local off = distance - VIEWS[view][2]
        if off > 0 then CameraZoomOut(off) else CameraZoomIn(-off) end
    end
    FlipCameraYaw(yaw - flipped)
    flipped = yaw
end

local function Turn(yaw)
    local function Off()
        return (yaw - GetPlayerFacing() + math.pi) % (2 * math.pi) - math.pi
    end
    local side = Off() > 0 and "Left" or "Right"
    if math.abs(Off()) > 0.05 then
        Secure("Turn" .. side .. "Start()")
        Until(3, function()
            local off = Off()
            return math.abs(off) < 0.05 or (off > 0) ~= (side == "Left") and math.abs(off) < 1
        end)
        Secure("Turn" .. side .. "Stop()")
    end
end

-- The nearest upright surface around, by rays from the head; one that is flat for three yards if there is any.
local function FindWall(reach)
    local best
    for step = 0, 71 do
        local yaw = step * math.pi / 36
        local x, y, z, nx, ny, nz = MadosQASprayRay(yaw, reach)
        if nx and math.abs(nz) < 0.25 and -(nx * math.cos(yaw) + ny * math.sin(yaw)) > 0.8 then
            local near, far = 0, reach
            for _ = 1, 9 do     -- how far: the shortest ray that still meets it
                local mid = (near + far) / 2
                if MadosQASprayRay(yaw, mid) then far = mid else near = mid end
            end
            local flat = true
            for side = -1, 1, 2 do
                local sx, sy, _, snx, sny = MadosQASprayRay(yaw + side * math.atan(1.5 / far), reach)
                flat = flat and snx ~= nil and snx * nx + sny * ny > 0.97 and math.abs((sx - x) * nx + (sy - y) * ny) < 0.2
            end
            if far > 2 and (not best or flat and not best.flat or flat == best.flat and far < best.far) then
                best = { yaw = yaw, far = far, nx = nx, ny = ny, flat = flat }
            end
        end
    end
    return best
end

local function GoToWall(reach, stop)
    local wall = FindWall(reach)
    if not Check(wall, "found a wall within " .. reach .. " yd") then return end
    Log(("%s wall %.1f yd away at yaw %.2f"):format(wall.flat and "flat" or "uneven", wall.far, wall.yaw))
    Turn(wall.yaw)
    if wall.far > stop then
        Secure("MoveForwardStart()")
        Until((wall.far - stop) / 7 + 1, function() return MadosQASprayRay(GetPlayerFacing(), stop) end)
        Secure("MoveForwardStop()")
    end
    wall = FindWall(stop + 6) or wall       -- square on
    Turn(math.atan2(-wall.ny, -wall.nx))
    Wait(0.3)
end

-- ------------------------------------------------------------------ spraying
local function Sprays()
    local list = {}
    while MadosQASprayInfo(#list + 1) do
        table.insert(list, (MadosQASprayInfo(#list + 1)))
    end
    return list
end
local function LogSprays(label)
    local list = Sprays()
    Log(("%s: %d spray(s)"):format(label, #list))
    for _, text in ipairs(list) do Log("  " .. text) end
    return list
end

local function Spray(label, number)
    SetCVar("sprayEmblem", number)
    said = {}
    local why = CenturionSprays_Spray()
    if not Check(why == nil, ("%s: the client sent it (%s)"):format(label, tostring(why))) then return end
    local answer = Hears("^SPRAY:ADD:%d+:1:" .. number .. ":")
    Check(answer, label .. ": the realm put it there")
    Wait(0.6)
    local list = LogSprays(label)
    local mine = 0
    local cover = 0
    for _, text in ipairs(list) do
        if text:find("mine 1") then
            mine = mine + 1
            cover = math.max(cover, tonumber(text:match("cover ([%d.]+)")) or 0)
        end
    end
    Check(cover > 0.3, ("%s: it lies on something, %.0f%% of it"):format(label, cover * 100))
    return answer, mine
end

local function Refused(why, text, send)
    said = {}
    MadosQASpraySend(send)
    Check(Hears("^SPRAY:NO:" .. why .. "$"), ("refused with %s: %s"):format(why, text))
end

-- PUT:<emblem>:x:y:z:n:turn out of the last answer, moved along its normal and up.
local function PutLike(answer, number, off, up)
    local x, y, z, nx, ny, nz = answer:match("^SPRAY:ADD:%d+:1:%d+:([^:]+):([^:]+):([^:]+):([^:]+):([^:]+):([^:]+)")
    x, y, z, nx, ny, nz = tonumber(x), tonumber(y), tonumber(z), tonumber(nx), tonumber(ny), tonumber(nz)
    return ("PUT:%d:%.3f:%.3f:%.3f:%.4f:%.4f:%.4f:0"):format(number, x + nx * off, y + ny * off, z + nz * off + up, nx, ny, nz)
end

local function HasBinding()
    for i = 1, GetNumBindings() do
        if GetBinding(i) == "CENTURION_SPRAY" then return true end
    end
end

local function BagItems()
    local count, slot = 0, nil
    for i = 1, GetContainerNumSlots(0) do
        if GetContainerItemID(0, i) == BOX then
            count, slot = count + 1, slot or i
        end
    end
    return count, slot
end

local function OpenBox(label)
    local before, slot = BagItems()
    if not Check(slot, label .. ": there is a box in the bag") then return end
    said = {}
    Secure(("UseContainerItem(0, %d)"):format(slot))
    local got = Hears("^SPRAY:GOT:", 5)
    if not Check(got, label .. ": it held an icon") then return end
    Until(3, function() return BagItems() == before - 1 end)
    Check(BagItems() == before - 1, label .. ": the box is used up")
    local number, count = got:match("^SPRAY:GOT:(%d+):(%d+)$")
    local path, name, won = CenturionSprays_GetPicture(tonumber(number))
    Check(won, ("%s: icon %s (%s) is ours now, %s won"):format(label, number, tostring(name), count))
    return tonumber(number)
end

-- ------------------------------------------------------------------ the parts
local parts = {}

parts[1] = function()
    Check(Until(15, CenturionSprays_IsActive), "the realm has sprays")
    Check(HasBinding(), "the key is listed")
    Check(GetBindingKey("CENTURION_SPRAY") == nil, "the key is unbound")
    Check(GetCVar("sprayShowOthers") == "1", "other players' sprays show by default")
    Wait(4)
    UIParent:Hide()

    -- a wall outdoors
    GoToWall(45, 5)
    Look(0, 12, 7)
    Wait(0.5)
    Burst("wall", 2.5)
    Wait(0.7)
    local answer = Spray("wall", 1)
    Check(CenturionSprays_Spray() == "soon", "at once again: too soon")
    Wait(1.5)
    Shot("wall, from behind the player")
    Wait(1)
    Burst("wall, past it", 3)
    for step = 0, 40 do     -- the camera swings by: it must not flicker or swim
        Look(-55 + step * 2.75, 8, 7)
        Wait(0.07)
    end
    Look(0, 10, 0)
    Wait(0.5)
    Shot("wall, close")
    if answer then
        Wait(1.5)
        Refused("locked", "an icon that was not won", PutLike(answer, 150, 0, 0))
        Refused("far", "40 yards off", PutLike(answer, 2, 40, 0))
        Refused("far", "behind the wall", PutLike(answer, 2, -3, 0))
    end

    -- a slope, looked down on
    Look(150, 38, 8)
    Wait(4)
    Burst("ground", 2)
    Wait(0.5)
    local _, mine = Spray("ground", 10)
    Check(mine == 1, "the new one took the old one's place (" .. tostring(mine) .. ")")
    Wait(1.5)
    Shot("ground")

    -- a corpse: the console has put us beside a zombie
    local there = Until(60, function()
        Secure("TargetNearestEnemy()")
        return UnitName("target") == ZOMBIE and CheckInteractDistance("target", 3)
    end)
    if Check(there, "beside the zombie") then
        SetCVar("ragdollDeaths", 1)
        Look(20, 25, 9)
        local guid = UnitGUID("target")
        Secure("StartAttack()")
        Check(Until(15, function() return UnitIsDead("target") or not UnitExists("target") end), "the zombie is dead")
        Wait(3.5)
        local _, _, _, _, _, _, cx, cy, cz = MadosQARagdollInfo(guid)
        Log(("the corpse is at %s %s %s"):format(tostring(cx), tostring(cy), tostring(cz)))
        if cx then
            local away = math.sqrt((cx - 1936.4) ^ 2 + (cy - 1571.2) ^ 2)
            Turn(math.atan2(cy - 1571.2, cx - 1936.4))
            Look(0, 25, 8)
            if away > 5.5 then      -- the paint lands some five yards ahead
                Secure("MoveForwardStart()")
                Wait((away - 5) / 7)
                Secure("MoveForwardStop()")
            end
        end
        Wait(1)
        Look(0, 38, 7)
        Wait(0.5)
        Burst("corpse", 4.5)
        Wait(0.6)
        Spray("corpse", 7)
        Wait(0.6)
        for step = 0, 40 do
            Look(step * 1.75, 38, 7)
            Wait(0.05)
        end
        Wait(1)
        Shot("corpse, from the side")
    end

    -- indoors: the console takes us to the throne room
    local village = GetMinimapZoneText()
    if Check(Until(60, function() return GetMinimapZoneText() ~= village end), "in the throne room") then
        Wait(5)
        UIParent:Show()
        local first = OpenBox("first box")
        Wait(0.7)
        Shot("card of the first box")
        local second = OpenBox("second box")
        Wait(0.5)
        Check(first ~= second, "two boxes, two icons")
        if second then
            CenturionSpraysCard:Click()
            Check(tonumber(GetCVar("sprayEmblem")) == second, "a click on the card picks the icon")
        end

        InterfaceOptionsFrame_OpenToCategory(CenturionOptions.home)
        Wait(0.5)
        Shot("options, the pages")
        -- a page of its own, or a section of the home page (options-layout)
        local page = CenturionSpraysOptionsPanel or CenturionOptions.home
        CenturionOptions.Open(page)
        Wait(0.5)
        Shot("options")
        Check(page:IsVisible() and CenturionOptionsSpraysOthers and CenturionOptionsSpraysOthers:IsVisible(), "Sprays are on a page")
        Check(CenturionOptionsSpraysOthers and CenturionOptionsSpraysOthers:GetBottom() > page:GetBottom()
            and CenturionOptionsSpraysChoose:GetBottom() > page:GetBottom(), "and lie inside it")
        Check(CenturionOptionsSpraysOthers and CenturionOptionsSpraysOthers:GetChecked(), "the box on the options page is ticked")
        if CenturionOptionsSpraysOthers then
            CenturionOptionsSpraysOthers:Click()
            Check(GetCVar("sprayShowOthers") == "0", "unticked: the setting is off")
            CenturionOptionsSpraysOthers:Click()
            Check(GetCVar("sprayShowOthers") == "1", "ticked: the setting is on")
        end
        InterfaceOptionsFrame:Hide()
        if GameMenuFrame:IsShown() then HideUIPanel(GameMenuFrame) end
        CenturionSprays_Toggle()
        Wait(1)
        Shot("window, only won icons")
        CenturionSpraysFrameMine:Click()
        Wait(1)
        Shot("window, all icons")
        CenturionSpraysFrameSearch:SetText("sword")
        Wait(1)
        Shot("window, swords")
        CenturionSprays_Toggle()
        UIParent:Hide()

        GoToWall(45, 5)
        Look(0, 12, 7)
        Wait(0.5)
        Burst("indoors", 2.5)
        Wait(0.6)
        Spray("indoors", second or first or 3)
        Wait(1.5)
        Shot("indoors, a won icon")
        Look(0, 10, 0)
        Wait(0.5)
        Shot("indoors, close")
        Look(50, 12, 9)
        Wait(0.5)
        Shot("indoors, from the side")

        -- out again: the icon stays on the wall there for the second player
        SetMapToCurrentZone()
        local x, y = GetPlayerMapPosition("player")
        if Check(Until(60, function()
            SetMapToCurrentZone()
            local nx, ny = GetPlayerMapPosition("player")
            return math.abs(nx - x) + math.abs(ny - y) > 0.01
        end), "outside again") then
            Wait(4)
            GoToWall(45, 5)
            Look(0, 12, 7)
            Wait(0.5)
            Burst("a won icon", 2.5)
            Wait(0.6)
            Spray("a won icon", second or first or 3)
            Wait(1.5)
            Shot("a won icon on the wall")
        end
    end
end

parts[2] = function()
    Check(Until(15, CenturionSprays_IsActive), "the realm has sprays")
    Check(Until(10, function() return MadosQASprayInfo(1) end), "sees the spray that the other player left")
    Wait(4)
    local first = LogSprays("second player")[1]
    if first then
        Check(first:find("mine 0"), "it is somebody else's")
        local x, y = first:match(" at (%S+) (%S+) ")
        local dx, dy = tonumber(x) - 1774.2, tonumber(y) - 238.1
        Turn(math.atan2(dy, dx))
        UIParent:Hide()
        Look(0, 12, 7)
        local away = math.sqrt(dx * dx + dy * dy)
        if away > 8 then
            Secure("MoveForwardStart()")
            Wait((away - 7) / 7)
            Secure("MoveForwardStop()")
        end
        Wait(1)
        Shot("the other player's spray")
        SetCVar("sprayShowOthers", 0)
        Wait(0.5)
        Shot("other players' sprays off")
        SetCVar("sprayShowOthers", 1)
        Wait(0.3)
        Look(35, 10, 6)
        Wait(0.5)
        Burst("beside it", 2.5)
        Wait(0.6)
        Spray("beside it", 4)
        Check(#Sprays() == 2, "two sprays, one each")
        Wait(1.5)
        Look(0, 12, 8)
        Wait(1)
        Shot("both")
        local left = tonumber(Sprays()[1]:match("left ([%d.-]+)"))
        Log("the first has " .. tostring(left) .. " s left")
        if left and left < 160 then
            Wait(math.max(left - 4, 0))
            Burst("it fades", 5)
            Wait(5.5)
            local list = LogSprays("after its time")
            Check(#list == 1 and list[1]:find("mine 1"), "the first is gone after its time, ours is still there")
        end
        UIParent:Show()
    end

    -- the console drops us from a height
    if Check(Until(60, function() return UnitIsDeadOrGhost("player") end), "dead") then
        Wait(1)
        Check(CenturionSprays_Spray() == "dead", "the client refuses a dead player")
        Refused("dead", "a dead player", "PUT:1:1843.5:1590:93.3:0:0:1:0")
    end
    -- and switches sprays off
    if Check(Until(60, function() return not CenturionSprays_IsActive() end), "the realm switched sprays off") then
        Wait(0.5)
        Check(#Sprays() == 0, "no spray is left")
        Check(CenturionSprays_Spray() == "off", "the key does nothing")
        Check(not HasBinding(), "the key is not listed")
    end
end

parts[3] = function()
    Wait(12)
    Check(not CenturionSprays_IsActive(), "the realm has no sprays")
    Check(#said == 0, "it was not asked and said nothing")
    Check(not HasBinding(), "the key is not listed")
    Check(CenturionSprays_Spray() == "off", "the key does nothing")
    CenturionSprays_Toggle()
    Check(not CenturionSpraysFrame, "the window does not open")
    InterfaceOptionsFrame_OpenToCategory(CenturionOptions.home)
    Wait(0.5)
    Check(not CenturionSpraysOptionsPanel and not CenturionOptions.home.sections.sprays, "the options have no Sprays")
    Shot("options without sprays")
    InterfaceOptionsFrame:Hide()
end

local driver = CreateFrame("Frame")
driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / burstRate, now)
        shotCount = shotCount + 1
        Screenshot()
    elseif burstUntil > 0 and now >= burstUntil then
        burstUntil = 0
        Log(("burst ends at shot %d"):format(shotCount))
    end
    if not thread or now < wakeAt then return end
    local ok, wait = coroutine.resume(thread)
    if not ok then Log("LUA ERROR " .. tostring(wait)) end
    if coroutine.status(thread) == "dead" then
        thread = nil
        Log(("RESULT part %d done, %d screenshots"):format(PART, shotCount))
        SprayTestDone = true
    else
        wakeAt = now + (wait or 0)
    end
end)

function SprayTestStart()
    Log("START " .. RUN)
    thread = coroutine.create(parts[PART])
end
-- The harness's own steps only start it and quit once it is through.
local quitter = CreateFrame("Frame")
quitter:SetScript("OnUpdate", function(self)
    if SprayTestDone then
        self:Hide()
        SprayTestQuit = GetTime() + 1
        driver:HookScript("OnUpdate", function()
            if SprayTestQuit and GetTime() > SprayTestQuit then
                SprayTestQuit = nil
                ForceQuit()
            end
        end)
    end
end)

MadosSelfTestScenario = {
    { "wait", 3 },
    { "run", "SprayTestStart()" },
}
