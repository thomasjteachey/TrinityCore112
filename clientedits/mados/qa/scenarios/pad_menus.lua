-- Controller buttons on windows: none of them may be refused as an addon ("CenturionGamePad has been
-- blocked from an action only available to the Blizzard UI"). Run with
--   -Place '1773.6,337.3,-62.2,4.64' -Sql scenarios\soft_interact_setup.sql
-- (Undercity War Quarter, 4 yd in front of Derek the Undying). About 50 s.
-- MadosQAPad(0, 0, 0, 0, buttons) holds the pretend pad's buttons (XInput bits).
-- A  talk to Derek, B closes his window
-- B  the same with the bags open, and with Start
-- C  Start with nothing open: the radial menu; B closes it
-- D  the spellbook: D-pad to a spell, A casts it
-- E  the same B press run as an addon, as it was before the fix: refused, so the checks above can fail
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local NPC = "Derek the Undying"
local DOWN, RIGHT, START, B, A = 0x2, 0x8, 0x10, 0x2000, 0x1000

local function Log(text) table.insert(MadosSelfTestLog, "PM " .. text) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
local function Check(what, ok, detail)
    Log(("CHECK %s %s (%s)"):format(ok and "ok" or "FAIL", what, tostring(detail)))
end

local refused, what = 0, "nothing refused"
local listener = CreateFrame("Frame")
for _, event in ipairs({ "ADDON_ACTION_FORBIDDEN", "ADDON_ACTION_BLOCKED", "MACRO_ACTION_FORBIDDEN", "MACRO_ACTION_BLOCKED",
    "GOSSIP_SHOW", "TRAINER_SHOW", "UNIT_SPELLCAST_SENT", "UI_ERROR_MESSAGE" }) do
    listener:RegisterEvent(event)
end
listener:SetScript("OnEvent", function(_, event, a, b)
    Log(("%.2f %s %s %s"):format(GetTime(), event, tostring(a), tostring(b)))
    if event:find("_ACTION_") then refused, what = refused + 1, ("%s %s"):format(tostring(a), tostring(b)) end
end)

function PMPad(buttons) MadosQAPad(0, 0, 0, 0, buttons or 0) end
function PMDown() PMPad(DOWN) end
function PMRight() PMPad(RIGHT) end
function PMStart() PMPad(START) end
function PMA() PMPad(A) end
function PMB() PMPad(B) end
function PMTalk() MadosQASecure(('TargetUnit("%s") InteractUnit("target")'):format(NPC)) end
local function Window()
    if GossipFrame:IsShown() then return "GossipFrame" end
    if ClassTrainerFrame and ClassTrainerFrame:IsShown() then return "ClassTrainerFrame" end
end
function PMOpen(tag) Check(tag .. " window open", Window() and GetCVar("gamepadMenu") == "1", ("%s, gamepadMenu %s"):format(tostring(Window()), tostring(GetCVar("gamepadMenu")))) end
function PMClosed(tag) Check(tag .. " window closed", not Window(), Window()) end
function PMRefused(tag) Check(tag .. " not refused", refused == 0, what) end
function PMSelected()
    local _, frame = CenturionGamePadMenuCursor:GetPoint(1)
    return CenturionGamePadMenuCursor:IsShown() and frame and frame:GetName() or "none"
end
function PMSpell()
    Log("selected " .. PMSelected())
    Check("D a spell is selected", PMSelected():find("^SpellButton%d+$"), PMSelected())
end
function PMAsAddon()
    refused = 0
    CenturionGamePadMenu_Press("B")
    Check("E as an addon it is refused", refused > 0, what)
end

MadosSelfTestScenario = { {"wait", 12}, {"run", "PMPad()"}, {"wait", 1} }
local function Step(...) for _, s in ipairs({ ... }) do table.insert(MadosSelfTestScenario, s) end end
local function Press(button, after) Step({"run", "PM" .. button .. "()"}, {"wait", 0.15}, {"run", "PMPad()"}, {"wait", after or 0.6}) end

-- A
Step({"run", "PMTalk()"}, {"wait", 1.5}, {"run", "PMOpen('A')"}, {"shot", "A talking"})
Press("B")
Step({"run", "PMClosed('A')"}, {"run", "PMRefused('A')"}, {"shot", "A after B"})
-- B
Step({"run", "OpenBackpack() PMTalk()"}, {"wait", 1.5}, {"run", "PMOpen('B')"})
Press("B")
Press("B")
Step({"run", "PMClosed('B with bags')"}, {"run", "PMRefused('B with bags')"}, {"run", "CloseAllBags() PMTalk()"}, {"wait", 1.5})
Press("Start")
Step({"run", "PMClosed('B Start')"}, {"run", "PMRefused('B Start')"}, {"wait", 0.5})
-- C
Press("Start")
Step({"run", "CPM = CenturionGamePadRadial:IsShown() and 1 or 0"}, {"shot", "C radial"})
Press("B")
Step({"run", "PMRadial()"}, {"run", "PMRefused('C')"})
-- D
Step({"run", "MadosQASecure('ToggleSpellBook(BOOKTYPE_SPELL)')"}, {"wait", 1})
Step({"run", "PMRefused('D open')"}, {"run", "PMToSpell()"}, {"wait", 4}, {"run", "PMSpell()"}, {"shot", "D spell selected"})
Press("A", 1)
Step({"run", "PMRefused('D A on a spell')"})
Press("B")
Step({"run", "PMRefused('D close')"})
-- E
Step({"run", "PMTalk()"}, {"wait", 1.5}, {"run", "PMAsAddon()"}, {"wait", 0.5}, {"shot", "E refused"}, {"run", "MadosQAPad()"}, {"wait", 0.5}, {"quit"})

function PMRadial() Check("C Start opened the radial menu, B closed it", CPM == 1 and not CenturionGamePadRadial:IsShown(), CPM) end

-- walks the D-pad over the window until a spell is selected
local walker, tries, at, held = CreateFrame("Frame"), 0, 0, false
walker:Hide()
walker:SetScript("OnUpdate", function(self)
    if GetTime() < at then return end
    at = GetTime() + 0.1
    if held then held = false PMPad() return end
    if PMSelected():find("^SpellButton%d+$") or tries >= 16 then self:Hide() return end
    tries, held = tries + 1, true
    Log("at " .. PMSelected())
    if tries % 2 == 1 then PMDown() else PMRight() end
end)
function PMToSpell() walker:Show() end
