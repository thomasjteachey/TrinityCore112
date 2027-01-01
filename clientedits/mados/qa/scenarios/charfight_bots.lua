-- A glue script for charfight_bots.ps1: the character screen's fight goes on for a minute at each of some places. The realm's
-- bots play it: they have to cast, heal, charge or blink; nobody falls, and nobody goes through a wall.
local FIELDS = {0, 1, 3}
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local frames, slowest = 0, 0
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
    wait(1)
    local ever = {falls = 0, spells = 0, blows = 0, heals = 0, leaps = 0, captures = 0}
    local turned, hidden, thoughts, report0 = 0, 0, {}, ""
    for _, field in ipairs(FIELDS) do
        local began = now
        DevCharacterScreen("2", "0", tostring(10 + field))
        wait(0)
        while (CharacterFight() or 0) > 0 and now - began < 25 do wait(0) end
        Check(CharacterFight() == 0, ("field %d after %.1f s"):format(field, now - began))
        local fought, report = now, ""
        frames, slowest = 0, 0
        for shot = 1, 12 do
            wait(5)
            if shot == 1 then Names() end
            report = DevCharacterFight()
            DevGlueReport(("shot field %d at %.0f s: %s"):format(field, now - fought, report))
            Screenshot()
            report0 = report
            local _, a = report:gsub(" turned", "")
            local _, b = report:gsub(" hidden", "")
            turned, hidden = turned + a, hidden + b
            thoughts[report:match("watched [^:]*: ([^|]*)") or "none"] = true
        end
        Check(true, ("field %d: %.0f frames a second, slowest %.0f ms"):format(field, frames / (now - fought), slowest * 1000))
        for what, sum in pairs(ever) do ever[what] = sum + tonumber(report:match(what .. " (%d+)") or 0) end
        Check(tonumber(report:match("spells (%d+)")) > 100 and report:find("falls 0,", 1, true), ("field %d: it is a real fight, and nobody falls"):format(field))
        Check(report:find("crossed 0,", 1, true), ("field %d: nobody through a wall (%s)"):format(field, report:match("crossed %d+") or "?"))
        Check(report:find("backwards 0,", 1, true), ("field %d: nobody casts, shoots or strikes backwards (%s), %s turned in the air"):format(field, report:match("backwards %d+") or "?", report:match("turned in the air (%d+)") or "?"))
        Check((tonumber(report:match("(%d+) stand")) or 0) >= 4, ("field %d: they all stand"):format(field))
    end
    Check(tonumber(report0:match("held (%d+)")) > 20, "states are held once they have begun: " .. report0:match("held %d+"))
    local kinds = 0
    for _ in pairs(thoughts) do kinds = kinds + 1 end
    Check(kinds >= 5, ("the watched one had %d different thoughts"):format(kinds))
    Check(ever.heals > 0 and ever.leaps > 0 and ever.blows > 100, ("heals %d, leaps %d, blows %d, captures %d"):format(ever.heals, ever.leaps, ever.blows, ever.captures))
    Check(true, ("seen turned %d times, hidden %d times"):format(turned, hidden))
    DevGlueReport("done")
    QuitGame()
end)
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, pauseLeft = now + elapsed, pauseLeft - elapsed
    frames, slowest = frames + 1, math.max(slowest, elapsed)
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then DevGlueReport("CHECK FAIL LUA ERROR " .. tostring(pause)); QuitGame() end
    pauseLeft = pause or 0
end)
