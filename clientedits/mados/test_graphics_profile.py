"""Raid and battleground graphics tabs + the frame rate rows of the Mados video options.

    python test_graphics_profile.py <Mados source root> [<folder with the stock FrameXML Lua>]

Needs lupa. The Mados scripts (CenturionVideoOptions.h, Ui/CenturionGraphicsOptions.h) run against the
client's own stock options code (OptionsPanelTemplates.lua, VideoOptionsPanels.lua), not a rewrite of it.
Without the second argument those two files are read out of the installed client's archives with
wow/tools/mpqpy (read only).
"""

from pathlib import Path
import os
import sys
import tempfile

from lupa.lua51 import LuaRuntime

CLIENT_DATA = r"C:\Projects\Gamedev\wow\clients\centurion\Data"
MPQPY = r"C:\Projects\Gamedev\wow\tools\mpqpy"
STOCK = ["OptionsPanelTemplates.lua", "VideoOptionsPanels.lua"]


def stock_folder():
    sys.path.insert(0, MPQPY)
    import mpqread  # noqa: E402

    out = Path(tempfile.mkdtemp(prefix="mados-framexml-"))
    names = ["patch-enUS-Z", "patch-enUS-P", "patch-enUS-O", "patch-enUS-L", "patch-enUS-K", "patch-enUS-B",
             "patch-enUS-A", "patch-enUS-7", "patch-enUS-6", "patch-enUS-3", "patch-enUS-2", "patch-enUS",
             "lichking-locale-enUS", "expansion-locale-enUS", "locale-enUS"]
    for wanted in STOCK:
        for name in names:
            path = os.path.join(CLIENT_DATA, "enUS", name + ".MPQ")
            try:
                archive = mpqread.MPQ(path)
                data = archive.read("Interface\\FrameXML\\" + wanted) if hasattr(archive, "read") \
                    else archive.extract("Interface\\FrameXML\\" + wanted)
            except Exception:
                data = None
            if data:
                (out / wanted).write_bytes(data)
                break
        else:
            raise SystemExit("could not read " + wanted + " from the installed client")
    return out


WIDGETS = r"""
GlueParent, UIParent = {}, {}
local function noop() end
local methods = {
    SetSize=noop, SetHeight=noop, ClearAllPoints=noop, SetAlpha=noop, SetTextColor=noop, SetVertexColor=noop,
    SetJustifyH=noop, SetFontObject=noop, SetHitRectInsets=noop, SetFrameLevel=noop, RegisterEvent=noop,
    UnregisterEvent=noop, SetBackdropBorderColor=noop, SetBackdropColor=noop, SetDisabledFontObject=noop,
}
function methods:GetFrameLevel() return 1 end
function methods:GetFontObject() return {GetTextColor=function() return 1, 1, 1 end} end
function methods:GetName() return self.name end
function methods:GetTextWidth() return 40 end
function methods:SetPoint(_, a, b, c, d) self.points = (self.points or 0) + 1 end
function methods:SetWidth(w) self.width = w end
function methods:SetText(t) self.text = t end
function methods:GetText() return self.text end
function methods:SetFormattedText(f, ...) self.text = string.format(f, ...) end
function methods:SetScript(event, f) self.scripts[event] = f end
function methods:GetScript(event) return self.scripts[event] end
function methods:HookScript(event, f)
    local old = self.scripts[event]
    self.scripts[event] = old and function(...) old(...) f(...) end or f
end
function methods:Fire(event, ...) local f = self.scripts[event]; if f then return f(self, ...) end end
function methods:GetParent() return self.parent end
function methods:Show() if not self.shown then self.shown = true; self:Fire("OnShow") end end
function methods:Hide() if self.shown then self.shown = false; self:Fire("OnHide") end end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown and (not self.parent or not self.parent.IsVisible or self.parent:IsVisible()) end
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:IsEnabled() return self.enabled and 1 or nil end
function methods:SetChecked(c) self.checked = c and true or false end
function methods:GetChecked() return self.checked and 1 or nil end
function methods:SetMinMaxValues(lo, hi) self.lo, self.hi = lo, hi end
function methods:GetMinMaxValues() return self.lo, self.hi end
function methods:SetValueStep(step) self.step = step end
function methods:GetValue() return self.value_ or self.lo or 0 end
function methods:SetValue(v)
    if v == nil then return end
    if self.lo then
        if self.step and self.step > 0 then v = self.lo + self.step * math.floor((v - self.lo) / self.step + .5) end
        v = math.max(self.lo, math.min(self.hi, v))
    end
    if self.value_ == v then return end
    self.value_ = v
    self:Fire("OnValueChanged", v)
end
function methods:CreateFontString(name) return CreateFrame("FontString", name, self) end
function CreateFrame(kind, name, parent, template)
    local f = setmetatable({kind=kind, name=name, parent=parent, template=template, scripts={}, enabled=true, shown=true},
        {__index=methods})
    if name then assert(not _G[name], name); _G[name] = f end
    if kind == "Slider" then
        for _, part in ipairs({"Text", "Low", "High"}) do f:CreateFontString(name..part) end
    elseif kind == "CheckButton" and name then
        f:CreateFontString(name.."Text")
    elseif kind == "Button" and template == "OptionsFrameTabButtonTemplate" then
        for _, part in ipairs({"Left", "Middle", "Right", "LeftDisabled", "MiddleDisabled", "RightDisabled", "HighlightTexture", "Text"}) do
            f:CreateFontString(name..part)
        end
    end
    return f
end
function click(check)
    assert(check.enabled, "clicked a disabled box: "..tostring(check.name))
    check:SetChecked(not check.checked)
    check:Fire("OnClick")
end

securecall = function(f, ...) return f(...) end
tinsert, gsub, abs = table.insert, string.gsub, math.abs
GRAY_FONT_COLOR, NORMAL_FONT_COLOR, HIGHLIGHT_FONT_COLOR = {r=.5, g=.5, b=.5}, {r=1, g=.8, b=0}, {r=1, g=1, b=1}
function hooksecurefunc(name, hook)
    local old = _G[name]
    _G[name] = function(...) local a, b, c = old(...); hook(...); return a, b, c end
end
selected = {}
function PanelTemplates_SelectTab(tab) selected[tab.name] = true; tab:Disable() end
function PanelTemplates_DeselectTab(tab) selected[tab.name] = false; tab:Enable() end
PanelTemplates_TabResize = noop
PlaySound = noop
VIDEO_QUALITY_S = "Video Quality: %s"
for i, text in ipairs({"Low", "Fair", "Good", "High", "Ultra", "Custom"}) do
    _G["VIDEO_QUALITY_LABEL"..i], _G["VIDEO_QUALITY_SUBTEXT"..i] = text, text.." description"
end
"""

# The stock Effects page, as VideoOptionsPanels.xml builds it.
PANEL = r"""
local frame = CreateFrame("Frame", "VideoOptionsFrame", login and GlueParent or UIParent)
frame.panelContainer = CreateFrame("Frame", "VideoOptionsFramePanelContainer", frame)
frame.categoryList = {}
function OptionsFrame_AddCategory(parent, panel)
    assert(parent == frame)
    table.insert(frame.categoryList, panel)
end
VideoOptionsFrameApply = CreateFrame("Button", nil, frame)
VideoOptionsFrameApply:Disable()
if login then VideoOptionsFrameDefault = CreateFrame("Button") else VideoOptionsFrameDefaults = CreateFrame("Button") end
VideoOptionsResolutionPanelTripleBuffer = CreateFrame("CheckButton")
local resolution = CreateFrame("Frame", "VideoOptionsResolutionPanel", frame.panelContainer)
resolution.okay, resolution.cancel, resolution.default, resolution.refresh = function() end, function() end, function() end, function() end
OptionsFrame_AddCategory(frame, resolution)

local effects = CreateFrame("Frame", "VideoOptionsEffectsPanel", frame.panelContainer)
local box = CreateFrame("Frame", "VideoOptionsEffectsPanelQuality", effects)
box:CreateFontString("VideoOptionsEffectsPanelQualityLabel")
box:CreateFontString("VideoOptionsEffectsPanelQualitySubText")

local quality = CreateFrame("Slider", "VideoOptionsEffectsPanelQualitySlider", effects, "OptionsSliderTemplate")
quality.type, quality.label = CONTROLTYPE_SLIDER, "quality"
BlizzardOptionsPanel_RegisterControl(quality, effects)
quality:SetScript("OnValueChanged", function(self, value)
    self.newValue = value
    if self:GetParent():IsShown() then VideoOptionsEffectsPanel_SetVideoQuality(value) end
end)

local function Slider(suffix, cvar, inverted)
    local self = CreateFrame("Slider", "VideoOptionsEffectsPanel"..suffix, effects, "OptionsSliderTemplate")
    self.type, self.cvar = CONTROLTYPE_SLIDER, cvar
    self.SetDisplayValue = self.SetValue
    if inverted then
        self.SetValue = function(self, value)
            self:SetDisplayValue(value)
            local min, max = self:GetMinMaxValues()
            BlizzardOptionsPanel_SetCVarSafe(self.cvar, max - value + min)
        end
        self.GetCurrentValue = function(self)
            local value = BlizzardOptionsPanel_GetCVarSafe(self.cvar)
            local min, max = self:GetMinMaxValues()
            return min - value + max
        end
    else
        self.SetValue = function(self, value)
            self:SetDisplayValue(value)
            BlizzardOptionsPanel_SetCVarSafe(self.cvar, value)
        end
    end
    BlizzardOptionsPanel_RegisterControl(self, effects)
    self:SetScript("OnValueChanged", VideoOptionsEffectsPanelSlider_OnValueChanged)
end
local function Check(suffix, cvar)
    local self = CreateFrame("CheckButton", "VideoOptionsEffectsPanel"..suffix, effects, "VideoOptionsSmallCheckButtonTemplate")
    self.type, self.cvar = CONTROLTYPE_CHECKBOX, cvar
    self.setFunc = VideoOptionsEffectsPanel_UpdateVideoQuality
    BlizzardOptionsPanel_RegisterControl(self, effects)
    self:SetScript("OnClick", function(self) BlizzardOptionsPanel_CheckButton_OnClick(self) end)
end
Slider("ViewDistance", "farclip")
Slider("ParticleDensity", "particleDensity")
Slider("ShadowQuality", "extShadowQuality")
Slider("EnvironmentDetail", "environmentDetail")
Slider("ClutterDensity", "groundEffectDensity")
Slider("ClutterRadius", "groundEffectDist")
Slider("TextureResolution", "BaseMip", true)
Slider("TextureFiltering", "textureFilteringMode")
Slider("WeatherIntensity", "weatherDensity")
Slider("PlayerTexture", "componentTextureLevel")
Check("SpecularLighting", "specular")
Check("FullScreenGlow", "ffxGlow")
Check("DeathEffect", "ffxDeath")
Check("ProjectedTextures", "projectedTextures")

local P = "VideoOptionsEffectsPanel"
local function Level(far, particle, shadow, env, density, dist, tex, filter, weather, player, spec, glow, death, proj)
    return {[P.."ViewDistance"]=far, [P.."ParticleDensity"]=particle, [P.."ShadowQuality"]=shadow,
        [P.."EnvironmentDetail"]=env, [P.."ClutterDensity"]=density, [P.."ClutterRadius"]=dist,
        [P.."TextureResolution"]=tex, [P.."TextureFiltering"]=filter, [P.."WeatherIntensity"]=weather,
        [P.."PlayerTexture"]=player, [P.."SpecularLighting"]=spec, [P.."FullScreenGlow"]=glow,
        [P.."DeathEffect"]=death, [P.."ProjectedTextures"]=proj}
end
GraphicsQualityLevels = {
    Level(177, .1, 0, .5, 16, 70, 0, 0, 0, 8, false, false, false, false),
    Level(397, .4, 1, .75, 24, 80, 0, 1, 1, 8, false, true, true, false),
    Level(617, .6, 2, 1, 32, 100, 1, 2, 2, 9, true, true, true, true),
    Level(947, .8, 3, 1.25, 48, 120, 1, 4, 3, 9, true, true, true, true),
    Level(1277, 1, 4, 1.5, 64, 140, 1, 5, 3, 9, true, true, true, true),
    {},
}

-- The console variables. `engine` is what a twin's callback would put in force; here only the store matters.
defaults = {
    farclip=617, particleDensity=.6, extShadowQuality=2, environmentDetail=1, groundEffectDensity=32,
    groundEffectDist=100, BaseMip=0, textureFilteringMode=2, weatherDensity=2, componentTextureLevel=9,
    specular=1, ffxGlow=1, ffxDeath=1, projectedTextures=1,
    hdCataViewDistance=1, hdCataViewQuality=3, hdCataViewFar=0, hdObjDist=0, hdLitObjDist=0, hdLvQuality=2,
    hdParticles=3, hdPointLights=1, hdPointLightStrength=1, hdLvLamps=1, hdLvLampCount=64, hdLvSpells=1, hdLvSpellGain=1,
    hdFogDensity=1, hdAO=1, hdAOQuality=2, hdAOStrength=1, hdSunShadows=1, hdSunQuality=1, hdSunStrength=1,
    hdSunContact=1, hdSunContactStrength=1, hdBloom=1, hdBloomStrength=1, hdRays=1, hdRaysStrength=1,
    hdGradeStrength=1,
    useMaxFPS=1, maxFPS=200, useMaxFPSBk=1, maxFPSBk=30, useTargetFPS=0, targetFPS=60,
    RAIDsettingsEnabled=0, raidGraphicsQuality=0,
}
single = {BaseMip=true, textureFilteringMode=true, componentTextureLevel=true}
saved, writes = {}, {}
for name, value in pairs(defaults) do saved[name] = tostring(value) end
for name, value in pairs(defaults) do
    if not single[name] and not name:find("FPS") and not name:find("^RAID") and name ~= "raidGraphicsQuality" then
        saved["RAID"..name] = tostring(value)
    end
end
function GetCVar(name)
    if saved[name] ~= nil then return saved[name] end
    if login then error("Unknown CVar "..tostring(name)) end
end
function GetCVarDefault(name)
    if name:find("^RAID.") and name ~= "RAIDsettingsEnabled" then return "" end
    assert(defaults[name] ~= nil, name)
    return tostring(defaults[name])
end
function GetCVarMin() end
function GetCVarMax() end
function SetCVar(name, value)
    assert(saved[name] ~= nil, "write to an unknown cvar "..tostring(name))
    saved[name] = tostring(value)
    writes[#writes + 1] = name
end
function RestoreVideoEffectsDefaults()
    for _, name in ipairs({"farclip", "particleDensity", "extShadowQuality", "environmentDetail", "groundEffectDensity",
        "groundEffectDist", "BaseMip", "textureFilteringMode", "weatherDensity", "componentTextureLevel", "specular",
        "ffxGlow", "ffxDeath", "projectedTextures"}) do
        saved[name] = tostring(defaults[name])
    end
end
function GetMadosVideoRecommendation() return 4, {hdAO="1", hdBloom="1"} end
function IsPlayerResolutionAvailable() return true end
profileAsked = 0
function GetGraphicsProfile() profileAsked = profileAsked + 1; return "base", 0, 0 end

VideoOptionsEffectsPanel_OnLoad(effects)
effects:Fire("OnEvent", "PLAYER_ENTERING_WORLD")
effects:Hide()
frame:Hide()

function number(name) return tonumber(saved[name]) end
function open()
    frame:Show()
    for _, category in ipairs(frame.categoryList) do category:refresh() end
    effects:Show()
end
function okay()
    for _, category in ipairs(frame.categoryList) do category:okay() end
    VideoOptionsFrameApply:Disable()
end
function cancel()
    for _, category in ipairs(frame.categoryList) do category:cancel() end
end
function close() frame:Hide() end
"""

CHECKS = r"""
local P = "VideoOptionsEffectsPanel"
local far, shadow, texture = _G[P.."ViewDistance"], _G[P.."ShadowQuality"], _G[P.."TextureResolution"]
local glow, quality, label = _G[P.."FullScreenGlow"], _G[P.."QualitySlider"], _G[P.."QualityLabel"]
local hd, options, apply = VideoOptionsMadosPanel, CenturionGraphicsOptions, VideoOptionsFrameApply
local effects = VideoOptionsEffectsPanel
-- A drag moves the widget itself; the stock SetValue of these sliders is the page writing the cvar.
local function drag(slider, value) slider:SetDisplayValue(value) end
assert(options and options.advanced, "the options script did not run")

-- ------------------------------------------------------------------ Advanced: the three frame rate rows
local rows = {}
for _, row in ipairs(options.rows) do rows[row.cvar] = row end
assert(#options.rows == 3 and rows.maxFPS and rows.maxFPSBk and rows.targetFPS)
options.advanced:refresh()
local target = rows.targetFPS
for _, row in ipairs(options.rows) do
    assert(#row.check.tooltipText > 20 and #row.slider.tooltipText > 20 and row.check.tooltipText ~= row.slider.tooltipText)
end
assert(target.check.tooltipText:find("lower resolution") and target.slider.tooltipText:find("frame rate"))
assert(not target.check.checked and not target.slider.enabled, "Target FPS starts off, its slider greyed")
assert(rows.maxFPS.check.checked and rows.maxFPS.slider.enabled and rows.maxFPS.slider:GetValue() == 200)
assert(_G["VideoOptionsAdvancedPanelmaxFPSHigh"].text == "200 FPS")
click(target.check)
assert(saved.useTargetFPS == "1" and target.slider.enabled, "ticking applies at once and frees the slider")
target.slider:SetValue(90)
assert(saved.targetFPS == "90" and _G["VideoOptionsAdvancedPanelTargetFPSHigh" ] == nil)
assert(_G["VideoOptionsAdvancedPaneltargetFPSHigh"].text == "90 FPS")
target.slider:SetValue(1)
assert(saved.targetFPS == "8", "8 FPS is the lowest, as in Forever")
target.slider:SetValue(500)
assert(saved.targetFPS == "200")
click(rows.maxFPSBk.check)
assert(saved.useMaxFPSBk == "0" and not rows.maxFPSBk.slider.enabled and saved.maxFPSBk == "30")
options.advanced:default()
options.advanced:refresh()
assert(saved.useTargetFPS == "0" and saved.targetFPS == "60" and saved.useMaxFPSBk == "1")
assert(not target.check.checked and rows.maxFPSBk.check.checked)

if login then
    assert(not options.SetTab and not VideoOptionsEffectsPanelRaidTab, "the tabs are offered in game only")
    return
end

-- ------------------------------------------------------------------ the tabs
writes = {}
open()
assert(selected.VideoOptionsEffectsPanelBaseTab and not selected.VideoOptionsEffectsPanelRaidTab)
assert(selected.VideoOptionsMadosPanelBaseTab and VideoOptionsEffectsPanelRaidTab.text == "Raid and Battleground")
assert(VideoOptionsEffectsPanelBaseTab.text == "Base")
assert(label.text == "Base Game Quality: Good", label.text)
assert(not options.check.shown and #writes == 0)

-- A pending base edit, then over to the second tab: the control shows the copy, nothing is written.
drag(far, 947)
assert(apply.enabled and label.text == "Base Game Quality: Custom")
options.SetTab(true)
assert(options.IsRaidTab() and selected.VideoOptionsEffectsPanelRaidTab and selected.VideoOptionsMadosPanelRaidTab)
assert(far:GetValue() == 617 and far.cvar == "RAIDfarclip" and #writes == 0,
    tostring(far:GetValue()).." "..tostring(far.cvar).." "..table.concat(writes, ","))
assert(label.text == "Raid Graphics Quality: Good", label.text)
assert(options.check.shown and not options.check.checked)
assert(options.check.tooltipText:find("raid") and options.check.tooltipText:find("battleground"))
-- Switched off: every control of the second tab is greyed, on both pages.
assert(not far.enabled and not shadow.enabled and not glow.enabled and not quality.enabled and not texture.enabled)
for _, slider in ipairs(hd.sliders) do assert(not slider.enabled, slider.key) end
click(options.check)
assert(far.enabled and shadow.enabled and glow.enabled and quality.enabled)
assert(not texture.enabled, "a setting applied at the next start has one value: greyed on the second tab")
assert(saved.RAIDsettingsEnabled == "0", "the box waits for Okay like the rest of the page")
for _, slider in ipairs(hd.sliders) do assert(slider.enabled, slider.key) end

-- The preset slider of the second tab moves the copies only.
local textureBefore = texture:GetValue()
quality:SetValue(1)
assert(far:GetValue() == 177 and shadow:GetValue() == 0 and not glow.checked)
assert(texture:GetValue() == textureBefore and label.text == "Raid Graphics Quality: Low", label.text)
local ao
for _, slider in ipairs(hd.sliders) do if slider.key == "hdAOQuality" then ao = slider end end
ao:SetValue(0)
assert(#writes == 0)

-- Back to Base: the pending base edit is still there, the base controls work again.
options.SetTab(false)
assert(far:GetValue() == 947 and far.cvar == "farclip" and shadow:GetValue() == 2 and glow.checked)
assert(texture.enabled and label.text == "Base Game Quality: Custom" and not options.check.shown)
assert(ao:GetValue() == 2 and #writes == 0)

-- Okay saves both sets, then the switch.
okay()
assert(number("farclip") == 947 and number("extShadowQuality") == 2 and saved.ffxGlow == "1")
assert(number("RAIDfarclip") == 177 and number("RAIDextShadowQuality") == 0 and saved.RAIDffxGlow == "0")
assert(number("RAIDparticleDensity") == .1 and number("particleDensity") == .6)
assert(number("RAIDhdAOQuality") == 0 and number("hdAOQuality") == 2 and number("hdAO") == 1)
local at = {}
for i, name in ipairs(writes) do at[name] = i end
assert(saved.RAIDsettingsEnabled == "1" and at.RAIDsettingsEnabled > at.RAIDfarclip and at.RAIDsettingsEnabled > at.RAIDffxGlow,
    "the Effects page writes its copies before the switch")
assert(number("raidGraphicsQuality") == 1)
assert(number("BaseMip") == 0 and number("textureFilteringMode") == 2)
assert(not options.IsRaidTab() and far:GetValue() == 947)

-- Cancel puts both tabs back.
drag(far, 397)
options.SetTab(true)
assert(far:GetValue() == 177 and options.check.checked and far.enabled)
drag(shadow, 4)
click(options.check)
assert(not far.enabled)
writes = {}
cancel()
assert(number("farclip") == 947 and number("RAIDextShadowQuality") == 0 and saved.RAIDsettingsEnabled == "1")
close()
assert(not options.IsRaidTab(), "closing the window goes back to Base")
open()
assert(far:GetValue() == 947 and label.text == "Base Game Quality: Custom")
options.SetTab(true)
assert(shadow:GetValue() == 0 and options.check.checked and far.enabled)
assert(label.text == "Raid Graphics Quality: Low", label.text)

-- Another category resets the tab, as in Forever.
VideoOptionsResolutionPanel:Hide()
VideoOptionsResolutionPanel:Show()
assert(not options.IsRaidTab() and far.cvar == "farclip")

-- Auto Detect belongs to the base settings.
options.SetTab(true)
VideoOptionsFrameAutoDetect:Fire("OnClick")
assert(not options.IsRaidTab())
cancel()

-- Defaults: the second set switched off and equal to the first.
options.SetTab(true)
effects:default()
effects:refresh()
hd:default()
hd:refresh()
assert(saved.RAIDsettingsEnabled == "0" and number("farclip") == 617 and number("RAIDfarclip") == 617)
assert(number("RAIDextShadowQuality") == 2 and number("RAIDhdAOQuality") == 2 and number("RAIDhdAO") == 1)
assert(options.IsRaidTab() and far:GetValue() == 617 and not far.enabled)
close()
assert(profileAsked > 0)
"""


def exercise(root, stock, login):
    lua = LuaRuntime()
    lua.globals().login = login
    lua.execute(WIDGETS)
    for name in STOCK:
        lua.execute((stock / name).read_text(encoding="utf-8", errors="replace"))
    lua.execute(PANEL)
    video = (root / "WoW/Source/CenturionVideoOptions.h").read_text(encoding="utf-8")
    video = video.split('R"lua(')[1].split(')lua"')[0]
    options = (root / "WoW/Source/Ui/CenturionGraphicsOptions.h").read_text(encoding="utf-8")
    options = "".join(part.split(')lua"')[0] for part in options.split('R"lua(')[1:])
    for script in (video, options, options):
        lua.execute(script)
    lua.execute(CHECKS)


if __name__ == "__main__":
    root = Path(sys.argv[1])
    stock = Path(sys.argv[2]) if len(sys.argv) > 2 else stock_folder()
    for login in (True, False):
        exercise(root, stock, login)
    print("Graphics options passed at login and in game")
