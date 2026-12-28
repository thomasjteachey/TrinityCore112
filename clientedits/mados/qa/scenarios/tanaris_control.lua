-- Lasso, move, attack-move, hold, stop, keys, the ground and rally points in the War for Tanaris, with rts-qa.ps1 and tanaris_control_drive.sh.
-- The mouse is a pretended cursor and the map's own handlers: what is tested is the real frames at the real scale.
-- Every line "CHECK ok|FAIL" in MadosSelfTestLog is one of the checks.
local function Log(text) table.insert(MadosSelfTestLog, "CTL " .. text) end
seterrorhandler(function(message) if #MadosSelfTestLog < 400 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local lines, seen = CreateFrame("Frame"), {}
lines:RegisterEvent("CHAT_MSG_ADDON")
lines:SetScript("OnEvent", function(_, _, prefix, message)
    local what = prefix == "CCGAME" and message:match("^RTS:(%u+)")
    if what then seen[what] = (seen[what] or 0) + 1; if seen[what] <= 3 then Log(message) end end
end)
local War = CenturionTanarisWar
local function Check(what, ok, got) Log(("CHECK %s %s (%s) at %.1f"):format(ok and "ok" or "FAIL", what, tostring(got), GetTime())) end
local waits = {}
local function Until(what, condition, most)
    if condition() then return true end
    waits[what] = (waits[what] or 0) + 1
    for index, step in ipairs(MadosSelfTestScenario) do if step[2] == what then
        if waits[what] < (most or 40) then table.insert(MadosSelfTestScenario, index + 1, {"wait", 1}); table.insert(MadosSelfTestScenario, index + 2, {"run", what})
        else Check(what, false, "gave up") end
        return
    end end
end
-- The mouse on the map: a place of the world as a place of the cursor, whatever the zoom.
local pretend, cursor = nil, GetCursorPosition
GetCursorPosition = function() if pretend then return pretend[1], pretend[2] end return cursor() end
local hole, zoom, left, top = nil, 1, 0, 0        -- the map's view, followed here step by step
local function Point(x, y) return ((-2210 - y) / 2480 - left) * zoom * 196, ((-7040 - x) / 2480 - top) * zoom * 196 end
local function At(x, y)
    local right, down = Point(x, y)
    local scale = hole:GetEffectiveScale()
    pretend = { (hole:GetLeft() + right) * scale, (hole:GetTop() - down) * scale }
end
function Down(button, x, y) At(x, y); hole:GetScript("OnMouseDown")(hole, button) end
function Up(button, x, y) At(x, y); hole:GetScript("OnMouseUp")(hole, button) end
function Click(button, x, y) Down(button, x, y); Up(button, x, y) end
function Wheel(steps, x, y)
    At(x, y)
    local right, down = Point(x, y)
    hole:GetScript("OnMouseWheel")(hole, steps)
    local ulx, uly, _, _, urx = hole.picture:GetTexCoord(); zoom, left, top = 1 / (urx - ulx), ulx, uly
    local nowRight, nowDown = Point(x, y)
    if steps > 0 then Check("the wheel zooms where the cursor is", zoom > 1 and math.abs(nowRight - right) + math.abs(nowDown - down) < 30, ("%.1f times, %.1f %.1f"):format(zoom, nowRight - right, nowDown - down)) end
end
local function Count(test) local n = 0; for _, s in pairs(War.soldiers) do if test(s) then n = n + 1 end end; return n end
local function Off(s, x, y) return math.sqrt((s.x - x) ^ 2 + (s.y - y) ^ 2) end
function Started() Until("Started()", function() hole = CenturionTanarisWarFrame.map.hole; return CenturionTanarisWarFrame:IsShown() end, 90) end
function Army() Until("Army()", function() return Count(function() return true end) >= 10 end, 60) end
function Show(tag)
    local out = {}
    for id, s in pairs(War.soldiers) do table.insert(out, ("%s %d,%d k%d c%d %.0f%% %s%s"):format(id, s.x, s.y, s.kind, s.class, s.health * 100, s.order, s.fights and "!" or "")) end
    table.sort(out); Log(tag .. ": " .. table.concat(out, " + ") .. " ++ enemies " .. #War.enemies)
end
local movers, rest, corner = {}, {}
function Box()   -- a box round the southern half of them, held
    local list = {}
    for _, s in pairs(War.soldiers) do table.insert(list, s) end
    table.sort(list, function(a, b) return a.y > b.y end)
    corner = { -8500, (list[5].y + list[6].y) / 2 }
    if list[5].y == list[6].y then corner[2] = list[5].y + 1 end
    Down("LeftButton", -8250, -2950); At(corner[1], corner[2])
end
function Boxed()
    Up("LeftButton", corner[1], corner[2])
    local n = 0
    for id in pairs(War.soldiers) do if War.selection[id] then movers[id] = true; n = n + 1 else rest[id] = true end end
    Check("the box takes some of them", n > 0 and n < 10, n)
end
local goal
function Goal(x, y) goal = { x, y, GetTime() } end
local function Of(set, test) local all, n = true, 0; for id in pairs(set) do local s = War.soldiers[id]; if s then n = n + 1; if not test(s) then all = false end end end; return all and n > 0, n end
function Arrived() if Until("Arrived()", function() return (Of(movers, function(s) return s.order == "S" and Off(s, goal[1], goal[2]) < 30 end)) end, 60) then
    Check("the movers are there, and stand", true, ("%.0f s"):format(GetTime() - goal[3])); Show("there") end end
function Stayed() Check("the others held their spot", (Of(rest, function(s) return s.order == "H" end)), "") end
function Order(which, want) Check(which .. " carry " .. want, (Of(which == "movers" and movers or rest, function(s) return s.order == want end)), "") end
function Enemies() Until("Enemies()", function() local n = 0; for _, e in ipairs(War.enemies) do if Off(e, -8370, -3010) < 60 then n = n + 1 end end; return n >= 2 end, 90) end
local function Fighting(set) for id in pairs(set) do local s = War.soldiers[id]; if s and s.fights then return true end end end
function Fought() if Until("Fought()", function() return Fighting(rest) end, 20) then Check("those on hold fight who comes near", true, "") end end
function PassedBy() Check("the movers do not fight", not Fighting(movers), "") end
function Select(set) local ids = {}; for id in pairs(set) do if War.soldiers[id] then table.insert(ids, id) end end; War.Select(ids) end
function Movers() Select(movers) end
function Rest() Select(rest) end
-- keys, as if the cursor were on the console
function Keys(on)
    War.mapBlock.IsMouseOver = function() return on end
    War.card.IsMouseOver = War.mapBlock.IsMouseOver; War.squad.IsMouseOver = War.mapBlock.IsMouseOver
end
function Bound(want) local s, a = GetBindingAction("S", true), GetBindingAction("A", true); Check(want and "the keys are the console's" or "the keys are the player's again", (s:find("^CLICK CenturionTanarisWarKeyS") ~= nil) == want and (a:find("^CLICK CenturionTanarisWarKeyA") ~= nil) == want, s .. ", " .. a) end
-- (a test is no trusted code: in a fight the game keeps the keys until it is over)
function Released() if Until("Released()", function() return not GetBindingAction("S", true):find("^CLICK CenturionTanarisWarKeyS") end, 30) then Bound(false) end end
function Press(key) local b = _G["CenturionTanarisWarKey" .. key]; b:Click("LeftButton", true); b:Click("LeftButton", false) end
-- the same order by a click on the ground (a client with CenturionGroundOrder)
function Ground() PetMoveTo("hover", -8352, -3000, 9.3) end
function GroundClick() PetMoveTo(-8352, -3000, 9.3); PetMoveTo("hover") end
function Grounded() Check("the ground was clicked", not War.mode and Count(function(s) return s.order == "A" end) > 0, tostring(War.mode)) end
-- the workshop, 60 yards ahead of the player: its rally point, and one hired there
local old = {}
function Rally() for id in pairs(War.soldiers) do old[id] = true end; Click("LeftButton", -8305, -3010); Check("the workshop is picked", War.building ~= nil, tostring(War.building)) end
function Hired() if Until("Hired()", function() for id, s in pairs(War.soldiers) do if not old[id] and Off(s, -8200, -3150) < 25 then return true end end end, 70) then Check("a new soldier walks to the rally point", true, ""); Show("rallied") end end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 2}, {"run", "Army()"}, {"wait", 4}, {"run", "Show('army')"}, {"shot", "army follows"},
    {"run", "CenturionTanarisWar.Command('H')"}, {"run", "Wheel(4, -8360, -3010)"}, {"wait", 1}, {"run", "Box()"}, {"wait", 0.3}, {"shot", "the box"}, {"run", "Boxed()"},
    {"wait", 0.5}, {"shot", "half selected"}, {"run", "Wheel(-9, -8360, -3010)"}, {"wait", 0.5},
    {"run", "Click('RightButton', -8560, -3150)"}, {"run", "Goal(-8560, -3150)"}, {"wait", 0.2}, {"shot", "sent"}, {"wait", 1}, {"run", "Order('movers', 'M')"},
    {"run", "Show('on the way')"}, {"run", "Arrived()"}, {"run", "Stayed()"}, {"shot", "there"},
    {"run", "Enemies()"}, {"run", "Fought()"}, {"run", "Movers()"}, {"run", "CenturionTanarisWar.SetMode('M')"}, {"run", "Click('LeftButton', -8330, -3100)"}, {"shot", "fight, and others sent past it"},
    {"wait", 3}, {"run", "PassedBy()"}, {"run", "Show('passing')"}, {"wait", 4}, {"run", "PassedBy()"},
    {"run", "Rest()"}, {"run", "Keys(true)"}, {"wait", 0.3}, {"run", "Bound(true)"}, {"run", "Press('A')"}, {"run", "Click('LeftButton', -8460, -3060)"}, {"wait", 1}, {"run", "Order('rest', 'A')"},
    {"wait", 12}, {"run", "Show('after')"}, {"run", "CenturionTanarisWar.Select({})"}, {"run", "Press('S')"}, {"wait", 1.5}, {"run", "Order('rest', 'S')"}, {"run", "Order('movers', 'S')"},
    {"run", "Keys(false)"},
    {"run", "Ground()"}, {"run", "CenturionTanarisWar.SetMode('A')"}, {"wait", 1}, {"shot", "reticle"}, {"run", "GroundClick()"}, {"wait", 1}, {"run", "Grounded()"},
    {"wait", 6}, {"run", "Wheel(3, -8305, -3010)"}, {"run", "Rally()"}, {"run", "Click('RightButton', -8200, -3150)"}, {"wait", 1}, {"shot", "rally point"},
    {"run", "Hired()"}, {"shot", "rallied"}, {"run", "Released()"}, {"quit"},
}
