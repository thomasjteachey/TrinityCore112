// Combat formulas from ForeverCore 54d0dfb7a9. Callers select the realm rules.
#pragma once

#include "SharedDefines.h"
#include <algorithm>
#include <iterator>

class SpellInfo;
class Unit;
class WorldObject;

namespace EternityRules::Combat
{
    constexpr float SwingCritAdjustment(int32 weapon, int32 cap, int32 defense, bool playerTarget)
    {
        if (playerTarget || weapon > defense)
            return (weapon - defense) * 0.04f;
        return (std::min(weapon, cap) - defense) * 0.2f;
    }

    // Attack table entries use hundredths of one percent.
    constexpr int32 GlancingChance(int32 weapon, int32 cap, int32 defense)
    {
        return std::clamp(1000 + 200 * (defense - std::min(weapon, cap)), 0, 4000);
    }

    struct Range { float Low, High; };

    constexpr uint32 SummonedHawk = 264850;
    constexpr uint32 SummonHawkSpell = 1293248;
    constexpr uint32 HawkAvoidance = 415431;

    // SpellEffect.db2, Forever 1.60.1.71619. The converted integer dice
    // cannot recover the original mean or the relative spread.
    struct ChainHealRank
    {
        float Base;
        float Variance;
    };

    constexpr ChainHealRank ChainHealData(uint32 id)
    {
        switch (id)
        {
            case 1064:  return { 251.0f, 0.13953489f };
            case 10622: return { 335.0f, 0.13793103f };
            case 10623: return { 490.0f, 0.13220339f };
            default:    return {};
        }
    }

    constexpr bool ChainHeal(uint32 id) { return ChainHealData(id).Base != 0.0f; }
    constexpr bool Riptide(uint32 id) { return id == 408521 || id == 1239242 || id == 1239243; }

    constexpr float ChainHealPoints(uint32 id, float variance, uint32 level, uint32 firstLevel, uint32 maxLevel, float growth)
    {
        float const base = ChainHealData(id).Base;
        uint32 const capped = maxLevel ? std::min(level, maxLevel) : level;
        return base + base * variance + (std::max(capped, firstLevel) - firstLevel) * growth;
    }

    // Forever uses the same per-target roll in CalcValue and EffectHeal.
    constexpr int32 ChainHealWithVariance(int32 healing, float variance)
    {
        return healing + int32(healing * variance);
    }

    TC_GAME_API uint32 ChainHealDone(Unit* caster, Unit* target, SpellInfo const* spell, bool direct, float variance);

    // Forever ExpectedStat.CreatureAutoAttackDps, levels 1-60, expansion -2.
    // The hawk has no content tuning and its class modifier is 1. Forever's
    // Guardian::InitStatsForLevel uses this value directly as weapon damage.
    inline constexpr float HawkBaseDamage[] =
    {
        0.924446404f, 1.38895679f, 1.95490074f, 2.70093012f, 3.60762f, 4.80482864f,
        6.22028637f, 7.22887325f, 8.28680515f, 9.14348602f, 10.319438f, 11.8030262f,
        12.8552828f, 14.1699495f, 15.425766f, 16.304533f, 17.4766312f, 18.3035526f,
        19.4186382f, 20.5234356f, 21.2944965f, 22.3183804f, 23.0719719f, 24.0629368f,
        24.9941597f, 25.7821808f, 26.8175888f, 27.5953808f, 28.5862103f, 29.6325054f,
        30.3787651f, 31.3011303f, 32.0870743f, 33.0130386f, 33.9067726f, 34.7332458f,
        35.822834f, 36.7512245f, 37.9072113f, 39.1026993f, 40.9710579f, 43.5431404f,
        46.448967f, 50.2964859f, 52.791008f, 53.8745041f, 55.2256203f, 56.3150215f,
        57.6356239f, 59.0420456f, 60.191967f, 61.6621666f, 62.8428993f, 64.2751312f,
        65.6194458f, 66.9153824f, 68.3276749f, 69.6379242f, 71.0582199f, 72.5434952f,
    };

    constexpr Range HawkWeaponDamage(uint8 level)
    {
        float const base = HawkBaseDamage[std::clamp<std::size_t>(level, 1, std::size(HawkBaseDamage)) - 1];
        return { base, base * 1.5f };
    }

    constexpr Range GlancingFactor(int32 difference, bool wandUser)
    {
        float const low = std::clamp(1.3f - 0.05f * difference - (wandUser ? 0.7f : 0.0f), 0.01f, wandUser ? 0.6f : 0.91f);
        float const high = std::clamp(1.2f - 0.03f * difference - (wandUser ? 0.3f : 0.0f), 0.2f, 0.99f);
        return { std::min(low, high), std::max(low, high) };
    }

    constexpr uint32 ArmorDamage(uint32 damage, float mitigation)
    {
        return damage ? std::max(1u, uint32(damage * (1.0f - mitigation) + 0.5f)) : 0u;
    }

    constexpr uint32 CriticalBonus(uint32 amount) { return amount / 2; }

    constexpr float ResistFraction(float resistance, int32 level)
    {
        float const magnitude = resistance < 0 ? -resistance : resistance;
        return std::min(0.75f, resistance / (magnitude + 8.0f * level + 19.0f));
    }

    // The 3.3.5 channel casts a separate spell for each Hurricane wave.
    constexpr bool HurricaneWave(uint32 id) { return id >= 42231 && id <= 42233; }
    constexpr bool Flamestrike(uint32 id)
    {
        return id == 2120 || id == 2121 || id == 8422 || id == 8423 || id == 10215 || id == 10216;
    }

    enum class ResistRoll { Full, Tenth, Binary, BinaryWithPiercing };

    constexpr ResistRoll ResistanceRoll(uint32 id, bool tick, bool binary)
    {
        if (HurricaneWave(id))
            return ResistRoll::Binary;
        if (tick && Flamestrike(id))
            return ResistRoll::Tenth;
        if (binary)
        {
            // Only Mind Flay and Insect Swarm ticks can benefit from excess piercing.
            if (!tick || id == 15407 || (id >= 17311 && id <= 17314) || id == 18807 ||
                id == 5570 || (id >= 24974 && id <= 24977))
                return ResistRoll::BinaryWithPiercing;
            return ResistRoll::Binary;
        }
        if (!tick || !id)
            return ResistRoll::Full;
        switch (id)
        {
            case 2944: case 19276: case 19277: case 19278: case 19279: case 19280: // Devouring Plague
            case 11366: case 12505: case 12522: case 12523: case 12524: case 12525: case 12526: case 18809: // Pyroblast
            case 10797: case 19296: case 19299: case 19302: case 19303: case 19304: case 19305: // Starshards
                return ResistRoll::Full;
            default:
                return ResistRoll::Tenth;
        }
    }

    constexpr float PartialResist(float average, float roll)
    {
        if (average <= 0.0f)
            return 0.0f;
        if (average <= 0.1f)
            return roll < 1.0f - 7.5f * average ? 0.0f : roll < 1.0f - 2.5f * average ? 0.1f : 0.2f;

        float cumulative = 0.0f;
        for (int step = 0; step < 8; ++step)
        {
            float const delta = 0.1f * step - average;
            cumulative += std::max(0.0f, 0.5f - 2.5f * (delta < 0 ? -delta : delta));
            if (roll < cumulative)
                return step / 10.0f;
        }
        return 0.75f;
    }

    constexpr uint32 PiercingBonus(uint32 damage, float average, float roll)
    {
        if (average > -0.01f)
            return 0;
        float const chance = std::min(-average, 0.1f);
        return roll >= 1.0f - 2.5f * chance ? damage / 5 : roll >= 1.0f - 7.5f * chance ? damage / 10 : 0;
    }

    constexpr uint32 WholeTick(float amount, float& remainder)
    {
        float const total = std::max(0.0f, amount + remainder);
        uint32 const damage = uint32(total);
        remainder = total - damage;
        return damage;
    }

    void ClassifyDamageSpell(SpellInfo& spell);
    float SignedResistance(WorldObject const* caster, SpellSchoolMask mask, Unit const* target, SpellInfo const* spell);
}
