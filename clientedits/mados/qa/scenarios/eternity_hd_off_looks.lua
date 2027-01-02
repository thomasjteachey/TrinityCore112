-- Eternity's looks with HD creatures off: the client is started without the pack, then it is switched on and off. About 45 s on
-- the Eternity realm, nobody is moved and nothing is spawned. The profile needs graphics settings of its own (in every other one
-- they are the installed client's): make an empty <folder>\Data, run make_own_packs_profile.ps1 -Profile <folder>, take
-- hd-creatures out of <folder>\CenturionOptions\ActiveTestPacks.txt, then
--   run_eternity_qa.ps1 -Exe <automation build> -Profile <folder> -Scenario eternity_hd_off_looks.lua
-- Before the fix (2027-01-01) the looks below were cubes without the pack: GetModel names an HD model. Look at the pictures too.
local BEAST_RIDER = -89799      -- SetCreature with this draws the look whose number follows
local LOOKS = {     -- look, its model without the HD pack, and with it
    { 632, "tiger", "nightsaber" },             -- Suc's cat
    { 2450, "boar", "boar_armor" },
    { 180, "raptor", "compy" },
    { 6774, "gnomebot", "gnomebot" },           -- its stock model is not in the realm's own table
    { 26528, "gnomespidertank02", "gnomespidertank02" },
    { 4527, "orcmale", "thrall" },
    { 2970, "humanfemale", "jaina2" },
    { 137293, "humanfemale", "humanfemale" },   -- the realm's own look: never changes
}
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f LOOK %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local board
function LookDraw()     -- new frames each time, as a unit that comes into sight gets a new model
    if board then board:Hide() end
    board = CreateFrame("Frame", nil, UIParent)
    board:SetFrameStrata("FULLSCREEN_DIALOG") board:SetAllPoints()
    local back = board:CreateTexture(nil, "BACKGROUND") back:SetAllPoints() back:SetTexture(0.25, 0.3, 0.4)
    local wide, high = UIParent:GetWidth() / 4, UIParent:GetHeight() / 2
    for index, look in ipairs(LOOKS) do
        local model = CreateFrame("PlayerModel", nil, board)
        model:SetWidth(wide) model:SetHeight(high - 20)
        model:SetPoint("TOPLEFT", ((index - 1) % 4) * wide, -math.floor((index - 1) / 4) * high)
        model:SetCreature(BEAST_RIDER, look[1])
        local name = board:CreateFontString(nil, "OVERLAY", "GameFontNormal")
        name:SetPoint("TOP", model, "BOTTOM") name:SetText(look[1])
        board[index] = model
    end
end
function LookCheck(hd, when)
    Check((CenturionGetGraphicsPacks() % 2 == 1) == hd, when .. ": HD creatures " .. (hd and "on" or "off"))
    for index, look in ipairs(LOOKS) do
        local path = board[index]:GetModel()
        local file = type(path) == "string" and path:lower():match("([^\\/]+)%.[^.]*$") or tostring(path)
        local want = hd and look[3] or look[2]
        Check(file == want, ("%s: look %d is %s, want %s"):format(when, look[1], tostring(path), want))
    end
end

MadosSelfTestScenario = { {"wait", 5} }
local function Part(hd, when)
    for _, step in ipairs({ {"run", "LookDraw()"}, {"wait", 3}, {"run", ("LookCheck(%s, '%s')"):format(tostring(hd), when)}, {"shot", when} }) do table.insert(MadosSelfTestScenario, step) end
end
local function Switch(hd) table.insert(MadosSelfTestScenario, {"run", ("CenturionSetGraphicsPack(1, %s)"):format(tostring(hd))}) table.insert(MadosSelfTestScenario, {"wait", 4}) end
Part(false, "started off") Switch(true) Part(true, "switched on") Switch(false) Part(false, "switched off")
table.insert(MadosSelfTestScenario, {"quit"})
