"""The Monitor drop-down of the Mados video options (gxMonitor).

    python test_monitor_option.py <Mados source root> [<folder with FrameXML_*.lua and GlueXML_*.lua>]

Needs lupa. CenturionMonitorOption.h runs against the client's own stock options and drop-down code, at login and in
game, over three pretend monitors. Without the second argument the stock files are read out of the installed
client's archives with wow/tools/mpqpy (read only).
"""

from pathlib import Path
import os
import sys

from lupa.lua51 import LuaRuntime

CLIENT_DATA = r"C:\Projects\Gamedev\wow\clients\centurion\Data\enUS"
MPQPY = r"C:\Projects\Gamedev\wow\tools\mpqpy"
STOCK = {"FrameXML": ["OptionsPanelTemplates.lua", "VideoOptionsPanels.lua", "UIDropDownMenu.lua"],
         "GlueXML": ["OptionsPanelTemplates.lua", "VideoOptionsPanels.lua", "GlueDropDownMenu.lua"]}


def stock(folder):
    if folder:
        return {(ui, name): (Path(folder) / f"{ui}_{name}").read_text("utf-8-sig", "replace")
                for ui, names in STOCK.items() for name in names}
    sys.path.insert(0, MPQPY)
    import mpqread
    archives = []
    for name in ["patch-enUS-3", "patch-enUS-2", "patch-enUS", "lichking-locale-enUS", "expansion-locale-enUS", "locale-enUS"]:
        path = os.path.join(CLIENT_DATA, name + ".MPQ")
        if os.path.exists(path):
            archives.append(mpqread.MPQ(path))
    found = {}
    for ui, names in STOCK.items():
        for name in names:
            for archive in archives:
                try:
                    path = f"Interface\\{ui}\\{name}"
                    data = archive.read(path) if hasattr(archive, "read") else archive.extract(path)
                except Exception:
                    data = None
                if data:
                    found[ui, name] = data.decode("utf-8-sig", "replace")
                    break
            else:
                raise SystemExit(f"could not read {ui}\\{name} from the installed client")
    return found


WORLD = r"""
GlueParent, UIParent = {}, {}
strfind, strsub, strlen, tinsert, gsub = string.find, string.sub, string.len, table.insert, string.gsub
WIDESCREEN_TAG, HERTZ = "(Wide)", "Hz"
GRAY_FONT_COLOR, HIGHLIGHT_FONT_COLOR, NORMAL_FONT_COLOR = {r=.5,g=.5,b=.5}, {r=1,g=1,b=1}, {r=1,g=.8,b=0}
RESOLUTION_LABEL = "Resolution"
function securecall(f, ...) if type(f) == "string" then f = _G[f] end return f(...) end
function PlaySound() end
function issecure() return true end
function forceinsecure() end
function GetCursorPosition() return 0, 0 end

-- A widget answers every method; the ones below keep state.
local methods = {}
function methods:GetName() return self.name end
function methods:GetParent() return self.parent end
function methods:SetText(t) self.text = t end
function methods:GetText() return self.text end
function methods:SetWidth(w) self.width = w end
function methods:GetWidth() return self.width or 40 end
function methods:GetHeight() return 16 end
function methods:GetID() return self.id or 0 end
function methods:Show() self.shown = true end
function methods:Hide() self.shown = false end
function methods:IsShown() return self.shown end
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:SetPoint(...) self.point = {...} end
function methods:SetScript(e, f) self.scripts[e] = f end
function methods:GetScript(e) return self.scripts[e] end
function methods:SetAttribute(k, v)
    if k == "initmenu" then UIDROPDOWNMENU_INIT_MENU = v elseif k == "openmenu" then UIDROPDOWNMENU_OPEN_MENU = v end
end
function methods:CreateFontString(name) return CreateFrame("FontString", name, self) end
local function noop() end
local meta = {__index = function(_, key)
    if methods[key] then return methods[key] end
    -- Widget methods start with a capital and a verb; fields the stock code tests for must stay nil.
    if type(key) == "string" and key:find("^%u%l+%u") and not key:find("Value$") then return noop end
end}
function CreateFrame(kind, name, parent, template)
    local f = setmetatable({kind=kind, name=name, parent=parent, template=template, scripts={}, shown=true}, meta)
    if name then assert(not _G[name], name); _G[name] = f end
    if template and template:find("DropDownMenuTemplate$") then
        for _, part in ipairs({"Left", "Middle", "Right", "Text", "Button"}) do CreateFrame("Region", name..part, f) end
    end
    return f
end
for level = 1, 3 do
    local list = CreateFrame("Button", "DropDownList"..level)
    list.numButtons, list.maxWidth, list.maxButtons = 0, 0, 64
    for i = 1, 64 do
        local name = "DropDownList"..level.."Button"..i
        local button = CreateFrame("Button", name, list)
        button.id, button.shown = i, false
        for _, part in ipairs({"Check", "Icon", "Highlight", "ColorSwatch", "ColorSwatchNormalTexture", "ExpandArrow", "InvisibleButton", "NormalText"}) do
            CreateFrame("Region", name..part, button)
        end
    end
end
GameTooltip, OptionsTooltip = CreateFrame("GameTooltip", "TipA"), CreateFrame("GameTooltip", "TipB")

-- The pretend machine: a 4K primary, an ultrawide, and a small one. `store` is Config.wtf, `latched` waits for the restart.
screens = {
    {name="DELL U2720Q", primary=true, sizes={"1280x720", "1920x1080", "2560x1440", "3840x2160"}, rates={60}, w=3840, h=2160, hz=60},
    {name="AW3423DW", sizes={"1280x720", "1920x1080", "2560x1080", "3440x1440"}, rates={60, 100, 165}, w=3440, h=1440, hz=165},
    {name="AW3423DW", sizes={"1280x720", "1366x768"}, rates={75}, w=1366, h=768, hz=75},
}
store = {gxMonitor="0", gxResolution="3840x2160", gxRefresh="60"}
latched, log = {}, {}
listMonitor = nil
local function screen(value)
    if value and value > 0 and screens[value] then return screens[value] end
    for _, s in ipairs(screens) do if s.primary then return s end end
end
local function listed() return screen(listMonitor or tonumber(latched.gxMonitor or store.gxMonitor)) end
function GetCVar(name) return store[name] end
function GetCVarDefault(name) return "0" end
function GetCVarMin() end
function GetCVarMax() end
function SetCVar(name, value) latched[name] = tostring(value); log[#log + 1] = name.."="..tostring(value) end
function GetMonitorCount() return #screens + 1 end
function GetMonitorName(index) local s = screens[index - 1]; if s then return s.name, s.primary or false end end
function GetMonitorDesktopMode(value) local s = screen(value); return s.w, s.h, s.hz end
function SetResolutionListMonitor(value) listMonitor = value end
function GetScreenResolutions() return unpack(listed().sizes) end
function GetRefreshRates() return unpack(listed().rates) end
function GetCurrentResolution()
    for i, size in ipairs(listed().sizes) do if size == store.gxResolution then return i end end
    return 1
end
function SetScreenResolution(index)
    local size = assert(listed().sizes[index], "resolution index "..tostring(index).." is not in the list")
    if size ~= store.gxResolution then SetCVar("gxResolution", size) end
end
function RestartGx() for k, v in pairs(latched) do store[k] = v end latched = {} end
"""

PAGE = r"""
CONTROLTYPE_CHECKBOX, CONTROLTYPE_DROPDOWN, CONTROLTYPE_SLIDER = CONTROLTYPE_CHECKBOX or 1, CONTROLTYPE_DROPDOWN or 2, CONTROLTYPE_SLIDER or 3
local frame = CreateFrame("Frame", "VideoOptionsFrame", login and GlueParent or UIParent)
VideoOptionsFrameApply = CreateFrame("Button", nil, frame)
local panel = CreateFrame("Frame", "VideoOptionsResolutionPanel", frame)
CreateFrame("FontString", "VideoOptionsResolutionPanelSubText", panel)
local template = login and "GlueDropDownMenuTemplate" or "UIDropDownMenuTemplate"
for _, name in ipairs({"Resolution", "Refresh"}) do
    local menu = CreateFrame("Frame", "VideoOptionsResolutionPanel"..name.."DropDown", panel, template)
    menu.type = CONTROLTYPE_DROPDOWN
    BlizzardOptionsPanel_RegisterControl(menu, panel)
    _G["VideoOptionsResolutionPanel"..name.."DropDown_OnLoad"](menu)
end
panel.okay, panel.cancel, panel.refresh = VideoOptionsPanel_Okay, VideoOptionsPanel_Cancel, BlizzardOptionsPanel_Refresh

function open(menu)      -- what a click on the arrow does before the list shows
    (login and GlueDropDownMenu_Initialize or UIDropDownMenu_Initialize)(menu, menu.initialize)
    local texts = {}
    for i = 1, DropDownList1.numButtons do texts[i] = _G["DropDownList1Button"..i]:GetText() end
    return texts
end
function pick(menu, text)
    for i, shown in ipairs(open(menu)) do
        if shown == text or shown == text.." (Wide)" then
            local button = _G["DropDownList1Button"..i]
            button.func(button)
            return
        end
    end
    error("no line "..text)
end
function press(okay)
    log, frame.gxRestart = {}, nil
    if okay then panel:okay() else panel:cancel() end
    local restarted = frame.gxRestart
    if okay and restarted then RestartGx() end
    latched = {}
    return restarted, table.concat(log, " ")
end
"""

CHECKS = r"""
local P = "VideoOptionsResolutionPanel"
local panel, menu = _G[P], _G[P.."MonitorDropDown"]
local resolution, refresh, apply = _G[P.."ResolutionDropDown"], _G[P.."RefreshDropDown"], VideoOptionsFrameApply
local function eq(got, want, what) assert(got == want, what..": got "..tostring(got)..", want "..tostring(want)) end
local function shown(m) return (_G[m:GetName().."Text"]:GetText() or ""):gsub(" %(Wide%)", "") .. "" end

assert(menu and panel.controls[1] == menu, "the monitor is applied before the resolution")
assert(not _G[P.."SubText"].shown and _G[P.."MonitorDropDownLabel"].text == "Monitor")
eq(menu.width, 350, "width, on both screens' argument orders")
panel:refresh()
eq(shown(menu), "Primary", "default")
eq(table.concat(open(menu), "|"), "Primary|DELL U2720Q [Primary]|2: AW3423DW|3: AW3423DW", "lines")

-- Nothing touched: nothing written.
local restarted, wrote = press(true)
eq(restarted, nil, "restart"); eq(wrote, "", "untouched okay")
panel:refresh(); restarted, wrote = press(false); eq(wrote, "", "untouched cancel")

-- The old monitor's own size becomes the new one's; a rate it has stays.
panel:refresh()
apply.enabled = false
pick(menu, "2: AW3423DW")
assert(apply.enabled)
eq(shown(menu), "2: AW3423DW", "picked"); eq(shown(resolution), "3440x1440", "native"); eq(refresh.newValue, 60, "rate kept")
eq(open(resolution)[3], "2560x1080 (Wide)", "the new monitor's list")
restarted, wrote = press(true)
eq(restarted, true, "restart"); eq(wrote, "gxMonitor=2 gxResolution=3440x1440", "okay")
eq(listMonitor, nil, "the list follows the set monitor again")
panel:refresh(); eq(shown(menu), "2: AW3423DW", "after"); eq(shown(resolution), "3440x1440", "after")

-- A size the player chose stays when the new monitor has it, and another can be picked before Apply.
pick(resolution, "1920x1080"); press(true); eq(store.gxResolution, "1920x1080", "plain resolution change")
panel:refresh(); pick(menu, "DELL U2720Q [Primary]"); eq(shown(resolution), "1920x1080", "kept")
pick(resolution, "2560x1440")
restarted, wrote = press(true); eq(wrote, "gxMonitor=1 gxResolution=2560x1440", "two changes")

-- A monitor with neither the size nor the rate: its own.
panel:refresh(); pick(menu, "3: AW3423DW")
eq(shown(resolution), "1366x768", "fallback size"); eq(refresh.newValue, 75, "fallback rate")
-- There and back: nothing to do.
pick(menu, "DELL U2720Q [Primary]"); eq(shown(resolution), "2560x1440", "back")
restarted, wrote = press(true); eq(restarted, nil, "restart"); eq(wrote, "", "there and back")

-- The same place in both lists is still a change of monitor and size.
store.gxMonitor, store.gxResolution = "1", "3840x2160"
panel:refresh(); pick(menu, "2: AW3423DW")
restarted, wrote = press(true); eq(wrote, "gxMonitor=2 gxResolution=3440x1440", "same index")

-- Cancel after a pick.
panel:refresh(); pick(menu, "3: AW3423DW")
restarted, wrote = press(false); eq(wrote, "", "cancel"); eq(listMonitor, nil, "cancel list")
panel:refresh(); eq(shown(menu), "2: AW3423DW", "cancelled"); eq(shown(resolution), "3440x1440", "cancelled")
-- Closed without Cancel (Escape): the next opening starts clean.
pick(menu, "3: AW3423DW"); panel:refresh(); eq(shown(menu), "2: AW3423DW", "escape"); eq(shown(resolution), "3440x1440", "escape")

-- A resolution in no list (a window size): a pick and Cancel must not turn it into the smallest.
store.gxResolution = "1600x900"
panel:refresh(); pick(menu, "3: AW3423DW"); pick(menu, "2: AW3423DW")
restarted, wrote = press(true); eq(wrote, "", "window size kept")
panel:refresh(); pick(menu, "3: AW3423DW"); restarted, wrote = press(false); eq(wrote, "", "window size kept on cancel")

-- The saved monitor is unplugged: shown as Primary, and it stays saved.
store.gxMonitor = "3"; table.remove(screens); panel:refresh()
eq(shown(menu), "Primary", "unplugged"); eq(table.concat(open(menu), "|"), "Primary|DELL U2720Q [Primary]|AW3423DW", "one of a kind has no number")
restarted, wrote = press(true); eq(wrote, "", "unplugged stays saved")
-- One monitor, one without a name.
store.gxMonitor = "0"; screens = {screens[1]}; screens[1].name = nil; panel:refresh()
eq(table.concat(open(menu), "|"), "Primary|Monitor 1 [Primary]", "one monitor")
"""


def main():
    root = Path(sys.argv[1])
    files = stock(sys.argv[2] if len(sys.argv) > 2 else None)
    header = (root / "WoW/Source/Ui/CenturionMonitorOption.h").read_text("utf-8")
    script = header.split('R"lua(', 1)[1].split(')lua"', 1)[0]
    assert len(script) < 16000, "MSVC takes at most 16380 bytes in one string literal"
    for login, ui in ((False, "FrameXML"), (True, "GlueXML")):
        lua = LuaRuntime()
        lua.globals().login = login
        lua.execute(WORLD)
        for name in reversed(STOCK[ui]):   # drop-down code first
            if "DropDown" in name:
                lua.execute(files[ui, name])
        for name in STOCK[ui][:2]:
            lua.execute(files[ui, name])
        lua.execute(PAGE)
        lua.execute(script)
        lua.execute(script)     # a second run must do nothing
        lua.execute(CHECKS)
        print("ok", ui)


main()
