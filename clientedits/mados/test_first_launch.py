"""Run from an x64 MSVC shell with python test_first_launch.py <Mados source root>."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import sys


def main(root):
    gx = root / "Engine/Source/Gx"
    vk = gx / "CGxDeviceVulkan/wxl/src"

    def extract(name, start, stop):
        text = (vk / name).read_text(encoding="utf-8")
        a = text.index(start)
        return text[a:text.index(stop, a)]

    # Exercise the shipped resolver and fence retirement with a small fake adapter.
    code = r"""
#include "GxGraphicsProfile.h"
#include "HdEffectsQuality.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
using VkMemoryPropertyFlags = uint32_t;
using VkDeviceSize = uint64_t;
using VkFence = int;
constexpr uint32_t kNoType = ~0u;
constexpr unsigned VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT=1, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT=2,
                   VK_MEMORY_PROPERTY_HOST_COHERENT_BIT=4, VK_NULL_HANDLE=0;
enum class Where { HostVisible, DeviceLocal, Stream };
VkDeviceSize BlockSize(Where) { return 8; } // MiB
struct Slot { int memory; uint32_t typeIndex; uint64_t capacity; };
struct {
    struct {
        uint32_t memoryTypeCount=4;
        struct {unsigned propertyFlags, heapIndex;} memoryTypes[4]={{1,0},{6,1},{7,2},{7,2}};
        struct {uint64_t size;} memoryHeaps[3]={{12086},{8147},{214}};
    } props;
    Slot slots[1]={{1,2,24}};
    uint32_t fullStreamHeaps=0;
    VkFence imagesInFlight[3]={};
} s;
""" + extract("vulkan/memory/Types.cpp", "    uint32_t FindType(", "    /**\n     * Logs a failed call") + r"""
void retire(VkFence f) {
    struct {VkFence fence;} slot{f};
""" + extract("native/Present.cpp", "        for (VkFence& owner", "        // One queue,") + r"""
}
int main() {
    using namespace MadosGraphics;
    assert(Plan(-1,false)==Detect && Plan(-1,true)==Preserve);
    assert(Plan(0,false)==Skip && Plan(0,true)==Skip && Plan(1,true)==Detect);
    assert(Recommend({1920,1080,12,16294,12086,true})==Ultra);
    assert(Recommend({3440,1440,12,16294,12086,true})==High);
    assert(Recommend({1920,1080,8,16000,4096,true})==Good);
    assert(Recommend({3840,2160,12,32000,12086,true})==Good);
    assert(Recommend({1920,1080,8,16000,16384,false})==Fair);
    assert(Recommend({1920,1080,2,4096,2048,true})==Low);
    for (unsigned i=0; i<5; ++i) {
        auto v=[i](const char* name) {
            for(const auto& setting: settings)
                if(!std::strcmp(name,setting.name)) return std::strtof(setting.values[i],nullptr);
            std::abort();
        };
        assert(HD::Effects::Detect(v("farclip"),v("environmentDetail"),
            v("groundEffectDensity"),v("groundEffectDist"))==i);
        assert(v("baseMip")==float(i<Good) && v("shadowLevel")==float(i<High));
    }
    const char* reason="";
    assert(Resolve(15,Where::Stream,reason,8)==2);
    assert(Resolve(15,Where::Stream,reason,216)==1);
    s.fullStreamHeaps=1u<<2;
    assert(Resolve(15,Where::Stream,reason,8)==1);
    assert(Resolve(12,Where::Stream,reason,8)==2); // no legal alternate heap
    assert(Resolve(1,Where::Stream,reason,8)==kNoType);
    assert(Resolve(15,Where::DeviceLocal,reason,8)==0);
    for(int sequence=0;sequence<19683;++sequence) {
        std::memset(s.imagesInFlight,0,sizeof(s.imagesInFlight));
        int prev=-1;
        for(int n=sequence,i=0;i<9;++i,n/=3) {
            int current=n%3, fence=1+i%2;
            retire(fence);
            assert(s.imagesInFlight[current]==(current==prev?3-fence:0));
            s.imagesInFlight[current]=fence;
            prev=current;
        }
    }
}
"""
    with TemporaryDirectory() as tmp:
        p = Path(tmp)
        (p / "test.cpp").write_text(code, encoding="utf-8")
        run(["cl", "/nologo", "/O2", "/std:c++17", "/EHsc", f"/I{gx}",
             f"/I{root/'WoW/Source/WorldClient/HD'}", "test.cpp"], cwd=p, check=True)
        run([p/"test.exe"], cwd=p, check=True)
    print("First-run policy, Effects profiles, memory types and frame synchronization passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
