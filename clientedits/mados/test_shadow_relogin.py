"""Run python test_shadow_relogin.py <Mados source root> in an x64 MSVC shell."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import sys


def test(root):
    source = (root / "WoW/Source/WorldClient/HD/HdGpuFixed.cpp").read_text(encoding="utf-8")
    # Exercise the actual early exits and render predicates without a Vulkan device.
    start = source.index("        s_inQuery = false;", source.index("    void BeginQuery("))
    end = source.index("        if (s_groupKindChanged)", start)
    readers = source.index("    bool CpuBandOn(")
    stop = source.index("    bool DrawnByGpu(", readers)
    code = r"""
#include <vector>
struct CM2Model {};
namespace CShadowCache { bool HdSunRender() { return true; } }
namespace HD::GpuScene { bool FrameBusy() { return true; } }
bool ready;
bool HdGpuFixedDevReady() { return ready; }
void ClearAll() {}
bool s_inQuery, s_active, s_proof, s_listProof, s_tablesUp, s_meshesOk, s_frameOk;
bool s_bandOn[3];
int s_otherQueries;
std::vector<int> s_reg, s_cpu, s_mesh, s_cpuChosen[3];
std::vector<CM2Model*> s_cpuModels[3];
void begin(int mode, bool sunBands) {
""" + source[start:end] + r"""
    // A normal query continues into gathering and publishes fresh state in EndQuery.
}
""" + source[readers:stop] + r"""
int main() {
    CM2Model previous;
    for (int band = 0; band < 3; ++band) {
        s_cpuChosen[band].push_back(0);
        s_cpuModels[band].push_back(&previous);
    }
    for (int i = 0; i < 3; ++i) {
        s_meshesOk = s_frameOk = s_tablesUp = true;
        for (bool& active : s_bandOn) active = true;
        if (!BandOn(0) || CpuModels(0).front() != &previous) return 1;
        ready = i != 2;
        begin(i == 0 ? 0 : 1, i != 1);
        for (int band = 0; band < 3; ++band) {
            if (BandOn(band) || !CpuModels(band).empty() || s_frameOk) return 2 + i;
        }
    }
}
"""
    with TemporaryDirectory() as tmp:
        path = Path(tmp)
        (path / "shadow.cpp").write_text(code, encoding="utf-8")
        run(["cl", "/nologo", "/std:c++17", "/EHsc", "shadow.cpp"], cwd=path, check=True)
        run([path / "shadow.exe"], cwd=path, check=True)


if __name__ == "__main__":
    test(Path(sys.argv[1]))
