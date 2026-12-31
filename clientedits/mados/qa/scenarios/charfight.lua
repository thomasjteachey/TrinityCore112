-- A glue script (roster.ps1 -Script charfight.lua): the battleground fight behind the character screen, with one, ten and
-- fourteen characters. CHECK lines say what held, LOAD and FPS lines what it cost next to the classic screen, and FIGHT
-- lines what happened (CharacterFight::Report). It ends with the fight chosen, for charfight_world.lua.
local now, frames, worst, pauseLeft = 0, 0, 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local shots = 0
local function Shoot(label)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function Fight(label) DevGlueReport(("FIGHT %s: %s"):format(label, DevCharacterFight())) end
local function Fps(label, seconds)
    local from, first = now, frames
    worst = 0
    wait(seconds or 2)
    DevGlueReport(("FPS %s: %.0f, longest frame %.0f ms"):format(label, (frames - first) / (now - from), worst * 1000))
end
local function Want(set, count)
    DevGlueReport("WANT " .. set)
    for _ = 1, 20 do
        wait(1.5)
        GetCharacterListUpdate()
        local from = now
        repeat wait(0) until now - from > 1.5 or GetNumCharacters() == count
        if GetNumCharacters() == count then break end
    end
    Check(GetNumCharacters() == count, ("%s: %d characters on the list"):format(set, GetNumCharacters()))
end
-- From choosing it to the clear picture.
local function Begin(label)
    local from = now
    worst = 0
    wait(0)
    while (CharacterFight() or 0) > 0 and now - from < 40 do wait(0) end
    DevGlueReport(("LOAD %s: %.1f s, longest frame %.0f ms"):format(label, now - from, worst * 1000))
    Check(CharacterFight() == 0 and DevCharacterScreen() >= 5, ("%s: the fight is on, %d stand there"):format(label, DevCharacterScreen()))
end
-- A click on the entry in the list.
local function Pick(index)
    for row = 1, 40 do
        local entry = _G["CharSelectCharacterButton" .. row]
        if entry and entry:IsShown() and entry:GetID() == index then entry:Click() break end
    end
    Check(CharacterSelect.selectedIndex == index, ("a click on its entry selects character %d"):format(index))
end
-- Pictures one after another, for make_charfight_gif.py.
local function Film(seconds)
    local from = now
    while now - from < seconds do
        shots = shots + 1
        DevGlueReport(("FRAME %d %.3f"):format(shots, now))
        Screenshot()
        wait(0.05)
    end
end
local function Names() return (select("#", CharacterFight()) - 1) / 4 end

local script = coroutine.create(function()
    for _, limit in ipairs({"useMaxFPS", "useMaxFPSBk", "useTargetFPS"}) do SetCVar(limit, 0) end
    wait(4)
    DevCharacterScreen("0")
    wait(2)
    Fps("classic, one")
    DevCharacterScreen("2")
    Begin("one character")
    Check(Names() == 1, "its name is over its head")
    for i = 1, 6 do Shoot("one character, " .. i) wait(1) end
    Fps("one character", 5)
    Fight("one character")
    Want("ten", 10)
    wait(4)
    Check(tonumber(DevCharacterFight():match("(%d+) in the list")) == 10, "all ten are in the fight")
    for i = 1, 8 do Shoot("ten, " .. i) wait(1) end
    for _, index in ipairs({5, 2, 10}) do
        Pick(index)
        for _, moment in ipairs({0.3, 0.4, 0.5, 1.5}) do
            wait(moment)
            Shoot(("to character %d"):format(index))
        end
        Check(DevCharacterFight():find(("(%d in the list)"):format(index), 1, true), "the camera is on character " .. index)
    end
    Pick(1)
    wait(3)
    Film(4)
    for _, index in ipairs({6, 3}) do
        Pick(index)
        Film(5)
    end
    SetCharacterSelectFacing(GetCharacterSelectFacing() + 150)
    wait(1)
    Shoot("turned round")
    Fps("ten", 40)
    Fight("ten")
    local falls, captures = DevCharacterFight():match("falls (%d+), captures (%d+)")
    Check(tonumber(falls) > 5, "they fall: " .. falls)
    Check(tonumber(captures) > 0, "the flag changes hands: " .. captures)
    for i = 1, 6 do Shoot("later, " .. i) wait(2) end
    SetGlueScreen("charcreate")
    wait(3)
    Shoot("creation screen")
    SetGlueScreen("charselect")
    Begin("back from the creation screen")
    Shoot("back from the creation screen")
    DevCharacterScreen("1", "2")
    wait(6)
    Check(DevCharacterScreen() == 10 and not CharacterFight(), "the group after it: " .. DevCharacterScreen())
    Shoot("the group after it")
    Fps("group, ten")
    DevCharacterScreen("0")
    wait(3)
    Check(DevCharacterScreen() == 0 and not CharacterFightCover:IsShown(), "classic after it")
    Shoot("classic after it")
    Fps("classic, ten")
    DevCharacterScreen("2")
    Begin("again")
    Want("fourteen", 14)
    wait(5)
    Fight("fourteen")
    Shoot("fourteen")
    Fps("fourteen", 5)
    -- The same shape: another one makes the client load the whole screen anew, and this script is gone. That one is
    -- looked at from outside (shot-window.ps1): the fight has to begin again by itself.
    SetCVar("gxResolution", "1280x720")
    RestartGx()
    wait(3)
    Shoot("a smaller window")
    SetCVar("gxResolution", "1600x900")
    RestartGx()
    wait(3)
    Shoot("the first size again")
    Want("one", 1)
    wait(2)
    Check(tonumber(DevCharacterFight():match("(%d+) in the list")) == 1, "one again")
    Fight("one again")
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, frames, worst = now + elapsed, frames + 1, math.max(worst, elapsed)
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then Check(false, "LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
