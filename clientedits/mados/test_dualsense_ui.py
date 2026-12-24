"""Run python test_dualsense_ui.py <Mados source root> with lupa installed."""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime


def exercise(root):
    ui = root / "WoW/Source/Ui/Centurion"
    lua = LuaRuntime()
    # Load both production scripts in client order with mocked frames and CVars.
    lua.execute("""
        format, gmatch, tinsert, floor, ceil, min = string.format, string.gmatch, table.insert, math.floor, math.ceil, math.min
        function wipe(t) for k in pairs(t) do t[k]=nil end end
        function noop() end
        SetPortraitToTexture, SetPortraitTexture, PlaySound, InterfaceOptions_AddCategory = noop, noop, noop, noop
        CenturionOptions = { Register = noop } -- Options.lua: puts the two pages in the list
        PanelTemplates_SetTab, PanelTemplates_TabResize, CloseDropDownMenus = noop, noop, noop
        NUM_ACTIONBAR_BUTTONS=12
        function GetActionBarPage() return 1 end
        function GetActionTexture() return nil end
        function GetNumBindings() return 0 end
        function GetBindingText(cmd) return cmd end
        function UIDropDownMenu_CreateInfo() return {} end
        function UIDropDownMenu_AddButton(info, level)
            if info.isTitle then menuTitle = info.text end
            if info.text == "None" then none = info end
        end
        function UIDropDownMenu_Initialize(menu, fn) fn(menu,1) end
        ToggleDropDownMenu=noop
        vars = {
            gamepadEnabled="1", gamepadDualSense="0", gamepadState="-1",
            gamepadBindings="A=JUMP;X=ACTIONBUTTON1;LT+RT+A=JUMP;BACK=CURSOR;"
        }
        function GetCVar(n) return vars[n] end
        function SetCVar(n,v) vars[n]=v end
        local methods={}
        local mt = {__index=function(self, k)
            if methods[k] then return methods[k] end
            if string.find(k, "^[A-Z]") then return noop end
        end}
        fonts={}
        function CreateFrame(kind,name,parent,template)
          local f=setmetatable({name=name, scripts={}, shown=true},mt)
          if name then
            _G[name]=f
            if template=="InterfaceOptionsCheckButtonTemplate" then _G[name.."Text"]=CreateFrame() end
            if template == "OptionsSliderTemplate" then
              for _,s in ipairs({"Text","High","Low"}) do _G[name..s] = CreateFrame() end
            end
          end
          return f
        end
        function methods:GetName() return self.name end
        function methods:SetID(i) self.id=i end
        function methods:GetID() return self.id end
        function methods:GetFrameLevel() return 1 end
        function methods:SetScript(k,fn) self.scripts[k]=fn end
        function methods:GetScript(k) return self.scripts[k] end
        function methods:Show() self.shown=true if self.scripts.OnShow then self.scripts.OnShow(self) end end
        function methods:Hide() self.shown=false end
        function methods:IsShown() return self.shown end
        function methods:SetText(t) self.text=t end
        function methods:GetText() return self.text end
        function methods:GetStringWidth() return #self.text * 6 end
        function methods:GetFontString() return CreateFrame() end
        function methods:CreateFontString() local f=CreateFrame() tinsert(fonts,f) return f end
        function methods:CreateTexture() return CreateFrame() end
        function HasText(t)
            for _,f in ipairs(fonts) do
                if f.text and string.find(f.text, t, 1, true) then return true end
            end
        end
    """)
    for name in ["GamePadOptions.lua", "Gameplay/Realm/Modules/CenturionGamePadHUD.lua"]:
        lua.execute((ui / name).read_text(encoding="utf-8"), name=name)

    lua.execute("""
        local settings, binds, hud=CenturionGamePadPanel,CenturionGamePadButtonsPanel,CenturionGamePadHUD
        settings:Show()
        binds:Show()
        assert(HasText("Waiting for a controller."))
        local tab=CenturionGamePadButtonsPanelTab4
        local first, last=CenturionGamePadSlot1,CenturionGamePadSlot14
        local saved=vars.gamepadBindings
        local function state(sony, layer)
          vars.gamepadDualSense=sony
          vars.gamepadState=tostring(layer)
          CenturionGamePadHUD_SetState(layer)
          binds.scripts.OnUpdate(binds, .4)
        end
        state("0", 0)
        assert(hud:IsShown() and HasText("XInput controller connected.") and first.label.text=="A" and last.label.text=="Back")
        assert(tab.text=="Hold LT + RT" and HasText("LT + RT"))
        state("0", -1)
        assert(not hud:IsShown())
        local labels = {"Cross","Circle","Square","Triangle","L1","R1","Options",
                        "D-up","D-down","D-left","D-right","L3","R3","Create"}
        for i=0,3 do
          state("1",i)
          assert(hud:IsShown() and HasText("DualSense connected."))
          assert(HasText("L2 + R2") and not HasText("LT + RT") and HasText("Cross clicks and Circle right-clicks."))
          assert(tab.text=="Hold L2 + R2")
          for index,label in ipairs(labels) do
            assert(_G["CenturionGamePadSlot"..index].label.text==label,label)
          end
        end
        tab.scripts.OnClick(tab)
        assert(first.key=="LT+RT+A" and first.text=="JUMP" and last.key=="LT+RT+BACK")
        first.scripts.OnClick(first)
        assert(menuTitle=="|cffffd200L2+R2+Cross|r" and vars.gamepadBindings==saved)
        none.func(nil,none.arg1)
        assert(vars.gamepadBindings=="A=JUMP;X=ACTIONBUTTON1;BACK=CURSOR;LT+RT+A=;")
        CenturionGamePadHUD_Press("LT+RT+A",1)
        CenturionGamePadHUD_Press("LT+RT+A",0)
        state("0",-1)
        state("0",0)
        assert(first.label.text=="A" and tab.text=="Hold LT + RT" and HasText("LT + RT"))
    """)
    print("Lua 5.1 controller status, labels, saved bindings, trigger layers and switching passed.")


if __name__ == "__main__":
    exercise(Path(sys.argv[1]))
