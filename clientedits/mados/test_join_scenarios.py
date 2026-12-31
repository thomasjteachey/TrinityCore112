"""python clientedits/mados/test_join_scenarios.py : join_scenarios.py without a client. Its file is played on a clock of our own."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

import lupa.lua51

JOIN = Path(__file__).parent / "qa" / "join_scenarios.py"
GAME = """
clock, said, shown, cvars, frames = 0, {}, true, {}, {}
MadosSelfTestLog = {}
function GetTime() return clock end
function SendChatMessage(text) table.insert(said, text) end
function SetCVar(name, value) cvars[name] = value end
function RunScript(text) assert(loadstring(text))() end
function Screenshot() pictures = (pictures or 0) + 1 end
function ForceQuit() ended = true end
UIParent = { Hide = function() shown = false end, Show = function() shown = true end }
function CreateFrame() local f = {} table.insert(frames, f) function f:SetScript(_, code) self.code = code end return f end
function Play(seconds)
    local step = 0.05
    while seconds > 0 and not ended do
        clock, seconds = clock + step, seconds - step
        for _, f in ipairs(frames) do if f.code then f.code(f, step) end end
    end
end
"""
STEPS = """
function FirstRun() table.insert(MadosSelfTestLog, "first runs, UI " .. tostring(shown) .. ", cvar " .. tostring(cvars.a)) end
MadosSelfTestScenario = { {"cvar", "a", "7"}, {"hideui"}, {"wait", 4}, {"run", "FirstRun()"}, {"wait", 2}, {"shot", "one"}, {"quit"} }
local late = GetTime() + 345        -- says it once more while another part plays
CreateFrame("Frame"):SetScript("OnUpdate", function() if late and GetTime() > late then late = nil ForceQuit() end end)
"""
OWN = """
local at = GetTime() + 9
CreateFrame("Frame"):SetScript("OnUpdate", function() if at and GetTime() > at then at = nil table.insert(MadosSelfTestLog, "second ends, UI " .. tostring(shown)) Screenshot() Screenshot() ForceQuit() end end)
MadosSelfTestScenario = { {"wait", 100}, {"quit"} }
"""
BROKEN = 'error("oh no")\nMadosSelfTestScenario = { {"quit"} }'
NEVER = 'MadosSelfTestScenario = { {"wait", 5} }'


def join(folder, parts, client=b"MadosQAThere"):
    (folder / "client.exe").write_bytes(client)
    names = []
    for name, text in parts.items():
        (folder / f"{name}.lua").write_text(text, encoding="utf-8")
        names.append(str(folder / f"{name}.lua"))
    out = folder / "out.lua"
    out.unlink(missing_ok=True)
    done = subprocess.run([sys.executable, str(JOIN), str(out), "--exe", str(folder / "client.exe"), *names], capture_output=True, text=True)
    return out.read_text(encoding="utf-8") if out.exists() else None, done.stderr


def main():
    bad = 0

    def check(fine, text):
        nonlocal bad
        bad += not fine
        print("ok  " if fine else "FAIL", text)

    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        text, _ = join(folder, {"first": STEPS, "broken": BROKEN, "never": NEVER, "second": OWN})
        lua = lupa.lua51.LuaRuntime()
        lua.execute(GAME)
        lua.execute(text)
        lua.eval("Play")(600)
        log = [str(line) for line in lua.eval("MadosSelfTestLog").values()]
        print("\n".join("       " + line for line in log))
        has = lambda *words: any(all(word in line for word in words) for line in log)
        check(has("first runs, UI false, cvar 7"), "a part's own steps are played")
        check(has("CHECK FAIL", "oh no"), "a part that breaks is named")
        check(has("not over in time: never"), "one that never ends is given up")
        check(has("second ends, UI true"), "the next part starts with the UI there, and ends itself")
        check(has("second ends") and not has("late"), "a part that ends itself again later does not end another one")
        check(has("JOIN done") and lua.eval("ended"), "the last one ends the client")
        run = folder / "run"
        run.mkdir()
        for number in (1, 2):      # the client dropped the third, asked for in the same moment
            picture = run / f"{number:02d}.jpg"
            picture.write_text(str(number))
            os.utime(picture, (1000 + [10.8, 354.8][number - 1],) * 2)
        (run / "MadosSelfTestLog.lua").write_text("\n".join(["1.0 JOIN part 1 old", *log]), encoding="utf-8")
        said = subprocess.run([sys.executable, str(JOIN.with_name("split_run.py")), str(run)], capture_output=True, text=True)
        pictures = {p.parent.name + "/" + p.name: p.read_text() for p in run.glob("part_*/*.jpg")}
        check(pictures == {"part_first/01.jpg": "1", "part_second/01.jpg": "2", "part_second/02.jpg": "2"}, f"split: every part has its own pictures {pictures} {said.stderr[-300:]}")
        for what, parts in {
            "does not compile": {"a": "local = 3 " + NEVER},
            "calls MadosQAGone, which this client does not have": {"a": "MadosQAGone(1) " + NEVER},
            "has no steps": {"a": "print(1)"},
            "no such step: hop": {"a": 'MadosSelfTestScenario = { {"hop"} }'},
            "its steps run Missing": {"a": 'MadosSelfTestScenario = { {"run", "Missing()"} }'},
            "has to be the first part": {"a": NEVER, "b": 'MadosQAThere("JoinBattlefield(0)") ' + NEVER},
        }.items():
            text, said = join(folder, parts)
            check(text is None and what in said, "refused: " + what)
        for what, parts in {"a function that is there": {"a": "MadosQAThere(1) " + NEVER}, "one it asks for first": {"a": "if MadosQAGone then MadosQAGone(1) end " + NEVER}, "one in a comment": {"a": "-- MadosQAGone(1)\n" + NEVER}}.items():
            text, said = join(folder, parts)
            check(text is not None, "taken: " + what + " " + said.strip())
    print("FAILED: %d" % bad if bad else "all ok")
    return bad


if __name__ == "__main__":
    sys.exit(main())
