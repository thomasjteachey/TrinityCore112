"""Run from an x64 MSVC developer shell: python test_client_timers.py <Mados source root>."""

from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import sys


def between(path, start, end):
    source = path.read_text(encoding="utf-8")
    first = source.index(start)
    return source[first:source.index(end, first)]


def main(root):
    ui = root / "WoW/Source/Ui"
    set_cooldown = between(ui / "CGCooldown_Scripts.cpp",
                           "static int32_t Script_SetCooldown(", "\n}\n") + "\n}\n"
    push_aura_times = between(ui / "ScriptEvents.cpp", "if (aura->m_duration > 0)",
                              "lua_pushstring(L, Script_GetAuraToken")

    # Compile the production Lua binding and the aura output branch with a
    # controlled clock and a minimal Lua stack. HWND and game data are unnecessary.
    harness = """
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
struct lua_State {double start, duration, result;};
bool lua_isnumber(lua_State*, int) {return true;}
double lua_tonumber(lua_State* L, int i) {return i == 2 ? L->start : L->duration;}
void lua_pushnumber(lua_State* L, double value) {L->result = value;}
void luaL_error(lua_State*, const char*, const char*) {std::abort();}
struct CGCooldown {
    uint32_t start;
    static int GetObjectType() {return 0;}
    const char* GetName() {return "Test";}
    void SetCooldown(uint32_t value, uint32_t) {start = value;}
} cooldown;
void* FrameScript_GetObjectThis(lua_State*, int) {return &cooldown;}
struct Aura {int32_t m_endTime, m_duration;};
uint32_t nowMs;
uint32_t OsGetAsyncTimeMs() {return nowMs;}
""" + set_cooldown + """
double expiry(lua_State* L, const Aura* aura) {
""" + push_aura_times + """
    return L->result;
}
int main() {
    lua_State state{};
    for (uint32_t now : {100000u, 0x7fffff00u, 0x80000000u, 0x90000000u, 0xffffff00u}) {
        nowMs = now;
        Aura aura{static_cast<int32_t>(now + 1735952u), 1800000};
        assert(std::abs(expiry(&state, &aura) - now * .001 - 1735.952) < .000001);
        state.start = now * .001;
        state.duration = 120.0;
        Script_SetCooldown(&state);
        assert(now - cooldown.start <= 1u); // Seconds to milliseconds can truncate a fraction.
    }
    state.start = -0.016;
    Script_SetCooldown(&state);
    assert(cooldown.start == 0xfffffff0u);
    Aura expired{static_cast<int32_t>(nowMs - 4000), 1800000}, passive{0, 0};
    assert(std::abs(expiry(&state, &expired) - nowMs * .001 + 4) < .000001);
    assert(expiry(&state, &passive) == 0);
}
"""
    with TemporaryDirectory() as temp:
        directory = Path(temp)
        (directory / "timers.cpp").write_text(harness, encoding="utf-8")
        run(["cl", "/nologo", "/O2", "/EHsc", "timers.cpp"], cwd=directory, check=True)
        run([directory / "timers.exe"], check=True)
    print("Aura expiration and cooldown timestamp tests passed.")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
