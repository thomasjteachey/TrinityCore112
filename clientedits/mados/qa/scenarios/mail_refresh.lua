-- New mail shows while the mailbox is open, and the battleground pictures. Run with
--   -Map 1 -Place '-7153.0,-3826.9,9.2,4.22' -Sql mail_refresh_setup.sql     (Gadgetzan, at the mailbox)
-- and apply mail_refresh_cleanup.sql afterwards.
-- The setup leaves a letter that the server delivers 110 seconds later. The scenario opens the mailbox before that
-- and asks for the inbox every 4 seconds: every request must go to the server (the original client answered from its
-- own list for 60 seconds, inside the call), and the letter must show at the first request after it is delivered.
-- Then every battleground of the PvP window is selected: custom ones have a picture of their own
-- (CenturionPvpBgArt.lua) and never keep the one of the battleground looked at before.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f MAIL %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function MailCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local open, inCall, cached, asked, answers, first, seen, lastEmpty = false, false, 0, 0, 0, nil, nil, nil
local nextAsk = 0
local listener = CreateFrame("Frame")
for _, event in ipairs({ "MAIL_SHOW", "MAIL_CLOSED", "MAIL_INBOX_UPDATE" }) do listener:RegisterEvent(event) end
listener:SetScript("OnEvent", function(_, event)
    if event == "MAIL_SHOW" then
        open, first, nextAsk = true, GetTime(), GetTime() + 4
        Log("mailbox open")
    elseif event == "MAIL_CLOSED" then
        open = false
    elseif inCall then
        cached = cached + 1
    else
        answers = answers + 1
        local count = GetInboxNumItems()
        if count == 0 then
            lastEmpty = GetTime()
        elseif not seen then
            seen = GetTime()
            Log(("the letter shows, %.1f s after the mailbox was opened: %s"):format(seen - first, tostring(select(4, GetInboxHeaderInfo(1)))))
        end
    end
end)
listener:SetScript("OnUpdate", function()
    if not open or seen or GetTime() < nextAsk then return end
    nextAsk = GetTime() + 4
    asked, inCall = asked + 1, true
    CheckInbox()
    inCall = false
end)

function MailResult()
    Log(("%d requests, %d answers from the server, %d from the client's own list"):format(asked, answers, cached))
    MailCheck("requests were made", asked >= 2 and 1 or 0, 1)
    MailCheck("none was answered from the client's own list", cached, 0)
    MailCheck("the inbox was empty first", lastEmpty and 1 or 0, 1)
    MailCheck("the letter showed", seen and 1 or 0, 1)
    MailCheck("at the first request after it was delivered", seen and lastEmpty and seen - lastEmpty < 6 and 1 or 0, 1)
end

-- id: the picture, nil for the blank parchment
local ART = { [31] = "Battlefield", [100] = "ScarletChapel", [101] = "BlackrockThrone", [102] = "ObsidianColosseum", [104] = "Tanaris",
    [105] = "VioletHold", [106] = "TempleOfKotmogu", [108] = "WarsongGulch", [120] = "Gilneas" }
local STOCK = { [1] = true, [2] = true, [3] = true, [7] = true, [9] = true, [30] = true, [32] = true }
local shots = {}
function BgOpen()
    PVPParentFrame:Show()
    PVPParentFrameTab2:Click()
    for i = 1, GetNumBattlegroundTypes() do
        local name, _, _, _, id = GetBattlegroundInfo(i)
        Log(("battleground %d: %s, id %s"):format(i, tostring(name), tostring(id)))
        PVPBattleground_UpdateInfo(i)
        local texture = tostring(PVPBattlegroundFrameBGTex:GetTexture())
        if STOCK[id] then
            Log("   stock picture " .. texture)
        else
            local want = "Interface\\PVPFrame\\" .. (ART[id] and "PvpBg-" .. ART[id] or "PvpRandomBg")
            MailCheck(name .. ": picture", texture:lower(), want:lower())
            if ART[id] then shots[#shots + 1] = i end
        end
    end
    Log(#shots .. " custom pictures to look at")
end
function BgShot(n)
    if not shots[n] then return end
    PVPBattlegroundFrame.selectedBG = shots[n]
    PVPBattleground_UpdateInfo(shots[n])
end

MadosSelfTestScenario = {
    {"wait", 8}, {"cvar", "softTargetInteract", "3"}, {"wait", 1},
    {"run", "MadosQASecure([[RunBinding('INTERACTTARGET')]])"}, {"wait", 100},
    {"run", "MailResult()"}, {"shot", "the letter"},
    {"run", "CloseMail()"}, {"wait", 1},
    {"run", "BgOpen()"}, {"wait", 1},
}
for n = 1, 9 do
    table.insert(MadosSelfTestScenario, {"run", ("BgShot(%d)"):format(n)})
    table.insert(MadosSelfTestScenario, {"wait", 0.5})
    table.insert(MadosSelfTestScenario, {"shot", "battleground picture " .. n})
end
table.insert(MadosSelfTestScenario, {"quit"})
