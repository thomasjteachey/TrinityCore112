"""Run with Python + lupa against a patched native source tree."""
from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime


def exercise(script, login):
    lua = LuaRuntime()
    lua.globals().login = login
    lua.execute("""
        GlueParent, UIParent = {}, {}
        local anchor = {}
        if login then VideoOptionsFrameDefault = anchor else VideoOptionsFrameDefaults = anchor end
        VideoOptionsFrame = {
            GetParent = function() return login and GlueParent or UIParent end,
            HookScript = function(self, event, f) self[event] = f end,
        }
        VideoOptionsEffectsPanel = {
            okay = function() committed = true end,
            default = function() reset = true end,
        }
        VideoOptionsResolutionPanelTripleBuffer = {
            SetChecked = function(self, checked) self.checked = checked end,
        }
        function BlizzardOptionsPanel_CheckButton_SetNewValue(control)
            staged = control.checked
        end
        VideoOptionsFrameApply = {Enable = function() enabled = true end}
        function CreateFrame(kind, name, parent, template)
            assert(parent == VideoOptionsFrame and kind == "Button")
            assert(template == (login and "GlueButtonSmallTemplateBlue" or "UIPanelButtonTemplate"))
            assert(not _G[name])
            label = {SetPoint = function() end, SetText = function(self, t) self.text = t end}
            _G[name] = {
                SetSize = function() end,
                SetPoint = function(self, side, other) assert(other == anchor) end,
                SetText = function(self, t) self.text = t end,
                CreateFontString = function() return label end,
                SetScript = function(self, event, f) self[event] = f end,
            }
            return _G[name]
        end
        function PlaySound() end
        function VideoOptionsEffectsPanel_SetVideoQuality(tier) preview = tier end
        VIDEO_QUALITY_LABEL5 = "Ultra"
        function GetMadosVideoRecommendation()
            if not unavailable then return 5, {hdAO = "1", unknown = "1"} end
        end
        saved = {hdAO = "0"}
        function GetCVar(k) return saved[k] end
        function SetCVar(k, v) assert(committed and k == "hdAO"); saved[k] = v end
    """)
    lua.execute(script)
    lua.execute(script)  # Reopening the screen must not install duplicate controls.
    lua.execute("""
        local button, effects = VideoOptionsFrameAutoDetect, VideoOptionsEffectsPanel
        assert(button.text == "Auto Detect")
        unavailable = true
        button:OnClick()
        assert(label.text == "Unavailable" and not enabled and not staged)
        unavailable = false
        button:OnClick()
        assert(enabled and staged and preview == 5 and label.text == "Ultra")
        assert(not committed and saved.hdAO == "0")
        VideoOptionsFrame:OnHide()
        effects:okay()
        assert(label.text == "" and saved.hdAO == "0")
        button:OnClick()
        effects:default()
        effects:okay()
        assert(reset and saved.hdAO == "0")
        committed = false
        button:OnClick()
        effects:okay()
        assert(saved.hdAO == "1" and label.text == "")
        saved.hdAO = "0"
        effects:okay()
        assert(saved.hdAO == "0")
    """)


if __name__ == "__main__":
    header = Path(sys.argv[1]) / "WoW/Source/CenturionVideoOptions.h"
    embedded = header.read_text(encoding="utf-8").split('R"lua(')[1].split(')lua"')[0]
    for login in (True, False):
        exercise(embedded, login)
    print("Login and in-game Auto Detect preview, commit, cancel and reset passed")
