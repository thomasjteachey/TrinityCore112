"""Run in an x64 MSVC developer shell with python test_effects_quality.py <Mados source root>."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import sys


def main(root):
    world = root / "WoW/Source/WorldClient/HD"
    renderer = root / "Engine/Source/Gx/CGxDeviceVulkan/hd"

    def extract(path, start, end):
        content = path.read_text(encoding="utf-8")
        begin = content.index(start)
        return content[begin:content.index(end, begin)]

    view = world / "HdCataViewDistance.cpp"
    # Run the actual frame policy and pass conditions with no GPU or account.
    code = """
#include "HdEffectsQuality.h"
#include "HdCataViewDistance.h"
#include <cassert>
#include <cstdio>
#include <cstring>
struct CVar {
    int m_intValue=1;
    float m_floatValue=0;
    static CVar* LookupRegistered(const char*) { static CVar lumen; return &lumen; }
} saved, distanceOption, environment, grassDensity, radius;
struct CWorldParam {
    inline static auto cvar_farClip=&distanceOption, cvar_environmentDetail=&environment,
                       cvar_groundEffectDensity=&grassDensity, cvar_groundEffectDist=&radius;
};
namespace HD::CataViewDistance {
    bool initialized=true;
    int applications=0;
    void Apply() {++applications;}
    bool Enabled() {return true;}
    unsigned preset=4;
    float customFar=1500;
""" + extract(view, "void RefreshEffects()", "void Initialize()") + """
    float effective(float requested, uint64_t memoryBytes, bool restricted) {
""" + extract(view, " float result=CataFarClip(", " // The 15595") + """
        return result;
    }
""" + extract(view, "float EnvironmentScale(", "float HorizonScale(") + """
}
CVar fogDensity, fogDebug;
CVar *density=&fogDensity, *debug=&fogDebug, *rays=&saved, *bloom=&saved;
""" + extract(renderer/"HdVulkanFog.cpp", "bool On() {", "bool BuildLive()") + """
""" + extract(renderer/"HdVulkanBloom.cpp", "bool BloomEnabled()", "void Resize(){") + """
struct Lights {
    bool lamps=true, fog=true, halos=true, spells=true;
    int quality=1, lampCount=128, lampCubes=1;
};
int main() {
    using namespace HD::Effects;
    using namespace HD::CataViewDistance;
    struct Row {float far, env, density, range; Level level; int lamps, quality; float cap;};
    const Row tests[] = {
        {1277,1.5,64,140, Ultra,128,1,1500},
        {177,.50,16,70, Low,0,1,MinimumFar},
        {507,.75,24,80, Fair,0,1,507},
        {727,1,48,120, Good,32,3,727},
        {1057,1.25,56,130, High,64,2,1057},
        {2500,1.5,128,280, Custom,128,1,1500},
        {177,1.5,64,140, Custom,128,1,MinimumFar},
        {177,.50,16,70, Low,0,1,MinimumFar},
        {1277,1.5,64,140, Ultra,128,1,1500}
    };
    for (const auto& row: tests) {
        distanceOption.m_floatValue=row.far;
        environment.m_floatValue=row.env;
        grassDensity.m_floatValue=row.density;
        radius.m_floatValue=row.range;
        const int prior=applications;
        const bool changed=current!=row.level;
        RefreshEffects();
        for (int i=0;i<600;++i) RefreshEffects();
        assert(current==row.level && applications==prior+int(changed));
        assert(effective(row.far,8*OneGiB,false)==row.cap);
        assert(effective(row.far,8*OneGiB,true)<=RestrictedFar);
        assert(EnvironmentScale(1.5f)==(current==Custom?1.5f:row.env));
        Lights c;
        LimitLighting(c);
        assert(c.lamps==bool(row.lamps) && c.spells==c.lamps && c.halos==c.lamps && !c.fog);
        if (c.lamps) assert(c.lampCount==row.lamps && c.quality==row.quality);
        assert(c.lampCubes==(current==Good?0:1));
        assert(ObjectLevel(2)==(current<=Fair?0u:current==Good?1u:2u));
        assert(AOQuality(3)==(current<=Fair?0u:current==Good?1u:current==High?2u:3u));
        assert(BloomEnabled()==(current!=Low) && RaysEnabled()==(current>=Good));
        fogDensity.m_floatValue=1;
        fogDebug.m_intValue=0;
        assert(On()==(current!=Low));
        saved.m_intValue=0;
        assert(!BloomEnabled() && !RaysEnabled());
        assert(On()==(current!=Low));
        fogDensity.m_floatValue=0;
        assert(!On());
        fogDebug.m_intValue=3;
        assert(On()==(current!=Low));
        saved.m_intValue=1;
        assert(customFar==1500 && preset==4);
    }
    Lights disabled{false,false,false,false,3,8,0};
    current=Good;
    LimitLighting(disabled);
    assert(!disabled.lamps && !disabled.fog && disabled.quality==3 && disabled.lampCount==8);
    puts("Effects quality transitions, caps, stable frames and saved preferences passed");
}
"""
    with TemporaryDirectory() as tmp:
        Path(tmp, "effects.cpp").write_text(code, encoding="utf-8")
        run(["cl", "/nologo", "/EHsc", "/std:c++17", "/I"+str(world), "effects.cpp"], cwd=tmp, check=True)
        run([str(Path(tmp, "effects.exe"))], cwd=tmp, check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
