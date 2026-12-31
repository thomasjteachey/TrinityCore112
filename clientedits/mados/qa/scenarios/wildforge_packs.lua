-- The nineteen currencies of Wildforged gear in a client with the packs players get: run it WITHOUT -Pack, which stands above them all and so
-- hides a pack that lacks the rows (patch-W's Spell.dbc comes before patch-enUS-A's). rts-qa.ps1 -Packs <folder with the packs to publish>.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f BENCH %s"):format(GetTime(), text)) end
local function Check(ok, text) Log(("CHECK %s %s"):format(ok and "ok" or "FAIL", text)) return ok end
seterrorhandler(function(message)
    if tostring(message):find("'CharacterSelect'", 1, true) then return end        -- the login screen's, in every test of this realm
    Log("CHECK FAIL LUA ERROR " .. tostring(message))
end)
ActionStatus:UnregisterAllEvents()
local Secure = MadosQASecure or MadosQARagdollSecure
local function wait(seconds) coroutine.yield(GetTime() + seconds) end
local function Shot(label) Log("shot " .. label) Screenshot() wait(0.5) end
local errors = {}
local ears = CreateFrame("Frame")
ears:RegisterEvent("CHAT_MSG_SYSTEM") ears:RegisterEvent("UI_ERROR_MESSAGE")
ears:SetScript("OnEvent", function(_, event, text)
    if event == "UI_ERROR_MESSAGE" then table.insert(errors, text) end
    Log(event .. " " .. tostring(text):gsub("|", "!"))
end)
local function GM(text, seconds) SendChatMessage(text, "SAY") wait(seconds or 0.4) end
local function Find(entry)
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do if GetContainerItemID(bag, slot) == entry then return bag, slot end end
    end
end
local function Tip(bag, slot)
    GameTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    GameTooltip:SetPoint("CENTER")
    GameTooltip:SetBagItem(bag, slot)
    local out = {}
    for i = 1, GameTooltip:NumLines() do table.insert(out, _G["GameTooltipTextLeft" .. i]:GetText() or "") end
    return table.concat(out, "\n")
end
local function Clean()
    for bag = 0, 4 do
        for slot = 1, GetContainerNumSlots(bag) do
            local id = GetContainerItemID(bag, slot)
            if id and id >= 300000 and id < 306000 then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.25) end
        end
    end
    wait(0.8)
end

local function Script()
    wait(4)
    GM(".revive", 1)
    Clean()
    GM(".gm on")
    -- One after another: the bags of this character may have few places
    for id = 305900, 305918 do
        GM(".additem " .. id .. " 2", 0.6)
        local bag, slot = Find(id)
        if not bag then wait(1) bag, slot = Find(id) end
        local name = GetItemInfo(id)
        if Check(bag ~= nil, id .. " is in the bags: " .. tostring(name)) then
            local spell, tip = GetItemSpell(id), Tip(bag, slot)
            Check(spell ~= nil and spell ~= "", "    its spell: " .. tostring(spell))
            local use = tip:match("Use: ([^\n]+)")
            Check(use ~= nil and tip:find("Right Click to Open the Wildforge", 1, true) ~= nil, "    " .. tostring(use))
            Check(GetItemIcon(id) ~= nil, "    " .. tostring(GetItemIcon(id)))
            if id ~= 305907 and id ~= 305900 then Secure(("PickupContainerItem(%d, %d) DeleteCursorItem()"):format(bag, slot)) wait(0.4) end
        end
    end
    GameTooltip:Hide()
    GM(".additem 302460", 1)                -- a white piece
    local bag, slot = Find(305907)
    local at, place = Find(302460)
    if not Check(bag ~= nil and at ~= nil, "a white piece and an Orb of Transmutation") then return end
    Secure(('ContainerFrameItemButton_OnClick({ GetParent = function() return { GetID = function() return %d end } end, GetID = function() return %d end }, "RightButton")'):format(bag, slot))
    wait(1)
    local W = CenturionWildforgeFrame
    if not Check(W ~= nil and W:IsShown(), "a right click on the orb opens the window") then return end
    for i, cell in ipairs(W.cells) do
        if cell:IsShown() and cell.piece.bag == at and cell.piece.slot == place then Secure(("CenturionWildforgeFrame.cells[%d]:Click()"):format(i)) end
    end
    wait(0.5)
    Shot("the window")
    local count = GetItemCount(305907)
    Secure('for _, b in ipairs(CenturionWildforgeFrame.orbs) do if b.id == 305907 then b:Click() end end')
    wait(0.5)
    Shot("the bar")
    local till = GetTime() + 6
    while GetTime() < till and GetItemCount(305907) == count do wait(0.2) end
    wait(1)
    local after = CenturionWildforge_Read(at, place)
    Check(GetItemCount(305907) == count - 1 and after == 1, "the orb is used and the piece is green: " .. tostring(after) .. ", " .. tostring(W.result:GetText()) .. ", " .. tostring(errors[#errors]))
    Shot("used")
    Secure("CenturionWildforgeFrame:Hide()")
    Clean()
    GM(".save", 1)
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
MadosSelfTestScenario = { {"wait", 240}, {"quit"} }
