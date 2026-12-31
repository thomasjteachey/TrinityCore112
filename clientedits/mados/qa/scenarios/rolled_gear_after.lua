-- After rolled_gear.lua, with the same character still dressed in rolled gear: the bonuses are there after a new login and in
-- Warsong Gulch from the world queue. A match may start with one player here (.debug bg).
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f ROLLED %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("CHECK FAIL LUA ERROR " .. tostring(message)) end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.5) end
local heard = {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM")
ears:SetScript("OnEvent", function(_, _, text) table.insert(heard, text) Log("SYSTEM " .. tostring(text):gsub("|", "!")) end)
local function GM(text, seconds) heard = {} SendChatMessage(text, "SAY") wait(seconds or 0.8) end
local function Totals()
    GM(".rolled totals", 1)
    return #heard - 1, heard[1] or ""
end
local function Worn()
    local count, names = 0, ""
    for slot = 1, 18 do
        local id = GetInventoryItemID("player", slot)
        if id and id >= 300000 and id < 306000 then count = count + 1 names = names .. " " .. id end
    end
    Log("rolled gear worn:" .. names)
    return count
end
local function Say(label)
    local text = label .. ":"
    for stat = 1, 5 do text = text .. " " .. select(2, UnitStat("player", stat)) end
    Log(text .. " health " .. UnitHealthMax("player") .. (" dodge %.2f"):format(GetDodgeChance()))
    return text:gsub("^.-:", "")
end

local function Join(what)
    local index
    for n = 1, 40 do
        local name = GetBattlegroundInfo(n)
        if name and name:find(what) then index = n end
    end
    ShowUIPanel(PVPParentFrame)
    PVPParentFrameTab2:Click()
    wait(1)
    if index then RequestBattlegroundInstanceInfo(index) end
    wait(2)
    Secure("JoinBattlefield(0)")
    wait(1)
    HideUIPanel(PVPParentFrame)
    for _ = 1, 60 do
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then Secure(("AcceptBattlefieldPort(%d, 1)"):format(queue)) end
        end
        if select(2, IsInInstance()) ~= "none" then break end
        wait(1)
    end
    StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
    return select(2, IsInInstance()) ~= "none"
end

local script = coroutine.create(function()
    wait(5)
    local worn = Worn()
    Check(worn >= 6, "still wears it after a new login: " .. worn)
    local lines = Totals()
    Check(lines > 0, "and it works: " .. lines .. " bonuses")
    local before = Say("in the world")
    GM(".debug bg")
    local inside = Join("Warsong")
    Check(inside, "came into Warsong Gulch")
    if inside then
        wait(5)
        Check(Worn() == worn and Totals() == lines, "the gear and its bonuses came along")
        Say("in the battleground")
        Shot("in the battleground")
        Secure("LeaveBattlefield()")
        local late = GetTime() + 25
        while select(2, IsInInstance()) ~= "none" and GetTime() < late do wait(0.5) end
        wait(7)
        Check(Worn() == worn and Totals() == lines, "and back again")
        Log("same stats as before: " .. tostring(Say("in the world again") == before))
    end
    GM(".debug bg")
    Log("done")
    ForceQuit()
end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 400}, {"quit"} }
