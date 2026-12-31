"""python test_killcam_scenario.py: qa/scenarios/killcam.lua against a pretend client, in a second.

Every case has to end and call the realm exactly once, also when one of them never comes to a verdict: a call too few or
too many would put the realm's part (killcam_drive.sh) out of step with all the cases after it.
"""

from pathlib import Path
import sys

from lupa.lua51 import LuaRuntime

MOCK = r'''
T, CV, SHOTS, UPD, EV, QUITS = 0, { screenshotFormat = "tga" }, {}, {}, nil, 0
MadosSelfTestLog = {}
function GetTime() return T end
function seterrorhandler() end
ActionStatus = { UnregisterAllEvents = function() end }
function SetCVar(k, v) CV[k] = v end  function GetCVar(k) return CV[k] end  function GetCVarDefault() return "1" end
function Screenshot() table.insert(SHOTS, CV.screenshotFormat); if CV.screenshotFormat == "tga" then CALLED = T end end
function CreateFrame() return { RegisterEvent = function() end, SetScript = function(_, k, f) if k == "OnUpdate" then table.insert(UPD, f) else EV = f end end } end
HP, DEAD, GHOST, KC, KT = 1400, false, false, "idle", 0
function UnitHealth() return HP end  function UnitHealthMax() return 2659 end
function UnitIsDead() return DEAD end  function UnitIsGhost() return GHOST end  function UnitIsDeadOrGhost() return DEAD or GHOST end
function MadosQAKillCam() local n = CV.killCam == "1" and 1 or 0 return "", n, 2, 100, n, 1, 1, 0, 3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 end
function CenturionKillCam() if CV.killCam ~= "1" then return "off" end return KC, "Sentinel" end
function MadosQASecure(t) if KC == "playing" and (t:find("MoveForwardStart") or t:find("ToggleGameMenu")) then KC = "done" end end
function StaticPopup_Visible() return DEAD and KC ~= "playing" end
CenturionKillCamFrame = { IsShown = function() return KC == "playing" end }
CenturionKillCamRelease = { IsVisible = function() return true end, Click = function() KC = "done"; DEAD, GHOST = false, true end }
GameMenuFrame = { IsShown = function() return false end }
CenturionKillCamCheck = { GetChecked = function() return CV.killCam == "1" end }
CenturionOptions = { Open = function() end }
function ForceQuit() QUITS = QUITS + 1 end
'''
PLAY = r'''
local n = 1
for i = 1, 60000 do
    T = T + 0.02
    if not DEAD and not GHOST then
        HP = math.max(HP - 4, n == STUCK and 1 or 0)
        if HP == 0 then DEAD, DIED = true, T; KC = CV.killCam == "1" and n ~= 7 and "waiting" or "done"; EV() end
    elseif DEAD and KC == "waiting" and T > DIED + 0.5 then KC, KT = "playing", T
    elseif KC == "playing" and T > KT + 5.58 then KC = "done" end      -- the body falling live, then the recorded seconds
    if CALLED and T > CALLED + 3 then CALLED, DEAD, GHOST, HP, KC = nil, false, false, 1400, "idle"; n = n + 1 end
    for _, f in ipairs(UPD) do f(nil, 0.02) end
    if QUITS > 0 then break end
end
'''


def main():
    source = (Path(__file__).parent / "qa/scenarios/killcam.lua").read_text(encoding="utf-8")
    good = True
    for stuck in range(8):
        lua = LuaRuntime()
        lua.globals().STUCK = stuck
        lua.execute(MOCK)
        lua.execute(source)
        lua.execute("CamStart()")
        lua.execute(PLAY)
        log = list(lua.globals().MadosSelfTestLog.values())
        calls = sum(shot == "tga" for shot in lua.globals().SHOTS.values())
        bad = [line.split(" ", 1)[1] for line in log if "CHECK FAIL" in line or "ERROR" in line]
        fine = calls == 6 and lua.globals().QUITS > 0 and len(bad) == (1 if stuck else 0)
        good = good and fine
        print(f"{'ok  ' if fine else 'FAIL'} case {stuck or '-'} stuck: {lua.globals().T:.0f} s, {calls} calls, "
              f"{sum('CHECK ok' in line for line in log)} ok, {bad}")
    return good


if __name__ == "__main__":
    sys.exit(0 if main() else 1)
