"""Run python test_autodetect_hd.py <Mados source root> with lupa installed.

Claude AUTOHD: Auto Detect sets every slider of the Mados HD page. The quality sliders and their on/off switches take
the detected level's value from MadosGraphics::autoHd / settings (GxGraphicsProfile.h); the strength sliders go back
to their CVar defaults. Moving the stock View Distance slider afterwards also drops the HD draw distance cap.
"""

from pathlib import Path
import re
import sys

from lupa.lua51 import LuaRuntime

SETUP = """
    GlueParent, UIParent = {}, {}
    local function noop() end
    local methods = {SetSize=noop, ClearAllPoints=noop, SetAlpha=noop, SetTextColor=noop, SetJustifyH=noop,
        SetChecked=noop, Hide=noop, SetWidth=noop, SetPoint=noop}
    function methods:SetText(t) self.text = t end
    function methods:SetScript(event, f) self[event] = f end
    function methods:HookScript(event, f)
        local old = self[event]
        self[event] = function(...) if old then old(...) end f(...) end
    end
    function methods:GetParent() return self.parent end
    function methods:Enable() self.enabled = true end
    function methods:Disable() self.enabled = false end
    function methods:SetMinMaxValues(lo, hi) self.lo, self.hi = lo, hi end
    function methods:GetMinMaxValues() return self.lo, self.hi end
    function methods:SetValueStep(step) self.step = step end
    function methods:GetValue() return self.value end
    function methods:SetValue(v)
        local step = self.step or 1
        v = self.lo + step * math.floor((v - self.lo) / step + .5)
        v = math.max(self.lo, math.min(self.hi, v))
        if self.value == v then return end
        self.value = v
        if self.OnValueChanged then self:OnValueChanged(v) end
    end
    function methods:CreateFontString() return CreateFrame("FontString") end
    sliders = {}
    function CreateFrame(kind, name, parent)
        local f = setmetatable({parent=parent}, {__index=methods})
        if name then _G[name] = f end
        if kind == "Slider" and name then
            for _, p in ipairs({"Text", "Low", "High"}) do _G[name..p] = f:CreateFontString() end
            f.label = _G[name.."High"]
            table.insert(sliders, f)
        end
        return f
    end
    local frame = CreateFrame("Frame", "VideoOptionsFrame", UIParent)
    frame.panelContainer = CreateFrame("Frame")
    frame.categoryList = {}
    -- Every HD slider starts away from what any level recommends.
    saved = {farclip=1277, extShadowQuality=5, hdShadowFarEvery=1,
        hdCataViewDistance=0, hdCataViewQuality=4, hdCataViewFar=1583, hdObjDist=2, hdLitObjDist=2,
        hdParticles=0, hdPointLights=0, hdPointLightStrength=1.6, hdLvQuality=1, hdLvLamps=1, hdLvLampCount=256,
        hdLvSpells=1, hdLvSpellGain=4, hdFogDensity=3, hdAO=0, hdAOQuality=3, hdAOStrength=2,
        hdSunShadows=0, hdSunQuality=1, hdSunStrength=.5, hdSunContact=1, hdSunContactStrength=.4,
        hdBloom=0, hdBloomStrength=5, hdRays=1, hdRaysStrength=3, hdGradeStrength=.3, hdCataWater=0}
    defaults = {hdParticles=3, hdPointLights=1, hdPointLightStrength=1, hdLvSpellGain=1, hdFogDensity=1, hdAOStrength=.85,
        hdSunStrength=1, hdSunContactStrength=1, hdBloomStrength=1, hdRaysStrength=1, hdGradeStrength=1}
    function GetCVar(k) if saved[k] ~= nil then return tostring(saved[k]) end end
    function GetCVarDefault(k) return defaults[k] and tostring(defaults[k]) end
    function SetCVar(k, v) saved[k] = tonumber(v) end
    local far = CreateFrame("Slider", nil, frame); far.cvar = "farclip"; far:SetMinMaxValues(177, 1277); far.value = 1277
    stock = {far=far}
    VideoOptionsEffectsPanel = {controls={far}}
    function VideoOptionsEffectsPanel.okay(self) for _, c in ipairs(self.controls) do SetCVar(c.cvar, c.value) end end
    VideoOptionsEffectsPanel.default = noop
    table.insert(frame.categoryList, VideoOptionsEffectsPanel)
    function VideoOptionsEffectsPanel_SetVideoQuality(q) far:SetValue(presetFar) end
    VideoOptionsResolutionPanelTripleBuffer = CreateFrame("CheckButton")
    VideoOptionsFrameApply = CreateFrame("Button")
    VideoOptionsFrameDefaults = {}
    PlaySound, BlizzardOptionsPanel_CheckButton_SetNewValue = noop, noop
    function OptionsFrame_AddCategory(parent, panel) table.insert(frame.categoryList, panel) end
    function GetMadosVideoRecommendation()
        local copy = {}
        for k, v in pairs(recommended) do copy[k] = v end
        return level + 1, copy
    end
    function apply() for _, category in ipairs(frame.categoryList) do category:okay() end end
"""

CHECK = """
    local button, controls = VideoOptionsFrameAutoDetect, {}
    assert(#sliders == 18)
    for _, s in ipairs(sliders) do controls[s.key] = s end
    VideoOptionsMadosPanel:refresh()
    button:OnClick()
    -- The preview shows the level's values before anything is saved.
    assert(saved.hdCataViewFar == 1583 and saved.hdLvLampCount == 256)
    labels = {}
    for key, s in pairs(controls) do labels[key] = s.label.text end
    apply()
    for _, s in ipairs(sliders) do
        for _, name in ipairs({s.key, s.toggle}) do
            local want = tonumber(recommended[name] or defaults[name])
            assert(want, name .. " has no auto-detect value")
            assert(saved[name] == want, name .. " = " .. tostring(saved[name]) .. ", wanted " .. want)
        end
    end
    assert(saved.farclip == tonumber(recommended.farclip or presetFar))

    -- The player raises View Distance after Auto Detect: the HD draw distance cap goes too, the rest stays.
    saved.hdCataViewFar, saved.hdLvLampCount = 0, 8
    button:OnClick()
    stock.far:SetValue(1100)
    apply()
    assert(saved.farclip == 1100 and saved.hdCataViewFar == 0, "HD draw distance cap dropped with the view cap")
    assert(saved.hdLvLampCount == tonumber(recommended.hdLvLampCount))
"""


def table(text, name):
    body = re.search(r"%s\[\] = \{(.*?)\n\};" % name, text, re.S).group(1)
    rows = re.findall(r'\{"(\w+)",\s*\{((?:"[^"]*",?)+)\}\}', body)
    return {key: re.findall(r'"([^"]*)"', values) for key, values in rows}


def main(root):
    root = Path(root)
    profile = (root / "Engine/Source/Gx/GxGraphicsProfile.h").read_text(encoding="utf-8")
    settings, auto_hd = table(profile, "settings"), table(profile, "autoHd")
    caps = re.findall(r'\{"(\w+)",\s*(-?[\d.]+)f,\s*"(\d+)"\}', profile)
    assert len(auto_hd) == 13 and len(caps) == 3, (len(auto_hd), len(caps))
    text = (root / "WoW/Source/CenturionVideoOptions.h").read_text(encoding="utf-8")
    script = re.search(r'R"lua\((.*?)\)lua"', text, re.S).group(1)
    seen = {}
    for level in range(5):
        # As Script_GetMadosVideoRecommendation builds it: HD switches, HD sliders, then the caps that bite.
        rec = {k: v[level] for k, v in settings.items() if k.startswith("hd")}
        rec.update({k: v[level] for k, v in auto_hd.items()})
        for name, limit, value in caps:
            preset = settings.get(name, [None] * 5)[level]
            if float(limit) < 0 or preset is None or float(preset) > float(limit):
                rec[name] = value
        lua = LuaRuntime()
        g = lua.globals()
        g.level, g.presetFar = level, float(settings["farclip"][level])
        lua.execute("recommended = {}")
        for k, v in rec.items():
            g.recommended[k] = v
        lua.execute(SETUP)
        lua.execute(script)
        lua.execute(CHECK)
        seen[level] = dict(g.labels)
    assert seen[0]["hdAOQuality"] == "Off" and seen[0]["hdLvLampCount"] == "Off"
    assert seen[2]["hdAOQuality"] == "Medium" and seen[2]["hdCataViewFar"] == "Preset"
    assert [seen[i]["hdParticles"] for i in range(5)] == ["Classic", "Soft", "Lit", "Full", "Full"]
    assert seen[3]["hdLvLampCount"] == "64" and seen[3]["hdLvQuality"] == "Medium"
    assert seen[4]["hdCataViewFar"] == "727 yd" and seen[4]["hdLvQuality"] == "High"
    assert seen[4]["hdAOQuality"] == "Ultra" and seen[4]["hdBloomStrength"] == "100%"
    print("Auto Detect HD sliders passed for all five levels")


if __name__ == "__main__":
    main(sys.argv[1])
