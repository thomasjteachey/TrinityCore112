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

#ifndef TRINITYCORE_ETERNITY_STAT_RULES_H
#define TRINITYCORE_ETERNITY_STAT_RULES_H

#include "Define.h"

class Guardian;
class Player;
class Unit;

// WoW: Forever's stat, regeneration and pet rules for the Eternity realm.
//
// Centurion and Eternity run the same worldserver binary, so every rule here
// is a key in worldserver.conf (Eternity.Rules.*) that only Eternity's conf
// sets. With a key absent its function returns the value the core had
// hard-coded before, and the caller computes exactly what it always did.
//
// The keys are read once, on first use (after the conf is loaded); changing
// one needs a restart of that realm, ".reload config" does not re-read them.
// Keys, defaults and Forever's values: centurion/eternity/server/eternity_rules_stats.conf.
namespace EternityRules
{
    // Health per point of Stamina above 20 (Player::GetHealthBonusFromStamina). Default 10.
    TC_GAME_API float HealthPerStamina();

    // Melee and ranged critical strike chance, in percent, per point of Agility,
    // from gtChanceToMeleeCrit.dbc by class and level. False (pctPerPoint
    // untouched) when the rule is off or the table has no row: the caller keeps
    // its own constants.
    TC_GAME_API bool MeleeCritPerAgility(uint8 playerClass, uint8 level, float& pctPerPoint);

    // The same for spell critical strike chance per point of Intellect, from
    // gtChanceToSpellCrit.dbc.
    TC_GAME_API bool SpellCritPerIntellect(uint8 playerClass, uint8 level, float& pctPerPoint);

    // Mana per second from Spirit alone (no Intellect term), by class. False
    // (manaPerSecond untouched) when the rule is off or the class has no row.
    TC_GAME_API bool SpiritManaRegenPerSecond(Player const* player, float& manaPerSecond);

    // True: the armor constant is 400 + 85 * attacker level at every level (no
    // extra term above level 59). Default false.
    TC_GAME_API bool FlatArmorConstant();

    // Rage lost per 2 second tick out of combat, in the core's power units
    // (10 = 1 rage). Default 20.
    TC_GAME_API float RageDecayPerTick();

    // True: a player's energy regenerates every update (10 a second, as stock
    // 3.3.5 does) and not as 20 every 2 seconds. Default false.
    TC_GAME_API bool SmoothEnergy();

    // With SmoothEnergy: writes the player's energy per second, less the 10 the
    // client adds itself, into the two power regeneration unit fields its own
    // prediction reads, so the bar it draws between server updates follows
    // percent and flat regeneration auras too. Does nothing otherwise.
    TC_GAME_API void SyncEnergyPrediction(Player* player);

    // Focus a hunter pet gains per focus tick (PET_FOCUS_REGEN_INTERVAL). Default 24.
    TC_GAME_API float PetFocusPerTick();

    // Health a warlock's pet gains from its master's Stamina. Default 0.
    TC_GAME_API float WarlockPetHealthFromOwnerStamina(Guardian const* pet);

    // A hunter's pet takes the higher of its master's melee and ranged critical
    // strike chance as its own base chance. False (chance untouched) when the
    // rule is off or the unit is not a hunter's pet.
    TC_GAME_API bool HunterPetInheritedCrit(Unit const* unit, float& chance);

    // Dodge and parry chance, in percent, a hunter's pet takes off its target
    // from its master's Expertise. Default 0.
    TC_GAME_API float HunterPetExpertiseReduction(Unit const* unit);

    // The divisor of Unit::CalculateAverageResistReduction (average share of
    // magic damage resisted = resistance / scale, capped at 75%). Default:
    // fixedScale, whoever casts. With the rule on and a caster unit, the scale
    // that puts the 75% cap at (conf value) * caster level points of resistance.
    TC_GAME_API float ResistScale(float fixedScale, Unit const* caster);
}

#endif // TRINITYCORE_ETERNITY_STAT_RULES_H
