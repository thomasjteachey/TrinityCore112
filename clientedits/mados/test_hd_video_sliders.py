"""Run python test_hd_video_sliders.py <Mados source root> with lupa installed."""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime


def exercise(script, login):
    lua = LuaRuntime()
    lua.globals().login = login
    lua.execute("""
        GlueParent, UIParent = {}, {}
        local function noop() end
        local methods = {
            SetSize=noop, ClearAllPoints=noop, SetAlpha=noop, SetTextColor=noop,
            SetJustifyH=noop, SetChecked=noop, Hide=noop,
        }
        function methods:SetPoint(_, x, y) self.x, self.y = x, y end
        function methods:SetWidth(w) self.width = w end
        function methods:SetText(t) self.text = t end
        function methods:SetScript(event, f) self[event] = f end
        methods.HookScript = methods.SetScript
        function methods:GetParent() return self.parent end
        function methods:Enable() self.enabled = true end
        function methods:Disable() self.enabled = false end
        function methods:SetMinMaxValues(lo, hi) self.lo, self.hi = lo, hi end
        function methods:SetValueStep(step) self.step = step end
        function methods:GetValue() return self.value end
        function methods:SetValue(v)
            v = self.lo + self.step * math.floor((v - self.lo) / self.step + .5)
            v = math.max(self.lo, math.min(self.hi, v))
            if self.value == v then return end
            self.value = v
            if self.OnValueChanged then self:OnValueChanged(v) end
        end
        function methods:CreateFontString() return CreateFrame("FontString") end
        sliders = {}
        function CreateFrame(kind, name, parent, template)
            local f = setmetatable({parent=parent}, {__index=methods})
            if name then assert(not _G[name]); _G[name] = f end
            if kind == "Slider" then
                assert(template == "OptionsSliderTemplate" and parent == VideoOptionsMadosPanel)
                for _, part in ipairs({"Text", "Low", "High"}) do
                    _G[name..part] = f:CreateFontString()
                end
                f.label = _G[name.."High"]
                table.insert(sliders, f)
            end
            return f
        end
        local frame = CreateFrame("Frame", "VideoOptionsFrame", login and GlueParent or UIParent)
        frame.panelContainer = CreateFrame("Frame")
        frame.categoryList = {{okay=noop, default=noop}}
        VideoOptionsEffectsPanel = frame.categoryList[1]
        VideoOptionsResolutionPanelTripleBuffer = CreateFrame("CheckButton")
        VideoOptionsFrameApply = CreateFrame("Button")
        if login then VideoOptionsFrameDefault = {} else VideoOptionsFrameDefaults = {} end
        function OptionsFrame_AddCategory(parent, panel)
            assert(parent == frame and panel:GetParent() == frame.panelContainer)
            table.insert(frame.categoryList, panel)
        end
        PlaySound, VideoOptionsEffectsPanel_SetVideoQuality, BlizzardOptionsPanel_CheckButton_SetNewValue = noop, noop, noop
        function GetMadosVideoRecommendation()
            return 4, {hdCataViewDistance="1", hdAO="1", hdSunShadows="0", hdBloom="1"}
        end
        saved = {
            hdCataViewDistance=0, hdCataViewQuality=4, hdCataViewFar=1234, hdObjDist=0, hdLitObjDist=1,
            hdParticles=3, hdPointLights=1, hdPointLightStrength=1,
            hdLvQuality=3, hdLvLamps=1, hdLvLampCount=32, hdLvSpells=0, hdLvSpellGain=1,
            hdFogDensity=1, hdLvFog=0, hdLvDensity=3, hdAO=0, hdAOQuality=2, hdAOStrength=.85,
            hdSunShadows=1, hdSunQuality=1, hdSunStrength=1, hdSunContact=1, hdSunContactStrength=1,
            hdBloom=0, hdBloomStrength=1.4, hdRays=1, hdRaysStrength=1, hdGradeStrength=1
        }
        defaults, writes = {}, {}
        for k, v in pairs(saved) do defaults[k] = v end
        function GetCVar(k)
            if saved[k] ~= nil then return tostring(saved[k]) end
            if login then error("Unknown CVar "..k) end
        end
        function GetCVarDefault(k) assert(saved[k]); return tostring(defaults[k]) end
        function SetCVar(k, v)
            assert(saved[k] and tonumber(v) and not writes[k], k)
            saved[k], writes[k] = tonumber(v), true
        end
        function apply()
            for _, category in ipairs(frame.categoryList) do category:okay() end
            writes = {}
            VideoOptionsFrameApply:Disable()
        end
    """)
    lua.execute(script)
    lua.execute(script)
    lua.execute("""
        local panel, button = VideoOptionsMadosPanel, VideoOptionsFrameAutoDetect
        assert(#VideoOptionsFrame.categoryList == 2 and #sliders == 18)
        local controls, occupied = {}, {}
        panel:refresh()
        for _, s in ipairs(sliders) do
            assert(s.enabled and s.label.text and s.tooltipText and not controls[s.key])
            assert(s.x > 0 and s.x + s.width < 413 and -s.y + 17 < 428)
            local slot = s.x..","..s.y
            assert(not occupied[slot])
            occupied[slot], controls[s.key] = true, s
        end
        local far, ao, bloom = controls.hdCataViewFar, controls.hdAOQuality, controls.hdBloomStrength
        assert(not VideoOptionsFrameApply.enabled and not next(writes))
        assert(far.label.text == "1234 yd" and ao.label.text == "Off")
        assert(controls.hdLvQuality.label.text == "Low" and controls.hdAOStrength.label.text == "85%")
        local point = controls.hdPointLightStrength
        assert(point.label.text == "100%" and point.lo == 0 and point.hi == 200 and point.step == 5)
        point:SetValue(90)
        assert(point.label.text == "90%" and VideoOptionsFrameApply.enabled and not next(writes))
        panel:cancel()
        panel:refresh()
        assert(point.label.text == "100%" and saved.hdPointLightStrength == 1)
        point:SetValue(125)
        apply()
        assert(saved.hdPointLights == 1 and saved.hdPointLightStrength == 1.25)
        point:SetValue(5)
        point:SetValue(0)
        assert(point.label.text == "Off" and not next(writes))
        apply()
        assert(saved.hdPointLights == 0 and saved.hdPointLightStrength == 1.25)
        assert(saved.hdLvLamps == 1 and saved.hdLvLampCount == 32)
        assert(saved.hdLvSpells == 0 and saved.hdLvSpellGain == 1)
        point:SetValue(90)
        apply()
        assert(saved.hdPointLights == 1 and saved.hdPointLightStrength == .9)
        local particles = controls.hdParticles
        assert(particles.label.text == "Full" and particles.lo == 0 and particles.hi == 3 and particles.step == 1)
        for level, name in pairs({[0]="Classic", "Soft", "Lit"}) do
            particles:SetValue(level)
            assert(particles.label.text == name)
            apply()
            assert(saved.hdParticles == level)
        end
        particles:SetValue(3)
        apply()
        local fog = controls.hdFogDensity
        assert(fog.label.text == "100%" and not controls.hdLvDensity)
        fog:SetValue(150)
        assert(fog.label.text == "150%" and not next(writes))
        panel:cancel()
        panel:refresh()
        assert(fog.label.text == "100%")
        button:OnClick()
        assert(ao.label.text == "High" and bloom.label.text == "140%")
        ao:SetValue(0)
        bloom:SetValue(75)
        assert(ao.label.text == "Low" and bloom.label.text == "80%" and not next(writes))
        panel:cancel()
        panel:refresh()
        assert(ao.label.text == "Off" and bloom.label.text == "Off" and not next(writes))
        controls.hdObjDist:SetValue(2)
        assert(VideoOptionsFrameApply.enabled)
        VideoOptionsFrame:OnHide()
        panel:refresh()
        apply()
        assert(saved.hdObjDist == 0 and saved.hdCataViewFar == 1234)

        point:SetValue(115)
        controls.hdLvQuality:SetValue(2)
        controls.hdAOStrength:SetValue(115)
        button:OnClick()
        -- Claude AUTOHD: Auto Detect owns every slider of the page, so it replaces the staged edits too.
        assert(point.label.text == "100%" and not next(writes))
        ao:SetValue(0)
        bloom:SetValue(100)
        bloom:SetValue(0)
        assert(not next(writes))
        apply()
        assert(saved.hdAO == 1 and saved.hdAOQuality == 0 and saved.hdAOStrength == .85)
        assert(saved.hdBloom == 0 and saved.hdBloomStrength == 1.4 and saved.hdSunShadows == 0)
        assert(saved.hdLvQuality == 3 and saved.hdCataViewDistance == 1)
        assert(saved.hdPointLights == 1 and saved.hdPointLightStrength == 1)
        for _, s in ipairs(sliders) do s:SetValue(s.hi) end
        assert(not next(writes))
        apply()
        assert(saved.hdCataViewFar == 1583 and saved.hdAOQuality == 3 and saved.hdLvLampCount == 256)
        assert(saved.hdRaysStrength == 5 and saved.hdLvSpellGain == 4 and saved.hdGradeStrength == 2)
        assert(saved.hdFogDensity == 5 and saved.hdLvDensity == 3 and saved.hdLvFog == 0)
        assert(saved.hdPointLights == 1 and saved.hdPointLightStrength == 2)
        point:SetValue(0)
        apply()
        assert(saved.hdLvLamps == 1 and saved.hdLvLampCount == 256)
        assert(saved.hdLvSpells == 1 and saved.hdLvSpellGain == 4)
        for _, s in ipairs(sliders) do s:SetValue(s.lo) end
        apply()
        assert(saved.hdCataViewFar == 0 and saved.hdAO == 0 and saved.hdAOQuality == 3)
        assert(saved.hdLvQuality == 3 and saved.hdLvLamps == 0 and saved.hdLvFog == 0)

        assert(saved.hdPointLights == 0 and saved.hdPointLightStrength == 2)
        assert(saved.hdFogDensity == 0 and saved.hdLvDensity == 3)
        panel:default()
        writes = {}
        assert(saved.hdFogDensity == 1)
        saved.hdPointLights = nil
        panel:refresh()
        assert(not point.enabled and point.label.text == "N/A")
        saved.hdPointLights = 0
        saved.hdFogDensity, saved.hdRaysStrength = nil, nil
        panel:refresh()
        assert(not fog.enabled and not controls.hdRaysStrength.enabled)
        button:OnClick()
        far:SetValue(1)
        panel:default()
        panel:refresh()
        writes = {}
        apply()
        for k, v in pairs(saved) do assert(v == defaults[k], k) end
        assert(point.enabled and point.label.text == "100%")
        assert(far.label.text == "1234 yd" and ao.label.text == "Off")
    """)


if __name__ == "__main__":
    header = Path(sys.argv[1]) / "WoW/Source/CenturionVideoOptions.h"
    script = header.read_text(encoding="utf-8").split('R"lua(')[1].split(')lua"')[0]
    for login in (True, False):
        exercise(script, login)
    print("Mados HD sliders passed at login and in game")
