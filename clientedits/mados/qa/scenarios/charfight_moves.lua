-- A glue script for charfight_moves.ps1: nobody casts, shoots or strikes at somebody behind it; a hunter on the run turns in the
-- air for that; an assassination rogue with daggers stabs in the back, and mostly that; and a disk that never comes to rest does not keep the loading
-- picture there.
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local function Select(name)
    local index
    for i = 1, GetNumCharacters() do if (GetCharacterInfo(i) or ""):find(name, 1, true) then index = i end end
    for row = 1, 40 do
        local entry = _G["CharSelectCharacterButton" .. row]
        if index and entry and entry:IsShown() and entry:GetID() == index then entry:Click() return end
    end
    Check(false, name .. " is not in the list")
end
local function Load(field, most)
    local began = now
    DevCharacterScreen("2", "0", tostring(10 + field))
    wait(0)
    while (CharacterFight() or 0) > 0 and now - began < most do wait(0) end
    return now - began, CharacterFight() == 0
end
-- What the one the camera is on does, and a picture of it whenever "what" comes up in its part of the report.
local function Follow(who, field, seconds, what)
    local began, last, shots, turns, stabs, report, part = now, -10, 0, 0, 0, "", ""
    local was = false
    while now - began < seconds do
        report = DevCharacterFight()
        local slot = report:match("camera on (%-?%d+)")
        part = report:match(" | " .. slot .. " ([^|]*)") or ""
        local count = tonumber(part:match("stabs (%d+)") or 0)
        local turning = part:find("turning", 1, true) ~= nil
        if turning and not was then turns = turns + 1 end
        if (what == "turning" and turning and not was) or (what == "stabs" and count > stabs) then
            if now - last > 2 and shots < 6 then
                DevGlueReport(("shot %s %s in field %d after %.0f s: %s"):format(who, what, field, now - began, part))
                for _ = 1, 4 do
                    wait(0.1)
                    Screenshot()
                end
                last, shots = now, shots + 1
            end
        end
        was, stabs = turning, count
        wait(0)
    end
    DevGlueReport(("FOLLOWED %s in field %d for %d s: %d turns in the air, %d stabs, now %s"):format(who, field, seconds, turns, stabs, part))
    return turns, stabs, part, report
end
local script = coroutine.create(function()
    wait(1)
    local turns, stabs, part, report = 0, 0
    for _, field in ipairs(FIELDS) do
        local took, on = Load(field, 25)
        Check(on, ("field %d after %.1f s"):format(field, took))
        for who, what in pairs({[HUNTER] = "turning", [ROGUE] = "stabs"}) do
            Select(who)
            wait(1)
            local a, b, c, d = Follow(who, field, SECONDS, what)
            turns, stabs, report = turns + (who == HUNTER and a or 0), stabs + (who == ROGUE and b or 0), d
            if who == ROGUE then
                Check(c:find("Assassination", 1, true) and c:find("dagger", 1, true), ("%s is an assassination rogue with daggers: %s"):format(who, c))
                Check(b == 0 or c:find("(85)", 1, true), "its Backstab is a thrust (animation 85)")
            end
        end
        Check(report:find("backwards 0,", 1, true), ("field %d: nobody did anything backwards (%s), %s turned in the air"):format(field, report:match("backwards %d+") or "?", report:match("turned in the air (%d+)") or "?"))
        Check(tonumber(report:match("turned in the air (%d+)") or 0) > 0, ("field %d: somebody turned in the air"):format(field))
        Check(report:find("crossed 0,", 1, true), ("field %d: nobody through a wall"):format(field))
        DevGlueReport("REPORT " .. report)
    end
    DevGlueReport(("hunter: %d turns in the air"):format(turns))
    Check(stabs >= 2 * #FIELDS, ("the rogue stabbed %d times"):format(stabs))
    -- pictures that are never all read, and then nothing that ever is
    for what, most in ipairs({6, 15}) do
        DevCharacterFightReads(what)
        local took, on = Load(14 - what, 25)
        DevCharacterFightReads(0)
        Check(on and took > (what == 1 and 3 or 11) and took < most, ("reading %s without end: the fight was there after %.1f s"):format(what == 1 and "pictures" or "anything", took))
        wait(3)
        report = DevCharacterFight()
        Check(not report:find("blows 0, spells 0", 1, true) and report:find("crossed 0,", 1, true), "and it is a real one: " .. report:sub(1, 300))
        Screenshot()
        wait(0.5)
    end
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
