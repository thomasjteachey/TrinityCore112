-- Say, yell and emote while dead (the old launcher's Wow.exe patch; ERR_CHAT_WHILE_DEAD in the original client). Run with
--   -Place '-13207,275,160,0' -Sql dead_chat_setup.sql     (a deadly fall into the Gurubashi Arena)
-- and apply ragdoll_player_cleanup.sql afterwards: the character logs out as a ghost.
-- The proof that a message left the client is the server's answer: it answers a spoken ".mokgora" for every
-- account, dead or alive. Spoken words of a dead player it drops, so nothing is checked about those but the
-- client's own error.
-- A client without the fix fails the "sent" and "no error" checks.
local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f DEAD %s"):format(GetTime(), text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function DeadCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local answers, errors = 0, 0
local listener = CreateFrame("Frame")
for _, event in ipairs({ "CHAT_MSG_SYSTEM", "UI_ERROR_MESSAGE", "PLAYER_DEAD", "PLAYER_ALIVE" }) do
    listener:RegisterEvent(event)
end
listener:SetScript("OnEvent", function(_, event, text)
    Log(event .. " " .. tostring(text))
    if event == "UI_ERROR_MESSAGE" and text == ERR_CHAT_WHILE_DEAD then errors = errors + 1 end
    if event == "CHAT_MSG_SYSTEM" and text:find("Mok'gora", 1, true) then answers = answers + 1 end
end)

function DeadSay(type, text)
    answers, errors = 0, 0
    SendChatMessage(text, type)
end

function DeadResult(state, type, answered)
    if answered then DeadCheck(state .. ", " .. type .. ": sent, the server answered", answers, 1) end
    DeadCheck(state .. ", " .. type .. ": no error from the client", errors, 0)
end

MadosSelfTestScenario = {
    {"wait", 14},
    {"run", "DeadCheck('dead after the fall', UnitIsDead('player') and 1 or 0, 1)"},
}
local steps = MadosSelfTestScenario
local function Add(step) steps[#steps + 1] = step end
local function Try(state)
    for _, type in ipairs({ "SAY", "YELL" }) do
        Add({"run", ("DeadSay('%s', '.mokgora')"):format(type)}) Add({"wait", 1.5})
        Add({"run", ("DeadResult('%s', '%s', true)"):format(state, type)})
    end
    Add({"run", "DeadSay('SAY', 'Can anybody hear me?')"}) Add({"wait", 1})
    Add({"run", ("DeadResult('%s', 'SAY of words', false)"):format(state)})
    Add({"run", "DeadSay('EMOTE', 'lies very still.')"}) Add({"wait", 1})
    Add({"run", ("DeadResult('%s', 'EMOTE', false)"):format(state)})
end
Try("corpse")
Add({"shot", "dead, after the messages"})
Add({"run", "RepopMe()"}) Add({"wait", 8})
Add({"run", "DeadCheck('a ghost after releasing', UnitIsGhost('player') and 1 or 0, 1)"})
Try("ghost")
Add({"quit"})
