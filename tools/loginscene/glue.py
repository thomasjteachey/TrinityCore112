"""Write the AccountLogin.lua that goes with the two-camera login scene.

    python glue.py random     -> camera 0 or 1 at 50/50, rolled once per game start
    python glue.py 1          -> always camera 1 (test build)

Base = the copy the client uses today: enUS\\patch-enUS-3.MPQ (no Centurion
archive or HD pack carries GlueXML). Changes: AccountLogin_OnLoad (runs once per game start)
rolls the camera into a global; AccountLogin_OnShow sets it right after its
SetSequence(0), so the view stays the same for the whole session (owner 12-20).
Camera 0 = Warsong Flag (Horde base), camera 1 = Silverwing Flag (Alliance).
"""
import os
import sys

import export as E
import wowdata as W

mode = sys.argv[1] if len(sys.argv) > 1 else "random"
m = W.MPQ(os.path.join(W.DATA, "enUS", "patch-enUS-3.MPQ"))
src = m.extract(r"Interface\GlueXML\AccountLogin.lua").decode("latin1")
old = "function AccountLogin_OnShow(self)\r\n\tself:SetSequence(0);\r\n"
assert src.count(old) == 1
load = "function AccountLogin_OnLoad(self)\r\n"
assert src.count(load) == 1
if mode == "random":
    # GetTime() is the system uptime in seconds with ms precision: its last
    # millisecond is as good a coin as math.random (unseeded in the glue).
    pick = "math.floor(GetTime() * 1000) % 2"
else:
    pick = str(int(mode))
new = old
model = 'AccountLogin:SetModel("Interface\\\\Glues\\\\Models\\\\UI_MainMenu_Northrend\\\\UI_MainMenu_Northrend.m2");\r\n'
assert src.count(model) == 1, "stock SetModel line not found"
pick_model = ('-- Centurion HD login: Horde (0) or Alliance (1) flag room\r\n'
              '\t\tif ( ACCOUNTLOGIN_FLAG_CAMERA == 1 ) then\r\n'
              '\t\t\tAccountLogin:SetModel("Interface\\\\Glues\\\\Models\\\\UI_MainMenu_Northrend\\\\UI_MainMenu_Northrend_Alliance.m2");\r\n'
              '\t\telse\r\n'
              '\t\t\t' + model +
              '\t\tend\r\n')
if os.environ.get("WSG_GLUE_DEBUG"):
    # test builds: show the roll in the version line (bottom left)
    new += ('\tAccountLoginVersion:SetText((AccountLoginVersion:GetText() or "") .. '
            '"  [flag camera " .. tostring(ACCOUNTLOGIN_FLAG_CAMERA) .. "]");\r\n')
out = src.replace(old, new).replace(model, pick_model)
out = out.replace(load, load + "\tACCOUNTLOGIN_FLAG_CAMERA = %s;\r\n" % pick)
path = os.path.join(E.STAGE, "Interface", "GlueXML", "AccountLogin.lua")
os.makedirs(os.path.dirname(path), exist_ok=True)
open(path, "wb").write(out.encode("latin1"))
print(path, mode)
