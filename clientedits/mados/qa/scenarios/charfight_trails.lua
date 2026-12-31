-- A glue script for charfight_trails.ps1: pictures of everybody in the battleground fight behind the character list who has the
-- trail of Sprint, Dash, Charge or Intervene behind them. The list is made of rogues and warriors, so that there are many.
local TRAILS = { "ribbontrail", "sprint_impact_chest", "chargetrail", "intervenetrail" }
local now, pauseLeft = 0, 0
local function wait(seconds) coroutine.yield(seconds) end
local function Check(ok, text) DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
local script = coroutine.create(function()
    DevGlueList("4 0 4 Runner", "2 0 4 Dasher", "1 0 4 Hurry", "2 0 1 Charger", "4 0 1 Stormer", "1 1 1 Rusher", "5 0 4 Quick", "3 0 1 Bolter")
    DevCharacterScreen("2", "0", "11")
    wait(1)
    local began = now
    while (CharacterFight() or 1) > 0 and now - began < 40 do wait(0) end
    Check(CharacterFight() == 0, ("the fight is on after %.1f s"):format(now - began))
    began = now
    local pictures, last, seen, frames = 0, 0, {}, 0
    while now - began < 45 and pictures < 14 do
        for file, x, y in DevCharacterFight():gmatch("trail (%S+) at (%-?[%d.]+) (%-?[%d.]+)") do
            for _, trail in ipairs(TRAILS) do
                if file:lower():find(trail, 1, true) then
                    seen[trail] = (seen[trail] or 0) + 1
                    frames = frames + 1
                    if now - last > (trail == "ribbontrail" and 1.5 or 0.3) and tonumber(x) < 0.75 then
                        pictures, last = pictures + 1, now
                        DevGlueReport(("shot %d: %s at %s %s, %.1f s"):format(pictures, trail, x, y, now - began))
                        Screenshot()
                    end
                end
            end
        end
        wait(0)
    end
    for trail, count in pairs(seen) do DevGlueReport(("TRAIL %s in %d frames"):format(trail, count)) end
    Check(pictures >= 3, ("%d pictures of trails"):format(pictures))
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
