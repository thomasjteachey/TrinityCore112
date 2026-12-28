#ifndef TANARIS_WAR_PLANS_H
#define TANARIS_WAR_PLANS_H

// How the computer plays with the tech tree: three openings, one drawn for each
// side of a match, and what all of them go on with. A list is gone through from
// its top every few seconds, and the computer saves for the first thing it has
// not got: what it loses it gets back before it goes on.

#include "TanarisWarTech.h"

namespace TanarisWarData
{
    enum StepKind : uint8
    {
        STEP_PEONS,             // so many in all, as far as its mines have room
        STEP_SOLDIERS,          // that share of the most it can have, in percent
        STEP_BUILD,             // so many of What, a building
        STEP_CANNONS,           // so many at each Core
        STEP_CORES,             // so many whose mine will last a while
        STEP_TECH,              // What, a row of TECHS
        STEP_ADD_ON             // so many of What, an add-on
    };

    struct Step
    {
        StepKind Kind;
        uint8 Count;
        uint8 What = 0;
    };

    struct PlanRow
    {
        char const* Name;
        uint8 Strike;           // sets out for the enemy's Cores with that share of a full army, in percent
        uint8 Tech;             // and once it has this, or NO_TECH
        uint32 LatestMs;        // or by then with what is usual
        bool Camps;             // its hero goes for camps before that
        uint32 RaidsFromMs;     // a few go for the enemy's peons
        Step Steps[16];         // up to the first with Count 0
    };

    inline constexpr PlanRow PLANS[TRT_WAR_PLANS] =
    {
        { "rush", 30, NO_TECH, 5 * 60000, false, 6 * 60000,
            { { STEP_BUILD, 1, BUILDING_BARRACKS }, { STEP_PEONS, 6 }, { STEP_BUILD, 1, BUILDING_LODGE }, { STEP_SOLDIERS, 35 }, { STEP_PEONS, 8 },
              { STEP_SOLDIERS, 45 } } },
        { "timing attack", 45, TECH_ARMS_1, 9 * 60000, true, 4 * 60000,
            { { STEP_BUILD, 1, BUILDING_BARRACKS }, { STEP_PEONS, 8 }, { STEP_SOLDIERS, 20 }, { STEP_BUILD, 1, BUILDING_LODGE }, { STEP_SOLDIERS, 30 },
              { STEP_TECH, 1, TECH_CORE_2 }, { STEP_SOLDIERS, 40 }, { STEP_BUILD, 1, BUILDING_FORGE }, { STEP_TECH, 1, TECH_ARMS_1 }, { STEP_SOLDIERS, 50 },
              { STEP_BUILD, 1, BUILDING_TEMPLE }, { STEP_SOLDIERS, 60 } } },
        { "turtle", 80, TECH_CORE_3, 15 * 60000, true, 8 * 60000,
            { { STEP_BUILD, 1, BUILDING_BARRACKS }, { STEP_PEONS, 8 }, { STEP_BUILD, 1, BUILDING_LODGE }, { STEP_SOLDIERS, 20 }, { STEP_CANNONS, 1 },
              { STEP_SOLDIERS, 40 }, { STEP_CORES, 2 }, { STEP_PEONS, 16 }, { STEP_TECH, 1, TECH_CORE_2 }, { STEP_CANNONS, 2 }, { STEP_BUILD, 1, BUILDING_TEMPLE },
              { STEP_SOLDIERS, 50 }, { STEP_BUILD, 1, BUILDING_SANCTUM }, { STEP_TECH, 1, TECH_CORE_3 } } }
    };

    inline constexpr Step LATER[] =
    {
        { STEP_PEONS, 8 }, { STEP_SOLDIERS, 40 }, { STEP_TECH, 1, TECH_CORE_2 }, { STEP_BUILD, 1, BUILDING_TEMPLE }, { STEP_CORES, 2 }, { STEP_PEONS, 16 },
        { STEP_CANNONS, 1 }, { STEP_SOLDIERS, 60 }, { STEP_BUILD, 1, BUILDING_FORGE }, { STEP_TECH, 1, TECH_ARMS_1 }, { STEP_BUILD, 1, BUILDING_SANCTUM },
        { STEP_TECH, 1, TECH_ARMOUR_1 }, { STEP_ADD_ON, 1, ADDON_YARD }, { STEP_BUILD, 1, BUILDING_SIEGE }, { STEP_SOLDIERS, 75 }, { STEP_TECH, 1, TECH_ARMS_2 },
        { STEP_CORES, 3 }, { STEP_PEONS, 24 }, { STEP_TECH, 1, TECH_ARMOUR_2 }, { STEP_TECH, 1, TECH_CORE_3 }, { STEP_ADD_ON, 2, ADDON_ELITE }, { STEP_SOLDIERS, 100 },
        { STEP_CANNONS, 2 }, { STEP_TECH, 1, TECH_ARMS_3 }, { STEP_TECH, 1, TECH_ARMOUR_3 }
    };

    inline constexpr float CORE_LASTS = 800.0f;         // a mine with less gold than this calls for the next
    inline constexpr uint32 SEEN_OF_LATE_MS = 90000;    // where it looked since then it does not look again, while there is anywhere else
    inline constexpr uint8 RAID_SIZE = 4;
    inline constexpr uint8 RAID_ARMY = 8;               // with fewer soldiers than this nobody is spared for one
    inline constexpr uint32 RAID_EVERY_MS = 180000;
    inline constexpr uint32 RAID_LONGEST_MS = 240000;
    inline constexpr uint8 SETTLERS_LEAST = 3;          // who stand at a free mine until the Core goes up
    inline constexpr uint8 SETTLERS_MOST = 4;
    inline constexpr float ALARM_HELP = 250.0f;         // whoever is this near what is attacked counts as there
}

#endif
