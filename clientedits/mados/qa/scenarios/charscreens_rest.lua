-- A glue script, started on the Eternity list (run_eternity_qa.ps1 with MADOS_DEV_GLUE_SCRIPT set to this file): what else
-- the character screen does with the group on it. Another realm and back, the names' colours, a body shape alone and in the
-- group. Nothing is made or changed on either realm. A window of another shape is not in here: the client then loads the
-- whole screen anew and this script is gone (that was looked at from outside on 2026-12-30, 1600x686: all stand there).
local now, pauseLeft = 0, 0
local function wait(seconds)
    coroutine.yield(seconds)
end
local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local shots = 0
local function Shoot(label)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.4)
end
local function Stand(label)
    local from = now
    local function all() return GetNumCharacters() > 0 and DevCharacterScreen() == math.min(10, GetNumCharacters()) end
    while not all() and now - from < 20 do wait(0) end
    Check(all(), ("%s: %d of %d stand there after %.1f s"):format(label, DevCharacterScreen(), GetNumCharacters(), now - from))
    wait(1)
end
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
                Check(GetServerName() == name, "on the realm " .. tostring(GetServerName()))
                Stand(name)
                return true
            end
        end
    end
    RealmList:Hide()
    Check(false, "no realm " .. name)
end
local function Colours()
    local all = ""
    for row = 1, GetNumCharacters() do
        local text = _G["CharSelectCharacterButton" .. row .. "ButtonTextName"]
        if text then all = all .. ("%s %.2f %.2f %.2f; "):format(text:GetText() or "", text:GetTextColor()) end
    end
    return all
end

local script = coroutine.create(function()
    wait(3)
    DevCharacterScreen("1", "1")
    Stand("Eternity")
    if Realm("CenturionDev") then
        for index = 1, GetNumCharacters() do
            if GetCharacterInfo(index):match("^Madosshape") then CharacterSelect_SelectCharacter(index) end
        end
        wait(2.5)
        local colours = Colours()
        Shoot("body shape in the group")
        DevCharacterScreen("0")
        wait(2)
        Check(DevCharacterScreen() == 0, "classic: nobody else stands there")
        Check(colours == Colours() and colours ~= "", "the names have the same colours: " .. colours)
        Shoot("body shape alone")
        DevCharacterScreen("1", "1")
        Stand("all again")
        Realm("Eternity")
        Shoot("Eternity again")
    end
    DevCharacterScreen("1", "0")
    DevGlueReport("done")
    QuitGame()
end)

CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now = now + elapsed
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
