-- Measures what delays Auto Shot on the server. Run with
--   -Character Madoshunt -Place '1770.4,346.6,-62.2,6.09' -Sql scenarios\auto_shot_clip_setup.sql -TimeoutSeconds 420
-- With Auto Shot running on the Expert's Training Dummy, each test does one thing r seconds
-- before the next shot is due (a Multi-Shot, an Arcane Shot, or a short step) and logs how late
-- that shot then was. "CLIP" lines in MadosSelfTestLog are the table.
local DUMMY = "Expert's Training Dummy"

local function Log(text)
    table.insert(MadosSelfTestLog, "CLIP " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local queue = {}
local function Cast(spell, r) queue[#queue + 1] = { kind = "cast", spell = spell, r = r } end
local function Step(r, hold) queue[#queue + 1] = { kind = "move", r = r, hold = hold } end
for _, r in ipairs({ 1.5, 1.2, 1.05, 0.95, 0.85, 0.7, 0.4 }) do Cast("Multi-Shot", r) end
for _, r in ipairs({ 1.2, 0.9, 0.6, 0.3 }) do Cast("Arcane Shot", r) end
Step(1.0, 0.2) Step(0.6, 0.2) Step(0.45, 0.2) Step(0.3, 0.2) Step(0.3, 0.1)

local current, swings = nil, 0
local driver = CreateFrame("Frame")
driver:RegisterEvent("PLAYER_SWING")
driver:RegisterEvent("UNIT_SPELLCAST_SENT")
driver:RegisterEvent("UNIT_SPELLCAST_START")
driver:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED")
driver:RegisterEvent("UNIT_SPELLCAST_FAILED")
driver:RegisterEvent("UI_ERROR_MESSAGE")

local function Ready(test)
    if test.kind ~= "cast" then return true end
    local start, duration = GetSpellCooldown(test.spell)
    return start ~= nil and (start == 0 or start + duration <= GetTime() + 1.0)
end

driver:SetScript("OnEvent", function(_, event, a, b, c)
    local now = GetTime()
    if event == "PLAYER_SWING" then
        if b ~= 2 then return end
        swings = swings + 1
        if current and current.done then
            Log(("RESULT %s r=%.2f: shot %.3f s late (interval %.3f, swing %.3f); did it %.3f after the shot before, %.3f before this one was due%s"):format(
                current.kind == "cast" and current.spell or ("step " .. current.hold), current.r,
                (now - current.t0) - current.duration, now - current.t0, current.duration,
                current.done - current.t0, current.t0 + current.duration - current.done,
                current.notes and ("; " .. table.concat(current.notes, ", ")) or ""))
            current = nil
            return
        end
        if not current and swings >= 3 and queue[1] and Ready(queue[1]) and queue[1].r < a - 0.1 then
            current = table.remove(queue, 1)
            current.t0, current.duration, current.at = now, a, now + a - current.r
        end
    elseif current and current.done and (event == "UI_ERROR_MESSAGE" or a == "player") then
        current.notes = current.notes or {}
        current.notes[#current.notes + 1] = ("%s %s +%.3f"):format(event:gsub("UNIT_SPELLCAST_", ""), tostring(event == "UI_ERROR_MESSAGE" and a or b), now - current.done)
    end
end)

driver:SetScript("OnUpdate", function()
    local now = GetTime()
    if not current then return end
    if not current.done and now >= current.at then
        current.done = now
        if current.kind == "cast" then
            MadosQASecure(("CastSpellByName(%q)"):format(current.spell))
        else
            MadosQASecure("StrafeLeftStart()")
            current.stop = now + current.hold
        end
    elseif current.stop and now >= current.stop then
        MadosQASecure("StrafeLeftStop()")
        current.notes = { ("stopped %.3f before the shot was due"):format(current.t0 + current.duration - now) }
        current.stop = nil
    end
end)

function ClipInfo()
    local speed = UnitRangedDamage("player")
    Log(("level %s, ranged speed %.3f, Multi-Shot known %s cast %s ms, Arcane Shot known %s, mana %s, %s tests queued"):format(
        tostring(UnitLevel("player")), speed or -1, tostring(IsSpellKnown(2643)), tostring(select(7, GetSpellInfo(2643))),
        tostring(IsSpellKnown(3044)), tostring(UnitPower("player")), #queue))
end

function ClipLeft()
    Log(("%d tests left, %d shots seen, auto shot %s, mana %s"):format(#queue + (current and 1 or 0), swings,
        tostring(IsAutoRepeatSpell(GetSpellInfo(75))), tostring(UnitPower("player"))))
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "ClipInfo()"},
    {"cvar", "rightClickAutoShot", "1"}, {"cvar", "autoRangedCombat", "1"},
    {"run", "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\")]])"}, {"wait", 1},
    {"run", "MadosQASecure([[InteractUnit('target')]])"},
    {"wait", 60}, {"run", "ClipLeft()"},
    {"wait", 60}, {"run", "ClipLeft()"},
    {"wait", 45}, {"run", "ClipLeft()"},
    {"run", "MadosQASecure('StopAttack() ClearTarget()')"}, {"wait", 2},
    {"quit"},
}
