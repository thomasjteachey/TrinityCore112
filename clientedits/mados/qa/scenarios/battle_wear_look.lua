-- Battle wear (client: battleWear; Object/ObjectClient/UnitBattleWear.cpp), how it looks. Madosprobe, open ground by day:
--   -Place '-1777.2,-198.8,-9.0,0.8' -Map 1 -TimeoutSeconds 240
-- The amounts are set by hand (MadosQAWear) and held. From the front and from behind: clean, blood, mud, snow, all
-- three, each at half and at full; the face close up, the camera so close that the character fades, the setting at 0.
-- With -Sql scenarios\battle_wear_stealth_setup.sql it logs in stealthed and looks at that first: nothing may show, and it
-- does once the stealth is off. battle_wear_sheet.py lays the pictures out in one; the races are in battle_wear_crowd.lua.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f WEAR %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture

local shots, script, wake = 0, nil, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label)
    shots = shots + 1
    Log(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.35)
end
local Secure = MadosQARagdollSecure or MadosQASecure
local function Info() return MadosQAWearInfo("player") end
local function Set(blood, mud, snow) MadosQAWear("player", blood, mud, snow, true) end

CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)

local STATES = {
    { "clean", 0, 0, 0 }, { "blood-half", 0.5, 0, 0 }, { "blood", 1, 0, 0 }, { "mud-half", 0, 0.5, 0 }, { "mud", 0, 1, 0 },
    { "snow-half", 0, 0, 0.5 }, { "snow", 0, 0, 1 }, { "all", 0.8, 0.8, 0.8 },
}

function WearLook()
    script = coroutine.create(function()
        local blood, mud, snow, shown, ground = Info()
        Check(blood ~= nil, "the player is remembered")
        Log(("battleWear starts at %s, ground %s, head %s"):format(GetCVar("battleWear"), tostring(ground), tostring(select(10, Info()))))
        Check(select(9, Info()) == 1, "the head is found")
        SetCVar("battleWear", "1")
        CameraZoomIn(50)
        wait(1.5)
        CameraZoomOut(3.6)
        FlipCameraYaw(160)
        wait(1.5)
        if UnitBuff("player", GetSpellInfo(58984)) then
            Set(1, 1, 1)
            wait(1.5)
            Check(select(4, Info()) == 0, "nothing shows in stealth")
            Shot("stealth")
            Secure("CancelUnitBuff('player', GetSpellInfo(58984))")
            wait(3)
            Check(select(4, Info()) == 1, "it shows out of stealth")
            Shot("out of stealth")
        end
        for side = 1, 2 do
            for _, s in ipairs(STATES) do
                Set(s[2], s[3], s[4])
                wait(side == 1 and 1.6 or 0.5)       -- the first time, the pipelines come one by one
                Shot((side == 1 and "front " or "back ") .. s[1])
            end
            FlipCameraYaw(180)
            wait(0.6)
        end
        -- The face, close.
        CameraZoomIn(2.2)
        Set(1, 1, 1)
        wait(1)
        Shot("face all")
        CameraZoomOut(2.2)
        CameraZoomIn(3.0)
        wait(1.2)
        Check(select(4, Info()) == 1, "the camera's own fade takes nothing off")
        Shot("camera very close")
        CameraZoomOut(3.0)
        wait(1)
        SetCVar("battleWear", "0")
        wait(0.6)
        Check(Info() == nil, "at 0 nothing is remembered")
        Shot("off")
        SetCVar("battleWear", "0.5")
        wait(0.6)
        Set(1, 1, 1)
        wait(1.6)
        Shot("default strength")
        UIParent:Show()
        InterfaceOptionsFrame_OpenToCategory(CenturionGraphicsPacksPanel)
        wait(0.8)
        Shot("options page")
    end)
end

MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "10"}, {"cvar", "cameraSmoothStyle", "0"},
    {"cvar", "cameraSmoothTrackingStyle", "0"}, {"hideui"}, {"wait", 6},
    {"run", "WearLook()"}, {"wait", 75}, {"quit"},
}
