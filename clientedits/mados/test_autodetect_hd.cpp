// From an x64 MSVC shell:
//   cl /nologo /EHsc /std:c++17 /I"<Mados source root>" /I"<Mados source root>\WoW\Source\WorldClient\HD" test_autodetect_hd.cpp
// then run test_autodetect_hd.exe.
// Claude AUTOHD: what the engine makes of the values auto-detect sets at each level (MadosGraphics::settings, autoCaps
// and autoHd). The capped view distance turns High and Ultra into HD::Effects::Custom, which limits nothing, so the
// HD values themselves must hold the caps.
#include "Engine/Source/Gx/GxGraphicsProfile.h"
#include "HdEffectsQuality.h"
#include "HdCataViewDistance.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAILED level %d: %s\n", level, #condition); } } while (0)

static const char* Auto(const char* name, int level) {
    for (const auto& option : MadosGraphics::autoHd)
        if (!std::strcmp(option.name, name)) return option.values[level];
    for (const auto& option : MadosGraphics::settings)
        if (!std::strcmp(option.name, name)) return MadosGraphics::AutoValue(name, option.values[level]);
    return MadosGraphics::AutoValue(name, nullptr);
}
static float Number(const char* name, int level) {
    const char* value = Auto(name, level);
    if (!value) { ++failures; std::printf("FAILED level %d: no value for %s\n", level, name); return 0; }
    return float(std::atof(value));
}

int main() {
    using namespace HD;
    const Effects::Level expected[] = {Effects::Low, Effects::Fair, Effects::Good, Effects::Custom, Effects::Custom};
    for (int level = 0; level < 5; ++level) {
        const float farClip = Number("farclip", level);
        Effects::current = Effects::Detect(farClip, Number("environmentDetail", level),
                                           Number("groundEffectDensity", level), Number("groundEffectDist", level));
        CHECK(Effects::current == expected[level]);
        CHECK(farClip <= 727.0f && Number("extShadowQuality", level) <= 4.0f && Number("hdShadowFarEvery", level) == 8.0f);

        // HD view: the far clip the world really gets (HdCataViewDistance.cpp ResolveFarClip, an open outdoor map).
        const auto quality = uint32_t(Number("hdCataViewQuality", level));
        CHECK(quality == uint32_t(level));
        float hdFar = farClip;
        if (Number("hdCataViewDistance", level) != 0.0f) {
            hdFar = CataViewDistance::CataFarClip(farClip, quality, Number("hdCataViewFar", level),
                                                  16 * CataViewDistance::OneGiB, false);
            if (Effects::current < Effects::Ultra)
                hdFar = std::min(hdFar, CataViewDistance::Profiles[Effects::current].farClip);
        }
        CHECK(hdFar <= 727.0f);
        if (level >= 2) CHECK(hdFar == 727.0f);

        // Each slider's value is one the engine accepts and, where the level is recognised, one it would not cut.
        const auto ao = uint32_t(Number("hdAOQuality", level));
        CHECK(ao <= 3 && Effects::AOQuality(ao) == ao);
        const auto object = uint32_t(Number("hdObjDist", level)), lit = uint32_t(Number("hdLitObjDist", level));
        CHECK(object <= 2 && lit <= 2 && Effects::ObjectLevel(object) == object && Effects::ObjectLevel(lit) == lit);
        struct { bool fog = true, lamps, halos = false, spells; int quality, lampCount, lampCubes = 1; } lighting;
        lighting.lamps = Number("hdLvLamps", level) != 0.0f;
        lighting.spells = Number("hdLvSpells", level) != 0.0f;
        lighting.quality = int(Number("hdLvQuality", level));
        lighting.lampCount = int(Number("hdLvLampCount", level));
        const auto asked = lighting;
        CHECK(asked.quality >= 1 && asked.quality <= 3 && asked.lampCount >= 0 && asked.lampCount <= 256);
        Effects::pointLightStrength = 1.0f;
        Effects::LimitLighting(lighting);
        CHECK(lighting.lamps == asked.lamps && lighting.spells == asked.spells);
        CHECK(lighting.quality == asked.quality && lighting.lampCount == asked.lampCount);

        // Switches the engine ignores below a level are off there, so the page shows what is drawn.
        const bool sun = Number("hdSunShadows", level) != 0.0f;
        CHECK(sun == (level >= 2));
        if (!sun) CHECK(Number("hdSunContact", level) == 0.0f);
        if (level < 3) CHECK(Number("hdSunContact", level) == 0.0f && Number("hdRays", level) == 0.0f);
        std::printf("%d: effects %s, HD far %.0f, AO %u, lighting %s quality %d lamps %d\n", level, Effects::Name(), hdFar,
                    ao, asked.lamps ? "on" : "off", asked.quality, asked.lampCount);
    }
    if (failures) return 1;
    std::printf("Auto-detect HD values passed\n");
    return 0;
}
