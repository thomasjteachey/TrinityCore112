// These assertions run during syntax checks as well as in the test target.
#include "EternityCombat.h"

namespace
{
    using namespace EternityRules::Combat;

    constexpr bool Near(float a, float b) { return a - b < 0.00001f && b - a < 0.00001f; }

    static_assert(ChainHeal(1064) && ChainHeal(10622) && ChainHeal(10623) && !ChainHeal(25422));
    static_assert(Riptide(408521) && Riptide(1239242) && Riptide(1239243) && !Riptide(61295));
    static_assert(ChainHealPoints(1064, 0, 40, 40, 45, 2.5f) == 251.0f);
    static_assert(ChainHealPoints(1064, 0, 60, 40, 45, 2.5f) == 263.5f);
    static_assert(ChainHealPoints(10622, 0, 60, 46, 51, 2.8f) == 349.0f);
    static_assert(ChainHealPoints(10623, 0, 54, 54, 59, 3.3f) == 490.0f);
    static_assert(ChainHealPoints(10623, 0, 60, 54, 59, 3.3f) == 506.5f);
    static_assert(ChainHealWithVariance(507, 0.05f) == 532);
    static_assert(ChainHealWithVariance(507, -0.05f) == 482);

    static_assert(std::size(HawkBaseDamage) == 60);
    static_assert(HawkWeaponDamage(0).Low == HawkWeaponDamage(1).Low);
    static_assert(Near(HawkWeaponDamage(1).Low, 0.92445f));
    static_assert(Near(HawkWeaponDamage(20).High, 30.785153f));
    static_assert(Near(HawkWeaponDamage(40).Low, 39.102699f));
    static_assert(Near(HawkWeaponDamage(60).Low, 72.543495f));
    static_assert(Near(HawkWeaponDamage(60).High, 108.81524f));
    static_assert(HawkWeaponDamage(61).High == HawkWeaponDamage(60).High);

    static_assert(Near(SwingCritAdjustment(300, 300, 315, false), -3.0f));
    static_assert(Near(SwingCritAdjustment(305, 300, 315, false), -3.0f));
    static_assert(Near(SwingCritAdjustment(305, 300, 300, false), 0.2f));
    static_assert(Near(SwingCritAdjustment(300, 300, 315, true), -0.6f));
    static_assert(GlancingChance(300, 300, 315) == 4000);
    static_assert(GlancingChance(305, 300, 300) == 1000);
    static_assert(GlancingChance(300, 300, 295) == 0);
    static_assert(GlancingChance(270, 300, 315) == 4000);
    static_assert(Near(GlancingFactor(15, false).Low, 0.55f));
    static_assert(Near(GlancingFactor(15, false).High, 0.75f));
    static_assert(Near(GlancingFactor(15, true).Low, 0.01f));
    static_assert(Near(GlancingFactor(15, true).High, 0.45f));
    static_assert(Near(GlancingFactor(0, false).Low, 0.91f));
    static_assert(Near(GlancingFactor(0, false).High, 0.99f));

    static_assert(ArmorDamage(0, 0.75f) == 0 && ArmorDamage(1, 0.75f) == 1);
    static_assert(ArmorDamage(5, 0.75f) == 1 && ArmorDamage(6, 0.75f) == 2);
    static_assert(100 + CriticalBonus(100) == 150 && 101 + CriticalBonus(101) == 151);
    static_assert(Near(ResistFraction(315, 63), 315.0f / 838.0f));
    static_assert(ResistFraction(5000, 60) == 0.75f);
    static_assert(ResistFraction(-5, 60) > -0.01f && ResistFraction(-6, 60) < -0.01f);
    static_assert(PiercingBonus(100, ResistFraction(-5, 60), 0.999f) == 0);
    static_assert(PiercingBonus(100, -0.1f, 0.24f) == 0);
    static_assert(PiercingBonus(100, -0.1f, 0.25f) == 10);
    static_assert(PiercingBonus(100, -0.1f, 0.75f) == 20);
    static_assert(PiercingBonus(100, -0.5f, 0.5f) == 10);
    static_assert(PartialResist(0.75f, 0.999f) == 0.75f);
    static_assert(PartialResist(0.0f, 0.999f) == 0.0f);

    static_assert(ResistanceRoll(116, false, true) == ResistRoll::BinaryWithPiercing);
    static_assert(ResistanceRoll(348, true, true) == ResistRoll::Binary);
    static_assert(ResistanceRoll(15407, true, true) == ResistRoll::BinaryWithPiercing);
    static_assert(ResistanceRoll(24977, true, true) == ResistRoll::BinaryWithPiercing);
    static_assert(ResistanceRoll(42231, false, true) == ResistRoll::Binary);
    static_assert(ResistanceRoll(2120, false, true) == ResistRoll::BinaryWithPiercing);
    static_assert(ResistanceRoll(2120, true, true) == ResistRoll::Tenth);
    static_assert(ResistanceRoll(42208, false, false) == ResistRoll::Full);
    static_assert(ResistanceRoll(172, true, false) == ResistRoll::Tenth);
    static_assert(ResistanceRoll(689, true, false) == ResistRoll::Tenth);
    static_assert(ResistanceRoll(2944, true, false) == ResistRoll::Full);
    static_assert(ResistanceRoll(18809, true, false) == ResistRoll::Full);
    static_assert(ResistanceRoll(19305, true, false) == ResistRoll::Full);

    constexpr float Average(float fraction)
    {
        float sum = 0;
        for (int i = 0; i < 400; ++i)
            sum += PartialResist(fraction, (i + 0.5f) / 400.0f);
        return sum / 400.0f;
    }

    static_assert(Near(Average(0.04f), 0.04f));
    static_assert(Near(Average(0.4f), 0.4f));

    constexpr bool TickCarry()
    {
        float a = 0, b = 0;
        return WholeTick(5.75f, a) == 5 && WholeTick(5.75f, b) == 5 &&
            WholeTick(8.5f, a) == 9 && WholeTick(5.25f, b) == 6 && a == 0.25f && b == 0.0f;
    }
    static_assert(TickCarry());
}
