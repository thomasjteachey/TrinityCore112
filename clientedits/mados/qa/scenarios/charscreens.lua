-- A glue script (roster.ps1 -Script charscreens.lua): the character screen's choices. The group at each battleground for
-- both sides, the classic screen, ten characters, another window shape, the creation screen and back. CHECK lines say what
-- held, FPS and LOAD lines what it cost.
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
local function Standing() return DevCharacterScreen() end
local function Stand(count, label)
    local from = now
    worst = 0
    wait(0)
    while Standing() ~= count and now - from < 20 do wait(0) end
    DevGlueReport(("LOAD %s: %.1f s, longest frame %.0f ms"):format(label, now - from, worst * 1000))
    Check(Standing() == count, ("%s: %d of %d stand there"):format(label, Standing(), count))
    wait(1)
end
local function Fps(label)
    local from, first = now, frames
    wait(2)
    DevGlueReport(("FPS %s: %.0f"):format(label, (frames - first) / (now - from)))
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
local PLACES = { "Warsong Gulch", "Arathi Basin", "Battle for Gilneas", "Twin Peaks" }

local script = coroutine.create(function()
    for _, limit in ipairs({"useMaxFPS", "useMaxFPSBk", "useTargetFPS"}) do SetCVar(limit, 0) end
    wait(4)
    Check(not CharacterGroupButton, "no button for it on this screen")
    Want("ten", 10)
    for place, name in ipairs(PLACES) do
        DevCharacterScreen("1", tostring(place))
        Stand(10, name .. ", ten")
        Shoot(name .. ", ten")
        CharacterSelect_SelectCharacter(place + 3)
        wait(0.6)
        Shoot(name .. ", another walks to the front")
        wait(2)
        Shoot(name .. ", it stands in front")
        Fps(name .. ", ten")
    end
    DevCharacterScreen("0")
    Stand(0, "classic")
    Shoot("classic")
    CharacterSelect_SelectCharacter(2)
    wait(2)
    Shoot("classic, the second")
    Check(Standing() == 0, "classic: nobody else stands there")
    Fps("classic")
    DevCharacterScreen("7", "9")
    Stand(10, "settings nobody can choose")
    Shoot("settings nobody can choose")
    Want("alliance", 5)
    for place, name in ipairs(PLACES) do
        DevCharacterScreen("1", tostring(place))
        Stand(5, name .. ", alliance")
        Shoot(name .. ", alliance")
    end
    -- The same shape of window: another one makes the client load this whole screen anew, and with it goes this script.
    SetCVar("gxResolution", "1280x720")
    RestartGx()
    wait(3)
    Stand(5, "1280x720")
    Shoot("1280x720")
    SetCVar("gxResolution", "1600x900")
    RestartGx()
    wait(3)
    SetGlueScreen("charcreate")
    wait(3)
    Shoot("creation screen")
    SetGlueScreen("charselect")
    wait(1)
    Stand(5, "back from the creation screen")
    Want("one", 1)
    DevCharacterScreen("1", "2")
    Stand(1, "one character, Arathi Basin")
    Shoot("one character, Arathi Basin")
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
