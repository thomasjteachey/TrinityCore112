-- A glue script (roster.ps1): the character screen's group with one, three, ten and fourteen characters. It chooses from
-- the list and by clicking in the scene, turns the selected one, goes to the creation screen and back, and uses the
-- button that shows only one. CHECK lines say what held, FPS and HITCH lines what it cost.
local real = CharacterGroupAt
local now, worst, frames = 0, 0, 0

local function Check(ok, text)
    DevGlueReport(("CHECK %s %s"):format(ok and "ok" or "FAIL", text))
end
local function wait(seconds)
    coroutine.yield(seconds)
end
local shots = 0
local function Shoot(label)
    shots = shots + 1
    DevGlueReport(("shot %d %s"):format(shots, label))
    Screenshot()
    wait(0.3)
end
local function Standing()
    return select(3, GetCharacterGroup())
end
local function Want(set, count, shown)
    DevGlueReport("WANT " .. set)
    for _ = 1, 20 do
        wait(1.5)
        GetCharacterListUpdate()
        wait(1.5)
        if GetNumCharacters() == count then break end
    end
    Check(GetNumCharacters() == count, ("%s: %d characters on the list"):format(set, GetNumCharacters()))
    worst = 0
    local from = now
    while Standing() < shown and now - from < 15 do wait(0) end
    DevGlueReport(("HITCH %s: %d of %d standing after %.1f s, longest frame %.0f ms"):format(set, Standing(), shown, now - from, worst * 1000))
    Check(Standing() == shown, ("%s: %d stand there"):format(set, Standing()))
    wait(1)
end
local function Fps(label)
    local from, first = now, frames
    wait(3)
    DevGlueReport(("FPS %s: %.0f"):format(label, (frames - first) / (now - from)))
end
-- Where a character is in the picture, found the way the mouse finds it.
local function Find(index)
    for y = 0.12, 0.8, 0.02 do
        for x = 0.02, 0.98, 0.01 do
            local hit, headX, headY = real(x, y)
            if hit == index then return x, y, headX, headY end
        end
    end
end
local function Click(index)
    local x, y = Find(index)
    Check(x, ("character %d can be clicked at %.2f, %.2f"):format(index, x or 0, y or 0))
    if not x then return end
    CharacterGroupAt = function() return real(x, y) end
    CharacterSelectFrame_OnUpdate()
    Check(CharacterGroupName:IsShown() and CharacterGroupName:GetText() == GetCharacterInfo(index), "its name is over its head: " .. tostring(CharacterGroupName:GetText()))
    Shoot("pointing at " .. index)
    CharacterSelectFrame_OnMouseDown("LeftButton")
    CharacterSelectFrame_OnMouseUp("LeftButton")
    CharacterGroupAt = real
    Check(CharacterSelect.selectedIndex == index, ("clicking selects it: %d"):format(CharacterSelect.selectedIndex))
end
local function Walk(label)
    worst = 0
    for step = 1, 3 do
        wait(0.35)
        Shoot(label .. " walking " .. step)
    end
    wait(2)
    Shoot(label .. " arrived")
end

local script = coroutine.create(function()
    wait(4)
    local _, group = GetCharacterGroup()
    Check(group, "the group is on")
    Want("one", 1, 1)
    Check(not CharacterGroupButton:IsShown(), "no button with one character")
    Shoot("one")
    SetCharacterSelectFacing(60)
    wait(0.5)
    Check(math.abs(GetCharacterSelectFacing() - 60) < 0.1, "turned")
    Shoot("one turned")
    Fps("one")

    Want("three", 3, 3)
    Check(CharacterGroupButton:IsShown(), "the button is there with three")
    Shoot("three")
    CharacterSelect_SelectCharacter(3)
    Walk("three, 3 from the list")
    Click(1)
    Walk("three, 1 by clicking")
    Fps("three")

    Want("ten", 10, 10)
    Shoot("ten")
    Fps("ten")
    CharacterSelect_SelectCharacter(8)
    worst = 0
    Walk("ten, 8")
    CharacterSelect_SelectCharacter(4)
    Walk("ten, 4")
    Click(10)
    wait(0.3)
    CharacterSelect_SelectCharacter(2)
    wait(0.3)
    CharacterSelect_SelectCharacter(5)
    Shoot("ten, three choices at once")
    wait(3)
    Shoot("ten, settled")

    CharacterGroupButton:Click()
    wait(2)
    Check(Standing() == 0 and CharacterGroupButton:GetText() == "Show All", "only the selected one")
    Shoot("ten, show one")
    Fps("ten, only one shown")
    CharacterGroupButton:Click()
    local from = now
    while Standing() < 10 and now - from < 10 do wait(0) end
    wait(1)
    Check(Standing() == 10, "all of them again")
    Shoot("ten, show all")

    SetGlueScreen("charcreate")
    wait(4)
    Shoot("creation screen")
    SetGlueScreen("charselect")
    wait(1)
    from = now
    while Standing() < 10 and now - from < 15 do wait(0) end
    wait(1)
    Shoot("back from the creation screen")
    Check(Standing() == 10, "the group is back")

    Want("alliance", 5, 5)
    Shoot("alliance")

    Want("fourteen", 14, 10)
    Shoot("fourteen")
    CharacterSelect_SelectCharacter(14)
    Walk("fourteen, 14 a ghost")
    from = now
    while Standing() < 10 and now - from < 10 do wait(0) end
    wait(1)
    Shoot("fourteen, around 14")
    CharacterSelect_SelectCharacter(9)
    Walk("fourteen, 9")
    Check(Standing() == 10, "ten of fourteen")
    DevGlueReport("done")
    QuitGame()
end)

local pauseLeft = 0
CreateFrame("Frame"):SetScript("OnUpdate", function(self, elapsed)
    now, frames, worst = now + elapsed, frames + 1, math.max(worst, elapsed)
    pauseLeft = pauseLeft - elapsed
    if pauseLeft > 0 or coroutine.status(script) == "dead" then return end
    local fine, pause = coroutine.resume(script)
    if not fine then
        Check(false, "LUA ERROR " .. tostring(pause))
        QuitGame()
    end
    pauseLeft = pause or 0
end)
