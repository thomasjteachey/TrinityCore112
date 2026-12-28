-- The character panel's pages: the icons on top, and the titles page with a short and a long list.
-- Any character, any place. The lists are made up here; no title is set.
local function Log(text) table.insert(MadosSelfTestLog, "TITLES " .. text) end
local function Check(what, ok, detail) Log(("CHECK %s %s: %s"):format(ok and "ok" or "FAIL", what, detail)) end
local known = 0
IsTitleKnown = function(id) return id <= known and 1 or nil end

local function Pages()
    -- the four page icons are the only buttons of their size on the panel
    local pages = {}
    local function Walk(frame)
        for _, child in ipairs({ frame:GetChildren() }) do
            if child:GetObjectType() == "Button" and math.floor(child:GetWidth() + 0.5) == 42 and math.floor(child:GetHeight() + 0.5) == 42 and child.icon then
                pages[#pages + 1] = child
            end
            Walk(child)
        end
    end
    Walk(CenturionForeverCharacterPane)
    return pages
end

-- "Character window" under Interface > Centurion may be off in the test profile
local wasOn
function TitlesOpen() wasOn = CENTURION_FOREVER_PANE_ENABLED CENTURION_FOREVER_PANE_ENABLED = true ToggleCharacter("PaperDollFrame") end
function TitlesClose() HideUIPanel(CharacterFrame) CENTURION_FOREVER_PANE_ENABLED = wasOn end
function TitlesPage(page) Pages()[page]:Click() end
function TitlesList(count) known = count Pages()[1]:Click() Pages()[3]:Click() end
function TitlesMeasure(what, bar)
    local pane = CenturionForeverTitleManagerPane
    local scroll, slider
    for _, child in ipairs({ pane:GetChildren() }) do
        if child:GetObjectType() == "ScrollFrame" then scroll = child elseif child:GetObjectType() == "Slider" then slider = child end
    end
    local first = scroll:GetScrollChild():GetChildren()
    local scale = pane:GetTop()
    Check(what .. ", first row under the corner ornaments", pane:GetTop() - first:GetTop() >= 13.5, ("%.1f below the page's top"):format(pane:GetTop() - first:GetTop()))
    Check(what .. ", scroll bar", (slider:IsShown() and true or false) == bar, tostring(slider:IsShown()))
    local right = bar and slider:GetRight() or first:GetRight()
    Check(what .. ", same room left and right", math.abs((first:GetLeft() - pane:GetLeft()) - (pane:GetRight() - 3 - right)) <= 3,
        ("%.1f left, %.1f right"):format(first:GetLeft() - pane:GetLeft(), pane:GetRight() - 3 - right))
    local icon = Pages()[1]
    -- the border hides the window's first 42 units; the icon art has 3 empty units around it
    Check("icons clear of the border", CenturionForeverCharacterPane:GetTop() - icon:GetTop() + 3 - 42 >= 5,
        ("%.1f units"):format(CenturionForeverCharacterPane:GetTop() - icon:GetTop() + 3 - 42))
end

MadosSelfTestScenario = {
    { "wait", 4 },
    { "run", "TitlesOpen()" }, { "wait", 2 }, { "run", "TitlesPage(1)" }, { "wait", 1 }, { "shot" }, { "wait", 1 },
    { "run", "TitlesPage(2)" }, { "wait", 1 }, { "shot" }, { "wait", 1 },
    { "run", "TitlesList(3)" }, { "wait", 1 }, { "run", "TitlesMeasure('short list', false)" }, { "shot" }, { "wait", 1 },
    { "run", "TitlesList(60)" }, { "wait", 1 }, { "run", "TitlesMeasure('long list', true)" }, { "shot" }, { "wait", 1 },
    { "run", "TitlesClose()" }, { "wait", 1 }, { "quit" },
}
