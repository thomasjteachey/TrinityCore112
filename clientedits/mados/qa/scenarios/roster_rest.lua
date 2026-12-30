-- A glue script, started on the Eternity list (run_eternity_qa.ps1 with MADOS_DEV_GLUE_SCRIPT set to this file): what else
-- the character screen does, with the group on it. Another realm and back, the names' colours, a body shape alone and in
-- the group, and other window shapes. Nothing is made or changed on either realm.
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
local function Standing()
    return select(3, GetCharacterGroup())
end
local function Stand(count, seconds, label)
    local from = now
    while (GetNumCharacters() ~= count or Standing() ~= math.min(10, count)) and now - from < seconds do wait(0) end
    Check(GetNumCharacters() == count and Standing() == math.min(10, count), ("%s: %d of %d stand there after %.1f s"):format(label, Standing(), GetNumCharacters(), now - from))
    wait(1)
end
-- As the Change Realm button and the list behind it do.
local function Realm(name, count)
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
                Stand(count, 20, name)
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
local function Window(size)
    SetCVar("gxResolution", size)
    RestartGx()
    wait(3)
    DevGlueReport(("window %s: the screen is %.0f by %.0f"):format(size, CharacterSelectUI:GetWidth(), CharacterSelectUI:GetHeight()))
end

local script = coroutine.create(function()
    wait(3)
    Stand(1, 10, "Eternity")
    if Realm("CenturionDev", 3) then
        Shoot("CenturionDev")
        local shape
        for index = 1, 3 do
            if GetCharacterInfo(index):match("^Madosshape") then shape = index end
        end
        CharacterSelect_SelectCharacter(shape or 3)
        wait(2.5)
        local colours = Colours()
        Shoot("body shape in the group")
        CharacterGroupButton:Click()
        wait(2)
        Check(colours == Colours() and colours ~= "", "the names have the same colours: " .. colours)
        Shoot("body shape alone")
        CharacterGroupButton:Click()
        Stand(3, 10, "all again")
        Window("1024x768")
        Stand(3, 10, "4:3")
        Shoot("4:3, three")
        DevGlueList("2 0 1 Aa", "6 0 1 Bb", "6 0 1 Cc", "2 0 1 Dd", "4 0 1 Ee", "8 0 1 Ff", "1 0 1 Gg", "5 1 8 Hh", "7 0 8 Ii", "3 0 2 Jj")
        Stand(10, 15, "4:3, ten")
        Shoot("4:3, ten")
        Window("1600x686")
        Stand(10, 10, "21:9, ten")
        Shoot("21:9, ten")
        Window("1600x900")
        Stand(10, 10, "16:9 again")
        Shoot("16:9 again")
        Realm("Eternity", 1)
        Shoot("Eternity again")
    end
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
