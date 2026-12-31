"""Run python test_podium_choice.py [scratch folder].

Who stands on the victory podium, for what, and under which title: VictoryPodium::Choose of the server's
BattlegroundPodium.cpp, cut out of it and compiled with stand-ins for the two core headers it needs. No game needed.
"""

from pathlib import Path
import subprocess
import sys
import tempfile

VCVARS = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
SERVER = Path(__file__).resolve().parents[2] / "src/server/game/Battlegrounds"
TEST = r'''
#include "BattlegroundPodium.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <tuple>
#include <vector>
@CHOOSE@
using namespace VictoryPodium;
static int s_checks = 0, s_failures = 0;
#define CHECK(what) do { ++s_checks; if (!(what)) { ++s_failures; std::printf("FAILED line %d: %s\n", __LINE__, #what); } } while (0)
using C = Candidate; using R = PodiumReason; using T = PodiumTitle;

static C One(uint32 guid, bool winner, uint32 blows, uint32 takedowns, uint32 deaths, uint32 damage, uint32 healing)
{
    C c; c.Guid = guid; c.Winner = winner; c.KillingBlows = blows; c.KillStreak = blows ? 1 : 0; c.Takedowns = takedowns; c.Deaths = deaths; c.Damage = damage; c.Healing = healing;
    return c;
}
static bool Is(Place const& p, uint32 guid, T title, R reason, uint32 value)
{
    bool const same = p.Guid == guid && p.Title == title && p.Reason == reason && p.Value == value;
    if (!same)
        std::printf("  got %u, title %u, reason %u, %u\n", unsigned(p.Guid), unsigned(p.Title), unsigned(p.Reason), unsigned(p.Value));
    return same;
}

int main()
{
    CHECK(Choose({}, R::HonorableKills, R::Flags).empty());
    CHECK(Choose({ One(1, true, 0, 0, 0, 0, 0), One(2, false, 5, 5, 0, 9000, 0) }, R::HonorableKills, R::Flags).empty());     // did nothing; lost

    {   // Everybody for what they were best at, and each title once.
        auto const p = Choose({ One(1, true, 6, 12, 2, 60000, 2000), One(2, true, 1, 12, 1, 5000, 70000), One(3, true, 7, 11, 5, 40000, 0),
            One(4, true, 0, 5, 6, 10000, 0), One(5, false, 3, 6, 5, 55000, 0) }, R::HonorableKills, R::Flags);
        CHECK(p.size() == 3);
        CHECK(Is(p[0], 1, T::Painbringer, R::Damage, 60000));
        CHECK(Is(p[1], 2, T::MainHealer, R::Healing, 70000));
        CHECK(Is(p[2], 3, T::Finisher, R::KillingBlows, 7));
    }
    {   // A death is a takedown lost.
        auto const p = Choose({ One(1, true, 3, 10, 6, 20000, 0), One(2, true, 3, 6, 1, 20000, 0) }, R::HonorableKills, R::Flags);
        CHECK(p.size() == 2 && p[0].Guid == 2);
        auto const even = Choose({ One(1, true, 3, 10, 4, 20000, 0), One(2, true, 3, 6, 1, 20000, 0) }, R::HonorableKills, R::Flags);
        CHECK(even[0].Guid == 1);
    }
    {   // Damage and healing count for as much of the match's best as they are, also the enemy's.
        auto const p = Choose({ One(1, true, 2, 8, 2, 30000, 0), One(2, true, 2, 8, 2, 45000, 0), One(3, false, 2, 8, 2, 90000, 0) }, R::HonorableKills, R::Flags);
        CHECK(p[0].Guid == 2 && p[1].Guid == 1);
        CHECK(p[0].Title == T::Painbringer);                    // the best of the side: the match's best lost
        auto const healed = Choose({ One(1, true, 2, 8, 2, 30000, 0), One(2, true, 2, 8, 2, 30000, 20000) }, R::HonorableKills, R::Flags);
        CHECK(healed[0].Guid == 2 && healed[0].Title != T::MainHealer);     // lifts them, but a healer they are not
    }
    {   // Flags: two captures beat somewhat better fighters, and a capture is worth two returns.
        C runner = One(1, true, 0, 5, 3, 8000, 0); runner.Objectives = 2; runner.ObjectiveWorth = 4;
        C fighter = One(2, true, 4, 9, 3, 30000, 0);
        C returns = One(3, true, 0, 5, 3, 8000, 0); returns.Objectives = 2; returns.ObjectiveWorth = 2;
        auto const p = Choose({ fighter, returns, runner }, R::HonorableKills, R::Flags);
        CHECK(p.size() == 3 && Is(p[0], 2, T::Painbringer, R::Damage, 30000) && Is(p[1], 1, T::FlagRunner, R::Flags, 2) && p[2].Guid == 3);
        CHECK(Choose({ runner, returns }, R::HonorableKills, R::Bases)[0].Title == T::PointGuard);
        CHECK(Choose({ runner, returns }, R::HonorableKills, R::Alterac)[0].Title == T::SiegeMaster);
    }
    {   // The rarer things, and the scores of a big match.
        C best = One(1, true, 10, 40, 4, 90000, 0);
        C stuns = One(2, true, 9, 38, 5, 50000, 0); stuns.HardControl = 60;
        C streak = One(3, true, 9, 39, 6, 60000, 0); streak.KillStreak = 7;
        C other = One(4, true, 9, 37, 9, 60000, 0); other.Interrupts = 1; other.Avenged = 1;
        auto const p = Choose({ other, streak, stuns, best }, R::HonorableKills, R::Bases);
        CHECK(p.size() == 3 && Is(p[0], 1, T::Painbringer, R::Damage, 90000));
        CHECK(Is(p[1], 2, T::Stunner, R::HardControl, 60) && Is(p[2], 3, T::Dominator, R::KillStreak, 7));
        C cuts = One(5, true, 1, 38, 1, 30000, 0); cuts.Interrupts = 9;
        C saves = One(6, true, 1, 38, 1, 1000, 30000); saves.ClutchHeals = 6; saves.Healing = 30000;
        C healer = One(7, false, 1, 38, 1, 1000, 90000);
        C avenger = One(8, true, 1, 38, 1, 30000, 0); avenger.Avenged = 4;
        auto const q = Choose({ cuts, saves, avenger, healer, One(9, false, 20, 50, 0, 99999, 0) }, R::HonorableKills, R::Bases);
        CHECK(q.size() == 3);
        for (Place const& place : q)
            CHECK(place.Title == (place.Guid == 5 ? T::Silencer : place.Guid == 6 ? T::ClutchHealer : T::Avenger));
    }
    {   // An arena: the healer, the fighter who died, the third best at nothing.
        auto const p = Choose({ One(1, true, 0, 0, 0, 500, 20000), One(2, true, 2, 2, 0, 30000, 0), One(3, true, 1, 1, 0, 20000, 0) }, R::KillingBlows, R::Bases);
        CHECK(p.size() == 3 && Is(p[0], 2, T::Painbringer, R::Damage, 30000));
        CHECK(p[1].Guid == 1 && p[1].Title == T::MainHealer && Is(p[2], 3, T::SoleSurvivor, R::Deaths, 0));
        auto const q = Choose({ One(1, true, 0, 0, 0, 500, 20000), One(2, true, 2, 2, 0, 30000, 0), One(3, true, 1, 1, 1, 20000, 0) }, R::KillingBlows, R::Bases);
        CHECK(q.size() == 3 && Is(q[2], 3, T::Scrapper, R::Damage, 20000));
    }
    {   // One winner alone, who did not much.
        auto const p = Choose({ One(1, true, 0, 0, 1, 40, 0), One(2, false, 0, 0, 0, 60, 0) }, R::KillingBlows, R::Bases);
        CHECK(p.size() == 1 && Is(p[0], 1, T::Painbringer, R::Damage, 40));
    }
    std::printf("%d checks, %d failed\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
'''


def main():
    scratch = Path(sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="podium-test-")).resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    source = (SERVER / "BattlegroundPodium.cpp").read_text(encoding="utf-8")
    start = source.index("std::vector<VictoryPodium::Place> VictoryPodium::Choose(")
    choose = source[start:source.index("\n}\n", start) + 3]
    (scratch / "Define.h").write_text("#pragma once\n#include <cstddef>\n#include <cstdint>\nusing uint8 = std::uint8_t; using uint16 = std::uint16_t; "
                                      "using uint32 = std::uint32_t; using uint64 = std::uint64_t;\n")
    (scratch / "ObjectGuid.h").write_text("#pragma once\n#include <cstdint>\nusing ObjectGuid = std::uint64_t;\n")
    (scratch / "test.cpp").write_text(TEST.replace("@CHOOSE@", choose), encoding="utf-8")
    exe = scratch / "test_podium_choice.exe"
    bat = scratch / "build.bat"
    bat.write_text("@echo off\r\ncall \"%s\" >nul\r\ncl /nologo /W4 /EHsc /RTC1 /MDd /std:c++20 /DNOMINMAX /I\"%s\" /I\"%s\" /Fo\"%s\\\\\" /Fe\"%s\" \"%s\"\r\n"
                   % (VCVARS, scratch, SERVER, scratch, exe, scratch / "test.cpp"))
    exe.unlink(missing_ok=True)
    run = subprocess.run(["cmd", "/c", str(bat)], capture_output=True, text=True, errors="replace")
    print("\n".join(line for line in run.stdout.splitlines() if "error" in line or "warning" in line) or "built without a warning")
    if run.returncode or not exe.exists():
        return 1
    test = subprocess.run([str(exe)], capture_output=True, text=True, errors="replace")
    print(test.stdout + test.stderr)
    return test.returncode


if __name__ == "__main__":
    sys.exit(main())
