-- A glue script for charfight_fixes.ps1, run after a character has been in the world and logged out: the fight must not
-- hold on to anything of the world it left, its black picture covers the whole window, a crossbow is in the right hand,
-- and a guild tabard has its colours.
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local function Shoot(label) DevGlueReport("shot " .. label) Screenshot() wait(0.3) end
local function Pick(index)
    for row = 1, 40 do
        local entry = _G["CharSelectCharacterButton" .. row]
        if entry and entry:IsShown() and entry:GetID() == index then entry:Click() break end
    end
    Check(CharacterSelect.selectedIndex == index, "selected character " .. index)
end
local function Report() return DevCharacterFight() end
-- What the character screen itself has of a name over a head, and one of the same kind put in the middle by hand.
local function Names()
    local name = CharacterFightName1
    if not name then DevGlueReport("CHECK FAIL no name was ever made"); return end
    local left, bottom, width, height = name:GetRect()
    local a, b, w, h = CharacterSelect:GetRect()
    DevGlueReport(("NAME %s shown %s visible %s alpha %.2f at %s %s size %s %s, screen %s %s %s %s"):format(tostring(name:GetText()), tostring(name:IsShown()), tostring(name:IsVisible()),
        name:GetAlpha(), tostring(left), tostring(bottom), tostring(width), tostring(height), tostring(a), tostring(b), tostring(w), tostring(h)))
    for i, parent in ipairs({CharacterSelect, CharacterSelectUI}) do
        local probe = parent:CreateFontString(nil, "OVERLAY", "GlueFontNormalSmall")
        probe:SetPoint("CENTER", CharacterSelect, "CENTER", -100, 60 + 20 * i)
        probe:SetText("probe on " .. (parent:GetName() or "?"))
    end
end
local script = coroutine.create(function()
    local early = 0
    while (CharacterFight() or 1) > 0 and now < 40 do
        if now > 0.6 * (early + 1) and early < 3 then early = early + 1 Shoot("while it is read " .. early) else wait(0) end
    end
    Check(CharacterFight() == 0, ("after the world: the fight is on after %.1f s, %d stand there"):format(now, DevCharacterScreen()))
    wait(2)
    local report = Report()
    DevGlueReport("FIGHT " .. report)
    Check(report:find("left over 0", 1, true), "nothing left over of the world before")
    Names()
    local named = 0
    for index = 1, GetNumCharacters() do
        Pick(index)
        for i = 1, 5 do
            wait(i == 1 and 2 or 0.8)
            report = Report()
            named = named + (report:find("name 1", 1, true) and 1 or 0)
            Shoot(("character %d, %d: %s"):format(index, i, report))
        end
    end
    Check(named > GetNumCharacters() * 2, ("the watched one has its name over it, %d times"):format(named))
    Check(report:find("tabards waiting 0, unpainted 0", 1, true), "every tabard has its colours")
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
