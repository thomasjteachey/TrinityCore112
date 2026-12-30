/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef TRINITYCORE_ETERNITY_ITEM_RULES_H
#define TRINITYCORE_ETERNITY_ITEM_RULES_H

#include "Define.h"
#include <string>
#include <vector>

class Item;
class Player;
class SpellInfo;
class Unit;
class WorldObject;

// What the item spells of the Eternity realm (WoW: Forever's data, realm 9)
// need beyond their Spell.dbc rows. Forever keeps "Deals 3 times as much
// damage to Plants" as a bare number in the spell and the rest in its own
// server; here the rest is world tables that only Eternity's database has,
// read once on first use, and the scripts in scripts/Spells/
// spell_eternity_items.cpp and spell_eternity_item_uses.cpp that read them.
// On a realm that does not run Forever's classes (EternityClassRules.h) every
// table is empty and nothing here does anything.
namespace EternityRules
{
    // Only honor and vendor currencies. Material exchanges and arena prices stay intact.
    TC_GAME_API bool WaiveVendorCost(uint32 extendedCost);

    constexpr uint32 HangingThread = 17330;
    constexpr uint32 InvertedStopwatch = 1309283;
    TC_GAME_API bool HasHangingThread(Unit const* unit);
    TC_GAME_API int32 PetTreatsBonus(Unit const* attacker, Unit const* victim);

    // Kinds of creature that Forever's item texts name and 3.3.5's creature
    // types do not tell apart (table eternity_creature_kind: entry, kinds; and
    // eternity_display_kind: display, kinds, for creatures of mixed looks).
    enum CreatureKind : uint32
    {
        CREATURE_KIND_PLANT           = 0x00000001,
        CREATURE_KIND_WOLF            = 0x00000002,   // wolves, worgs and worgen
        CREATURE_KIND_TROLL           = 0x00000004,
        CREATURE_KIND_ORC             = 0x00000008,
        CREATURE_KIND_ELF             = 0x00000010,
        CREATURE_KIND_SWINE           = 0x00000020,   // boars and quilboar
        CREATURE_KIND_AQUATIC         = 0x00000040,
        CREATURE_KIND_EARTH_ELEMENTAL = 0x00000080,
        CREATURE_KIND_GOLEM           = 0x00000100,
        CREATURE_KIND_TITAN_FORGED    = 0x00000200,
        CREATURE_KIND_FIRE_ELEMENTAL  = 0x00000400,
        CREATURE_KIND_MOUNTAIN_GIANT  = 0x00000800,
        CREATURE_KIND_WINGED          = 0x00001000,
        CREATURE_KIND_DINOSAUR        = 0x00002000,
        CREATURE_KIND_OGRE            = 0x00004000,
        CREATURE_KIND_DWARF           = 0x00008000,
        CREATURE_KIND_FURBOLG         = 0x00010000,
        CREATURE_KIND_NAGA            = 0x00020000,
        CREATURE_KIND_SATYR           = 0x00040000,
        CREATURE_KIND_MURLOC          = 0x00080000,
        CREATURE_KIND_SERPENT         = 0x00100000,   // snakes, wind serpents, hydras
        CREATURE_KIND_WORGEN          = 0x00200000,
        CREATURE_KIND_QIRAJI_SILITHID = 0x00400000
    };

    // The kinds of a unit: a creature's from the table, a player's from the race.
    TC_GAME_API uint32 GetCreatureKinds(Unit const* unit);

    // Forever's own area groups (table eternity_area_group: area_group, area).
    enum AreaGroup : uint32
    {
        AREA_GROUP_HYJAL     = 9085,
        AREA_GROUP_DESERT    = 9097,
        AREA_GROUP_FOREST    = 9161,
        AREA_GROUP_WASTELAND = 9163,
        AREA_GROUP_SNOWY     = 9164
    };

    TC_GAME_API bool IsInAreaGroup(WorldObject const* object, uint32 areaGroup);

    // "Deals N times as much damage to ..." (table eternity_spell_versus).
    enum VersusCondition : uint8
    {
        VERSUS_ANY           = 0,
        VERSUS_FROM_BEHIND   = 1,   // the caster stands behind the target
        VERSUS_FROM_FRONT    = 2,   // the caster stands in front of the target
        VERSUS_CASTING       = 3,   // the target is casting
        VERSUS_BELOW_HEALTH  = 4,   // the target has less than arg percent of its health
        VERSUS_MOVING        = 5,   // the target is moving
        VERSUS_ALONE         = 6,   // no other player friendly to the caster is within arg yards of the caster
        VERSUS_IN_WATER      = 7,   // the target is a player in water
        VERSUS_FROZEN        = 8    // the target is frozen
    };

    // For a proc aura the multiplier is how much likelier the proc is against a match.
    struct SpellVersus
    {
        float Multiplier = 1.0f;
        uint32 TypeMask = 0;        // creature type mask
        uint32 KindMask = 0;        // CreatureKind mask; with TypeMask 0 and KindMask 0 the condition alone decides
        uint8 Condition = VERSUS_ANY;
        float Arg = 0.0f;
        uint32 ExtraSpell = 0;      // cast on the target as well ...
        bool ExtraAlways = false;   // ... on every target, its duration multiplied on a match, instead of on a match only
        bool NearestAlly = false;   // the spell also hits the target's nearest ally
    };

    TC_GAME_API SpellVersus const* GetSpellVersus(uint32 spellId);
    TC_GAME_API bool Matches(SpellVersus const& versus, Unit const* caster, Unit const* target);
    // 1 when the spell has no row or the target does not match.
    TC_GAME_API float GetVersusMultiplier(uint32 spellId, Unit const* caster, Unit const* target);

    // "Reduces the crafting time of ..." (table eternity_spell_cast_time:
    // aura_spell, spell, pct): while the caster has the aura, the spell's cast
    // time is pct shorter. Called from WorldObject::ModSpellCastTime.
    TC_GAME_API void ApplyCastTimeAuras(Unit const* caster, SpellInfo const* spellInfo, int32& castTime);

    // An aura that does something only while a condition holds (table
    // eternity_aura_while), looked at once a second while the aura is on.
    enum AuraWhileMode : uint8
    {
        AURA_WHILE_BUFF      = 0,   // `buff` is on the player while the condition holds
        AURA_WHILE_AMOUNT    = 1,   // effect `effect` of the aura has `amount` while the condition holds, else the number in `buff`
        AURA_WHILE_KEEP      = 2,   // the aura itself goes when the condition ends
        AURA_WHILE_DOUBLED   = 3    // the spell the aura sets off has twice its amount while the condition holds (of several rows, any)
    };

    enum AuraWhileCondition : uint8
    {
        WHILE_BAGS_FULL      = 0,
        WHILE_NIGHT          = 1,
        WHILE_BLEEDING       = 2,
        WHILE_IN_AREA_GROUP  = 3,   // arg = area group
        WHILE_NOT_MOVED      = 4,   // arg = seconds
        WHILE_AURA_NAMED     = 5,   // arg = a spell; any rank of it, by name
        WHILE_CARRYING_ITEM  = 6,   // arg = item
        WHILE_IN_WATER       = 7    // in water, or walking on it
    };

    struct AuraWhile
    {
        uint8 Mode = AURA_WHILE_BUFF;
        uint32 Buff = 0;
        uint8 Effect = 0;
        int32 Amount = 0;
        uint8 Condition = WHILE_BAGS_FULL;
        uint32 Arg = 0;
    };

    TC_GAME_API std::vector<AuraWhile> const& GetAuraWhile(uint32 spellId);

    // Forever's poisons last as long as their spell says and hold a number of
    // charges, one for each time they take hold; its Firestones last two hours.
    // Changes nothing on another realm or for another spell.
    TC_GAME_API void GetTemporaryEnchantRules(SpellInfo const* spellInfo, uint32& durationSecs, uint32& charges);
    // True when that was the last charge and the enchant is gone.
    TC_GAME_API bool UseTemporaryEnchantCharge(Player* player, Item* item, uint8 slot);

    // Class relics: "Shred extends the duration of your Rake" (table
    // eternity_relic: aura_spell, trigger_name, action, target_name,
    // type_mask, crit_only). Names stand for every rank of the wearer's class.
    enum RelicAction : uint8
    {
        RELIC_COOLDOWN         = 0,   // the target spell's cooldown changes by effect 0 (ms), against type_mask only
        RELIC_EXTEND           = 1,   // the target spell's aura on the victim lasts effect 0 (ms) longer, effect 1 more against type_mask
        RELIC_RESET            = 2,   // the target spell's cooldown ends
        RELIC_COOLDOWN_PER_HOT = 3    // the target spell's cooldown shrinks by effect 0 (ms) for each of the caster's heals over time on the target
    };

    struct Relic
    {
        std::string TriggerName;
        uint8 Action = RELIC_COOLDOWN;
        std::string TargetName;
        uint32 TypeMask = 0;
        bool CritOnly = false;
    };

    TC_GAME_API std::vector<Relic> const& GetRelics(uint32 auraId);

    // Waylaid crates: "Fill the crate with any bundle from the following list"
    // (table eternity_spell_crate: spell, item, count, result).
    struct CrateBundle
    {
        uint32 Item = 0;
        uint32 Count = 0;
        uint32 Result = 0;
    };

    TC_GAME_API std::vector<CrateBundle> const& GetCrateBundles(uint32 spellId);

    // Spells that place an object: camp features and feasts (table
    // eternity_spell_object: spell, gameobject, replaces, beside, creature, npc_flags).
    struct SpellObject
    {
        uint32 GameObjectEntry = 0;
        uint32 Replaces = 0;          // the simpler camp feature this one may be placed over: its object, or for a creature the spell that made it
        uint32 Beside = 0;            // a second object on the same spot (a spell focus)
        uint32 CreatureEntry = 0;     // summoned instead of an object
        uint32 NpcFlags = 0;          // the creature's npc flags, when not 0
    };

    TC_GAME_API SpellObject const* GetSpellObject(uint32 spellId);

    // What sitting at a campfire gives for a camp feature beside it (table
    // eternity_camp_buff: feature, creature, min_level, buff, amount0-2, team,
    // rested_pct). The row with the highest min_level the player reaches counts.
    struct CampBuff
    {
        bool IsCreature = false;
        uint32 Feature = 0;           // the object, or for a creature the spell that made it
        uint8 MinLevel = 0;
        uint32 Buff = 0;
        int32 Amounts[3] = { };
        uint32 Team = 0;              // 0 both, else ALLIANCE / HORDE
        float RestedPct = 0.0f;       // raises Rested experience to this part of a level
    };

    TC_GAME_API std::vector<CampBuff> const& GetCampBuffs();

    // Items used on a thing of a quest (table eternity_spell_quest_use).
    struct QuestUse
    {
        uint32 CreatureEntry = 0;
        float Range = 0.0f;           // around the spell's destination, else around the caster
        uint32 Credit = 0;            // kill credit
        uint32 Item = 0;
        uint32 Count = 0;
        bool Despawn = false;         // the creature goes, and comes back with its spawn time
        bool Attack = false;          // the creature attacks the caster
    };

    TC_GAME_API std::vector<QuestUse> const& GetQuestUses(uint32 spellId);
}

#endif
