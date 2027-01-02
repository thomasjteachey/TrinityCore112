-- HD creatures switched off and on in the world, first with no spell effects in sight, then with lasting ones on four
-- creatures and the player. About 85 s, on a realm where the tester is a GM:
--   run_qa.ps1 -Exe <automation build> -Scenario scenarios\hd_creatures_switch.lua -Place '-13204,275,21.9,0' -TimeoutSeconds 150
-- with -Profile <a folder from make_own_packs_profile.ps1>: in the usual one the switch changes the installed client's own setting.
-- Before the fix (2027-01-01) the client froze for good on the first switch with effects on two or more units: the run ends in
-- TIMEOUT without a log, and CenturionOptions\ActiveTestPacks.txt still names hd-creatures. "CHECK ok/FAIL" lines are the verdict.
local HD_CREATURES = 1      -- its number in CenturionSetGraphicsPack, and its bit
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f HDSW %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local CREATURES = {
    { 1922, "Gray Forest Wolf", 324 },      -- Lightning Shield
    { 1108, "Mistvale Gorilla", 11426 },    -- Ice Barrier
    { 113, "Stonetusk Boar", 642 },         -- Divine Shield
    { 38, "Defias Thug", 974 },             -- Earth Shield
}

function HdSay(text) SendChatMessage(text, "SAY") end
function HdTarget(index) MadosQASecure(("TargetUnit('%s')"):format(CREATURES[index][2])) end
function HdGlow(index)      -- a command on the wrong target would leave nothing to test
    Check(UnitName("target") == CREATURES[index][2], "target is " .. tostring(UnitName("target")) .. ", want " .. CREATURES[index][2])
    HdSay(".aura " .. CREATURES[index][3])
end
function HdHasGlow(index, when)
    Check(UnitName("target") == CREATURES[index][2] and UnitAura("target", 1) ~= nil,
        ("%s: %s has %s"):format(when, CREATURES[index][2], tostring((UnitAura("target", 1)))))
end

local asked
function HdSwitch(on)
    asked = GetTime()
    Check(CenturionSetGraphicsPack(HD_CREATURES, on) and true or false, "switch " .. (on and "on" or "off") .. " accepted")
end
function HdSwitched(on, when)
    local active, status = CenturionGetGraphicsPacks()
    Check((active % 2 == 1) == on, ("%s: HD creatures %s, %.1f s after the click, status '%s', %.0f fps"):format(
        when, active % 2 == 1 and "on" or "off", GetTime() - asked, tostring(status), GetFramerate()))
end

MadosSelfTestScenario = { {"wait", 5}, {"run", "HdSay('.revive')"}, {"wait", 0.5}, {"run", "HdSay('.gm on')"}, {"wait", 0.5} }
local function Add(...) for _, step in ipairs({ ... }) do table.insert(MadosSelfTestScenario, step) end end
local function Run(code, wait) Add({ "run", code }, { "wait", wait }) end

for index, creature in ipairs(CREATURES) do
    Run(("HdSay('.go xyz %.1f %.1f 21.9 0 0')"):format(-13198, 263 + index * 5), 1)
    Run(("HdSay('.npc add temp noloot %d')"):format(creature[1]), 1)
end
Run("HdSay('.go xyz -13212 275.5 21.9 0 0')", 3)

Run("HdSwitch(false)", 4) Run("HdSwitched(false, 'no effects')", 0)
Run("HdSwitch(true)", 4) Run("HdSwitched(true, 'no effects')", 0)

for index in ipairs(CREATURES) do
    Run(("HdTarget(%d)"):format(index), 0.5)
    Run(("HdGlow(%d)"):format(index), 1)
    Run(("HdHasGlow(%d, 'before')"):format(index), 0)
end
Run("MadosQASecure('ClearTarget()')", 0.5) Run("HdSay('.aura 324')", 2)
Add({ "shot", "HD, effects" })
Run("HdSay('.go xyz -13204 275.5 21.9 0 0')", 7) Add({ "shot", "HD, effects settled" })      -- a fresh shield flares for a while: compare with this one

Run("HdSwitch(false)", 5) Run("HdSwitched(false, 'effects')", 0) Add({ "shot", "original, effects" })
Run("HdSwitch(true)", 5) Run("HdSwitched(true, 'effects')", 0) Add({ "shot", "HD again, effects" })

Run("HdSay('.unaura 324')", 0.5) Run("HdSay('.gm off')", 1)
Add({ "quit" })
