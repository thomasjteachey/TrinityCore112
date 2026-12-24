-- The damage meter, end to end. Run with
--   -Place '1781.2,344.5,-62.2,6.09'   (Undercity War Quarter, 3 yd in front of the Expert's Training Dummy)
-- on Madosprobe (warrior), or for the pet's damage and shots with
--   -Character Madoshunt -Place '1770.4,346.6,-62.2,6.09' -Sql scenarios\\damage_meter_setup.sql   (14 yd)
--
-- The scenario adds up the character's (and pet's) damage from COMBAT_LOG_EVENT_UNFILTERED itself
-- and compares it with what C_DamageMeter reports, per fight and per spell. It fights three short
-- fights, opens the per-spell breakdown, the three header menus, a second window, resets, and
-- places and restyles the meter in Edit Mode (discarded at the end: nothing is left in the layout).
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict; the screenshots show the windows.
--
-- The generated art is read from <profile>\Interface\Centurion\DamageMeter\ when it is there;
-- without it the meter falls back to stock art.
local DUMMY = "Expert's Training Dummy"

local function Log(text)
    table.insert(MadosSelfTestLog, "METER " .. text)
end

function MeterNote(text) Log(text) end

function MeterCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

-- the combat log, added up here ----------------------------------------------------
local seen = { done = 0, bySpell = {}, events = 0 }
local SPELL_EVENTS = { RANGE_DAMAGE = true, SPELL_DAMAGE = true, SPELL_PERIODIC_DAMAGE = true, DAMAGE_SHIELD = true,
    DAMAGE_SPLIT = true, SPELL_BUILDING_DAMAGE = true }
local listener = CreateFrame("Frame")
listener:RegisterEvent("COMBAT_LOG_EVENT_UNFILTERED")
listener:SetScript("OnEvent", function(_, _, _, event, source, _, _, dest, _, _, ...)
    local pet = UnitGUID("pet")
    if source ~= UnitGUID("player") and (not pet or source ~= pet) then return end
    if dest == UnitGUID("player") or (pet and dest == pet) then return end
    local spell, amount
    if event == "SWING_DAMAGE" then
        spell, amount = 6603, ...
    elseif SPELL_EVENTS[event] then
        local id, _, _, a = ...
        spell, amount = id, a
    else
        if event:find("_MISSED") then Log("log: " .. event .. " " .. tostring(select(event == "SWING_MISSED" and 1 or 4, ...))) end
        return
    end
    -- The whole blow: the dummy has 1 health and never dies, so its overkill is damage done.
    seen.done = seen.done + amount
    seen.bySpell[spell] = (seen.bySpell[spell] or 0) + amount
    seen.events = seen.events + 1
end)

function MeterSeen() return seen.done end
function MeterSeenReset() seen.done, seen.bySpell, seen.events = 0, {}, 0 end

local function Mine(sessionType, meterType)
    local session = C_DamageMeter.GetCombatSessionFromType(sessionType, meterType)
    for _, source in ipairs(session and session.combatSources or {}) do
        if source.isLocalPlayer then return source, session end
    end
    return nil, session
end

-- the meter's damage done for this character against the log's, in all and by spell
function MeterCompare(tag, sessionType)
    local me, session = Mine(sessionType, 0)
    Log(("%s: log %d in %d events; meter %s (session total %s, %d rows, %.1f s)"):format(tag, seen.done, seen.events,
        tostring(me and me.totalAmount), tostring(session and session.totalAmount), session and #session.combatSources or -1,
        session and session.durationSeconds or -1))
    MeterCheck(tag .. ": damage done equals the combat log", me and me.totalAmount or -1, seen.done)
    if not me then return end
    MeterCheck(tag .. ": the row's GUID is the player's", me.sourceGUID, UnitGUID("player"))
    local breakdown = C_DamageMeter.GetCombatSessionSourceFromType(sessionType, 0, me.sourceGUID, nil)
    local bySpell, parts = {}, {}
    for _, spell in ipairs(breakdown and breakdown.combatSpells or {}) do
        bySpell[spell.spellID] = (bySpell[spell.spellID] or 0) + spell.totalAmount
        parts[#parts + 1] = ("%s%s=%d"):format(GetSpellInfo(spell.spellID) or spell.spellID,
            spell.creatureName and spell.creatureName ~= "" and ("(" .. spell.creatureName .. ")") or "", spell.totalAmount)
    end
    Log(tag .. ": by spell " .. table.concat(parts, ", "))
    local wrong = 0
    for spell, amount in pairs(seen.bySpell) do
        if bySpell[spell] ~= amount then wrong = wrong + 1 Log(("  spell %d: log %d, meter %s"):format(spell, amount, tostring(bySpell[spell]))) end
    end
    for spell in pairs(bySpell) do
        if not seen.bySpell[spell] then wrong = wrong + 1 Log(("  spell %d only in the meter"):format(spell)) end
    end
    MeterCheck(tag .. ": spells that differ from the combat log", wrong, 0)
    -- the dummy is the only thing hit: what it took is what was done
    local taken = C_DamageMeter.GetCombatSessionFromType(sessionType, 10)
    MeterCheck(tag .. ": enemy damage taken equals the combat log", taken and taken.totalAmount or -1, seen.done)
    local dps = Mine(sessionType, 1)
    if dps and session.durationSeconds > 0 then
        MeterCheck(tag .. ": DPS is damage over the fight's length",
            math.floor(dps.amountPerSecond + 0.5), math.floor(me.totalAmount / session.durationSeconds + 0.5))
    end
end

function MeterSessions(tag)
    local parts = {}
    local list = C_DamageMeter.GetAvailableCombatSessions()
    for _, s in ipairs(list) do
        parts[#parts + 1] = ("#%d '%s' %.1fs"):format(s.sessionID, s.name or "", s.durationSeconds or -1)
    end
    Log(tag .. ": sessions " .. (#parts > 0 and table.concat(parts, ", ") or "none"))
    return #list
end

function MeterWindow(index) return CenturionDamageMeter.GetWindow(index or 1) end

-- 1 when the cog is drawn from the generated sheet, 0 when stock art stands in
function MeterArt()
    local texture = MeterWindow(1).cog:GetNormalTexture():GetTexture() or ""
    Log("the cog's texture: " .. texture)
    return texture:lower():find("centurion\\damagemeter", 1, true) and 1 or 0
end

function MeterDump(tag)
    local parts = {}
    for index = 1, 3 do
        local w = MeterWindow(index)
        if w and w:IsVisible() then
            local rows = {}
            for _, row in ipairs(w.list.rows) do
                if row:IsShown() and #rows < 4 then
                    rows[#rows + 1] = (row.name:GetText() or "") .. " = " .. (row.value:GetText() or "")
                end
            end
            parts[#parts + 1] = ("window %d %dx%d at %d,%d '%s%s' [%s] {%s}"):format(index, w:GetWidth(), w:GetHeight(),
                w:GetLeft() or -1, w:GetTop() or -1, w.timer:GetText() or "", w.typeName:GetText() or "",
                w.sessionName:GetText() or "", table.concat(rows, "; "))
        end
    end
    Log(("%s: meter %s; %s"):format(tag, DamageMeter:IsShown() and "shown" or "hidden",
        #parts > 0 and table.concat(parts, " | ") or "no window visible"))
end

function MeterBreakdown(tag)
    local b = MeterWindow(1).breakdown
    local rows = {}
    for _, row in ipairs(b.list.rows) do
        if row:IsShown() then rows[#rows + 1] = (row.name:GetText() or "") .. " = " .. (row.value:GetText() or "") end
    end
    Log(("%s: breakdown %s {%s}"):format(tag, b:IsShown() and "shown" or "hidden", table.concat(rows, "; ")))
    return b:IsShown() and #rows or 0
end

-- click the item of an open drop-down menu whose text starts with this
function MeterMenuClick(text)
    for level = 2, 1, -1 do
        local list = _G["DropDownList" .. level]
        if list and list:IsShown() then
            for i = 1, UIDROPDOWNMENU_MAXBUTTONS do
                local button = _G["DropDownList" .. level .. "Button" .. i]
                local label = button and button:IsShown() and button:GetText()
                if label and label:sub(1, #text) == text then
                    button:Click()
                    return true
                end
            end
        end
    end
    Log("CHECK FAIL no menu item " .. text)
end

function MeterMenuItems(tag)
    local parts = {}
    for level = 1, 2 do
        local list = _G["DropDownList" .. level]
        if list and list:IsShown() then
            for i = 1, UIDROPDOWNMENU_MAXBUTTONS do
                local button = _G["DropDownList" .. level .. "Button" .. i]
                if button and button:IsShown() then parts[#parts + 1] = button:GetText() or "" end
            end
            parts[#parts + 1] = "//"
        end
    end
    Log(tag .. ": menu " .. table.concat(parts, " | "))
end

local function EditBox()
    for _, child in ipairs({ CenturionEditModeOverlays:GetChildren() }) do
        if child.sys and child.sys.key == "DamageMeter" then return child end
    end
end
function MeterEditSelect()
    local box = EditBox()
    MeterCheck("the meter has an Edit Mode box", box and box:IsShown() and 1 or 0, 1)
    if box then
        box:GetScript("OnMouseDown")(box, "LeftButton")
        box:GetScript("OnMouseUp")(box, "LeftButton")
    end
end
function MeterEditSet(...)
    for i = 1, select("#", ...), 2 do
        local key, value = select(i, ...)
        if not CenturionEditMode_SetSetting("DamageMeter", key, value) then Log("CHECK FAIL could not set " .. key) end
    end
end
function MeterEditDiscard()
    SlashCmdList.CENTURIONEDITMODE()
    local popup = StaticPopup_FindVisible("CENTURION_EDITMODE_UNSAVED")
    MeterCheck("leaving Edit Mode with changes asks first", popup and 1 or 0, 1)
    if popup then _G[popup:GetName() .. "Button2"]:Click() end
end

-- Holds the scenario until combat has been over for 4 seconds: the meter counts a pull within 2
-- seconds of leaving combat as the same fight. Gives up after 40 seconds.
local calmSince, calmStart = nil, nil
function MeterAwaitCalm(n)
    local now = GetTime()
    calmStart = calmStart or now
    if UnitAffectingCombat("player") or UnitAffectingCombat("pet") then
        calmSince = nil
    else
        calmSince = calmSince or now
    end
    if (calmSince and now - calmSince >= 4) or now - calmStart > 40 then
        Log(("calm after %.1f s"):format(now - calmStart))
        calmSince, calmStart = nil, nil
        return
    end
    for i, step in ipairs(MadosSelfTestScenario) do
        if step.mark == "calm " .. n then
            table.insert(MadosSelfTestScenario, i, { "run", "MeterAwaitCalm(" .. n .. ")" })
            table.insert(MadosSelfTestScenario, i, { "wait", 0.5 })
            return
        end
    end
end

-- The hunter is here for the pet's damage; the warrior's run covers Edit Mode and the options.
function MeterSkipForHunter()
    if select(2, UnitClass("player")) ~= "HUNTER" then return end
    local steps, from, to = MadosSelfTestScenario, nil, nil
    for i, step in ipairs(steps) do
        if step.mark == "edit mode" then from = i elseif step.mark == "end" then to = i end
    end
    for i = to - 1, from, -1 do table.remove(steps, i) end
    Log("hunter: Edit Mode and options steps left out")
end

local FIGHT = "MadosQASecure([[TargetUnit(\"" .. DUMMY .. "\") AttackTarget() PetAttack()]])"
-- whatever of these the character knows (the warrior needs Bloodrage's rage before anything else)
local STRIKES = "MadosQASecure([[CastSpellByName('Bloodrage') CastSpellByName('Arcane Shot')]])"
local STRIKES2 = "MadosQASecure([[CastSpellByName('Rend') CastSpellByName('Multi-Shot')]])"
local STRIKES3 = "MadosQASecure([[CastSpellByName('Heroic Strike') CastSpellByName('Arcane Shot')]])"
local STOP = "MadosQASecure('StopAttack() PetFollow() ClearTarget()')"

MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "MeterCheck('C_DamageMeter', type(C_DamageMeter), 'table')"},
    {"run", "MeterCheck('the meter frame', type(DamageMeter), 'table')"},
    {"run", "MeterCheck('MadosQASecure (without it nothing is fought)', type(MadosQASecure), 'function')"},
    {"run", "MeterCheck('available', C_DamageMeter.IsDamageMeterAvailable(), true)"},
    {"run", "C_DamageMeter.ResetAllCombatSessions() for i = 2, 3 do local w = MeterWindow(i) if w then CenturionDamageMeter.DeleteWindow(w) end end"},
    {"run", "CenturionDamageMeter.SetWindowType(MeterWindow(1), 0) CenturionDamageMeter.SetWindowSession(MeterWindow(1), 0, nil) CenturionDamageMeter.SetWindowMinimized(MeterWindow(1), false)"},
    {"cvar", "damageMeterEnabled", "0"}, {"wait", 1},
    {"run", "MeterCheck('hidden while off', DamageMeter:IsShown() and 1 or 0, 0)"},
    {"cvar", "damageMeterEnabled", "1"}, {"wait", 1},
    {"run", "MeterCheck('shown once on', DamageMeter:IsShown() and 1 or 0, 1) MeterDump('enabled') MeterCheck('the first window is as high as the meter', math.floor(MeterWindow(1):GetHeight() + 0.5), 140)"},
    {"run", "MeterCheck('generated art loaded', MeterArt(), 1)"},
    {"shot", "enabled, nothing counted yet"},

    -- first fight
    {"run", "MeterNote('pet: ' .. tostring(UnitName('pet')) .. ', class ' .. tostring(select(2, UnitClass('player'))))"},
    {"run", FIGHT}, {"wait", 1}, {"run", STRIKES}, {"wait", 1.5}, {"run", STRIKES2}, {"wait", 1.5}, {"run", STRIKES3}, {"wait", 4},
    {"run", "MeterCheck('target', UnitName('target'), \"" .. DUMMY .. "\")"},
    {"run", "MeterCompare('first fight, fighting', 1) MeterDump('fighting')"},
    {"run", "MeterCheck('the timer runs in combat', (MeterWindow(1).timer:GetText() or '') ~= '' and 1 or 0, 1)"},
    {"shot", "first fight: Damage Done, Overall, the timer running"},
    {"run", "MeterWindow(1).list.rows[1]:Click()"}, {"wait", 1},
    {"run", "MeterCheck('a click on a row opens its breakdown', MeterBreakdown('first fight') > 0 and 1 or 0, 1)"},
    {"shot", "the breakdown by spell beside the window"},
    {"run", STOP}, {"wait", 1}, {"run", "MeterAwaitCalm(1)"}, {"wait", 0, mark = "calm 1"},
    {"run", "MeterCheck('out of combat', UnitAffectingCombat('player') and 1 or 0, 0)"},
    {"run", "MeterCheck('one fight recorded', MeterSessions('after the first fight'), 1)"},
    {"run", "MeterCompare('first fight, over', 0) MeterDump('after the first fight') MeterFirst = MeterSeen()"},
    {"run", "MeterCheck('no timer out of combat', MeterWindow(1).timer:GetText() or '', '')"},
    {"run", "MeterWindow(1).breakdown:Hide()"},

    -- second fight
    {"run", FIGHT}, {"wait", 5}, {"run", STOP}, {"wait", 1}, {"run", "MeterAwaitCalm(2)"}, {"wait", 0, mark = "calm 2"},
    {"run", "MeterCheck('two fights recorded', MeterSessions('after the second fight'), 2)"},
    {"run", "MeterCompare('both fights, Overall', 0)"},
    {"run", "local me = C_DamageMeter.GetCombatSessionFromType(1, 0).combatSources[1] MeterCheck('Current is the second fight alone', me and me.totalAmount or -1, MeterSeen() - MeterFirst)"},

    -- the session menu, and an earlier fight
    {"run", "MeterWindow(1).sessionButton:Click()"}, {"wait", 1},
    {"run", "MeterMenuItems('session menu')"},
    {"shot", "the session menu"},
    {"run", "MeterMenuClick('Combat 1')"}, {"wait", 1},
    {"run", "MeterDump('first fight picked') MeterCheck('the header shows the fight number', MeterWindow(1).sessionName:GetText(), '1')"},
    {"run", "local s = C_DamageMeter.GetCombatSessionFromID(1, 0) MeterCheck('the first fight still holds its own total', s and s.totalAmount or -1, MeterFirst)"},
    {"run", "MeterCheck('an earlier fight shows its length', (MeterWindow(1).timer:GetText() or '') ~= '' and 1 or 0, 1)"},
    {"shot", "the first fight picked: its number and length in the header"},
    {"run", "MeterWindow(1).sessionButton:Click()"}, {"wait", 0.5},
    {"run", "MeterMenuClick('Overall')"}, {"wait", 0.5},

    -- the type menu
    {"run", "MeterWindow(1).typeButton:Click()"}, {"wait", 0.5},
    {"run", "ToggleDropDownMenu(2, 1, nil, nil, nil, nil, nil, DropDownList1Button1)"}, {"wait", 0.5},
    {"run", "MeterMenuItems('type menu')"},
    {"shot", "the type menu, Damage opened"},
    {"run", "MeterMenuClick('DPS')"}, {"wait", 1},
    {"run", "MeterDump('DPS') MeterCheck('the window lists DPS', MeterWindow(1).typeName:GetText(), 'DPS')"},
    {"run", "CloseDropDownMenus()"},

    -- the settings menu, a second window
    {"run", "MeterWindow(1).cog:Click()"}, {"wait", 0.5},
    {"run", "MeterMenuItems('settings menu')"},
    {"shot", "the settings menu (window on DPS)"},
    {"run", "MeterMenuClick('Create New Window')"}, {"wait", 1},
    {"run", "MeterCheck('a second window', MeterWindow(2) and MeterWindow(2):IsVisible() and 1 or 0, 1)"},
    {"run", "CenturionDamageMeter.SetWindowType(MeterWindow(2), 10) CenturionDamageMeter.SetWindowType(MeterWindow(1), 0)"}, {"wait", 1},
    {"run", "MeterDump('two windows')"},
    {"shot", "two windows: Damage Done and Enemy Damage Taken"},
    {"run", "MeterWindow(2).minimize:Click()"}, {"wait", 0.5},
    {"shot", "the second window minimized"},
    {"run", "MeterWindow(2).cog:Click()"}, {"wait", 0.5},
    {"run", "MeterMenuItems('second window menu') MeterMenuClick('Delete Window')"}, {"wait", 0.5},
    {"run", "MeterCheck('Delete Window', MeterWindow(2):IsShown() and 1 or 0, 0)"},

    -- reset
    {"run", "MeterWindow(1).cog:Click()"}, {"wait", 0.5},
    {"run", "MeterMenuClick('Reset Data')"}, {"wait", 1},
    {"run", "MeterCheck('Reset Data: no fights left', MeterSessions('after reset'), 0)"},
    {"run", "MeterCheck('Reset Data: nothing counted', C_DamageMeter.GetCombatSessionFromType(0, 0).totalAmount, 0) MeterDump('after reset')"},
    {"shot", "after Reset Data"},
    {"run", "MeterSeenReset()"},
    {"run", FIGHT}, {"wait", 4},
    {"run", "MeterCompare('third fight, after the reset', 0)"},
    {"run", STOP}, {"wait", 1}, {"run", "MeterAwaitCalm(3)"}, {"wait", 0, mark = "calm 3"},
    {"run", "MeterCheck('fights are numbered from 1 again', C_DamageMeter.GetAvailableCombatSessions()[1].sessionID, 1)"},

    -- Edit Mode: placement and the settings
    {"run", "MeterSkipForHunter()"},
    {"run", "MeterCheck('out of combat', UnitAffectingCombat('player') and 1 or 0, 0)", mark = "edit mode"},
    {"run", "CenturionEditMode_Open()"}, {"wait", 2},
    {"run", "MeterDump('edit mode')"},
    {"shot", "Edit Mode: the meter's box with sample rows"},
    {"run", "MeterEditSelect()"}, {"wait", 1},
    {"shot", "Edit Mode: the meter selected, its settings page"},
    {"run", "MeterEditSet('x', -360, 'y', 120, 'point', 'CENTER', 'width', 300, 'height', 240, 'meterStyle', 'bordered', 'numbers', 'complete')"}, {"wait", 1},
    {"run", "MeterDump('edit mode, moved') MeterCheck('Frame Width 300', math.floor(DamageMeter:GetWidth() + 0.5), 300)"},
    {"shot", "Edit Mode: moved to the middle, 300 x 240, Bordered, Complete numbers"},
    {"run", "MeterEditSet('meterStyle', 'thin', 'barHeight', 26, 'textSize', 120, 'background', 100, 'showIcon', false)"}, {"wait", 1},
    {"shot", "Edit Mode: Thin style, bar height 26, text 120%, no icons, full background"},
    {"run", "MeterEditSet('meterStyle', 'default', 'classColor', false, 'opacity', 60, 'showIcon', true)"}, {"wait", 1},
    {"shot", "Edit Mode: Default style, class colours off, 60% transparency"},
    {"run", "MeterEditDiscard()"}, {"wait", 1},
    {"run", "MeterDump('after edit mode') MeterCheck('discarded: Frame Width 400 again', math.floor(DamageMeter:GetWidth() + 0.5), 400)"},
    {"shot", "back in play: the third fight at the meter's home"},

    -- the options page
    {"run", "MeterWindow(1).cog:Click()"}, {"wait", 0.5},
    {"run", "MeterMenuClick('Settings')"}, {"wait", 2},
    {"run", "MeterCheck('Settings opens the options page', CenturionCombatOptionsPanel:IsVisible() and 1 or 0, 1)"},
    {"run", "MeterCheck('Enable Damage Meter is ticked', CenturionDamageMeterCheck:GetChecked() and 1 or 0, 1)"},
    {"shot", "Interface options: Centurion, Combat"},
    {"run", "HideUIPanel(InterfaceOptionsFrame)"},
    {"cvar", "damageMeterEnabled", "0", mark = "end"},
    {"wait", 1},
    {"quit"},
}
