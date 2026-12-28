// Combat formulas from ForeverCore 54d0dfb7a9. Callers select the realm rules.
#pragma once

#include "SharedDefines.h"
#include <algorithm>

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
