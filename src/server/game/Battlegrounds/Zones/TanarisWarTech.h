#ifndef TANARIS_WAR_TECH_H
#define TANARIS_WAR_TECH_H

// What can be built, trained and researched in the War for Tanaris: one row
// each, and nothing about any of them anywhere else. The console is sent these
// rows (TanarisWar::SendTables), the spells' script finds its building here.
//
// Two rule sets share the tables. The first version's has the Goblin Workshop,
// the Guard Cannon and the three plain soldiers, and everything stands at once.
// With Centurion.TanarisWar.TechTree = 1 there are all the buildings, soldiers
// by class, building times and the Core's tiers.
//
// The buildings' models, creatures and spells: tools/tanaris/redesign/base.

#include "BattlegroundTRTWar.h"

namespace TanarisWarData
{
    enum RuleSet : uint8 { RULES_FIRST = 1, RULES_TECH = 2, RULES_BOTH = 3 };

    enum Soldier : uint8
    {
        SOLDIER_MELEE = 0, SOLDIER_RANGED, SOLDIER_HEALER,      // whoever has the talents, by TanarisWarKind
        SOLDIER_WARRIOR, SOLDIER_PALADIN, SOLDIER_ROGUE, SOLDIER_HUNTER, SOLDIER_MAGE, SOLDIER_WARLOCK,
        SOLDIER_PRIEST, SOLDIER_SHAMAN, SOLDIER_DRUID,
        SOLDIERS_END
    };

    struct SoldierRow
    {
        char const* Name;
        char const* Icon;
        uint8 Kind;             // the squad it joins, and the talents asked for
        uint8 Class;            // 0: any
        uint32 Cost;
        uint32 TrainMs;
        uint32 Spell;           // its button on the bar of the building that trains it
        char const* About;
    };

    inline constexpr SoldierRow SOLDIERS[SOLDIERS_END] =
    {
        { "Melee fighter",  "INV_Sword_27",             TRT_WAR_MELEE,  0,              60, 10000, 95520, "Fights up close." },
        { "Ranged fighter", "Ability_Marksmanship",     TRT_WAR_RANGED, 0,              60, 10000, 95521, "Fights from range." },
        { "Healer",         "Spell_Holy_FlashHeal",     TRT_WAR_HEALER, 0,              60, 10000, 95522, "Keeps the others alive. Send it with company." },
        { "Warrior",        "INV_Sword_27",             TRT_WAR_MELEE,  CLASS_WARRIOR,  60, 30000, 95533, "Tough, and holds the front." },
        { "Paladin",        "Ability_ThunderBolt",      TRT_WAR_MELEE,  CLASS_PALADIN,  70, 30000, 95534, "Armoured, and helps its friends with blessings." },
        { "Rogue",          "INV_ThrowingKnife_04",     TRT_WAR_MELEE,  CLASS_ROGUE,    55, 25000, 95535, "Quick and hard to see. Good at killing healers and casters." },
        { "Hunter",         "INV_Weapon_Bow_07",        TRT_WAR_RANGED, CLASS_HUNTER,   65, 30000, 95536, "Shoots from far off, and brings a beast." },
        { "Mage",           "INV_Staff_13",             TRT_WAR_RANGED, CLASS_MAGE,     75, 35000, 95537, "Heavy spells from range, and slows whoever comes near." },
        { "Warlock",        "Spell_Nature_Drowsy",      TRT_WAR_RANGED, CLASS_WARLOCK,  75, 35000, 95538, "Curses, fear, and a demon at its side." },
        { "Priest",         "INV_Staff_30",             TRT_WAR_HEALER, CLASS_PRIEST,   75, 35000, 95539, "The strongest healing. Send it with company." },
        { "Shaman",         "Spell_Nature_BloodLust",   TRT_WAR_HEALER, CLASS_SHAMAN,   75, 35000, 95540, "Heals several at once, and its totems help all around." },
        { "Druid",          "Ability_Druid_Maul",       TRT_WAR_HEALER, CLASS_DRUID,    70, 35000, 95541, "Heals on the move, and is hard to catch." },
    };

    constexpr uint32 TrainsBit(uint8 soldier) { return uint32(1) << soldier; }

    struct BuildingRow
    {
        char const* Name;
        char const* Icon;
        char Letter;                // in the console's lines
        uint8 Rules;                // RuleSet: in which of them it can be built
        uint8 Tier;                 // what the Core must have reached
        uint32 Cost;
        uint32 BuildMs;             // 0: stands at once
        uint8 SideCap;
        uint32 Entry[2];            // the creature, by side
        uint32 Spell[2];            // what places it, by side; 0: put up right ahead of the commander
        uint32 Shell;               // the solid, invisible object with it; 0: none
        float Health;               // times the plain creature's of its level
        float Radius;               // how far out it reaches on the ground
        float Front;                // where its soldiers step out, ahead of its centre
        float Under;                // how deep its foundation goes below its centre
        float MaxRise;              // from the lowest to the highest ground under it
        float NearOwn;              // must be this near something its side holds; 0: anywhere
        uint32 Trains[2];           // TrainsBit of each soldier: first version, tech tree
        char const* About;
    };

    inline constexpr BuildingRow BUILDINGS[BUILDING_TYPES] =
    {
        { "Core", "INV_Misc_Head_ClockworkGnome_01", 'K', 0, 1, 0, 0, 1, { 900120, 900121 }, { 0, 0 }, 0,
            120.0f, 12.0f, 20.0f, 0.0f, 100.0f, 0.0f, { 0, 0 }, "If it falls, your side loses." },
        { "Goblin Workshop", "INV_Misc_Gear_01", 'W', RULES_FIRST, 1, 200, 40000, 4, { 900116, 900116 }, { 90216, 90216 }, 900001,
            30.0f, 28.0f, 42.0f, 2.0f, 4.0f, 0.0f, { TrainsBit(SOLDIER_MELEE) | TrainsBit(SOLDIER_RANGED) | TrainsBit(SOLDIER_HEALER), 0 },
            "Your soldiers are hired here." },
        { "Guard Cannon", "Ability_Vehicle_SiegeEngineCannon", 'C', RULES_BOTH, 1, 150, 15000, 8, { 900122, 900122 }, { 0, 0 }, 0,
            10.0f, 5.0f, 8.0f, 0.0f, 2.5f, 120.0f, { 0, 0 },
            "Built right in front of you. It fires on enemies who come near. It must stand near your Core, another building or a well you hold." },
        { "Barracks", "INV_Shield_06", 'B', RULES_TECH, 1, 150, 30000, 4, { 900130, 900131 }, { 95500, 95501 }, 900010,
            30.0f, 26.0f, 27.0f, 7.7f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_WARRIOR) | TrainsBit(SOLDIER_PALADIN) },
            "Trains warriors and paladins: the front of your army." },
        { "Lodge", "INV_Weapon_Bow_05", 'L', RULES_TECH, 1, 150, 30000, 4, { 900132, 900133 }, { 95502, 95503 }, 900011,
            24.0f, 19.0f, 22.0f, 1.8f, 3.0f, 0.0f, { 0, TrainsBit(SOLDIER_ROGUE) | TrainsBit(SOLDIER_HUNTER) },
            "Trains rogues and hunters: quick, and good at raiding wells." },
        { "Sanctum", "INV_Misc_Book_06", 'S', RULES_TECH, 2, 200, 40000, 4, { 900134, 900135 }, { 95504, 95505 }, 900012,
            24.0f, 27.0f, 30.0f, 0.7f, 3.0f, 0.0f, { 0, TrainsBit(SOLDIER_MAGE) | TrainsBit(SOLDIER_WARLOCK) },
            "Trains mages and warlocks: the heaviest damage from range." },
        { "Temple", "Spell_Holy_HealingAura", 'T', RULES_TECH, 2, 200, 40000, 4, { 900136, 900137 }, { 95506, 95507 }, 900013,
            24.0f, 20.0f, 22.0f, 2.4f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_PRIEST) | TrainsBit(SOLDIER_SHAMAN) | TrainsBit(SOLDIER_DRUID) },
            "Trains priests, shamans and druids, who keep your army alive." },
        { "Forge", "Trade_BlackSmithing", 'F', RULES_TECH, 1, 150, 30000, 1, { 900138, 900139 }, { 95508, 95509 }, 900014,
            24.0f, 20.0f, 22.0f, 2.4f, 4.0f, 0.0f, { 0, 0 },
            "Makes the whole army stronger." },
    };

    enum Tech : uint8 { TECH_CORE_2 = 0, TECH_CORE_3, TECHS_END };

    struct TechRow
    {
        char const* Name;
        char const* Icon;
        TanarisWarBuilding At;      // where it is worked on, which does nothing else meanwhile
        uint8 Tier;                 // what the Core must have reached
        uint32 Cost;
        uint32 Ms;
        char const* About;
    };

    // Techs of a side, each once a match.
    inline constexpr TechRow TECHS[TECHS_END] =
    {
        { "Second tier", "INV_Misc_Gem_Sapphire_02", BUILDING_CORE, 1, 300, 60000, "Your Core grows stronger, and your side may build a Sanctum and a Temple." },
        { "Third tier",  "INV_Misc_Gem_Diamond_02",  BUILDING_CORE, 2, 450, 75000, "Your Core grows stronger again." },
    };

    inline constexpr float CORE_HEALTH_PER_TIER = 0.35f;
    inline constexpr float CORE_SIZE_PER_TIER = 0.2f;
    inline constexpr float BUILDING_GAP = 4.0f;             // between the outsides of two
    inline constexpr float WELL_KEEPOUT = 32.0f;            // a well's own outside
    inline constexpr float ENEMY_CORE_KEEPOUT = 150.0f;
    inline constexpr float HEALTH_AT_START = 0.1f;          // a building going up grows from this
    inline constexpr uint8 QUEUE_CAP = 5;
    inline constexpr uint8 NO_TECH = 0xFF;
}

#endif
