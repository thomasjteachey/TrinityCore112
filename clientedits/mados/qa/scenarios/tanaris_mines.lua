-- Gold mines, peons and several Cores on the map of the War for Tanaris, with rts-qa.ps1 and tanaris_mines_drive.sh.
-- In less than five minutes: after that the client counts as away, and who is away leaves the battle.
-- The mouse is a pretended cursor and the map's own handlers. Every line "CHECK ok|FAIL" in MadosSelfTestLog is one of the checks.
local function Log(text) table.insert(MadosSelfTestLog, "MIN " .. text) end
seterrorhandler(function(message) if #MadosSelfTestLog < 400 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
local lines, seen = CreateFrame("Frame"), {}
lines:RegisterEvent("CHAT_MSG_ADDON"); lines:RegisterEvent("UI_ERROR_MESSAGE"); lines:RegisterEvent("CHAT_MSG_BG_SYSTEM_ALLIANCE")
lines:SetScript("OnEvent", function(_, event, prefix, message)
    if event ~= "CHAT_MSG_ADDON" then return Log(event .. " " .. tostring(prefix)) end
    local what = prefix == "CCGAME" and message:match("^RTS:(%u+)")
    if what then seen[what] = (seen[what] or 0) + 1; if seen[what] <= 2 or ((what == "M" or what == "C") and seen[what] % 10 == 0) then Log(message) end end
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
local hole, pretend, cursor = nil, nil, GetCursorPosition
GetCursorPosition = function() if pretend then return pretend[1], pretend[2] end return cursor() end
local function At(right, down) local scale = hole:GetEffectiveScale(); pretend = { (hole:GetLeft() + right) * scale, (hole:GetTop() - down) * scale } end
local function Spot(x, y)
    local ulx, uly, _, _, urx = hole.picture:GetTexCoord(); local zoom = 1 / (urx - ulx)
    return ((-2210 - y) / 2480 - ulx) * zoom * 196, ((-7040 - x) / 2480 - uly) * zoom * 196
end
local function Click(button, right, down) At(right, down); hole:GetScript("OnMouseDown")(hole, button); hole:GetScript("OnMouseUp")(hole, button) end
local function Mark(kind, owner, mine)
    for _, mark in ipairs(War.console.marks) do local p = mark.place; if p and mark:IsShown() and p.kind == kind and (not owner or p.owner == owner) and (not mine or p.mine == mine) then return p, mark end end
end
local function Count(set, test) local n = 0; for _, one in pairs(set) do if not test or test(one) then n = n + 1 end end return n end
function Started() Until("Started()", function() hole = CenturionTanarisWarFrame.map.hole; return CenturionTanarisWarFrame:IsShown() and Count(War.peons) >= 5 end, 100) end
function Tell(tag)
    local out = {}
    for _, mark in ipairs(War.console.marks) do local p = mark.place; if p and mark:IsShown() then
        table.insert(out, ("%s %s%s %d,%d pin %.0f,%.0f %s"):format(p.kind, p.owner, p.unseen and " unseen" or p.rising and " rising" or "", p.x, p.y, p.right, p.down, p.gold and p.gold .. " left, peons " .. p.peons or tostring(p.percent) .. "%")) end end
    for id, p in pairs(War.peons) do table.insert(out, ("peon %s %d,%d mine %d%s"):format(id, p.x, p.y, p.class, p.kind == 2 and " gold" or "")) end
    Log(tag .. ": " .. table.concat(out, " + ") .. " ++ enemy peons " .. #War.enemyPeons)
end
function Marks()
    local mines, cores = 0, 0
    for _, mark in ipairs(War.console.marks) do if mark:IsShown() then if mark.place.kind == "mine" then mines = mines + 1 elseif mark.place.kind == "core" then cores = cores + 1 end end end
    Check("seven mines and the two Cores of the start", mines == 7 and cores == 2, mines .. ", " .. cores)
    local p = Mark("mine", "O"); Check("five peons at home", p and p.peons == 5, p and p.peons)
end
function Zoom(steps, x, y) At(Spot(x, y)); hole:GetScript("OnMouseWheel")(hole, steps) end
function MineClick() local p = Mark("mine", "O", 1); Click("LeftButton", p.right, p.down); Check("a click on the mine picks its peons", Count(War.workers) == 5, Count(War.workers)) end
function Guarded() local p = Mark("mine", nil, 4); Click("RightButton", p.right, p.down) end
function StillHome() Check("a mine without a Core: they stay", Count(War.peons, function(p) return p.class == 0 end) >= 5, "") end
function Second() if Until("Second()", function() local p = Mark("core", "O", 4); return p and not p.rising end, 60) then Check("the second Core is on the map", true, "") end end
local sent, since = {}, nil
function Box() local a, b = Spot(-9290, -2985); At(a, b); hole:GetScript("OnMouseDown")(hole, "LeftButton"); At(Spot(-9365, -3045)) end
function Boxed() hole:GetScript("OnMouseUp")(hole, "LeftButton"); Check("a box takes peons where no soldier is", Count(War.workers) >= 1 and not next(War.selection), Count(War.workers)) end
function Send() local n = 0; for id in pairs(War.workers) do n = n + 1; if n > 3 then War.workers[id] = nil else sent[id] = true end end
    local p = Mark("mine", nil, 4); since = GetTime(); Click("RightButton", p.right, p.down) end
local function Sent(test) local n = 0; for id in pairs(sent) do local p = War.peons[id]; if p and test(p) then n = n + 1 end end return n end
function Under() Check("they dig at the western mine from now on", Sent(function(p) return p.class == 3 end) == Count(sent), Sent(function(p) return p.class == 3 end) .. " of " .. Count(sent)) end
function There() if Until("There()", function() return Sent(function(p) return p.class == 3 and math.sqrt((p.x + 8639) ^ 2 + (p.y + 2787) ^ 2) < 50 end) == Count(sent) end, 180) then Check("they are there", true, ("%.0f s"):format(GetTime() - since)) end end
function Gold() if Until("Gold()", function() return Sent(function(p) return p.kind == 2 end) > 0 end, 30) then Check("and carry gold", true, "") end end
-- Your own soldiers near a place march off to another; the hero is not among them.
function Leave(x, y, toX, toY)
    local near = {}; for id, s in pairs(War.soldiers) do if math.sqrt((s.x - x) ^ 2 + (s.y - y) ^ 2) < 150 then table.insert(near, id) end end
    War.Select(near); War.Command("M", toX, toY); War.Select({}); Log("sent away " .. #near)
end
-- The computer sends its soldiers where it likes, so a GM's blows stand in for an attack on the second Core.
function Attacked()
    MadosQASecure("TargetUnit('Alliance Core')"); SendChatMessage(".damage 9000", "SAY")
    if Until("Attacked()", function() local p = Mark("core", "O", 4); return p and p.taking == "E" end, 15) then Check("the map says which Core is under attack", true, Mark("core", "O", 4).percent) end
end
function Defend() local x = War.CoreToDefend(); Check("Defend goes there", x and math.abs(x + 8639) < 60, x); War.Select({}); War.Command("A", War.CoreToDefend()) end
function SeeHorde() if Until("SeeHorde()", function() local p = Mark("core", "E", 2); return p and p.id and #War.enemyPeons > 0 end, 40) then local p = Mark("core", "E", 2); Check("the enemy's Core and peons, seen", true, tostring(p.percent) .. "%, " .. #War.enemyPeons) end end
local prey
function Hunt()
    prey = War.enemyPeons[1]; Zoom(9, prey.x, prey.y)
    local near = {}; for id, s in pairs(War.soldiers) do if math.sqrt((s.x + 7200) ^ 2 + (s.y + 3730) ^ 2) < 80 then table.insert(near, id) end end
    War.Select(near); Log("hunters " .. #near)
    local asked; local send = War.Send; War.Send = function(line) asked = line; send(line) end
    local again = War.enemyPeons[1]; War.Command("T", again.x, again.y, "p" .. again.id); War.Send = send; prey = again
end
function Killed() if Until("Killed()", function() for _, p in ipairs(War.enemyPeons) do if p.id == prey.id then return p.health == 0 end end return true end, 40) then Check("the peon they hunt has fallen", true, prey.id) end end
function Remembered() if Until("Remembered()", function() local p = Mark("core", "E", 2); return p and p.unseen end, 90) then Check("out of sight the enemy's Core stays on the map", true, "") end end
MadosSelfTestScenario = {
    {"wait", 5}, {"run", "Started()"}, {"wait", 4}, {"run", "Tell('start')"}, {"run", "Marks()"}, {"shot", "the whole field"},
    {"run", "MineClick()"}, {"wait", 0.5}, {"shot", "peons picked"}, {"run", "Guarded()"}, {"wait", 1.5}, {"run", "StillHome()"}, {"shot", "refused"},
    {"wait", 6}, {"run", "Tell('rising')"}, {"shot", "a Core goes up"}, {"run", "Second()"}, {"run", "CenturionTanarisWar.Select({})"},
    {"run", "Zoom(9, -9330, -3015)"}, {"wait", 0.5}, {"run", "Box()"}, {"wait", 0.4}, {"shot", "a box at home"}, {"run", "Boxed()"}, {"run", "Zoom(-9, -9330, -3015)"}, {"wait", 0.5},
    {"run", "Send()"}, {"wait", 0.2}, {"shot", "sent"}, {"wait", 1.5}, {"run", "Under()"}, {"wait", 10}, {"run", "Tell('on the way')"},
    {"run", "There()"}, {"run", "Gold()"}, {"run", "Tell('there')"}, {"shot", "there"},
    {"run", "Attacked()"}, {"run", "Defend()"}, {"wait", 0.4}, {"shot", "under attack"}, {"wait", 0.4}, {"shot", "it blinks"},
    {"run", "SeeHorde()"}, {"wait", 1}, {"run", "Tell('the enemy')"}, {"shot", "the enemy seen"}, {"wait", 6}, {"run", "Hunt()"}, {"run", "Killed()"}, {"shot", "hunted"},
    {"run", "Zoom(-9, -7250, -3760)"}, {"run", "Leave(-7250, -3760, -8300, -3350)"}, {"run", "Remembered()"}, {"run", "Tell('end')"}, {"wait", 1}, {"shot", "remembered"}, {"quit"},
}
