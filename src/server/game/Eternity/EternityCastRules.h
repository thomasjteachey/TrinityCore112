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

#ifndef TRINITYCORE_ETERNITY_CAST_RULES_H
#define TRINITYCORE_ETERNITY_CAST_RULES_H

#include "Define.h"
#include "SharedDefines.h"
#include <unordered_map>

class Aura;
class ProcEventInfo;
class Spell;
class SpellInfo;
class Unit;

// WoW: Forever's casting, stealth and crowd-control rules for the Eternity
// realm (realm 9). Eternity and Centurion run the same worldserver binary, so
// every rule here is OFF unless Eternity's own worldserver.conf turns it on
// with an Eternity.Rules.* key. With the keys absent each function below
// answers "no change" and the caller does exactly what it did before; nothing
// is read from the database either (eternity_spell_diminish exists only in
// eternityworld).
//
// The keys are read once, on first use, with sConfigMgr; changing one needs a
// realm restart (`.reload config` does not re-read them). The conf lines and
// the in-game checks are in centurion/eternity/server/eternity_rules_casting*.
namespace EternityRules
{
    // --- C1: Eternity.Rules.DispelWithoutTarget -----------------------------
    // Dispel Magic, Purge, Cleanse, Remove Curse and the like go off on a valid
    // target that has nothing to remove. Player-controlled casters only, so
    // creature scripts keep their "nothing to dispel" refusal.
    bool DispelWithoutTarget(Unit const* caster);

    // --- C2: Eternity.Rules.VanishIgnoresFaerieFire (0, 1 or 2) -------------
    // 1: Vanish's own stealth aura (11327, 11329) passes the "cannot stealth"
    //    immunity of Faerie Fire; Stealth, Prowl and Shadowmeld stay blocked.
    // 2: as 1, and the rogue's Stealth also passes while that Vanish aura is
    //    on him (so openers work); it falls off when the Vanish aura ends.
    // A hunter's Flare keeps blocking both.
    //
    // dispelImmunities is the unit's IMMUNITY_DISPEL list (type -> source spell).
    bool StealthPassesDispelImmunity(Unit const* unit, SpellInfo const* stealthSpell,
        std::unordered_multimap<uint32, uint32> const& dispelImmunities);
    // The same question when the immunity lands on a unit already stealthed
    // (SPELL_ATTR1_DISPEL_AURAS_ON_IMMUNITY removes auras of that dispel type).
    bool StealthSurvivesDispelImmunity(Unit const* unit, SpellInfo const* stealthSpell, SpellInfo const* immunitySource);

    // --- C3: Eternity.Rules.DiminishingFromTable ----------------------------
    // Reads eternity_spell_diminish (world DB). Call before the spell infos
    // compute their diminishing data; does nothing with the key off.
    void LoadDiminishingTable();
    // True when the table names a group for this spell.
    bool GetDiminishingGroupOverride(uint32 spellId, DiminishingGroup& group);
    // Time after the last aura of the group ends before the count resets.
    uint32 DiminishingResetMs(DiminishingGroup group);
    // Duration multiplier at the given diminishing level; coreMod is what the
    // core computed (1, 0.5, 0.25, 0) and is returned untouched with the key off.
    float DiminishingDurationMod(DiminishingGroup group, DiminishingLevels level, float coreMod);
    // A spell diminished to nothing is refused as a whole even when it has
    // effects other than auras (Distract: the turn is an effect of its own).
    bool DiminishedSpellIsImmune(DiminishingGroup group);

    // --- C4: Eternity.Rules.LowRankProcPenaltyPct ---------------------------
    // --- C5: Eternity.Rules.ClearcastingForever -----------------------------
    // One shared check, called where the core is about to roll a proc.
    // C4: Arcane Concentration, Frostbite, Fingers of Frost and Improved Wing
    //     Clip trigger less from a spell rank far below the caster's level.
    // C5: the Clearcasting talents do not trigger from a cast started out of
    //     combat and roll once per cast instead of once per target; Arcane
    //     Missiles does not use up Clearcasting while Missile Barrage is up.
    // Marks the triggering Spell as "rolled" for C5, hence not a pure function.
    float ModProcChance(Aura const* aura, ProcEventInfo& eventInfo, float chance);

    // --- C6: Eternity.Rules.StunPetWhileSummoning ---------------------------
    // A warlock's current pet is stunned (Summoning Disorientation, 32752)
    // when he starts to summon another one. True for a warlock player with
    // the key on; the caller checks the spell and the pet.
    bool StunPetWhileSummoning(Unit const* caster);
}

#endif // TRINITYCORE_ETERNITY_CAST_RULES_H
