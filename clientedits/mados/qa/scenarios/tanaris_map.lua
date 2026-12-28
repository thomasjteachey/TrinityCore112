-- The War for Tanaris' world map: run with tanaris_map_drive.sh, which starts the match and hires three soldiers.
-- 01 the minimap, 02 the world map, 03 the same with the army out.
local function Log(text) table.insert(MadosSelfTestLog, "MAP " .. text) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
function MapState(tag)
    local x, y = GetPlayerMapPosition("player")
    -- the box of WorldMapArea row 9532
    Log(("%s: map %s, area id %s, level %s, overlays %s, shown %s, zone %s, at %.3f %.3f = world X %.0f Y %.0f"):format(tag, tostring(GetMapInfo()), tostring(GetCurrentMapAreaID()),
        tostring(GetCurrentMapDungeonLevel()), tostring(GetNumMapOverlays()), tostring(WorldMapFrame:IsShown()), tostring(GetRealZoneText()), x, y, -6980 - y * 2600, -1450 - x * 3900))
    for i = 1, 12, 11 do local t = _G["WorldMapDetailTile" .. i]; Log(("tile %d: %s"):format(i, tostring(t and t:GetTexture()))) end
    Log(("raid %d, party %d, landmarks %d"):format(GetNumRaidMembers(), GetNumPartyMembers(), GetNumMapLandmarks()))
end
local tries = 0
function MapWait()
    if CenturionTanarisWarFrame and CenturionTanarisWarFrame:IsShown() then return end
    tries = tries + 1
    local at
    for index, step in ipairs(MadosSelfTestScenario) do if step[2] == "MapWait()" then at = index end end
    if tries < 40 then table.insert(MadosSelfTestScenario, at + 1, {"wait", 3}); table.insert(MadosSelfTestScenario, at + 2, {"run", "MapWait()"})
    else Log("no match started"); table.insert(MadosSelfTestScenario, at + 1, {"quit"}) end
end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "MapWait()"}, {"wait", 8}, {"shot", "minimap"},
    {"run", "ToggleFrame(WorldMapFrame)"}, {"wait", 3}, {"run", "MapState('start')"}, {"shot", "map"},
    {"wait", 40}, {"run", "MapState('army')"}, {"shot", "map army"}, {"quit"},
}
