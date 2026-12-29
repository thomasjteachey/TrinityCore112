#ifndef TRINITYCORE_ETERNITY_CLASS_STATS_H
#define TRINITYCORE_ETERNITY_CLASS_STATS_H

#include "SharedDefines.h"
#include <algorithm>

namespace EternityRules
{
    // ForeverCore 719197e8, Player.cpp and StatSystem.cpp. Both crit bases are
    // percentages. Agility and Intellect crit slopes still come from the realm DBCs.
    struct ClassStats
    {
        float PhysicalCritAndDodge;
        float SpellCrit;
        float AgilityPerDodgeAt60;
        float HealthPerSpirit;
        float HealthOffset;

        constexpr float DodgeFromAgility(float agility, float level, float levelOneRate) const
        {
            level = std::clamp(level, 1.0f, 60.0f);
            float const rate = levelOneRate * (60.0f - level) / 59.0f + AgilityPerDodgeAt60 * (level - 1.0f) / 59.0f;
            return rate > 0.0f ? std::max(0.0f, agility) / rate : 0.0f;
        }

        constexpr float HealthPerTick(float spirit, float dwarfSpirit) const
        {
            // A missing Dwarf/class pair has zero Spirit and imposes no minimum.
            return std::max(0.0f, std::max(spirit, dwarfSpirit) * HealthPerSpirit + HealthOffset);
        }
    };

    constexpr ClassStats ForeverStats(uint8 playerClass)
    {
        switch (playerClass)
        {
            //                         physical  spell  Agility per 1% dodge   HP per Spirit, offset
            case CLASS_WARRIOR: return { 0.0f,   0.0f,  20.0f,                 1.26f, -22.6f };
            case CLASS_PALADIN: return { 0.7f,   3.5f,  1.0f / 0.0506f,        0.25f,   0.0f };
            case CLASS_HUNTER:  return { 0.0f,   3.6f,  0.5f / 0.0189f,        0.43f,  -5.5f };
            case CLASS_ROGUE:   return { 0.0f,   0.0f,  0.5f / 0.0345f,        0.84f, -13.0f };
            case CLASS_PRIEST:  return { 3.0f,   0.8f,  20.0f,                 0.15f,   1.4f };
            case CLASS_SHAMAN:  return { 1.7f,   2.3f,  1.0f / 0.0508f,        0.28f,  -3.6f };
            case CLASS_MAGE:    return { 3.2f,   0.2f,  1.0f / 0.0514f,        0.11f,   1.0f };
            case CLASS_WARLOCK: return { 2.0f,   1.7f,  20.0f,                 0.12f,   1.5f };
            case CLASS_DRUID:   return { 0.9f,   1.8f,  20.0f,                 0.11f,   1.0f };
            default:            return {};
        }
    }

    // Retain sub-point healing across ticks without banking any at full health.
    constexpr int32 HealthGain(float amount, uint32 missingHealth, float& fraction)
    {
        float const total = amount + fraction;
        int32 const gain = int32(total);
        fraction = total < missingHealth ? total - gain : 0.0f;
        return gain;
    }

    constexpr float HunterRangedPower(float level, float agility)
    {
        return 2.0f * level + 2.0f * agility - 20.0f;
    }
}

#endif
