-- The King's Menagerie as its wearer sees it: names, icons and the set's bonuses in the tooltip, the robe from both sides, the pets in a fight, a
-- stampede. The character wears all eight pieces already (tools/kingsmenagerie/fight.sh dresses them) and knows some companions.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f BENCH %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure or RunScript
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.6) end
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.4) end
local told, bites = nil, 0
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
ears:SetScript("OnEvent", function(_, event, a, b, _, who, _, _, _, _, spell, name)
    if event == "CHAT_MSG_SYSTEM" then
        if a:find("King's Menagerie", 1, true) then told = a end
        Log("SAID " .. a:gsub("|", "!"))
    elseif b == "SPELL_DAMAGE" and (spell == 94725 or spell == 94726) then
        bites = bites + 1
        if bites < 4 then Log("bite: " .. tostring(name) .. " by " .. tostring(who)) end
    end
end)
local SLOTS = { [1] = 305920, [3] = 305921, [5] = 305922, [9] = 305923, [10] = 305924, [6] = 305925, [7] = 305926, [8] = 305927 }

local function Script()
    wait(6)
    CameraZoomIn(50) CameraZoomOut(5)
    for slot, id in pairs(SLOTS) do
        local worn, name, icon = GetInventoryItemID("player", slot), GetItemInfo(id), GetInventoryItemTexture("player", slot)
        Check(worn == id and name ~= nil and icon ~= nil and not icon:find("QuestionMark"), ("slot %d: %s, %s, %s"):format(slot, tostring(worn), tostring(name), tostring(icon)))
    end
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:SetPoint("CENTER", 250, 0)
    GameTooltip:SetInventoryItem("player", 5) wait(1) GameTooltip:SetInventoryItem("player", 5)    -- the other pieces' names come from the realm
    local lines = {}
    for i = 1, GameTooltip:NumLines() do table.insert(lines, _G["GameTooltipTextLeft" .. i]:GetText() or "") Log("tip: " .. lines[i]:gsub("|", "!")) end
    local all = table.concat(lines, "\n")
    Check(all:find("The King's Menagerie (8/8)", 1, true) ~= nil, "the set counts all eight")
    Secure("ToggleCharacter('PaperDollFrame')") wait(1)
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE") GameTooltip:SetPoint("CENTER", 250, 0) GameTooltip:SetInventoryItem("player", 5) wait(0.3)
    Shot("the tooltip and the character")
    Secure("HideUIPanel(CharacterFrame)") GameTooltip:Hide()
    for id = 94720, 94726 do
        local name, _, icon = GetSpellInfo(id)
        Check(name ~= nil and icon ~= nil, ("%d: %s, %s"):format(id, tostring(name), tostring(icon)))
    end
    Shot("from behind")
    FlipCameraYaw(180) wait(1) Shot("from before") FlipCameraYaw(180)
    Check(told ~= nil, "told: " .. tostring(told))
    GM(".cheat god on") GM(".npc add temp 31146", 1.5)
    SetCVar("cameraDistanceMax", 30) CameraZoomOut(12)
    Secure("MoveBackwardStart()") wait(2.2) Secure("MoveBackwardStop()")
    Secure("TargetNearestEnemy()") wait(0.5)
    Check(UnitExists("target"), "a target: " .. tostring(UnitName("target")))
    Secure("CastSpellByName('Shadow Word: Pain')")
    wait(4) Shot("the gang")
    for i = 1, 7 do wait(0.5) Shot("stampede " .. i) end
    Check(bites > 5, bites .. " bites in the combat log")
    Secure("ClearTarget()") GM(".npc delete")
end

local script = coroutine.create(function() Script() Log("done") wait(1) ForceQuit() end)
local wake = 0
CreateFrame("Frame"):SetScript("OnUpdate", function()
    if script and GetTime() >= wake then
        local fine, at = coroutine.resume(script)
        if not fine then Log("CHECK FAIL LUA ERROR " .. tostring(at)) script = nil ForceQuit() return end
        if coroutine.status(script) == "dead" then script = nil else wake = at end
    end
end)
MadosSelfTestScenario = { {"wait", 120}, {"quit"} }
