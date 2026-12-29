-- The camera in every building one can sit in: near, far and from the other side, with the building and its rider in sight, and no line under
-- a building's name. qa_run.sh camera: qa_common.lua, qa_setup.sql and qa_camera_drive.sh. The pictures say whether the building is there.
function AtCore() Until("AtCore()", function() local x = At(); return x and x < -9300 end, 60) end
function OnFlat(n) Until("OnFlat(" .. n .. ")", function() local x = At(); return x and x > -8450 and x < -8250 and Buildings() >= n end, 90) end
-- camera height, height over the rider, on the rider, distance
function Cam(what, least)
    local s = { MadosQAPadState() }; for i = 1, 11 do s[i] = s[i] == nil and "-" or s[i] end
    Check("camera " .. what, s[10] == true and s[11] >= least and s[9] > -1, ("%s, %.1f high, %.1f over the rider, on the rider %s, %.1f away"):format(tostring(s[1]), s[8], s[9], tostring(s[10]), s[11]))
end
function Named(name)   -- under the name comes the level or nothing, never a title
    GameTooltip:SetOwner(UIParent, "ANCHOR_CENTER"); GameTooltip:SetUnit("target"); local said = {}
    for line = 1, GameTooltip:NumLines() do table.insert(said, _G["GameTooltipTextLeft" .. line]:GetText() or "") end; GameTooltip:Hide()
    Check("no title under " .. name, said[1] == name and not (said[2] or ""):find("Converted") and not (said[2] or ""):find("NULL"), table.concat(said, " / "))
end
function Left(name) Check("out of the " .. name, not UnitInVehicle("player")) end
-- On the Goblin Workshop a chimney stands behind the rider and holds the camera near; from the other side it goes all the way out.
local S = { {"wait", 5}, {"run", "Started()"}, {"wait", 4}, {"shot", "started"}, {"zoom", 20} }
for index, name in ipairs({ "Alliance Core", "Barracks", "Lodge", "Sanctum", "Temple", "Goblin Workshop" }) do
    local core = index == 1
    for _, step in ipairs({ {"run", core and "AtCore()" or "OnFlat(" .. index - 1 .. ")"}, {"wait", core and 1 or 4}, {"run", core and "Halt()" or "Run()"}, {"wait", core and 0 or 5}, {"run", "Halt()"}, {"wait", 0.5},
        {"run", "Target('" .. name .. "')"}, {"run", "Named('" .. name .. "')"}, {"run", "Board()"}, {"wait", 2}, {"run", "Aboard(" .. index .. ")"}, {"wait", 1},
        {"run", "ResetView(4) SetView(4)"}, {"wait", 2.5}, {"run", "Cam('near, " .. name .. "', 2)"}, {"shot", name .. " near"},
        {"run", "CameraZoomOut(30)"}, {"wait", 2.5}, {"run", "Cam('far, " .. name .. "', " .. (index == 6 and 3 or 12) .. ")"}, {"shot", name .. " far"},
        {"run", "MadosQASecure('MoveViewRightStart(1)')"}, {"wait", 1}, {"run", "MadosQASecure('MoveViewRightStop()')"}, {"wait", 1.5}, {"run", "Cam('round, " .. name .. "', 12)"}, {"shot", name .. " round"},
        {"run", "MadosQASecure('VehicleExit()')"}, {"wait", 2.5}, {"run", "Left('" .. name .. "')"}, {"shot", name .. " left"} }) do table.insert(S, step) end
end
table.insert(S, {"quit"}); MadosSelfTestScenario = S
