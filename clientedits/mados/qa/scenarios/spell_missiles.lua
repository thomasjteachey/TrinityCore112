-- The missiles of Wrath and Serpent Sting (HD Spells): each three times, from the side and from behind. Madoshunt, CenturionDev, Gurubashi.
local C, DUMMY, NAME = { -13211, 275, 21.9 }, 32666, "Expert's Training Dummy"
local WRATH, STING, FAR = 5176, 1978, 26
local function L(s) table.insert(MadosSelfTestLog, ("%.2f MIS|%s"):format(GetTime(), (tostring(s):gsub("[\r\n]", " ")))) end
seterrorhandler(function(m) L("LUAERR|" .. tostring(m)) end)
ActionStatus:UnregisterAllEvents()
local function Sleep(t) coroutine.yield(t) end
local function Cmd(s) SendChatMessage(s, "SAY") end
local shots, done, failed = 0
local function Shot(label) Screenshot() shots = shots + 1 L(("SHOT %d|%s"):format(shots, label)) end
local ev = CreateFrame("Frame")
ev:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED") ev:RegisterEvent("UI_ERROR_MESSAGE") ev:RegisterEvent("CHAT_MSG_SYSTEM")
ev:SetScript("OnEvent", function(_, e, a, b)
    if e == "UNIT_SPELLCAST_SUCCEEDED" and a == "player" and b ~= "Auto Shot" then done = b L("CAST|" .. tostring(b))
    elseif e == "UI_ERROR_MESSAGE" then failed = a L("ERR|" .. tostring(a))
    elseif e == "CHAT_MSG_SYSTEM" then L("MSG|" .. tostring(a):gsub("|", " "):sub(1, 90)) end
end)
local function Cast(id, label, after)
    Cmd(".cooldown") Sleep(.6) done, failed = nil, nil
    local t0 = GetTime()
    MadosQASecure('CastSpellByName("' .. GetSpellInfo(id) .. '")')   -- by name: the character may know a higher rank
    while not done and GetTime() - t0 < 5 do Sleep(0) end
    if not done then L("POWER|" .. UnitPower("player") .. "|ammo " .. tostring(GetInventoryItemCount("player", 0)) .. "|usable " .. tostring(IsUsableSpell(GetSpellInfo(id))) .. "|range " .. tostring(IsSpellInRange(GetSpellInfo(id), "target"))) L("FAIL|" .. label .. "|never went off: " .. tostring(failed)) return end
    local t1 = GetTime()
    for _, t in ipairs(after) do while GetTime() - t1 < t do Sleep(0) end Shot(label .. (" +%.2f"):format(GetTime() - t1)) end
    MadosQASecure("StopAttack()") Sleep(1.4)
end
local had
local function Main()
    had = IsSpellKnown(STING)
    L("WHO|" .. GetRealmName() .. "|" .. UnitName("player"))
    if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
    Cmd((".go xyz %f %f %f 0 3.14159"):format(C[1] + FAR, C[2], C[3])) Sleep(8)
    Cmd(".gm off") Cmd(".npc add temp " .. DUMMY) Sleep(1)
    Cmd((".go xyz %f %f %f 0 0"):format(C[1], C[2], C[3])) Sleep(3)
    Cmd(".learn " .. WRATH) Cmd(".learn " .. STING) Sleep(1.5) Cmd(".cheat god on") Sleep(.5)
    UIParent:Hide()
    SetCVar("cameraDistanceMax", 30) CameraZoomIn(50) CameraZoomOut(17) FlipCameraYaw(90) Sleep(2)
    MadosQASecure('TargetUnit("' .. NAME .. '", 1)') Sleep(.5) L("TARGET|" .. tostring(UnitName("target")))
    if not UnitExists("target") then return end
    Cast(WRATH, "wrath side", { .1, .25, .4, .55 })
    Cast(WRATH, "wrath side", { .15, .3, .45, .6 })
    Cast(STING, "sting side", { .05, .12, .2, .3 })
    Cast(STING, "sting side", { .08, .16, .25, .35 })
    CameraZoomIn(50) CameraZoomOut(5) FlipCameraYaw(-70) Sleep(2)
    Cast(WRATH, "wrath behind", { .1, .25, .4, .55 })
    Cast(STING, "sting behind", { .05, .12, .2, .3 })
end
local co, due = nil, 0
local pump = CreateFrame("Frame")
function MissilesStart()
    co = coroutine.create(function()
        Main() UIParent:Show()
        Cmd(".unlearn " .. WRATH) if not had then Cmd(".unlearn " .. STING) end Cmd(".cheat god off")
        for i = 1, 4 do
            MadosQASecure("ClearTarget()") MadosQASecure('TargetUnit("' .. NAME .. '", 1)') Sleep(.4)
            if UnitName("target") ~= NAME then L("dummies removed: " .. (i - 1)) break end
            Cmd(".npc delete") Sleep(.6)
        end
        Sleep(1.5) L("DONE")
    end)
    pump:SetScript("OnUpdate", function()
        if GetTime() < due then return end
        local ok, wait = coroutine.resume(co)
        if not ok then L("LUAERR|driver: " .. tostring(wait)) end
        if not ok or coroutine.status(co) == "dead" then pump:SetScript("OnUpdate", nil) ForceQuit() return end
        due = GetTime() + (wait or 0)
    end)
end
MadosSelfTestScenario = { { "wait", 8 }, { "run", "MissilesStart()" } }
