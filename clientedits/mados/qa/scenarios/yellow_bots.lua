-- World bots are yellow to somebody whose War Mode is off, and only the ones who mean them harm are red. On the private test realm:
--   tools/tanaris/realm/rts-qa.ps1 -Scenario ...\yellow_bots.lua -Drive ...\yellow_bots_drive.sh -Map 1 -Place '-7426.87,1005.31,1.13,2.97'
-- which needs Centurion.Tales.Enable = 1 there. Silithus: open world, and a zone a level 60 is not too big for.
-- Checks: name, nameplate and tooltip with War Mode off, on and off again on a bot already in sight; that a yellow bot keeps its
-- menu, is left alone by Tab and by an area spell, and is ours to start on, which makes it red and nobody else; its pet; a duelist out of the tales, yellow until it is bowed to and red and fighting after; a bot in the party, not yellow.
-- With -Lua a file that says YELLOW_BOTS_PART = "duelist", only that tale.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f YELLOW %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end        -- the login screen's, in every test of this realm
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
local Secure = MadosQASecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.7) end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 1) end

-- The realm and the chat know a character by the first name; UnitName and the nameplate add the surname.
local function First(name) return tostring(name or ""):match("^%S+") or "" end
local function Same(a, b) return First(a) ~= "" and First(a) == First(b) end

local bots, setOut = {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("CHAT_MSG_SAY") ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:SetScript("OnEvent", function(_, event, text, who)
    local names = text:match("QABOT (.*)")
    if names then
        bots = {}
        for name in names:gmatch("%a+") do table.insert(bots, name) end
        return
    end
    if text:find("It has set out", 1, true) then setOut = true end
    Log(event .. " " .. tostring(who) .. ": " .. tostring(text):gsub("|", "!"))
end)

local function Named(r, g, b)
    if r > 0.9 and g > 0.9 and b < 0.1 then return "yellow" end
    if math.abs(r - 0.9) < 0.02 and math.abs(g - 0.7) < 0.02 and b < 0.1 then return "yellow" end       -- the tooltip's, FACTION_BAR_COLORS[4]
    if r > 0.9 and g < 0.3 and b < 0.3 then return "red" end
    if r < 0.1 and g > 0.9 and b < 0.1 then return "green" end
    if r < 0.1 and g < 0.1 and b > 0.9 then return "blue" end
    return ("%.2f %.2f %.2f"):format(r, g, b)
end
local function Plate(name)
    for _, frame in ipairs({ WorldFrame:GetChildren() }) do
        if frame:IsShown() and frame.GetRegions then
            for _, region in ipairs({ frame:GetRegions() }) do
                if region.GetText and Same(region:GetText(), name) then
                    for _, child in ipairs({ frame:GetChildren() }) do
                        if child.GetStatusBarColor then return Named(child:GetStatusBarColor()) end
                    end
                end
            end
        end
    end
    return "none"
end
local function Look(unit, label)
    local look = { name = Named(UnitSelectionColor(unit)), plate = Plate(UnitName(unit)), hit = UnitCanAttack("player", unit) and true or false,
        hits = UnitCanAttack(unit, "player") and true or false, menu = UnitCanCooperate("player", unit) and true or false, reaction = UnitReaction(unit, "player") }
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:SetPoint("CENTER") GameTooltip:SetUnit(unit)
    look.tip = Named(GameTooltipTextLeft1:GetTextColor())
    GameTooltip:Hide()
    Log(("LOOK %s %s: name %s, plate %s, tooltip %s, reaction %s, I can hit %s, it can hit %s, menu %s, pvp %s, ffa me %s it %s"):format(label,
        tostring(UnitName(unit)), look.name, look.plate, look.tip, tostring(look.reaction), tostring(look.hit), tostring(look.hits), tostring(look.menu),
        tostring(UnitIsPVP(unit)), tostring(UnitIsPVPFreeForAll("player")), tostring(UnitIsPVPFreeForAll(unit))))
    return look
end
local function Yellow(unit, label)
    local look = Look(unit, label)
    Check(look.name == "yellow", label .. ": the name is yellow (" .. look.name .. ")")
    Check(look.plate == "yellow" or look.plate == "none", label .. ": so is the nameplate (" .. look.plate .. ")")
    Check(look.tip == "yellow", label .. ": and the tooltip (" .. look.tip .. ")")
    Check(look.hit and not look.hits, label .. ": we may start on it, and it not on us")
    return look
end

local function Fetch()
    for _ = 1, 12 do
        for _, name in ipairs(bots) do
            GM(".summon " .. name, 3)
            Secure(('ClearTarget() TargetUnit("%s")'):format(name))
            wait(0.4)
            if Same(UnitName("target"), name) and UnitIsDeadOrGhost("target") then GM(".revive", 2) end
            if Same(UnitName("target"), name) and not UnitIsDeadOrGhost("target") then return name end
            Log(("not %s: target %s, dead %s"):format(name, tostring(UnitName("target")), tostring(UnitIsDead("target"))))
        end
        wait(3)
    end
end
local function AskFlagger(on, last)
    GM(".npc add temp 900201", 1.5)
    Secure('TargetUnit("Grix Warbrand")') wait(0.5)
    Secure('InteractUnit("target")') wait(1.5)
    local found
    local options = { GetGossipOptions() }
    for i = 1, #options, 2 do
        if options[i]:find(on and "^Flag me" or "^Remove my") then found = (i + 1) / 2 end
    end
    if found or last then Check(found, "the flagger offers to switch War Mode " .. (on and "on" or "off")) end
    if found then SelectGossipOption(found) end
    wait(1)
    CloseGossip()
    Secure('TargetUnit("Grix Warbrand")') wait(0.3)
    GM(".npc delete", 1.5)
end
-- An armed bot fights, and nobody gets a word in while it fears them: the bots stand still for as long as this takes.
local function WarMode(on)
    for _, name in ipairs(bots) do GM(".freeze " .. name, 0.5) end
    for try = 1, 5 do
        GM(".unaura all", 0.5)
        AskFlagger(on, try == 5)
        for _ = 1, 6 do if (UnitIsPVPFreeForAll("player") and true or false) == on then break end wait(0.5) end
        if (UnitIsPVPFreeForAll("player") and true or false) == on then break end
        wait(2)
    end
    Check((UnitIsPVPFreeForAll("player") and true or false) == on, "War Mode is " .. (on and "on" or "off"))
    for _, name in ipairs(bots) do GM(".unfreeze " .. name, 0.5) end
end
-- Whoever a tale has sent: the one that speaks to us. A bot just revived or just out of a fight is not free yet.
local function Comer(tale, seconds)
    local who
    local ear = CreateFrame("Frame")
    ear:RegisterEvent("CHAT_MSG_SAY") ear:RegisterEvent("CHAT_MSG_EMOTE") ear:RegisterEvent("CHAT_MSG_TEXT_EMOTE")
    ear:SetScript("OnEvent", function(_, _, _, name) if First(name) ~= "" and not Same(name, UnitName("player")) then who = who or First(name) end end)
    for _ = 1, 2 do
        setOut = nil
        for _ = 1, 12 do
            GM(".tales force " .. tale .. " " .. First(UnitName("player")) .. " near", 1)
            if setOut then break end
            wait(4)
        end
        local till = GetTime() + seconds
        while not who and GetTime() < till do wait(0.5) end
        if who then break end
        GM(".tales stop", 3)
    end
    ear:UnregisterAllEvents()
    return who
end

local function Script()
    wait(4)
    for _, name in ipairs({ "nameplateShowFriends", "nameplateShowEnemies", "UnitNameFriendlyPlayerName", "UnitNameEnemyPlayerName" }) do SetCVar(name, 1) end
    GM(".gm off") GM(".cheat god on")
    local bot = Fetch()
    for _, name in ipairs(bots) do GM(".unfreeze " .. name, 0.5) end            -- gear_paint.lua leaves them frozen
    if not Check(bot, "a world bot is here") then return end

    -- A step aside: a summoned bot stands right behind us as the camera sees it.
    Secure(('TargetUnit("%s")'):format(bot))
    Secure("StrafeRightStart()") wait(0.5) Secure("StrafeRightStop()") wait(0.5)
    Shot("its outline") wait(0.5)
    if YELLOW_BOTS_PART ~= "duelist" then
    Look("target", "as logged in")
    if UnitIsPVPFreeForAll("player") then WarMode(false) Secure(('TargetUnit("%s")'):format(bot)) wait(1) end
    local off = Yellow("target", "off")
    Check(off.menu, "off: Invite, Trade and Follow stay on its menu")
    Shot("war mode off")
    Secure("ClearTarget() TargetNearestEnemy()") wait(0.5)
    Check(not UnitIsPlayer("target"), "off: Tab does not pick it out (" .. tostring(UnitName("target")) .. ")")
    Secure("ClearTarget()") wait(0.3)
    GM(".cast self 11581 triggered", 1.5)            -- Thunder Clap
    Secure(('TargetUnit("%s")'):format(bot)) wait(0.5)
    Yellow("target", "after an area spell beside it")
    if UnitExists("targetpet") then Yellow("targetpet", "its pet, off") else Log("no pet to look at") end

    WarMode(true)
    Secure(('TargetUnit("%s")'):format(bot)) wait(2)
    if not Same(UnitName("target"), bot) then bot = Fetch() end
    local on = Look("target", "on")
    Check(UnitIsPVPFreeForAll("player"), "on: armed")
    Check(on.name == "red" and on.hit and on.hits, "on: red, and a fight")
    Shot("war mode on")
    for _, name in ipairs(bots) do                    -- the others in sight: which of them are armed
        Secure(('ClearTarget() TargetUnit("%s")'):format(name)) wait(0.4)
        if UnitExists("target") and not Same(UnitName("target"), bot) then
            local other = Look("target", "on, another")
            Check(other.hit == (other.name == "red"), "on, another: red if it can be fought (" .. other.name .. ")")
        end
    end
    WarMode(false)
    Secure(('TargetUnit("%s")'):format(bot)) wait(2)
    if not Same(UnitName("target"), bot) then bot = Fetch() end
    Yellow("target", "off again")
    Shot("war mode off again")

    -- Our choice: one blow, and that one is an enemy until it is over.
    bot = Fetch()
    if Check(bot, "a bot to start on") then
        for _ = 1, 8 do
            Secure(('TargetUnit("%s") StartAttack()'):format(bot)) wait(2)
            if UnitCanAttack("target", "player") then break end
            if not CheckInteractDistance("target", 3) then GM(".summon " .. bot, 1.5) end
        end
        local struck = Look("target", "struck")
        Check(struck.name == "red" and struck.hit and struck.hits, "struck: red, and it may hit back")
        local back
        for _ = 1, 10 do if UnitIsUnit("targettarget", "player") and UnitAffectingCombat("target") then back = true break end wait(1) end
        Check(back, "struck: it turns on us")
        Shot("struck")
        for _, name in ipairs(bots) do
            Secure(('ClearTarget() TargetUnit("%s")'):format(name)) wait(0.4)
            if UnitExists("target") and not Same(UnitName("target"), bot) then Yellow("target", "another bot, meanwhile") end
        end
        Secure(('TargetUnit("%s")'):format(bot)) wait(0.5)
        if Same(UnitName("target"), bot) then
            GM(".die", 3) GM(".revive", 3)
            Secure(('TargetUnit("%s")'):format(bot)) wait(1)
            Yellow("target", "after its death")
        end
    end

    end
    local duelist = Comer("duelist", 45)
    if Check(duelist, "a duelist has come") then
        Secure(('TargetUnit("%s")'):format(duelist)) wait(1)
        local before = Look("target", "duelist")
        Check(before.name == "yellow" and before.hit, "duelist: yellow, and open to a blow")
        Shot("duelist")
        for _ = 1, 4 do
            DoEmote("BOW", "target")
            for _ = 1, 8 do if UnitCanAttack("target", "player") then break end wait(1) end
            if UnitCanAttack("target", "player") then break end
        end
        local after = Look("target", "duelist, bowed to")
        Check(after.name == "red" and after.hit and after.hits, "duelist: red once the fight is on")
        wait(5)
        Check(UnitAffectingCombat("player") or UnitAffectingCombat("target"), "duelist: and it fights")
        Shot("duelist fights")
        GM(".tales stop", 3)
    end

    if YELLOW_BOTS_PART == "duelist" then return end
    local friend = Comer("friend", 45)
    if Check(friend, "a friend has come") then
        Secure(('TargetUnit("%s")'):format(friend)) wait(5)
        DoEmote("NOD", "target")
        local function Joined() return Same(UnitName("party1"), friend) end
        for _ = 1, 20 do if Joined() then break end wait(1) end
        if Check(Joined(), "friend: in the party") then
            wait(2)
            Secure(('TargetUnit("%s")'):format(friend)) wait(0.5)
            local look = Look("target", "friend in the party")
            Check(look.name ~= "yellow" and look.name ~= "red", "friend: keeps the colour of a party member (" .. look.name .. ")")
            Shot("friend")
        end
    end
    LeaveParty()
end

local script = coroutine.create(function() Script() Log("done") wait(1) ForceQuit() end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at or 0 end
    end
end)
MadosSelfTestScenario = { {"wait", 460}, {"quit"} }
