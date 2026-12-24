-- The spell alerts Centurion ships: every row of CenturionSpellAlertData.lua against its real
-- aura. Run with
--   -Sql scenarios\button_visuals_procs_setup.sql -Place '1781.2,344.5,-62.2,6.09' -Map 0
-- (Undercity War Quarter), then pipe button_visuals_procs_teardown.sql.
-- A  the shipped rows as they are at login: each aura on the player has its picture up
-- B  one row at a time: the picture alone, and the glow on exactly the buttons it empowers
-- The art comes from a loose folder (build_button_visuals_art.py --qa). "CHECK ok/FAIL" lines in
-- MadosSelfTestLog are the verdict; look at the pictures too.
local ART = "Interface\\AddOns\\MadosButtonVisualsArt\\"
-- the action slots of Battle Stance buttons 7, 8 and 10-12. Shadow Bolt has none: the server takes
-- it off anyone who is not a warlock, so for that one the client is asked whether it is lit.
local BUTTONS = { [79] = "Smite", [80] = "Flash Heal", [82] = "Wrath", [83] = "Lightning Bolt", [84] = "Holy Nova" }
local LIGHTS = { [81314] = 79, [81315] = 80, [69369] = 82, [89745] = 83, [90383] = 84 }
local PARTS = { [9] = 2, [11] = 2 }

local function Log(text)
    table.insert(MadosSelfTestLog, "BV " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function BVCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local function Button(action)
    for _, prefix in ipairs({ "BonusActionButton", "ActionButton" }) do
        for index = 1, 12 do
            local button = _G[prefix .. index]
            if button and button.action == action and button:IsVisible() then return button end
        end
    end
end

local function HasAura(spellID)
    for index = 1, 40 do
        local id = select(11, UnitBuff("player", index))
        if not id then return false end
        if id == spellID then return true end
    end
end

-- the pictures that are up, for one spell or for all
local function Pictures(spellID)
    local count = 0
    for _, overlay in ipairs(CenturionButtonVisuals.SpellAlerts.overlays) do
        if overlay:IsShown() and overlay.state == "pulse" and (not spellID or overlay.spellID == spellID) then
            count = count + 1
        end
    end
    return count
end

function BVAll()
    for _, action in ipairs({ 79, 80, 82, 83, 84 }) do
        local kind, id = GetActionInfo(action)
        Log(("action %d: %s %s, button %s"):format(action, tostring(kind), tostring(id), tostring(Button(action) and Button(action):GetName())))
    end
    local on = 0
    for _, row in ipairs(CenturionButtonVisuals.SpellAlertRows) do
        local has = HasAura(row[1])
        if has then on = on + 1 end
        BVCheck(("A %d %s: pictures"):format(row[1], tostring((GetSpellInfo(row[1])))), Pictures(row[1]), has and (PARTS[row[3]] or 1) or 0)
    end
    BVCheck("A auras on the player", on, 12)
    BVCheck("A no art in this client: the pictures draw nothing", CenturionButtonVisuals.SpellAlerts.overlays[1].texture:GetTexture(), nil)
end

function BVOne(spellID)
    for _, row in ipairs(CenturionButtonVisuals.SpellAlertRows) do
        if row[1] == spellID then CenturionSpellAlert_SetOverlays({ row }) end
    end
end

function BVCheckOne(spellID, parts)
    BVCheck(("B %d: pictures"):format(spellID), Pictures(), parts)
    for action, name in pairs(BUTTONS) do
        local button = Button(action)
        local glows = button ~= nil and ActionButtonSpellAlertManager:HasAlert(button) and button.SpellActivationAlert:IsVisible() == 1
        BVCheck(("B %d: glow on %s"):format(spellID, name), glows, LIGHTS[spellID] == action)
    end
    for _, bolt in ipairs({ 686, 25307, 90429 }) do   -- ranks 1 and 10, and a set bonus's own copy
        BVCheck(("B %d: Shadow Bolt %d is lit"):format(spellID, bolt), C_SpellActivationOverlay.IsSpellOverlayed(bolt), spellID == 17941)
    end
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "displaySpellActivationOverlays", "1"}, {"cvar", "spellActivationOverlayOpacity", "0.65"},
    {"cvar", "countdownForCooldowns", "0"}, {"zoom", 6}, {"wait", 1},
    {"run", "BVAll()"},
    {"shot", "A twelve alerts up, art missing"},
    {"run", "CenturionButtonVisuals.SetMedia('" .. ART:gsub("\\", "\\\\") .. "')"},
}
for _, one in ipairs({ { 12536, 2 }, { 22008, 1 }, { 16870, 2 }, { 69369, 1 }, { 16246, 2 }, { 89745, 1 }, { 81314, 1 }, { 81315, 1 },
    { 90383, 1 }, { 17941, 2 }, { 21887, 1 }, { 90401, 2 } }) do
    table.insert(MadosSelfTestScenario, {"run", ("BVOne(%d)"):format(one[1])})
    table.insert(MadosSelfTestScenario, {"wait", 1.5})
    table.insert(MadosSelfTestScenario, {"run", ("BVCheckOne(%d, %d)"):format(one[1], one[2])})
    table.insert(MadosSelfTestScenario, {"shot", ("B %d"):format(one[1])})
end
for _, step in ipairs({
    -- a priest with both surges and Kindled Zeal, and the boon round the outside
    {"run", "local rows = {} for _, row in ipairs(CenturionButtonVisuals.SpellAlertRows) do if row[1] == 81314 or row[1] == 81315 or row[1] == 90383 or row[1] == 90401 then rows[#rows + 1] = row end end CenturionSpellAlert_SetOverlays(rows)"},
    {"wait", 1.5},
    {"shot", "C four at once"},
    {"wait", 1},
    {"quit"},
}) do table.insert(MadosSelfTestScenario, step) end
