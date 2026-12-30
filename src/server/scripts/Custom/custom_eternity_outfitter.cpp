// Eternity only. Bram offers level 60 PvP presets and enchanted gear.
#include "ScriptMgr.h"
#include "Bag.h"
#include "Creature.h"
#include "DBCStores.h"
#include "EternityClassRules.h"
#include "EternityPvpBuilds.h"
#include "Item.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TournamentMode.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
// Forever spell IDs. Resolve the actual permanent enchant from the realm DBC.
struct Enchants
{
    uint32 Arcanum;
    uint32 Neck;
    uint32 Wrists;
    uint32 Hands;
    uint32 Cloak;
    uint32 OneHand;
    uint32 TwoHand;
};

constexpr Enchants Strength = { 15397, 1249019, 20010, 1248640, 1219587, 20034, 20034 };
constexpr Enchants Defense  = { 15389, 1249019, 20011, 1248640, 20014, 20034, 20034 };
constexpr Enchants Agility  = { 15402, 1249059, 1248599, 25080, 1219587, 23800, 27837 };
constexpr Enchants Healing  = { 22844, 1249058, 23802, 25079, 20014, 22750, 1248636 };
constexpr Enchants Arcane   = { 22844, 1249057, 1220624, 1213626, 20014, 22749, 1248607 };
constexpr Enchants Fire     = { 22844, 1249057, 1220624, 25078, 20014, 22749, 1248607 };
constexpr Enchants Frost    = { 22844, 1249057, 1220624, 25074, 20014, 22749, 1248607 };
constexpr Enchants Shadow   = { 22844, 1249057, 1220624, 25073, 20014, 22749, 1248607 };
constexpr Enchants Nature   = { 22844, 1249057, 1220624, 1248645, 20014, 22749, 1248607 };

using Outfit = std::array<uint32, EQUIPMENT_SLOT_END>;

struct FactionOutfits
{
    Outfit Alliance;
    Outfit Horde;
};

// Scoring references for bram_gear.py, in EquipmentSlots order. Zero ranged means
// preserve that slot. Zero off-hand clears it for a two-handed weapon.
// Head, neck, shoulders, 0, chest, waist, legs, feet, wrists, hands, rings (2),
// insignia, trinket, back, main hand, off hand, ranged/relic, 0.

// Rank rewards and battleground rewards only. See the source checks in check_outfitter.py.
constexpr FactionOutfits HonorArmsWarrior = {
    { 272787, 19097, 272789, 0, 272786, 272791, 272788, 272792, 272790, 272793, 19325, 19514, 274445, 20071, 20073, 272851, 0, 272841, 0 },
    { 272507, 19095, 272509, 0, 272506, 272791, 272508, 272510, 272790, 272513, 19325, 19510, 274444, 20072, 20068, 272604, 0, 272594, 0 }
};
constexpr FactionOutfits HonorFuryWarrior = {
    { 272787, 19097, 272789, 0, 272786, 272791, 272788, 272792, 272790, 272793, 19325, 19514, 274445, 20071, 20073, 272847, 272859, 272841, 0 },
    { 272507, 19095, 272509, 0, 272506, 272791, 272508, 272510, 272790, 272513, 19325, 19510, 274444, 20072, 20068, 272600, 272684, 272594, 0 }
};
constexpr FactionOutfits HonorProtectionWarrior = {
    { 272787, 19097, 272789, 0, 272786, 272791, 272788, 272792, 272790, 272793, 19325, 19514, 274445, 20071, 272589, 272847, 272838, 272841, 0 },
    { 272507, 19095, 272509, 0, 272506, 272791, 272508, 272510, 272790, 272513, 19325, 19510, 274444, 20072, 272589, 272600, 272591, 272594, 0 }
};
constexpr FactionOutfits HonorHolyPaladin = {
    { 273332, 19098, 273334, 0, 273331, 273328, 273333, 273330, 273327, 273329, 19522, 271913, 274445, 20071, 19530, 272857, 278468, 0, 0 },
    { 274253, 19096, 274255, 0, 274252, 273328, 274254, 274251, 273327, 274250, 19518, 272068, 274444, 20072, 19526, 272681, 278469, 0, 0 }
};
constexpr FactionOutfits HonorProtectionPaladin = {
    { 272783, 19097, 272785, 0, 272782, 272779, 272784, 272781, 272778, 272780, 19325, 19514, 274445, 20071, 272589, 272857, 272838, 0, 0 },
    { 274239, 19095, 274241, 0, 274238, 272779, 274240, 274237, 272778, 274236, 19325, 19510, 274444, 20072, 272589, 272681, 272591, 0, 0 }
};
constexpr FactionOutfits HonorRetributionPaladin = {
    { 272783, 19097, 272785, 0, 272782, 272779, 272784, 272781, 272778, 272780, 19325, 19514, 274445, 20071, 20073, 272848, 0, 0, 0 },
    { 274239, 19095, 274241, 0, 274238, 272779, 274240, 274237, 272778, 274236, 19325, 19510, 274444, 20072, 20068, 272601, 0, 0, 0 }
};
constexpr FactionOutfits HonorHunter = {
    { 272774, 19097, 272777, 0, 272775, 272773, 272776, 272771, 272770, 272772, 19325, 19514, 274445, 20071, 20073, 272840, 0, 272842, 0 },
    { 272531, 19095, 272533, 0, 272530, 272773, 272532, 272534, 272770, 272536, 19325, 19510, 274444, 20072, 20068, 272593, 0, 272595, 0 }
};
constexpr FactionOutfits HonorRogue = {
    { 272764, 19097, 272766, 0, 272762, 272767, 272765, 272755, 272769, 272763, 19325, 19514, 274445, 20071, 20073, 272843, 19546, 272841, 0 },
    { 272526, 19095, 272527, 0, 272528, 272767, 272529, 272523, 272769, 272525, 19325, 19510, 274444, 20072, 20068, 272596, 19542, 272594, 0 }
};
constexpr FactionOutfits HonorHealingPriest = {
    { 273421, 19098, 273423, 0, 273424, 273428, 273422, 273426, 273425, 273427, 19522, 271913, 274445, 20071, 19530, 272857, 278157, 19108, 0 },
    { 273434, 19096, 273433, 0, 273435, 273428, 273436, 273429, 273425, 273431, 19518, 272068, 274444, 20072, 19526, 272681, 272686, 19108, 0 }
};
constexpr FactionOutfits HonorShadowPriest = {
    { 272818, 19098, 272820, 0, 272821, 272825, 272819, 272823, 272822, 272824, 19522, 271913, 274445, 20071, 19086, 272856, 278158, 19108, 0 },
    { 272575, 19096, 272574, 0, 272576, 272825, 272577, 272570, 272822, 272572, 19518, 272068, 274444, 20072, 19085, 272683, 272685, 19108, 0 }
};
constexpr FactionOutfits HonorElementalShaman = {
    { 274203, 19098, 274205, 0, 274202, 274200, 274204, 274198, 274201, 274199, 19522, 271913, 274445, 20071, 19086, 272856, 278468, 0, 0 },
    { 273341, 19096, 273343, 0, 273340, 274200, 273342, 273336, 274201, 273337, 19518, 272068, 274444, 20072, 19085, 272683, 278469, 0, 0 }
};
constexpr FactionOutfits HonorEnhancementShaman = {
    { 274188, 19097, 274190, 0, 274187, 274185, 274189, 274183, 274186, 274184, 19325, 19514, 274445, 20071, 20073, 272840, 0, 0, 0 },
    { 272543, 19095, 272545, 0, 272542, 274185, 272544, 272538, 274186, 272539, 19325, 19510, 274444, 20072, 20068, 272593, 0, 0, 0 }
};
constexpr FactionOutfits HonorRestorationShaman = {
    { 274211, 19098, 274213, 0, 274210, 274208, 274212, 274206, 274209, 274207, 19522, 271913, 274445, 20071, 19530, 272857, 278468, 0, 0 },
    { 273349, 19096, 273351, 0, 273348, 274208, 273350, 273344, 274209, 273345, 19518, 272068, 274444, 20072, 19526, 272681, 278469, 0, 0 }
};
constexpr FactionOutfits HonorMage = {
    { 272750, 19098, 272753, 0, 272752, 272748, 272751, 272746, 272747, 272749, 19522, 271913, 274445, 20071, 19086, 272856, 278158, 19108, 0 },
    { 272498, 19096, 272501, 0, 272500, 272748, 272499, 272504, 272747, 272505, 19518, 272068, 274444, 20072, 19085, 272683, 272685, 19108, 0 }
};
constexpr FactionOutfits HonorWarlock = {
    { 272802, 19098, 272804, 0, 272805, 272809, 272803, 272807, 272806, 272808, 19522, 271913, 274445, 20071, 19086, 272856, 278158, 19108, 0 },
    { 272559, 19096, 272558, 0, 272560, 272809, 272561, 272554, 272806, 272556, 19518, 272068, 274444, 20072, 19085, 272683, 272685, 19108, 0 }
};
constexpr FactionOutfits HonorBalanceDruid = {
    { 273394, 19098, 273392, 0, 273395, 273390, 273393, 273396, 273389, 273391, 19522, 271913, 274445, 20071, 19086, 272850, 0, 0, 0 },
    { 273406, 19096, 273407, 0, 273405, 273390, 273408, 273410, 273389, 273411, 19518, 272068, 274444, 20072, 19085, 272603, 0, 0, 0 }
};
constexpr FactionOutfits HonorFeralDruid = {
    { 272760, 19097, 272758, 0, 272761, 272756, 272759, 272768, 272754, 272757, 19325, 19514, 274445, 20071, 20073, 272848, 0, 0, 0 },
    { 272515, 19095, 272516, 0, 272514, 272756, 272517, 272519, 272754, 272520, 19325, 19510, 274444, 20072, 20068, 272601, 0, 0, 0 }
};
constexpr FactionOutfits HonorRestorationDruid = {
    { 273402, 19098, 273400, 0, 273403, 273398, 273401, 273404, 273397, 273399, 19522, 271913, 274445, 20071, 19530, 272857, 278157, 0, 0 },
    { 273414, 19096, 273415, 0, 273413, 273398, 273416, 273418, 273397, 273419, 19518, 272068, 274444, 20072, 19526, 272681, 272686, 0, 0 }
};

struct Profile
{
    uint8 Class;
    uint8 Tree;
    char const* Name;
    Enchants const& Enchant;
    FactionOutfits const& Honor;
    Outfit Alliance;
    Outfit Horde;
};

// Wowcalc Forever PvP BiS, 2026-12-29. See outfitter.md for coverage and substitutions.
constexpr Profile Profiles[] =
{
    { CLASS_WARRIOR, 0, "Arms", Strength, HonorArmsWarrior,
        { 272787, 278271, 20057, 0, 272786, 279497, 272788, 273947, 272790, 278390, 271908, 13373, 274445, 280065, 278412, 272851, 0, 272841, 0 },
        { 272507, 19095, 20212, 0, 272506, 279497, 272508, 273947, 272790, 278390, 278311, 275981, 274444, 280065, 278412, 272604, 0, 272594, 0 } },
    { CLASS_WARRIOR, 1, "Fury", Strength, HonorFuryWarrior,
        { 272787, 278271, 278297, 0, 272786, 278303, 272788, 273947, 272790, 271940, 271908, 13373, 274445, 280065, 278412, 272843, 272845, 272841, 0 },
        { 272507, 19095, 278297, 0, 272506, 278303, 272508, 273947, 272790, 272095, 278311, 19325, 274444, 280065, 278412, 272596, 272598, 272594, 0 } },
    { CLASS_WARRIOR, 2, "Protection", Defense, HonorProtectionWarrior,
        { 272787, 278323, 272789, 0, 272786, 278513, 272788, 272792, 278445, 272793, 278269, 275984, 274445, 278208, 278550, 278555, 278992, 278260, 0 },
        { 272507, 278323, 272509, 0, 272506, 278513, 272508, 272510, 278445, 272513, 278269, 275984, 274444, 278208, 278550, 278555, 278992, 278260, 0 } },
    { CLASS_PALADIN, 0, "Holy", Healing, HonorHolyPaladin,
        { 273332, 271917, 272957, 0, 273331, 278295, 273333, 273330, 273327, 271945, 271913, 275984, 274445, 18472, 271907, 272857, 278157, 272436, 0 },
        { 274253, 19096, 272958, 0, 274252, 278295, 274254, 274251, 273327, 272097, 272068, 275984, 274444, 18472, 272063, 272681, 272686, 272436, 0 } },
    { CLASS_PALADIN, 1, "Protection", Defense, HonorProtectionPaladin,
        { 272783, 278538, 272785, 0, 272782, 278240, 272784, 272781, 278507, 272780, 278269, 275984, 274445, 278208, 278550, 272857, 278658, 272434, 0 },
        { 274239, 278538, 274241, 0, 274238, 278240, 274240, 274237, 278507, 274236, 278269, 275984, 274444, 278208, 278550, 272681, 278658, 272434, 0 } },
    { CLASS_PALADIN, 2, "Retribution", Strength, HonorRetributionPaladin,
        { 272783, 278980, 272785, 0, 272782, 272779, 272784, 272781, 272778, 272780, 278311, 280212, 274445, 280065, 18204, 278478, 0, 272435, 0 },
        { 274239, 278980, 274241, 0, 274238, 272779, 274240, 274237, 272778, 274236, 278311, 280212, 274444, 280065, 18204, 278478, 0, 272435, 0 } },
    { CLASS_HUNTER, 0, "Beast Mastery", Agility, HonorHunter,
        { 272774, 271917, 271955, 0, 272775, 22207, 272776, 272771, 272770, 279257, 271908, 13373, 274445, 280065, 20073, 278669, 0, 272842, 0 },
        { 272531, 19095, 272105, 0, 272530, 22207, 272532, 272534, 272770, 279257, 275981, 278426, 274444, 280065, 20068, 278669, 0, 272595, 0 } },
    { CLASS_HUNTER, 1, "Marksmanship", Agility, HonorHunter,
        { 272774, 271917, 271955, 0, 272775, 22207, 272776, 272771, 272770, 279257, 271908, 13373, 274445, 280065, 278215, 278669, 0, 272842, 0 },
        { 272531, 19095, 272105, 0, 272530, 22207, 272532, 272534, 272770, 279257, 278426, 275981, 274444, 280065, 278215, 278669, 0, 272595, 0 } },
    { CLASS_HUNTER, 2, "Survival", Agility, HonorHunter,
        { 272774, 271917, 271955, 0, 272775, 272773, 272776, 272771, 272770, 271948, 271908, 13373, 274445, 280065, 20073, 278669, 0, 272842, 0 },
        { 272531, 19095, 272105, 0, 272530, 272773, 272532, 272534, 272770, 272099, 275981, 278426, 274444, 280065, 20068, 278669, 0, 272595, 0 } },
    { CLASS_ROGUE, 0, "Assassination", Agility, HonorRogue,
        { 272764, 278271, 20059, 0, 272762, 20045, 272765, 278930, 272769, 271948, 271908, 13373, 274445, 280065, 20073, 272843, 278461, 272841, 0 },
        { 272526, 19095, 20194, 0, 272528, 20190, 272529, 278930, 272769, 272099, 275981, 275976, 274444, 280065, 20068, 272596, 278461, 272594, 0 } },
    { CLASS_ROGUE, 1, "Combat", Agility, HonorRogue,
        { 272764, 278271, 20059, 0, 272762, 20045, 272765, 278930, 272769, 271948, 271908, 13373, 274445, 280065, 20073, 272843, 272845, 272841, 0 },
        { 272526, 19095, 20194, 0, 272528, 20190, 272529, 278930, 272769, 272099, 275981, 275976, 274444, 280065, 20068, 272596, 272598, 272594, 0 } },
    { CLASS_ROGUE, 2, "Subtlety", Agility, HonorRogue,
        { 272764, 278271, 20059, 0, 272762, 20045, 272765, 278930, 272769, 271948, 271908, 13373, 274445, 280065, 20073, 272843, 272845, 272841, 0 },
        { 272526, 19095, 20194, 0, 272528, 20190, 272529, 278930, 272769, 272099, 275981, 275976, 274444, 280065, 20068, 272596, 272598, 272594, 0 } },
    { CLASS_PRIEST, 0, "Discipline", Healing, HonorHealingPriest,
        { 273421, 271917, 271953, 0, 273424, 273428, 273422, 273426, 273425, 271945, 271913, 275984, 274445, 280074, 271907, 278664, 0, 278226, 0 },
        { 273434, 19096, 272103, 0, 273435, 273428, 273436, 273429, 273425, 272097, 278519, 280213, 274444, 280074, 272063, 272683, 278405, 278226, 0 } },
    { CLASS_PRIEST, 1, "Holy", Healing, HonorHealingPriest,
        { 273421, 271917, 271953, 0, 273424, 273428, 273422, 273426, 273425, 271945, 271913, 275984, 274445, 280074, 271907, 271928, 278157, 278226, 0 },
        { 273434, 19096, 272103, 0, 273435, 273428, 273436, 273429, 273425, 272097, 272068, 275984, 274444, 280074, 272063, 272083, 272686, 278226, 0 } },
    { CLASS_PRIEST, 2, "Shadow", Shadow, HonorShadowPriest,
        { 273421, 271917, 271953, 0, 273424, 273428, 273422, 273426, 273425, 271945, 271913, 275984, 274445, 17064, 271907, 271928, 278157, 278226, 0 },
        { 273434, 19096, 272103, 0, 273435, 273428, 273436, 273429, 273425, 272097, 272068, 275984, 274444, 17064, 272063, 272083, 272686, 278226, 0 } },
    { CLASS_SHAMAN, 0, "Elemental", Nature, HonorElementalShaman,
        { 274203, 271917, 272957, 0, 274202, 18405, 274204, 274198, 274201, 274199, 275982, 275977, 274445, 12930, 17078, 279260, 0, 23199, 0 },
        { 273341, 272072, 272958, 0, 273340, 18405, 273342, 273336, 274201, 273337, 275982, 275977, 274444, 12930, 19085, 20214, 19315, 23199, 0 } },
    { CLASS_SHAMAN, 1, "Enhancement", Strength, HonorEnhancementShaman,
        { 274188, 271917, 20060, 0, 274187, 279497, 274189, 274183, 274186, 278390, 271908, 13373, 274445, 280065, 278215, 272843, 272845, 22395, 0 },
        { 272543, 19095, 20175, 0, 272542, 279497, 272544, 272538, 274186, 278390, 278311, 275981, 274444, 280065, 278215, 272596, 272598, 22395, 0 } },
    { CLASS_SHAMAN, 2, "Restoration", Healing, HonorRestorationShaman,
        { 274211, 271917, 272957, 0, 274210, 278295, 274212, 274206, 274209, 271945, 271913, 275984, 274445, 280074, 271907, 271928, 278157, 272431, 0 },
        { 273349, 19096, 272958, 0, 273348, 278295, 273350, 273344, 274209, 272097, 272068, 275984, 274444, 280074, 272063, 272083, 272686, 272431, 0 } },
    { CLASS_MAGE, 0, "Arcane", Arcane, HonorMage,
        { 272750, 271917, 271953, 0, 272752, 272748, 272751, 272746, 272747, 271945, 271913, 275984, 274445, 12930, 271907, 278664, 0, 278226, 0 },
        { 272498, 19096, 272103, 0, 272500, 272748, 272499, 272504, 272747, 272097, 272068, 275984, 274444, 12930, 272063, 272083, 272686, 278226, 0 } },
    { CLASS_MAGE, 1, "Fire", Fire, HonorMage,
        { 272750, 271917, 271953, 0, 272752, 272748, 272751, 272746, 272747, 271945, 271913, 275984, 274445, 12930, 271907, 278664, 0, 278226, 0 },
        { 272498, 19096, 272103, 0, 272500, 272748, 272499, 272504, 272747, 272097, 272068, 275984, 274444, 12930, 272063, 272083, 272686, 278226, 0 } },
    { CLASS_MAGE, 2, "Frost", Frost, HonorMage,
        { 272750, 271917, 271953, 0, 272752, 272748, 272751, 272746, 272747, 271945, 271913, 275984, 274445, 12930, 17078, 278664, 0, 278226, 0 },
        { 272498, 19096, 272103, 0, 272500, 272748, 272499, 272504, 272747, 272097, 272068, 275984, 274444, 12930, 17078, 272683, 272685, 278226, 0 } },
    { CLASS_WARLOCK, 0, "Affliction", Shadow, HonorWarlock,
        { 272802, 271917, 271953, 0, 272805, 272809, 272803, 272807, 272806, 271945, 271913, 275984, 274445, 12930, 17078, 271928, 278158, 278226, 0 },
        { 272559, 278546, 272103, 0, 272560, 272809, 272561, 272554, 272806, 272097, 272068, 275984, 274444, 12930, 17078, 272083, 17067, 278226, 0 } },
    { CLASS_WARLOCK, 1, "Demonology", Shadow, HonorWarlock,
        { 272802, 271917, 271953, 0, 272805, 272809, 272803, 272807, 272806, 271945, 271913, 275984, 274445, 12930, 17078, 278664, 0, 278226, 0 },
        { 272559, 278546, 272103, 0, 272560, 272809, 272561, 272554, 272806, 272097, 17045, 278519, 274444, 12930, 17078, 272683, 272685, 278226, 0 } },
    { CLASS_WARLOCK, 2, "Destruction", Fire, HonorWarlock,
        { 272802, 271917, 271953, 0, 272805, 272809, 272803, 272807, 272806, 271945, 271913, 275984, 274445, 12930, 17078, 278664, 0, 278226, 0 },
        { 272559, 278546, 272103, 0, 272560, 272809, 272561, 272554, 272806, 272097, 17045, 280213, 274444, 12930, 17078, 272683, 272685, 278226, 0 } },
    { CLASS_DRUID, 0, "Balance", Arcane, HonorBalanceDruid,
        { 273394, 271917, 271953, 0, 273395, 18504, 273393, 273396, 273389, 271945, 271913, 275984, 274445, 12930, 17078, 272858, 0, 278460, 0 },
        { 273406, 19096, 272103, 0, 273405, 18504, 273408, 273410, 273389, 272097, 272068, 275984, 274444, 12930, 17078, 272682, 0, 278460, 0 } },
    { CLASS_DRUID, 1, "Feral", Agility, HonorFeralDruid,
        { 272760, 18205, 272758, 0, 272761, 272756, 272759, 272768, 272754, 272757, 278311, 275981, 274445, 280065, 18204, 278477, 0, 278969, 0 },
        { 272515, 18205, 272516, 0, 272514, 272756, 272517, 272519, 272754, 272520, 278311, 275981, 274444, 280065, 18204, 278477, 0, 278969, 0 } },
    { CLASS_DRUID, 2, "Restoration", Healing, HonorRestorationDruid,
        { 273402, 271917, 271953, 0, 273403, 273398, 273401, 273404, 273397, 271945, 271913, 275984, 274445, 17064, 271907, 271928, 278157, 272429, 0 },
        { 273414, 19096, 272103, 0, 273413, 273398, 273416, 273418, 273397, 272097, 272068, 275984, 274444, 17064, 272063, 272083, 272686, 272429, 0 } },
};

using PlayerBuild = EternityRules::Pvp::TalentBuild;
#include "BramBuilds.inc"

using TalentRanks = std::map<uint32, uint8>;

struct TalentAllocation
{
    std::array<uint32, 3> Points = {};
    TalentRanks Ranks;
};

struct TalentPlan : TalentAllocation
{
    uint32 Signature = 0;
    std::vector<uint32> Spells;
};

// Replay the cumulative steps against this realm's DBCs before offering a
// reset. The capstone can occur anywhere in the tab-ordered allocation.
bool PlanTalents(Profile const& profile, TalentPlan& plan)
{
    for (auto const& build : PlayerBuilds)
    {
        if (build.classId != profile.Class || build.tree != profile.Tree)
            continue;

        for (auto const& step : build.steps)
        {
            TalentSpellPos const* pos = GetTalentSpellPos(step.firstRankSpellId);
            TalentEntry const* talent = pos ? sTalentStore.LookupEntry(pos->talent_id) : nullptr;
            TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TabID) : nullptr;
            if (!tab || tab->PetTalentMask || !(tab->ClassMask & (1u << (profile.Class - 1))) ||
                tab->OrderIndex >= plan.Points.size() || talent->SpellRank[0] != step.firstRankSpellId)
                return false;

            uint8& held = plan.Ranks[talent->ID];
            uint32& points = plan.Points[tab->OrderIndex];
            if (step.points <= held || step.points > MAX_TALENT_RANK || points < talent->TierID * MAX_TALENT_RANK ||
                (talent->PrereqTalent && plan.Ranks[talent->PrereqTalent] <= talent->PrereqRank))
                return false;

            for (; held < step.points; ++held, ++points)
            {
                uint32 spell = talent->SpellRank[held];
                TalentSpellPos const* rank = GetTalentSpellPos(spell);
                if (!rank || rank->talent_id != talent->ID || rank->rank != held || !sSpellMgr->GetSpellInfo(spell))
                    return false;
                if (tab->OrderIndex == profile.Tree && talent->TierID == 6 && !plan.Signature)
                    plan.Signature = spell;
                plan.Spells.push_back(spell);
            }
        }
        return plan.Signature && plan.Spells.size() == 51;
    }
    return false;
}

TalentAllocation CurrentTalents(Player const* player)
{
    TalentAllocation current;
    for (TalentEntry const* talent : sTalentStore)
    {
        TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TabID) : nullptr;
        if (!tab || tab->PetTalentMask || !(tab->ClassMask & player->GetClassMask()) || tab->OrderIndex >= current.Points.size())
            continue;

        for (int rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            if (talent->SpellRank[rank] && player->HasTalent(talent->SpellRank[rank], player->GetActiveSpec()))
            {
                current.Ranks.emplace(talent->ID, rank + 1);
                current.Points[tab->OrderIndex] += rank + 1;
                break;
            }
    }
    return current;
}

Profile const* ActiveProfile(Player const* player, TalentAllocation const& current)
{
    auto const& points = current.Points;

    // Same first-tab tie break as the Forever talent selector.
    auto best = std::max_element(points.begin(), points.end());
    if (*best)
        for (Profile const& profile : Profiles)
            if (profile.Class == player->GetClass() && profile.Tree == best - points.begin())
                return &profile;
    return nullptr;
}

bool Trained(Player const* player, uint32 entry)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
    return proto && (!proto->GetSkill() || player->GetSkillValue(proto->GetSkill()));
}

// Insignias, High Warlord weapons and the Alliance cape use the same
// physical item in both modes.
constexpr std::array<uint32, 25> SharedItems = {
    272699,
    272452, 272591, 272592, 272593, 272594, 272595, 272596, 272597, 272598, 272599, 272600, 272601,
    272602, 272603, 272604, 272681,
    272682, 272683, 272684, 272685, 272686, 274444, 274445, 278469
};

// Alliance, Horde. Normalize after training fallbacks and before resolving
// tournament IDs. The scoring references use one side for some identical
// belt, wrist and cloak stats, even for characters of the other faction.
struct RewardPair { uint32 Alliance, Horde; };
constexpr RewardPair HonorPairs[] =
{
    // Insignias and battleground jewelry, trinkets, armor and weapons.
    { 274445, 274444 }, { 272699, 272589 }, { 19086, 19085 }, { 19097, 19095 }, { 19098, 19096 },
    { 19514, 19510 }, { 19522, 19518 }, { 19530, 19526 }, { 19546, 19542 },
    { 20057, 20212 }, { 20059, 20194 }, { 20060, 20175 }, { 20071, 20072 },
    { 20073, 20068 }, { 22672, 22651 }, { 22748, 22673 },
    { 271907, 272063 }, { 271908, 272064 }, { 271913, 272068 }, { 271917, 272072 },
    { 271940, 272095 }, { 271945, 272097 }, { 271948, 272099 }, { 271953, 272103 }, { 271955, 272105 },
    // Rank 14 arsenal, including the different sword speeds, shields and tomes.
    { 272693, 272452 }, { 272838, 272591 }, { 272839, 272592 }, { 272840, 272593 },
    { 272841, 272594 }, { 272842, 272595 }, { 272843, 272596 }, { 272844, 272597 },
    { 272845, 272598 }, { 272846, 272599 }, { 272847, 272600 }, { 272848, 272601 },
    { 272849, 272602 }, { 272850, 272603 }, { 272851, 272604 }, { 272856, 272683 },
    { 272857, 272681 }, { 272858, 272682 }, { 272859, 272684 }, { 278157, 272686 },
    { 278158, 272685 }, { 278468, 278469 },
};

// These Horde counterparts have realm templates and Item.dbc rows but no separate
// tournament copy. Only Bram issues them. Vendor inventories stay unchanged.
constexpr RewardPair RankPairs[] =
{
    { 272747, 272503 }, { 272748, 272502 },
    { 272754, 272518 }, { 272756, 272521 }, { 272767, 272522 }, { 272769, 272524 },
    { 272770, 272535 }, { 272773, 272537 }, { 272778, 274234 }, { 272779, 274235 },
    { 272790, 272511 }, { 272791, 272512 }, { 272806, 272555 }, { 272809, 272557 },
    { 272822, 272571 }, { 272825, 272573 }, { 273327, 274248 }, { 273328, 274249 },
    { 273389, 273409 }, { 273390, 273412 }, { 273397, 273417 }, { 273398, 273420 },
    { 273425, 273430 }, { 273428, 273432 }, { 274185, 272540 }, { 274186, 272541 },
    { 274200, 273338 }, { 274201, 273339 }, { 274208, 273346 }, { 274209, 273347 },
};

uint32 HonorReward(Profile const& profile, uint8 slot, uint32 entry, bool horde)
{
    switch (slot)
    {
        case EQUIPMENT_SLOT_HEAD:
        case EQUIPMENT_SLOT_SHOULDERS:
        case EQUIPMENT_SLOT_CHEST:
        case EQUIPMENT_SLOT_LEGS:
        case EQUIPMENT_SLOT_FEET:
        case EQUIPMENT_SLOT_HANDS:
            if (entry == profile.Honor.Alliance[slot] || entry == profile.Honor.Horde[slot])
                return horde ? profile.Honor.Horde[slot] : profile.Honor.Alliance[slot];
            break;
        default:
            break;
    }
    for (RewardPair const& pair : HonorPairs)
        if (entry == pair.Alliance || entry == pair.Horde)
            return horde ? pair.Horde : pair.Alliance;
    for (RewardPair const& pair : RankPairs)
        if (entry == pair.Alliance || entry == pair.Horde)
            return horde ? pair.Horde : pair.Alliance;
    return entry; // Neutral or PvE item.
}

bool SharedReward(uint32 entry)
{
    if (std::find(SharedItems.begin(), SharedItems.end(), entry) != SharedItems.end())
        return true;
    for (RewardPair const& pair : RankPairs)
        if (entry == pair.Horde)
            return true;
    return false;
}

// Source mask bits are raids (1), honor/BGs (2) and dungeons (4).
struct Selection
{
    uint8 Class, Tree, Horde, Sources, Stamina;
    std::array<uint16, 6> ByHit;
};

struct Alternative
{
    uint8 Class, Tree, Horde, Source;
    uint32 First, Second;
    uint8 Slot;
};

#include "BramLoadouts.inc"

uint32 HitTarget(Profile const& profile, TalentRanks const& ranks)
{
    if (&profile.Enchant == &Healing)
        return 0;
    auto points = [&](uint32 firstRank) -> uint32
    {
        TalentSpellPos const* pos = GetTalentSpellPos(firstRank);
        auto it = pos ? ranks.find(pos->talent_id) : ranks.end();
        return it == ranks.end() ? 0 : it->second;
    };
    // Same-level PvP specials, not dual-wield white swings. Exclude off-hand-only bonuses.
    uint32 const cap = (&profile.Enchant == &Strength || &profile.Enchant == &Agility ||
        &profile.Enchant == &Defense) ? 5 : 4;
    uint32 bonus = points(20189) + points(19290) + points(13705) + points(16179) +
        2 * points(16819) + 2 * points(29438) + points(18174) + points(15260);
    return 10 * (cap - std::min(cap, bonus));
}

bool MakeOutfit(Player const* player, Profile const& profile, uint32 option, uint32 target, bool hordeRewards,
    Outfit& gear, uint32& hit)
{
    bool const horde = player->GetTeam() == HORDE;
    uint32 const sources = (option - 1) % 7 + 1;
    auto matches = [&](auto const& row)
    {
        return row.Class == profile.Class && row.Tree == profile.Tree && row.Horde == horde;
    };
    auto selection = std::find_if(std::begin(Selections), std::end(Selections), [&](Selection const& row)
    {
        return matches(row) && row.Sources == sources && row.Stamina == (option > 7);
    });
    if (selection == std::end(Selections))
        return false;
    gear = Kits[selection->ByHit[target / 10]];

    // Use the highest ranked trained replacement in an allowed source. Never grant skills.
    auto usable = [&](uint32 first, uint32 second)
    {
        if (!first || !Trained(player, first))
            return false;
        if (!second)
            return true;
        ItemTemplate const* off = sObjectMgr->GetItemTemplate(second);
        return off && Trained(player, second) && (off->Class != ITEM_CLASS_WEAPON || player->CanDualWield());
    };
    for (uint8 slot : { EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_RANGED })
    {
        bool const hands = slot == EQUIPMENT_SLOT_MAINHAND;
        if (!gear[slot] || usable(gear[slot], hands ? gear[EQUIPMENT_SLOT_OFFHAND] : 0))
            continue;
        auto replacement = std::find_if(std::begin(Alternatives), std::end(Alternatives), [&](Alternative const& row)
        {
            return matches(row) && (row.Source & sources) && row.Slot == slot && usable(row.First, row.Second);
        });
        if (replacement == std::end(Alternatives))
        {
            if (hands || profile.Class == CLASS_HUNTER)
                return false;
            gear[slot] = 0;
            continue;
        }
        gear[slot] = replacement->First;
        if (hands)
            gear[EQUIPMENT_SLOT_OFFHAND] = replacement->Second;
    }

    if (sources & 2)
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (gear[slot])
                gear[slot] = HonorReward(profile, slot, gear[slot], hordeRewards);

    bool const tournament = Tournament::IsTournamentCharacter(player);
    hit = 0;
    for (uint32& entry : gear)
    {
        if (!entry)
            continue;
        if (tournament && !SharedReward(entry))
            entry = Tournament::GetTournamentItem(entry);
        ItemTemplate const* item = sObjectMgr->GetItemTemplate(entry);
        if (!item)
            return false;
        for (uint32 n = 0; n < item->StatsCount; ++n)
            if (item->ItemStat[n].ItemStatType == ITEM_MOD_HIT_RATING)
                hit += item->ItemStat[n].ItemStatValue;
    }
    return true;
}

struct Change
{
    uint16 Position;
    Item* Old;
    Item* Next;
    std::unique_ptr<Item> Created;
};

// Reserve each instance once, preferring items already in their destination.
Item* FindOutfitItem(Player* player, Outfit const& gear, uint8 target, std::vector<Change> const& changes)
{
    uint32 const entry = gear[target];
    auto available = [&](Item* item)
    {
        return item && item->GetEntry() == entry && std::none_of(changes.begin(), changes.end(),
            [&](Change const& other) { return other.Next == item; });
    };
    if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, target); available(item))
        return item;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (slot < EQUIPMENT_SLOT_END && gear[slot] == entry)
            continue;
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot); available(item))
            return item;
    }
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* container = player->GetBagByPos(bag))
            for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                if (Item* item = container->GetItemByPos(slot); available(item))
                    return item;
    return nullptr;
}

uint32 EnchantSpell(Profile const& profile, uint8 slot, ItemTemplate const& item)
{
    Enchants const& ench = profile.Enchant;
    switch (slot)
    {
        case EQUIPMENT_SLOT_HEAD:
        case EQUIPMENT_SLOT_LEGS:      return ench.Arcanum;
        case EQUIPMENT_SLOT_NECK:      return ench.Neck;
        case EQUIPMENT_SLOT_SHOULDERS: return 22599;   // Chromatic Mantle of the Dawn
        case EQUIPMENT_SLOT_CHEST:     return 20025;   // Greater Stats
        case EQUIPMENT_SLOT_FEET:      return 1328948; // Speed
        case EQUIPMENT_SLOT_WRISTS:    return ench.Wrists;
        case EQUIPMENT_SLOT_HANDS:     return ench.Hands;
        case EQUIPMENT_SLOT_BACK:
            if (profile.Class == CLASS_ROGUE || (profile.Class == CLASS_DRUID && profile.Tree == 1))
                return 25083; // Stealth
            return ench.Cloak;
        case EQUIPMENT_SLOT_MAINHAND:  return item.InventoryType == INVTYPE_2HWEAPON ? ench.TwoHand : ench.OneHand;
        case EQUIPMENT_SLOT_OFFHAND:
            if (item.InventoryType == INVTYPE_SHIELD)
                return 1219581; // Excellent Stamina
            if (item.InventoryType == INVTYPE_HOLDABLE)
                return 1219577; // Superior Intellect
            return 7220; // Steel Weapon Chain
        case EQUIPMENT_SLOT_RANGED:
            return profile.Class == CLASS_HUNTER ? 1307050 : 0; // SAF-T Ultra Precision Scope
        default:
            return 0;
    }
}

struct PendingEnchant
{
    Item* Target;
    uint32 Id;
};

// Preserve temporary imbues and custom enchants except for stealth cloaks
// and the old +15 Agility off-hand preset. Validate before moving any gear.
bool PlanEnchant(Profile const& profile, uint8 slot, Item* item, std::vector<PendingEnchant>& pending)
{
    if (!item)
        return true;
    ItemTemplate const& proto = *item->GetTemplate();
    uint32 spellId = EnchantSpell(profile, slot, proto);
    uint32 const existing = item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT);
    if (!spellId || (existing && spellId != 25083 && !(spellId == 7220 && existing == 2564)))
        return true;

    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId);
    if (!spell || spell->GetEffect(EFFECT_0).Effect != SPELL_EFFECT_ENCHANT_ITEM ||
        !item->IsFitToSpellRequirements(spell) || proto.ItemLevel < spell->BaseLevel ||
        (proto.RequiredLevel && proto.RequiredLevel < spell->BaseLevel))
        return false;

    uint32 id = spell->GetEffect(EFFECT_0).MiscValue;
    SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(id);
    if (!enchant || enchant->MinLevel > 60 || enchant->RequiredSkillID)
        return false;

    if (existing != id)
        pending.push_back({ item, id });
    return true;
}

// ResetTalents returns false if the active group has no points spent.
bool ApplyTalents(Player* player, TalentPlan const& plan, TalentRanks const& previous)
{
    if (!player->ResetTalents(true) && !previous.empty())
        return false;

    for (uint32 spell : plan.Spells)
    {
        TalentSpellPos const* pos = GetTalentSpellPos(spell);
        if (!pos)
            break;
        player->LearnTalent(pos->talent_id, pos->rank);
        if (!player->HasTalent(spell, player->GetActiveSpec()))
            break;
    }

    player->RecountUsedTalentsFromTalentMap();
    if (!player->GetFreeTalentPoints() && CurrentTalents(player).Ranks == plan.Ranks)
        return true;

    // A live learn check refused a point. Restore only the ranks this
    // character already held, including their trained ability ranks.
    player->ResetTalents(true);
    for (auto const& [id, rank] : previous)
    {
        uint32 spell = sTalentStore.LookupEntry(id)->SpellRank[rank - 1];
        player->LearnSpell(spell, false);
        player->AddTalent(spell, player->GetActiveSpec(), true);
    }
    player->LearnHeldTalentRanks();
    player->RecountUsedTalentsFromTalentMap();
    uint32 available = player->CalculateTalentsPoints();
    player->SetFreeTalentPoints(available > player->GetUsedTalentCount() ? available - player->GetUsedTalentCount() : 0);
    return false;
}

std::string RespecOnly(Player* player, Profile const& profile)
{
    TalentPlan plan;
    if (player->CalculateTalentsPoints() != 51 || !PlanTalents(profile, plan))
        return "This talent preset is unavailable.";
    TalentRanks const previous = CurrentTalents(player).Ranks;
    if (previous == plan.Ranks)
        return "You already have these talents.";

    bool const applied = ApplyTalents(player, plan, previous);
    player->SendTalentsInfoData(false);
    player->SaveToDB();
    if (!applied)
        return CurrentTalents(player).Ranks == previous ?
            "Could not apply the build. Your original talents were kept." :
            "Some talents could not be restored. Contact a GM.";
    return std::string("Your ") + profile.Name + " PvP talents are ready.";
}

std::string EquipOutfit(Player* player, Profile const& profile, Outfit const& gear)
{
    std::vector<Change> changes;
    std::vector<PendingEnchant> pending;
    constexpr char const* invalidEnchant = "A set enchant is unavailable. No gear was changed.";
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD || (slot == EQUIPMENT_SLOT_RANGED && !gear[slot]))
            continue;

        uint32 entry = gear[slot];
        uint16 pos = (uint16(INVENTORY_SLOT_BAG_0) << 8) | slot;
        Item* old = player->GetItemByPos(pos);
        if ((old ? old->GetEntry() : 0) == entry)
        {
            if (!PlanEnchant(profile, slot, old, pending))
                return invalidEnchant;
            continue;
        }
        if (old && (old->IsInTrade() || player->CanUnequipItem(pos, false) != EQUIP_ERR_OK))
            return "Finish trading or unlock your equipment first.";

        Change change{ pos, old, nullptr, {} };
        if (entry)
        {
            change.Next = FindOutfitItem(player, gear, slot, changes);
            if (!change.Next)
            {
                if (player->GetItemCount(entry, true) > player->GetItemCount(entry))
                    return "Move " + sObjectMgr->GetItemTemplate(entry)->Name1 + " from your bank into your bags first.";
                change.Created.reset(Item::CreateItem(entry, 1, player));
                change.Next = change.Created.get();
            }
            if (!change.Next || change.Next->IsInTrade() || player->CanUseItem(change.Next) != EQUIP_ERR_OK)
                return "Cannot use " + sObjectMgr->GetItemTemplate(entry)->Name1 + ". Check your weapon and armor training.";
        }
        if (!PlanEnchant(profile, slot, change.Next, pending))
            return invalidEnchant;
        changes.push_back(std::move(change));
    }

    if (changes.empty() && pending.empty())
        return "You are already wearing this set.";

    // Check the final hand layout without a stale two-hander or conflicting
    // unique ring. Nothing is issued or moved out of bags until all slots pass.
    for (Change const& change : changes)
        if (change.Old)
            player->RemoveItem(INVENTORY_SLOT_BAG_0, change.Position & 255, true);

    auto restoreGear = [&]()
    {
        for (Change const& restore : changes)
            if (restore.Old)
                player->EquipItem(restore.Position, restore.Old, true);
    };

    for (Change const& change : changes)
    {
        uint16 dest = 0;
        if (change.Next && (player->CanEquipItem(change.Position & 255, dest, change.Next, false) != EQUIP_ERR_OK ||
            dest != change.Position))
        {
            restoreGear();
            return "You cannot equip this set right now.";
        }
    }

    // Only now is the swap committed. An old item may be moving to another
    // slot in this set. A two-hander also replaces the previous off-hand.
    for (Change const& change : changes)
        if (change.Old && std::none_of(changes.begin(), changes.end(),
            [&](Change const& other) { return other.Next == change.Old; }))
            player->DestroyDetachedItem(change.Old, true);

    for (Change const& change : changes)
        if (change.Next && !change.Created && change.Next->GetSlot() != NULL_SLOT)
            player->RemoveItem(change.Next->GetBagSlot(), change.Next->GetSlot(), true);
    for (Change& change : changes)
    {
        if (change.Next)
        {
            if (change.Created)
                change.Created->SetBinding(true);
            player->EquipItem(change.Position, change.Created ? change.Created.release() : change.Next, true);
        }
    }
    for (PendingEnchant const& enchant : pending)
    {
        if (enchant.Target->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
            player->ApplyEnchantment(enchant.Target, PERM_ENCHANTMENT_SLOT, false);
        enchant.Target->SetEnchantment(PERM_ENCHANTMENT_SLOT, enchant.Id, 0, 0, player->GetGUID());
        player->ApplyEnchantment(enchant.Target, PERM_ENCHANTMENT_SLOT, true);
        player->RemoveTradeableItem(enchant.Target);
        enchant.Target->ClearSoulboundTradeable(player);
    }
    return "Your enchanted PvP set is equipped.";
}

// The complete inventory exceeds the 150 items Mados can display at once.
struct npc_ety_landers : ScriptedAI
{
    enum Page : uint32
    {
        ArmorScrolls = GOSSIP_ACTION_INFO_DEF,
        WeaponScrolls,
        Supplies
    };

    explicit npc_ety_landers(Creature* creature) : ScriptedAI(creature) { }

    static Page PageFor(ItemTemplate const& item)
    {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(item.Spells[0].SpellId);
        if (!spell || !spell->IsAbilityOfSkillType(SKILL_ENCHANTING) || !spell->HasEffect(SPELL_EFFECT_ENCHANT_ITEM))
            return Supplies;
        if (spell->EquippedItemClass == ITEM_CLASS_WEAPON ||
            (spell->EquippedItemSubClassMask & (1 << ITEM_SUBCLASS_ARMOR_SHIELD)) ||
            (spell->EquippedItemInventoryTypeMask & ((1 << INVTYPE_SHIELD) | (1 << INVTYPE_HOLDABLE))))
            return WeaponScrolls;
        return ArmorScrolls;
    }

    bool OnGossipHello(Player* player) override
    {
        if (!EternityRules::ForeverClasses())
            return false;
        ClearGossipMenuFor(player);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Armor and necklace enchants", GOSSIP_SENDER_MAIN, ArmorScrolls);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Weapon, shield and off-hand enchants", GOSSIP_SENDER_MAIN, WeaponScrolls);
        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Arcanums, scopes, kits and other supplies", GOSSIP_SENDER_MAIN, Supplies);
        SendGossipMenuFor(player, 1, me->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, uint32, uint32 index) override
    {
        uint32 page = GetGossipActionFor(player, index);
        CloseGossipMenuFor(player);
        if (EternityRules::ForeverClasses() && page >= ArmorScrolls && page <= Supplies)
            player->GetSession()->SendListInventory(me->GetGUID(), [page](ItemTemplate const& item)
            {
                return PageFor(item) == page;
            });
        return true;
    }
};

struct npc_ety_outfitter : ScriptedAI
{
    // Separate IDs from the old combined-respec menus. The page encodes the
    // selected tree (0..2) and faction (Alliance, then Horde). No shared NPC state.
    static constexpr uint32 FirstPage = 9202171;
    static constexpr uint32 SelectTree = 100;
    static constexpr uint32 SwitchFaction = 103;
    static constexpr uint32 Respec = 104;
    static constexpr uint32 Unavailable = 105;
    static constexpr uint32 Exit = 106;

    explicit npc_ety_outfitter(Creature* creature) : ScriptedAI(creature) { }

    // Keep the shared spawn in the database. No phase can see or interact
    // with Bram while the switch is off, even after a live config reload.
    void SyncVisibility()
    {
        if (CreatureData const* spawn = me->GetCreatureData())
            me->SetPhaseMask(sWorld->getBoolConfig(CONFIG_ETERNITY_FREE_GEAR) ? spawn->phaseMask : 0, true);
    }

    void Reset() override { SyncVisibility(); }

    void UpdateAI(uint32 diff) override
    {
        SyncVisibility();
        ScriptedAI::UpdateAI(diff);
    }

    Profile const* FindProfile(Player const* player, uint32 tree) const
    {
        for (Profile const& profile : Profiles)
            if (profile.Class == player->GetClass() && profile.Tree == tree)
                return &profile;
        return nullptr;
    }

    void ShowOptions(Player* player, uint32 tree, bool horde)
    {
        Profile const* selected = FindProfile(player, tree);
        if (!selected)
        {
            CloseGossipMenuFor(player);
            return;
        }
        ClearGossipMenuFor(player);
        InitGossipMenuFor(player, FirstPage + tree + (horde ? 3 : 0));
        uint32 const active = player->GetActiveSpec();
        TalentAllocation const current = CurrentTalents(player);
        Profile const* equipped = ActiveProfile(player, current);
        // Rows 1-3 select a profile without changing the character. Row 4
        // is the only action that can reset talents.
        bool canRespec = false;
        std::string buildName;
        for (uint32 tab = 0; tab < 3; ++tab)
        {
            Profile const* profile = FindProfile(player, tab);
            if (!profile)
            {
                CloseGossipMenuFor(player);
                return;
            }
            std::string label = profile->Name;
            TalentPlan plan;
            if (PlanTalents(*profile, plan))
            {
                auto const& p = plan.Points;
                label += " (" + std::to_string(p[0]) + "/" + std::to_string(p[1]) + "/" + std::to_string(p[2]) + ")";
                if (char const* name = sSpellMgr->GetSpellInfo(plan.Signature)->SpellName[LOCALE_enUS]; name && *name)
                    label += std::string(" - ") + name;
                if (tab == tree)
                {
                    buildName = label;
                    canRespec = player->CalculateTalentsPoints() == 51 && current.Ranks != plan.Ranks;
                }
            }
            AddGossipItemFor(player, profile == equipped ? GOSSIP_ICON_TABARD : GOSSIP_ICON_TRAINER,
                label, active, SelectTree + tab);
        }
        if (canRespec)
            AddGossipItemFor(player, GOSSIP_ICON_TRAINER, std::string("Respec to ") + selected->Name, active, Respec,
                "Replace your active talents with " + buildName + "? Your gear stays equipped.", 0, false);
        else
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, buildName.empty() || player->CalculateTalentsPoints() != 51 ?
                "Preset unavailable" : "Preset already active", active, Unavailable);

        // Rows 5-18 equip only. Even when another tree is selected, the
        // character's actual talents determine the remaining hit requirement.
        uint32 const target = HitTarget(*selected, current.Ranks);
        static constexpr char const* pools[] = {
            "Raids", "Honor", "Raids + Honor", "Dungeons", "Raids + Dungeons", "Honor + Dungeons", "All sources"
        };
        bool const healing = &selected->Enchant == &Healing;
        for (uint32 option = 1; option <= 14; ++option)
        {
            uint32 const mask = (option - 1) % 7 + 1;
            std::string label = pools[mask - 1];
            label += option > 7 ? " / Stamina" : healing ? " / Healing" : " / Damage";
            Outfit gear;
            uint32 hit;
            if (!MakeOutfit(player, *selected, option, target, horde, gear, hit))
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, label + " / Unavailable", active, Unavailable);
                continue;
            }
            if (healing)
                label += " / Healing priority";
            else if (!target)
                label += " / Hit capped by talents";
            else
                label += " / Hit " + std::to_string(hit) + " of " + std::to_string(target);
            if (mask & 2)
                label += horde ? " / Horde" : " / Alliance";
            std::string warning = std::string("Equip ") + selected->Name + " BiS? " + label +
                ". Talents stay unchanged. Replaced gear, including a displaced off-hand, is permanently destroyed. "
                "Bram may replace cloak and off-hand enchants. Bag gear you want to keep first.";
            AddGossipItemFor(player, GOSSIP_ICON_TABARD, label, active, option, warning, 0, false);
        }
        AddGossipItemFor(player, GOSSIP_ICON_TABARD, horde ? "Use Alliance rewards" : "Use Horde rewards",
            active, SwitchFaction);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Never mind.", active, Exit);
        SendGossipMenuFor(player, 1, me->GetGUID());
    }

    bool OnGossipHello(Player* player) override
    {
        if (!sWorld->getBoolConfig(CONFIG_ETERNITY_FREE_GEAR))
            return false;
        if (player->GetLevel() != 60)
        {
            player->GetSession()->SendNotification("Reach level 60 to choose a PvP build or set.");
            return true;
        }
        Profile const* active = ActiveProfile(player, CurrentTalents(player));
        ShowOptions(player, active ? active->Tree : 0, player->GetTeam() == HORDE);
        return true;
    }

    bool OnGossipSelect(Player* player, uint32 menu, uint32 index) override
    {
        auto const& current = player->PlayerTalkClass->GetGossipMenu();
        if (menu != current.GetMenuId() || menu < FirstPage || menu >= FirstPage + 6 || !current.GetItem(index))
            return true;

        uint32 const action = GetGossipActionFor(player, index);
        if (action == Exit)
        {
            CloseGossipMenuFor(player);
            return true;
        }
        if (!sWorld->getBoolConfig(CONFIG_ETERNITY_FREE_GEAR) || player->GetLevel() != 60 || !player->IsAlive() ||
            player->IsInCombat() || player->GetTradeData() || player->IsNonMeleeSpellCast(false) ||
            player->InBattleground() || player->InArena() || player->HasAllStarPersona() ||
            GetGossipSenderFor(player, index) != player->GetActiveSpec())
        {
            CloseGossipMenuFor(player);
            player->GetSession()->SendNotification("Talk to me again when you are ready and out of combat.");
            return true;
        }

        bool const horde = menu >= FirstPage + 3;
        uint32 const tree = (menu - FirstPage) % 3;
        if (action >= SelectTree && action < SelectTree + 3)
        {
            ShowOptions(player, action - SelectTree, horde);
            return true;
        }
        if (action == SwitchFaction)
        {
            ShowOptions(player, tree, !horde);
            return true;
        }

        Profile const* profile = FindProfile(player, tree);
        if (!profile || action == Unavailable)
        {
            player->GetSession()->SendNotification("This choice is unavailable.");
            return true;
        }

        ClearGossipMenuFor(player);
        if (action == Respec)
        {
            if (Tournament::RefuseTalentChangeInMatch(player, "change talents"))
            {
                CloseGossipMenuFor(player);
                return true;
            }
            std::string const result = RespecOnly(player, *profile);
            player->GetSession()->SendNotification("%s", result.c_str());
            // Recompute hit for the new talents without equipping anything.
            ShowOptions(player, tree, horde);
            return true;
        }

        CloseGossipMenuFor(player);
        if (action >= 1 && action <= 14)
        {
            Outfit gear;
            uint32 hit;
            uint32 const target = HitTarget(*profile, CurrentTalents(player).Ranks);
            std::string result = MakeOutfit(player, *profile, action, target, horde, gear, hit) ?
                EquipOutfit(player, *profile, gear) : "An outfit item is missing. No gear was changed.";
            player->GetSession()->SendNotification("%s", result.c_str());
        }
        return true;
    }
};
}

void AddSC_custom_eternity_outfitter()
{
    RegisterCreatureAI(npc_ety_outfitter);
    RegisterCreatureAI(npc_ety_landers);
}
