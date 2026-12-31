-- Hired help on the bounty board (CENTURION_BountyBoard.lua), without a board or a realm that has it: the test
-- says what custom_hirelings.cpp would send. Every line of the log
-- with CHECK has to say ok. No place, map or SQL needed.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f HIRE %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
-- What the board asks stays here: a real server would answer that there is no board in reach, and close it.
local send = SendAddonMessage
SendAddonMessage = function(prefix, text, ...)
    if prefix == "CCGAMEREQ" and (text:find("^BOUNTY:") or text:find("^HIRELING:")) then Log("asked " .. text) return end
    return send(prefix, text, ...)
end
local script, wake = nil, 0
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Check(good, what) Log("CHECK " .. (good and "ok " or "FAIL ") .. what) end
-- The realm's lines go straight to the board's own event handler: a server drops every "CCGAME" line a client sends,
-- so that nobody can play the realm to somebody else. The handler is the one that opens the board on BBOP.
local handler
local function Deliver(line)
    if handler then return handler:GetScript("OnEvent")(handler, "CHAT_MSG_ADDON", "CCGAME", line, "WHISPER", "") end
    local f = EnumerateFrames()
    while f do
        local on = f:IsEventRegistered("CHAT_MSG_ADDON") and f:GetScript("OnEvent")
        if on then
            on(f, "CHAT_MSG_ADDON", "CCGAME", line, "WHISPER", "")
            if CenturionBountyBoard:IsShown() then handler = f return end
        end
        f = EnumerateFrames(f)
    end
    Log("CHECK FAIL nothing answered " .. line)
end
local function Say(...)
    for _, line in ipairs({ ... }) do Deliver(line) end
    wait(1)
end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.7) end
-- The visible button with this label.
local function Find(label)
    local f = EnumerateFrames()
    while f do
        if f:IsObjectType("Button") and f:IsVisible() and f:GetText() == label then return f end
        f = EnumerateFrames(f)
    end
end
local function Press(label)
    local b = Find(label)
    Check(b and b:IsEnabled() and b:IsEnabled() ~= 0, "button " .. label)
    if b then b:Click() end
    wait(0.5)
end
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) end
        if coroutine.status(script) == "dead" then script = nil Log("done") ForceQuit() else wake = at end
    end
end)
local ZONE = "BBRS:33|501,34,2,1,31,10,10,12,2,2000:3/2001:2,Grimtusk Bloodhoof;"
function HirelingsLook()
    script = coroutine.create(function()
        Check(CenturionBountyBoard and CenturionHirelingFrame and CenturionBountyBoardOffer, "the interface loaded")
        Say("BBOP:33", "BBZL:33,1,Stranglethorn Vale;", "BBZE:1", ZONE, "BBRE:33|1", "BBWO:1", "BBNO:1",
            "BBHO:1,1,3,5,10,72,30/60/120", "BBGH:0")
        Check(CenturionBountyBoard:IsShown(), "the board opened")
        Shot("board")
        local card = EnumerateFrames()
        while card and not (card.guid == 501 and card:IsVisible()) do card = EnumerateFrames(card) end
        Check(card, "Grimtusk is posted")
        if card then card:Click() end
        wait(0.5)
        Say("BBPI:501|16,2000,3,40,0,0,0,0,0,0;", "BBPT:501|31,10,10|", "BBPX:501|ok,ok,ok", "BBPH:501|5|", "BBPE:501|1")
        Shot("poster")
        Press("Hire")
        Shot("paper")
        Press("Back")
        Press("Bodyguards")
        Say("BBGL:700,36,1,8,31,20,0,12500,1,Baku;701,35,5,5,0,41,10,35000,1,Mirelle;702,30,2,1,5,31,15,7500,0,Thunk;",
            "BBGM:25000,1,4,95000", "BBGE:3")
        Shot("bodyguards")
        CenturionBountyBoardOffer:SetText("3.25")
        wait(0.3)
        Press("Change price")
        Say("BBMS:1|Your likeness hangs on every board.", "BBGM:32500,1,4,95000", "BBGE:0")
        CenturionBountyBoard:Hide()
        Say("BBGH:1,0,3590,3600,1,34,0,Grimtusk Bloodhoof")
        Check(CenturionHirelingFrame:IsShown(), "the little window is up")
        Shot("window")
        Press("Stay")
        Press("Dismiss")
        Shot("dismiss")
        Check(StaticPopup_Visible("CENTURION_HIRELING_DISMISS"), "it asks first")
        StaticPopup_Hide("CENTURION_HIRELING_DISMISS")
        Say("BBGH:0")
        Check(not CenturionHirelingFrame:IsShown(), "and goes when they do")
    end)
end
MadosSelfTestScenario = {
    {"wait", 1}, {"cvar", "screenshotFormat", "jpeg"}, {"cvar", "screenshotQuality", "9"},
    {"wait", 4}, {"run", "HirelingsLook()"}, {"wait", 60}, {"quit"},
}
