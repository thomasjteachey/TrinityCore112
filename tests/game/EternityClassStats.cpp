// Compile-time checks for the same formulas used by the realm.
#include "EternityClassStats.h"

namespace
{
    using EternityRules::ForeverStats;
    using EternityRules::HealthGain;

    constexpr bool Near(float a, float b)
    {
        return a - b < 0.00001f && b - a < 0.00001f;
    }

    static_assert(ForeverStats(CLASS_MAGE).PhysicalCritAndDodge == 3.2f);
    static_assert(ForeverStats(CLASS_MAGE).SpellCrit == 0.2f);
    static_assert(ForeverStats(CLASS_HUNTER).PhysicalCritAndDodge == 0.0f);
    static_assert(ForeverStats(CLASS_HUNTER).SpellCrit == 3.6f);
    static_assert(ForeverStats(CLASS_ROGUE).SpellCrit == 0.0f);
    static_assert(EternityRules::HunterRangedPower(40, 221) == 502.0f);

    constexpr auto rogue = ForeverStats(CLASS_ROGUE);
    static_assert(Near(rogue.DodgeFromAgility(11, 1, 1.1f), 10.0f));
    static_assert(Near(rogue.DodgeFromAgility(209, 60, 1.1f), 14.421f));
    static_assert(Near(rogue.DodgeFromAgility(209, 61, 1.1f), 14.421f));
    static_assert(Near(ForeverStats(CLASS_SHAMAN).DodgeFromAgility(100, 60, 4.6f), 5.08f));

    static_assert(Near(ForeverStats(CLASS_WARRIOR).HealthPerTick(18, 19), 1.34f));
    static_assert(ForeverStats(CLASS_WARRIOR).HealthPerTick(1, 0) == 0.0f);
    static_assert(Near(ForeverStats(CLASS_MAGE).HealthPerTick(100, 0), 12.0f));

    constexpr bool CarriesFractionUntilFull()
    {
        float fraction = 0.0f;
        return HealthGain(0.75f, 2, fraction) == 0 && fraction == 0.75f &&
            HealthGain(0.75f, 2, fraction) == 1 && fraction == 0.5f &&
            HealthGain(0.75f, 1, fraction) == 1 && fraction == 0.0f;
    }

    static_assert(CarriesFractionUntilFull());
}
