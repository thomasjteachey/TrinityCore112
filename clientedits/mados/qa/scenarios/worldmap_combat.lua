-- The world map in combat after an addon has tainted it. About 45 s, on any realm where the tester is a GM:
--   run_qa.ps1 -Exe <automation build> -Scenario scenarios\worldmap_combat.lua -Map 1 -Place '-7215.96,455.47,13.8,1.5'   (Southwind Village, Silithus)
-- Before the fix (CGQuestPOIFrame was protected) the switch from the quest list to the full map resized the marker layer but
-- not the map art, so the player and the graveyards stood in the wrong place. Each part measures where they really are on
-- the art. "CHECK ok/FAIL" lines are the verdict.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f WMAP %s"):format(GetTime(), text)) end
local function Check(fine, text) Log(("CHECK %s %s"):format(fine and "ok" or "FAIL", text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

local blocked = 0
local listener = CreateFrame("Frame")
for _, event in ipairs({ "ADDON_ACTION_BLOCKED", "ADDON_ACTION_FORBIDDEN", "INTERFACE_ACTION_BLOCKED" }) do listener:RegisterEvent(event) end
listener:SetScript("OnEvent", function(_, event, a, b) blocked = blocked + 1; Log(("%s %s %s"):format(event, tostring(a), tostring(b))) end)

-- Where the middle of a frame is on the map art, 0 to 1 each way.
local function OnArt(frame)
    local art, x, y = WorldMapDetailFrame, frame:GetCenter()
    local scale, artScale = frame:GetEffectiveScale(), art:GetEffectiveScale()
    return (x * scale - art:GetLeft() * artScale) / (art:GetWidth() * artScale),
        (art:GetTop() * artScale - y * scale) / (art:GetHeight() * artScale)
end

function WMapTaint()        -- what any addon does that touches the map's settings
    MadosQASecure("WorldMapQuestShowObjectives:SetChecked(1); WorldMapQuestShowObjectives_Toggle(); if WORLDMAP_SETTINGS.size == WORLDMAP_WINDOWED_SIZE then WorldMap_ToggleSizeUp() end")
    WORLDMAP_SETTINGS.size = WORLDMAP_SETTINGS.size
    Log(("size %.3f, tainted %s, quests %d"):format(WORLDMAP_SETTINGS.size, tostring(not issecurevariable(WORLDMAP_SETTINGS, "size")), GetNumQuestLogEntries()))
end

-- Tries once a second until he really is in combat: out of it nothing is blocked, and every check would pass on a broken client.
local fighter, since = CreateFrame("Frame"), 1
fighter:Hide()
fighter:SetScript("OnUpdate", function(self, elapsed)
    since = since + elapsed
    if since < 1 then return end
    since = 0
    if InCombatLockdown() then self:Hide() else MadosQASecure("TargetNearestEnemy(); AttackTarget()") end
end)
function WMapFight() fighter:Show() end

function WMapMeasure(tag, size)
    Check(InCombatLockdown() and true or false, tag .. ": in combat")
    Check(WorldMapFrame:IsShown() and true or false, tag .. ": the map is open")
    Check(math.abs(WORLDMAP_SETTINGS.size - size) < 0.001, ("%s: layout %.3f, want %.3f"):format(tag, WORLDMAP_SETTINGS.size, size))
    local art, layer = WorldMapDetailFrame:GetScale(), WorldMapButton:GetScale()
    Check(math.abs(art - size) < 0.001 and math.abs(layer - size) < 0.001, ("%s: art scale %.3f, marker scale %.3f"):format(tag, art, layer))
    local x, y = GetPlayerMapPosition("player")
    local atX, atY = OnArt(WorldMapPlayer)
    Check(x > 0 and math.abs(atX - x) < 0.005 and math.abs(atY - y) < 0.005, ("%s: player drawn at %.3f %.3f, really %.3f %.3f"):format(tag, atX, atY, x, y))
    local graves, right = CENTURION_BOTMAP_GRAVEYARDS[GetCurrentMapAreaID() - 1] or {}, 0
    local seen = 0
    for _, child in ipairs({ WorldMapButton:GetChildren() }) do
        if type(child.label) == "string" and child:IsShown() then
            for _, grave in ipairs(graves) do
                if grave[3] == child.label then
                    seen = seen + 1
                    local gx, gy = OnArt(child)
                    if math.abs(gx - grave[1]) < 0.005 and math.abs(gy - grave[2]) < 0.005 then right = right + 1 end
                    break
                end
            end
        end
    end
    Check(seen > 0 and right == seen, ("%s: %d of %d graveyards in place"):format(tag, right, seen))
end

function WMapSay(text) SendChatMessage(text, "SAY") end
function WMapOpen() MadosQASecure("ToggleFrame(WorldMapFrame)") end       -- as the key does
function WMapFull() WorldMapFrame_SetFullMapView() end                    -- as an addon would

function WMapEnd() Check(blocked == 0, ("%d blocked actions"):format(blocked)) end

MadosSelfTestScenario = {
    {"wait", 6}, {"run", "WMapTaint()"},
    {"run", "WMapSay('.revive')"}, {"wait", 1}, {"run", "WMapSay('.cheat god on')"}, {"wait", 0.5}, {"run", "WMapSay('.gm off')"}, {"wait", 0.5},
    {"run", "WMapSay('.npc add temp noloot 12179')"}, {"wait", 2},
    {"run", "WMapFight()"}, {"wait", 8},
    -- opened with the key: Silithus has no quest of his, so the map changes to the full view by itself
    {"run", "WMapOpen()"}, {"wait", 2}, {"run", "WMapMeasure('opened', WORLDMAP_FULLMAP_SIZE)"}, {"shot", "opened"},
    {"run", "WorldMapFrame.blockWorldMapUpdate = true; WorldMapFrame_SetQuestMapView()"}, {"wait", 0.5}, {"run", "WMapMeasure('quest list', WORLDMAP_QUESTLIST_SIZE)"},
    {"run", "WMapFull()"}, {"wait", 0.5}, {"run", "WMapMeasure('full again', WORLDMAP_FULLMAP_SIZE)"},
    {"run", "WMapEnd()"}, {"run", "WorldMapFrame.blockWorldMapUpdate = nil; MadosQASecure('HideUIPanel(WorldMapFrame)')"},
    {"run", "WMapSay('.cheat god off')"}, {"wait", 0.5}, {"run", "WMapSay('.gm on')"}, {"wait", 0.5}, {"run", "WMapSay('.combatstop Madosprobe')"}, {"wait", 0.5}, {"run", "WMapSay('.gm off')"}, {"wait", 1}, {"quit"},
}
