-- A glue script for charfight_shots.ps1: in the battleground fight behind the character list something has to fly out of the
-- crossbow. The hunter with the crossbow is picked and watched for half a minute; whenever something is in the air there is
-- a picture, and eight seconds are filmed ("burst"). The report counts what was loosed, what had nothing to be seen, and what the world draws of it.
local HUNTER = "Madoshunt"
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local script = coroutine.create(function()
    while (CharacterFight() or 1) > 0 and now < 40 do wait(0) end
    Check(CharacterFight() == 0, ("the fight is on after %.1f s"):format(now))
    local index
    for i = 1, GetNumCharacters() do if (GetCharacterInfo(i) or ""):find(HUNTER, 1, true) then index = i end end
    Check(index, "the hunter is number " .. tostring(index))
    for row = 1, 40 do
        local entry = _G["CharSelectCharacterButton" .. row]
        if entry and entry:IsShown() and entry:GetID() == index then entry:Click() break end
    end
    wait(2)
    local began, pictures, seen, names, report, last = now, 0, 0, {}, "", 0
    local shots, film, filmed = 0, nil, 0
    local function Shoot(what)
        shots = shots + 1
        DevGlueReport(("shot %d at %.2f s: %s"):format(shots, now - began, what))
        Screenshot()
    end
    while now - began < 35 do
        report = DevCharacterFight()
        local flying, loaded, visible, name = report:match("flying (%d+), loaded (%d+), seen (%d+) %(([^)]*)%)")
        if tonumber(visible) > 0 then
            seen = seen + 1
            names[name] = (names[name] or 0) + 1
        end
        local arrow = name:find("flight", 1, true)
        if arrow and not film then film = now end
        if film and now - film < 8 then
            if now >= film + filmed / 12 then filmed = filmed + 1 Shoot("burst " .. name) end
        elseif arrow and pictures < 10 and now - last > 1 then
            pictures, last = pictures + 1, now
            Shoot(report:match("thrown.-%)"))
        end
        wait(0)
    end
    local arrows = 0
    for name, frames in pairs(names) do arrows = arrows + (name:find("flight", 1, true) and frames or 0) end
    local bare = tonumber(report:match("bare (%d+)"))
    shots = tonumber(report:match("shots (%d+)"))
    DevGlueReport("FIGHT " .. report)
    for name, frames in pairs(names) do DevGlueReport(("FLEW %s in %d frames"):format(name, frames)) end
    Check(shots >= 5, shots .. " shots of bows, crossbows and guns")
    Check(bare == 0, bare .. " of them without anything to be seen")
    Check(arrows > 20, ("an arrow is seen in the air in %d frames, anything at all in %d"):format(arrows, seen))
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
