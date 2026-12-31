-- A glue script, started on the Eternity list (run_eternity_qa.ps1 with MADOS_DEV_GLUE_SCRIPT set to this file): the ways out
-- of a running battleground fight that stay on the glue screens. Another realm and back, the creation screen, and Back to the
-- login. Nothing is made or changed on either realm. The way into the world is charfight_world.lua's.
local now, frames, worst, pauseLeft = 0, 0, 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local shots = 0
local function Shoot(label)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.4)
end
local function Fights(label)
    local from = now
    worst = 0
    while DevCharacterScreen() < 6 and now - from < 40 do wait(0) end
    Check(DevCharacterScreen() >= 6, ("%s: %d stand after %.1f s, longest frame %.0f ms"):format(label, DevCharacterScreen(), now - from, worst * 1000))
    wait(4)
    DevGlueReport("FIGHT " .. label .. ": " .. DevCharacterFight())
    Shoot(label)
end
local function Over(label) Check(DevCharacterScreen() == 0, ("%s: %d stand"):format(label, DevCharacterScreen())) end
-- As the Change Realm button and the list behind it do.
local function Realm(name)
    CharacterSelect_ChangeRealm()
    wait(2.5)
    for category = 1, 6 do
        for index = 1, 20 do
            if GetRealmInfo(category, index) == name then
                RealmList:Hide()
                ChangeRealm(category, index)
                local from = now
                while GetServerName() ~= name and now - from < 15 do wait(0) end
                wait(1)
                Check(GetServerName() == name and GetNumCharacters() > 0, ("on the realm %s with %d characters"):format(tostring(GetServerName()), GetNumCharacters()))
                return
            end
        end
    end
    RealmList:Hide()
    Check(false, "no realm " .. name)
end

local script = coroutine.create(function()
    wait(3)
    DevCharacterScreen("2", "0")
    Fights("Eternity")
    Realm("CenturionDev")
    Fights("CenturionDev, from a running fight")
    Realm("Eternity")
    Fights("Eternity again")
    SetGlueScreen("charcreate")
    wait(3)
    Over("the creation screen")
    Shoot("the creation screen, its own light and picture")
    SetGlueScreen("charselect")
    Fights("back from the creation screen")
    DevCharacterScreen("1", "0")
    wait(3)
    Shoot("the group after a fight")
    DevCharacterScreen("0")
    wait(2)
    Shoot("classic after a fight")
    DevCharacterScreen("2", "0")
    Fights("the last one")
    CharacterSelect_Exit()
    wait(4)
    Over("the login screen")
    Shoot("the login screen, its own light and picture")
    -- For the next test in this profile.
    SetCVar("characterGroup", "1")
    DevGlueReport("done")
    QuitGame()
end)

CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, frames, worst = now + elapsed, frames + 1, math.max(worst, elapsed)
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        Check(false, "LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
