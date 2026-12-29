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
        SOLDIER_PEON,                                           // no soldier: it digs for gold
        SOLDIER_CHAMPION, SOLDIER_HUNTMASTER, SOLDIER_ARCHMAGE, SOLDIER_HIGH_PRIEST,    // one of each building, for its add-on
        SOLDIER_BOMBARDIER,                                     // of the Goblin Workshop, against buildings
        SOLDIERS_END
    };

    inline constexpr uint8 KIND_PEON = TRT_WAR_KINDS;

    inline constexpr uint32 ELITE_AURA = 95569;
    inline constexpr uint32 SIEGE_AURA = 95570;             // three times the damage to buildings
    inline constexpr float SIEGE_DAMAGE = 3.0f;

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
        bool Elite = false;     // only from a building with the add-on for it
        uint32 Aura = 0;        // the buff that says what is special about it
    };

    inline constexpr SoldierRow SOLDIERS[SOLDIERS_END] =
    {
        { "Melee fighter",  "INV_Sword_27",             TRT_WAR_MELEE,  0,              60, 10000, 95520, "Fights up close." },
        { "Ranged fighter", "Ability_Marksmanship",     TRT_WAR_RANGED, 0,              60, 10000, 95521, "Fights from range." },
        { "Healer",         "Spell_Holy_FlashHeal",     TRT_WAR_HEALER, 0,              60, 10000, 95522, "Keeps the others alive. Send it with company." },
        { "Warrior",        "INV_Sword_27",             TRT_WAR_MELEE,  CLASS_WARRIOR,  60, 30000, 95533, "Tough, and holds the front. Strong against rogues and hunters." },
        { "Paladin",        "Ability_ThunderBolt",      TRT_WAR_MELEE,  CLASS_PALADIN,  70, 30000, 95534, "Armoured, and helps its friends with blessings. Strong against rogues and hunters." },
        { "Rogue",          "INV_ThrowingKnife_04",     TRT_WAR_MELEE,  CLASS_ROGUE,    55, 25000, 95535, "Quick and hard to see. Good at killing healers and casters. Strong against casters and healers." },
        { "Hunter",         "INV_Weapon_Bow_07",        TRT_WAR_RANGED, CLASS_HUNTER,   65, 30000, 95536, "Shoots from far off, and brings a beast. Strong against casters and healers." },
        { "Mage",           "INV_Staff_13",             TRT_WAR_RANGED, CLASS_MAGE,     75, 35000, 95537, "Heavy spells from range, and slows whoever comes near. Strong against warriors and paladins." },
        { "Warlock",        "Spell_Nature_Drowsy",      TRT_WAR_RANGED, CLASS_WARLOCK,  75, 35000, 95538, "Curses, fear, and a demon at its side. Strong against warriors and paladins." },
        { "Priest",         "INV_Staff_30",             TRT_WAR_HEALER, CLASS_PRIEST,   75, 35000, 95539, "The strongest healing. Send it with company." },
        { "Shaman",         "Spell_Nature_BloodLust",   TRT_WAR_HEALER, CLASS_SHAMAN,   75, 35000, 95540, "Heals several at once, and its totems help all around." },
        { "Druid",          "Ability_Druid_Maul",       TRT_WAR_HEALER, CLASS_DRUID,    70, 35000, 95541, "Heals on the move, and is hard to catch." },
        { "Peon",           "INV_Pick_02",              KIND_PEON,      0,              50, 12000, 95542, "Carries gold from the mine to this Core. Up to eight can work at one mine." },
        { "Champion",       "Ability_Warrior_BattleShout", TRT_WAR_MELEE,  CLASS_WARRIOR, 160, 45000, 95543, "An elite warrior: twice the health, and hits 60% harder. Strong against rogues and hunters.", true, ELITE_AURA },
        { "Huntmaster",     "Ability_Hunter_MasterMarksman", TRT_WAR_RANGED, CLASS_HUNTER, 160, 45000, 95544, "An elite hunter: twice the health, and shoots 60% harder. Strong against casters and healers.", true, ELITE_AURA },
        { "Archmage",       "Spell_Fire_Incinerate",    TRT_WAR_RANGED, CLASS_MAGE,    180, 50000, 95545, "An elite mage: twice the health, and spells 60% stronger. Strong against warriors and paladins.", true, ELITE_AURA },
        { "High Priest",    "Spell_Holy_InnerFire",     TRT_WAR_HEALER, CLASS_PRIEST,  180, 50000, 95546, "An elite priest: twice the health, and heals 60% more.", true, ELITE_AURA },
        { "Bombardier",     "INV_Misc_Bomb_05",         TRT_WAR_RANGED, CLASS_HUNTER,  120, 40000, 95547, "Loaded with goblin explosives: deals three times the damage to buildings and Cores. Send it with company.", false, SIEGE_AURA },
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
        { "Core", "INV_Misc_Head_ClockworkGnome_01", 'K', RULES_TECH, 1, 400, 60000, 7, { 900120, 900121 }, { 95510, 95511 }, 0,
            120.0f, 12.0f, 16.0f, 0.0f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_PEON) },
            "Built beside a free gold mine. Your peons bring it the gold, and you train more in it. Your side loses with its last finished Core." },
        { "Goblin Workshop", "INV_Misc_Gear_01", 'W', RULES_FIRST, 1, 200, 40000, 4, { 900116, 900116 }, { 90216, 90216 }, 900001,
            30.0f, 28.0f, 42.0f, 2.0f, 4.0f, 0.0f, { TrainsBit(SOLDIER_MELEE) | TrainsBit(SOLDIER_RANGED) | TrainsBit(SOLDIER_HEALER), 0 },
            "Your soldiers are hired here." },
        { "Guard Cannon", "Ability_Vehicle_SiegeEngineCannon", 'C', RULES_BOTH, 1, 150, 15000, 8, { 900122, 900122 }, { 0, 0 }, 0,
            10.0f, 5.0f, 8.0f, 0.0f, 2.5f, 120.0f, { 0, 0 },
            "Built right in front of you. It fires on enemies who come near. It must stand near something your side holds." },
        { "Barracks", "INV_Shield_06", 'B', RULES_TECH, 1, 150, 30000, 4, { 900130, 900131 }, { 95500, 95501 }, 900010,
            18.0f, 26.0f, 27.0f, 7.7f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_WARRIOR) | TrainsBit(SOLDIER_PALADIN) | TrainsBit(SOLDIER_CHAMPION) },
            "Trains warriors and paladins: the front of your army." },
        { "Lodge", "INV_Weapon_Bow_05", 'L', RULES_TECH, 1, 150, 30000, 4, { 900132, 900133 }, { 95502, 95503 }, 900011,
            15.0f, 19.0f, 22.0f, 1.8f, 3.0f, 0.0f, { 0, TrainsBit(SOLDIER_ROGUE) | TrainsBit(SOLDIER_HUNTER) | TrainsBit(SOLDIER_HUNTMASTER) },
            "Trains rogues and hunters: quick, and good at raiding the enemy's peons." },
        { "Sanctum", "INV_Misc_Book_06", 'S', RULES_TECH, 2, 200, 40000, 4, { 900134, 900135 }, { 95504, 95505 }, 900012,
            15.0f, 27.0f, 30.0f, 0.7f, 3.0f, 0.0f, { 0, TrainsBit(SOLDIER_MAGE) | TrainsBit(SOLDIER_WARLOCK) | TrainsBit(SOLDIER_ARCHMAGE) },
            "Trains mages and warlocks: the heaviest damage from range." },
        { "Temple", "Spell_Holy_HealingAura", 'T', RULES_TECH, 2, 200, 40000, 4, { 900136, 900137 }, { 95506, 95507 }, 900013,
            15.0f, 20.0f, 22.0f, 2.4f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_PRIEST) | TrainsBit(SOLDIER_SHAMAN) | TrainsBit(SOLDIER_DRUID) | TrainsBit(SOLDIER_HIGH_PRIEST) },
            "Trains priests, shamans and druids, who keep your army alive." },
        { "Forge", "Trade_BlackSmithing", 'F', RULES_TECH, 1, 150, 30000, 1, { 900138, 900139 }, { 95508, 95509 }, 900014,
            15.0f, 20.0f, 22.0f, 2.4f, 4.0f, 0.0f, { 0, 0 },
            "Makes your whole army stronger: sharper weapons and thicker armour, three steps of each." },
        { "Goblin Workshop", "INV_Misc_Gear_01", 'W', RULES_TECH, 2, 200, 40000, 4, { 900164, 900164 }, { 95512, 95512 }, 900001,
            15.0f, 28.0f, 42.0f, 2.0f, 4.0f, 0.0f, { 0, TrainsBit(SOLDIER_BOMBARDIER) },
            "Trains bombardiers, whose explosives bring down buildings and Cores." },
    };

    enum Tech : uint8
    {
        TECH_CORE_2 = 0, TECH_CORE_3,
        TECH_ARMS_1, TECH_ARMS_2, TECH_ARMS_3,
        TECH_ARMOUR_1, TECH_ARMOUR_2, TECH_ARMOUR_3,
        TECHS_END
    };
    inline constexpr uint8 NO_TECH = 0xFF;

    struct TechRow
    {
        char const* Name;
        char const* Icon;
        TanarisWarBuilding At;      // where it is worked on, which does nothing else meanwhile
        uint8 Tier;                 // what the Core must have reached
        uint8 After;                // the tech it follows, or NO_TECH: the console shows the next of a row
        uint32 Cost;
        uint32 Ms;
        uint32 Aura;                // on every soldier and commander of the side from then on, in place of the one before; 0: none
        char const* About;
    };

    // Techs of a side, each once a match.
    inline constexpr TechRow TECHS[TECHS_END] =
    {
        { "Second tier", "INV_Misc_Gem_Sapphire_02", BUILDING_CORE, 1, NO_TECH, 300, 60000, 0, "Your Cores grow stronger, and your side may build a Sanctum and a Temple." },
        { "Third tier",  "INV_Misc_Gem_Diamond_02",  BUILDING_CORE, 2, TECH_CORE_2, 450, 75000, 0, "Your Cores grow stronger again, and the Forge can take its last steps." },
        { "Sharp Weapons",    "INV_Sword_39",   BUILDING_FORGE, 1, NO_TECH,       150, 45000, 95560, "Your whole army deals 10% more damage and heals 10% more." },
        { "Sharper Weapons",  "INV_Sword_61",   BUILDING_FORGE, 2, TECH_ARMS_1,   250, 60000, 95561, "Your whole army deals 20% more damage and heals 20% more." },
        { "Sharpest Weapons", "INV_Sword_62",   BUILDING_FORGE, 3, TECH_ARMS_2,   350, 75000, 95562, "Your whole army deals 30% more damage and heals 30% more." },
        { "Thick Armour",     "INV_Shield_05",  BUILDING_FORGE, 1, NO_TECH,       150, 45000, 95563, "Your whole army takes 8% less damage." },
        { "Thicker Armour",   "INV_Shield_09",  BUILDING_FORGE, 2, TECH_ARMOUR_1, 250, 60000, 95564, "Your whole army takes 15% less damage." },
        { "Thickest Armour",  "INV_Shield_10",  BUILDING_FORGE, 3, TECH_ARMOUR_2, 350, 75000, 95565, "Your whole army takes 22% less damage." },
    };

    inline constexpr uint32 CORE_VEHICLE = 1014;            // Vehicle.dbc: one seat, and the bar of whoever sits in it
    // A dozen soldiers left alone with a Core bring it down in about a minute (at 25 it was 40 to 45 seconds).
    // Without the tech tree it is the row's.
    inline constexpr float CORE_HEALTH_TECH = 34.0f;
    // A building that trains soldiers takes one of these, for good. While it is
    // being fitted nothing is trained there.
    enum AddOn : uint8 { ADDON_NONE = 0, ADDON_YARD, ADDON_ELITE, ADDONS_END };

    struct AddOnRow
    {
        char const* Name;
        char const* Icon;
        uint8 TierAbove;            // what the Core must have reached, above what the building itself needs
        uint32 Cost;
        uint32 Ms;
        char const* About;
    };

    inline constexpr AddOnRow ADDONS[ADDONS_END] =
    {
        { "", "", 0, 0, 0, "" },
        { "Second Yard", "INV_Misc_GroupNeedMore", 0, 150, 30000, "This building trains two at once." },
        { "Hall of Heroes", "INV_Crown_02", 1, 200, 40000, "This building can train its elite: one soldier worth two." },
    };

    // Who is strong against whom. Each soldier wears the buff that says so, and
    // the damage follows the buff (rts_building.cpp).
    struct CounterRow
    {
        uint32 Classes;             // CLASSMASK of those who have it
        uint32 Against;             // and of those it works on
        uint32 Aura;
    };

    inline constexpr uint32 ClassBit(uint8 playerClass) { return uint32(1) << (playerClass - 1); }
    inline constexpr CounterRow COUNTERS[] =
    {
        { ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_PALADIN), ClassBit(CLASS_ROGUE) | ClassBit(CLASS_HUNTER), 95566 },
        { ClassBit(CLASS_ROGUE) | ClassBit(CLASS_HUNTER), ClassBit(CLASS_MAGE) | ClassBit(CLASS_WARLOCK) | ClassBit(CLASS_PRIEST) |
            ClassBit(CLASS_SHAMAN) | ClassBit(CLASS_DRUID), 95567 },
        { ClassBit(CLASS_MAGE) | ClassBit(CLASS_WARLOCK), ClassBit(CLASS_WARRIOR) | ClassBit(CLASS_PALADIN), 95568 },
    };
    inline constexpr float COUNTER_DAMAGE = 1.25f;

    inline constexpr float CORE_HEALTH_PER_TIER = 0.35f;
    inline constexpr float CORE_SIZE_PER_TIER = 0.2f;
    inline constexpr float BUILDING_GAP = 4.0f;             // between the outsides of two
    inline constexpr float WELL_KEEPOUT = 32.0f;            // a well's own outside
    inline constexpr float ENEMY_CORE_KEEPOUT = 150.0f;
    inline constexpr float HEALTH_AT_START = 0.1f;          // a building going up grows from this

    // Gold: about half a piece a second for each peon beside its Core.
    inline constexpr uint32 PEON_ENTRY[2] = { 900160, 900161 };
    inline constexpr uint32 MINE_ENTRY = 900040;
    // A big army is paid out of what comes in: above that share of the most
    // soldiers one can have, only so much of the gold is kept.
    struct UpkeepRow { uint32 Army; uint8 Keeps; };
    inline constexpr UpkeepRow UPKEEP[] = { { 80, 70 }, { 50, 85 } };
    inline constexpr float HOME_MINE_GOLD = 3000.0f;
    inline constexpr float MINE_GOLD = 2500.0f;
    inline constexpr float CORE_LASTS = 800.0f;         // a mine with less gold than this calls for the next
    inline constexpr uint8 PEONS_A_MINE = 8;
    inline constexpr uint8 PEONS_AT_START = 5;
    inline constexpr float PEON_LOAD = 8.0f;
    inline constexpr uint32 PEON_DIG_MS = 5000;
    inline constexpr float MINE_RADIUS = 10.0f;             // its outside, where the peons dig
    inline constexpr float CORE_DROP = 7.0f;                // from a Core's middle, where they put it down
    inline constexpr float CORE_REACH = 40.0f;              // a Core this near a mine works it

    inline constexpr uint8 QUEUE_CAP = 5;
}

#endif
