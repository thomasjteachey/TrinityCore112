-- Cooldown Viewer: Centurion's own rows (clientedits\mados\cooldown_viewer_centurion.py). Run with
--   -Sql scenarios\cooldown_viewer_centurion_setup.sql
-- once as Madosprobe (warrior) and once with -Character Madoshunt (hunter), then pipe
-- cooldown_viewer_centurion_teardown.sql. The exe needs MadosQASecure (see cooldown_viewer.lua).
-- It checks that talent abilities, spells held under a Centurion id and the racial are listed, then
-- casts a few and looks at their icons. Racials start under Not Displayed, as in Forever, so Blood
-- Fury is put on Utility first. A spell CenturionDev's own Spell.dbc lacks is dropped at login and
-- logged as "not on this server" (on 2026-12-24: Fatal Strike, Dauntless Spin, Manhandle and Sniper
-- Shot). "CHECK ok/FAIL" in MadosSelfTestLog is the verdict.
local M, Category = CenturionCooldownViewer, Enum.CooldownViewerCategory
local _, CLASS = UnitClass("player")

local function Log(text)
    table.insert(MadosSelfTestLog, "CDC " .. text)
end

local function Check(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local function Guard(name, body)
    _G[name] = function(...)
        local ok, problem = pcall(body, ...)
        if not ok then
            Log("CHECK FAIL ERROR in " .. name .. ": " .. tostring(problem))
        end
    end
end

-- category, the row's spell, the spell it should stand for on this character
local WANT = {
    WARRIOR = {
        { "Essential", 81506 }, { "Essential", 81513 }, { "Utility", 81271 }, { "Utility", 3411 },
        { "Utility", 81518 }, { "Utility", 676, 81492 }, { "Utility", 20572 }, { "TrackedBuff", 89753 },
    },
    HUNTER = {
        { "Essential", 1978, 90460 }, { "Essential", 1495, 81285 }, { "Essential", 19574, 81300 },
        { "Essential", 81542 }, { "Essential", 23989 }, { "Utility", 81297 }, { "Utility", 90263 },
        { "Utility", 19386 }, { "Utility", 20572 }, { "TrackedBuff", 81948 }, { "TrackedBuff", 81949 },
    },
}

-- in the client's Spell.dbc, not in CenturionDev's
local MISSING = { [81506] = true, [81513] = true, [81518] = true, [81542] = true }

local function Info(category, spellID, unlearned)
    for _, id in ipairs(C_CooldownViewer.GetCooldownViewerCategorySet(Category[category], unlearned)) do
        local info = C_CooldownViewer.GetCooldownViewerCooldownInfo(id)
        if info.spellID == spellID then
            return info
        end
    end
end

local function Frame(spellID)
    for _, viewer in ipairs({ EssentialCooldownViewer, UtilityCooldownViewer, BuffIconCooldownViewer }) do
        for _, frame in ipairs(viewer.frames) do
            if frame.item and frame:IsShown() and frame.item.info.spellID == spellID then
                return frame
            end
        end
    end
end

Guard("CDCLists", function()
    CENTURION_COOLDOWN_VIEWER = nil
    M.Layouts:Load("")
    M.Data:Refresh()
    for _, want in ipairs(WANT[CLASS]) do
        local category, spellID, held = want[1], want[2], want[3]
        local info = Info(category, spellID)
        local name = GetSpellInfo(spellID) or tostring(spellID)
        if not info and MISSING[spellID] then
            Log(name .. " is not on this server")
            Check(name .. " is offered as unlearned in " .. category, Info(category, spellID, true) and 1 or 0, 1)
        else
            Check(name .. " is learned and in " .. category, info and 1 or 0, 1)
        end
        if info and held then
            Check(name .. " stands for the spell held", info.overrideSpellID, held)
        end
    end
    -- nothing without a name, even with the unlearned spells listed, and no other race's racials
    local count, nameless = 0, 0
    for category = 0, 8 do
        for _, id in ipairs(C_CooldownViewer.GetCooldownViewerCategorySet(category, true)) do
            local info = C_CooldownViewer.GetCooldownViewerCooldownInfo(id)
            count = count + 1
            if not info.equipSlot and not GetSpellInfo(info.spellID) then
                nameless = nameless + 1
                Log("no name: " .. id)
            end
        end
    end
    Log(count .. " rows for this character")
    Check("rows without a name", nameless, 0)
    Check("War Stomp is not an orc's", Info("Utility", 20549, true) and 1 or 0, 0)
end)

Guard("CDCIcon", function(what, spellID, seconds)
    local frame = Frame(spellID)
    Log(("%s: frame %s, sweep %s, texture %s"):format(what, tostring(frame ~= nil), tostring(frame and frame.sweepDuration),
        tostring(frame and frame.icon:GetTexture())))
    Check(what .. " has an icon up", frame and 1 or 0, 1)
    Check(what .. " sweeps", frame and frame.sweepDuration and frame.sweepDuration >= seconds and 1 or 0, 1)
end)

Guard("CDCWindow", function()
    CooldownViewerSettings_Show()
    Check("settings window shown", CooldownViewerSettings:IsShown() and 1 or 0, 1)
end)

Guard("CDCCleanup", function()
    CooldownViewerSettings:Hide()
    M.Layouts:Load("")
    M.Layouts.dirty = true
    M.Layouts:Save()
end)

Guard("CDCShowRacial", function()
    local racial = Info("Utility", 20572)
    Check("Blood Fury starts under Not Displayed", M.Data:GetItem(racial.cooldownID).category, Category.HiddenActive)
    Check("Blood Fury to Utility", M.Data:SetCategory(racial.cooldownID, Category.Utility), Enum.CooldownLayoutStatus.Success)
end)

local function Cast(name)
    return { "run", ("MadosQASecure([[CastSpellByName(\"%s\")]])"):format(name) }
end

MadosSelfTestScenario = {
    {"wait", 12},
    {"cvar", "cooldownViewerEnabled", "1"}, {"wait", 1},
    {"run", "CDCLists()"}, {"wait", 1},
    {"shot", "the viewers with Centurion's rows"},
    {"run", "CDCShowRacial()"}, {"wait", 0.5},
    Cast("Blood Fury"), {"wait", 1},
    {"run", "CDCIcon('Blood Fury', 20572, 10)"},
}

local function Add(...)
    for _, step in ipairs({ ... }) do
        table.insert(MadosSelfTestScenario, step)
    end
end

if CLASS == "WARRIOR" then
    Add({"wait", 1}, Cast("Berserker Stance"), {"wait", 1}, {"run", "CDCIcon('Dancing', 89753, 4)"},
        {"shot", "Blood Fury and Dancer's buff"}, {"wait", 1}, Cast("Battle Stance"))
else
    Add({"wait", 1}, Cast("Readiness"), {"wait", 1}, {"run", "CDCIcon('Readiness', 23989, 500)"},
        {"shot", "Blood Fury and Readiness"})
end
Add({"run", "CDCWindow()"}, {"wait", 1}, {"shot", "Cooldown Settings"},
    {"run", "CDCCleanup()"}, {"cvar", "cooldownViewerEnabled", "0"}, {"wait", 1}, {"quit"})
