-- Mirri Twiceborn's appearance change (npc_character_services.cpp), with -Character Madosshape -Place '-13212.3,218.9,33.5,3.14'
-- and -Sql scenarios\appearance_setup.sql (250 gold): bought for 100 gold, called off for a refund, bought again. The
-- purchase stays: appearance_change.lua uses it on the character screen.
local PRICE = 100 * 10000

local function Log(text)
    table.insert(MadosSelfTestLog, ("%.2f LOOK %s"):format(GetTime(), text))
end
local function Check(ok, text)
    Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local function wait(seconds)
    coroutine.yield(GetTime() + seconds)
end
local function Option(pattern)
    local options = { GetGossipOptions() }
    for index = 1, #options / 2 do
        if options[index * 2 - 1]:find(pattern) then return index end
    end
end
local function Talk()
    MadosQASecure([[TargetUnit("Mirri Twiceborn")]])
    wait(1)
    MadosQASecure([[InteractUnit("target")]])
    wait(2)
end
local function Buy()
    local before = GetMoney()
    Talk()
    local index = Option("change my appearance")
    Check(index, "the change is offered")
    if not index then return end
    Screenshot()
    wait(1)
    SelectGossipOption(index)
    wait(1.5)
    local name = StaticPopup_Visible("GOSSIP_CONFIRM")
    Check(name and GetMoney() == before, "it asks first and takes nothing yet")
    if not name then return end
    Screenshot()
    wait(1)
    _G[name .. "Button1"]:Click()
    wait(2)
    Check(before - GetMoney() == PRICE, ("paid %d"):format(before - GetMoney()))
end

local script = coroutine.create(function()
    wait(3)
    Log(("%d copper"):format(GetMoney()))
    Buy()
    Talk()
    Check(not Option("change my appearance"), "not sold twice")
    local index, before = Option("keep the one I have"), GetMoney()
    Check(index, "it can be called off")
    if index then
        SelectGossipOption(index)
        wait(2)
        Check(GetMoney() - before == PRICE, ("refunded %d"):format(GetMoney() - before))
    end
    Buy()
    Log("done")
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if coroutine.status(script) == "dead" or GetTime() < wake then return end
    local fine, at = coroutine.resume(script)
    if not fine then Log("LUA ERROR " .. tostring(at)) end
    wake = at or 0
end)

MadosSelfTestScenario = {
    {"wait", 40},
    {"quit"},
}
