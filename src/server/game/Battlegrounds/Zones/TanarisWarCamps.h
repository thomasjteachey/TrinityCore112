#ifndef TANARIS_WAR_CAMPS_H
#define TANARIS_WAR_CAMPS_H

// The neutral camps of the War for Tanaris: who stands in each, what they take
// and how much a hero learns there. They pay nothing: gold comes from mines.
// Where they are: SITES in TanarisWarField.h. How tough each creature is: its
// creature_template row (tools/tanaris/redesign/field).

#include "BattlegroundTRTWar.h"

namespace TanarisWarData
{
    enum CampCreature : uint32
    {
        CAMP_HYENA = 900140, CAMP_RABID_HYENA,
        CAMP_BANDIT, CAMP_THIEF, CAMP_ROGUE, CAMP_SHADOW_MAGE,
        CAMP_OGRE, CAMP_BRUTE, CAMP_ENFORCER, CAMP_OGRE_WARLOCK,
        CAMP_DUNE_SMASHER,
        WAR_BANNER_ALLIANCE, WAR_BANNER_HORDE
    };

    struct CampRow
    {
        uint8 Size;                     // 1 small to 4 giant, for the console
        std::array<uint32, 5> Creatures;
        uint8 Needs;                    // so many fighters, the hero among them
        uint32 Experience;
    };

    inline constexpr CampRow SMALL_CAMP = { 1, { CAMP_RABID_HYENA, CAMP_HYENA, CAMP_HYENA, CAMP_HYENA, 0 }, 4, 100 };
    inline constexpr CampRow MIDDLE_CAMP = { 2, { CAMP_BANDIT, CAMP_THIEF, CAMP_ROGUE, CAMP_SHADOW_MAGE, 0 }, 6, 120 };
    inline constexpr CampRow LARGE_CAMP = { 3, { CAMP_ENFORCER, CAMP_OGRE, CAMP_OGRE, CAMP_BRUTE, CAMP_OGRE_WARLOCK }, 8, 200 };
    inline constexpr CampRow GIANT_CAMP = { 4, { CAMP_DUNE_SMASHER, 0, 0, 0, 0 }, 12, 250 };

    // In the order of their SITES: each side's own at its team's place in a pair.
    inline constexpr CampRow CAMPS[TRT_WAR_CAMPS] = { SMALL_CAMP, SMALL_CAMP, MIDDLE_CAMP, MIDDLE_CAMP, LARGE_CAMP, LARGE_CAMP, GIANT_CAMP };
    inline constexpr uint8 CAMP_GIANT = 6;

    inline constexpr float CAMP_REACH = 60.0f;          // a soldier sent this near one is sent at it
    inline constexpr float CAMP_FARTHEST = 1700.0f;     // the computer goes no further for one

    // Heroes.
    inline constexpr uint8 HERO_LEVELS = 5;
    // From each level to the next.
    inline constexpr uint32 HERO_NEEDS[HERO_LEVELS] = { 100, 150, 200, 250, 0 };
    inline constexpr uint8 POWER_RANKS = 2;
    inline constexpr float HERO_NEAR = 100.0f;          // what falls this near teaches
    inline constexpr uint32 SOLDIER_EXPERIENCE = 10;
    inline constexpr uint32 HERO_EXPERIENCE = 40;
    inline constexpr uint32 HERO_BACK_MS = 10000;       // and as much again as half of it for every level
    inline constexpr uint32 HERO_BACK_PER_LEVEL_MS = 5000;
    inline constexpr uint32 OTHERS_BACK_MS = 20000;     // of the bots a private game seats

    inline constexpr float POWER_REACH = 40.0f;         // of Battle Cry and Recall
    inline constexpr int32 CRY_PERCENT[POWER_RANKS + 1] = { 0, 25, 40 };
    inline constexpr int32 BANNER_PERCENT[POWER_RANKS + 1] = { 0, 2, 3 };   // of all health, a second
    inline constexpr uint32 BANNER_SECONDS = 15;
    inline constexpr float BANNER_RADIUS = 20.0f;
    inline constexpr uint32 BOMBARD_WARNING_MS = 2000;
    inline constexpr uint32 BOMBARD_SHELL_MS = 400;
    inline constexpr uint8 BOMBARD_SHELLS = 5;
    inline constexpr float BOMBARD_RADIUS = 12.0f;
    inline constexpr float SHELL_PER_LEVEL[POWER_RANKS + 1] = { 0.0f, 5.0f, 8.0f };
    inline constexpr int32 SHELL_AT_BUILDINGS = 4;      // times as much
    inline constexpr float BOMBARD_RANGE = 55.0f;       // the computer's: the spell reaches 60
}

#endif
