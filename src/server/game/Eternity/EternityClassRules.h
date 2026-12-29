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


#ifndef TRINITYCORE_ETERNITY_CLASS_RULES_H
#define TRINITYCORE_ETERNITY_CLASS_RULES_H

#include "Define.h"
#include "Duration.h"

class Player;
class SpellInfo;
class Unit;

// The Eternity realm (realm 9) runs WoW: Forever's classes on the same
// worldserver binary as Centurion. Centurion's own class design is partly code:
// rules keyed on a spell id, a talent tier or a class mask. On Eternity the same
// id, tier or mask belongs to a Forever ability, so that code would act on the
// wrong thing.
//
// One key says which class design the realm runs:
//
//     Eternity.Rules.ForeverClasses = 1      (tc-eternity's worldserver.conf only)
//
// Absent or 0, every caller takes the path it took before this file existed.
// The key is read once, on first use (quietly: Centurion's conf does not carry
// the line); changing it needs a realm restart. Per-ability behaviour that only
// Eternity needs is not here: it is spell scripts bound in eternityworld only
// (scripts/Spells/spell_eternity_*.cpp).
namespace EternityRules
{
    // True on a realm that runs Forever's classes.
    TC_GAME_API bool ForeverClasses();

    // Re-evaluate the hunter's passive when the active pet changes.
    TC_GAME_API void RefreshLoneWolf(Player* hunter);

    // What kind of exclusive spell a spell is (a SpellSpecificType: seal,
    // judgement, hand ...), from the world table eternity_spell_specific
    // (spell, specific). False when the realm does not run Forever's classes
    // or the table does not name the spell: the caller then decides as before.
    // The table is read once, on first use.
    TC_GAME_API bool GetSpellSpecific(uint32 spellId, uint32& specific);

    // Forever's "while this talent or buff is held, one spell is cast as
    // another" (its action-bar override aura, which 3.3.5 does not have):
    // Improved Slam, Metamorphosis, Exorcist, Enhanced Restoration, Vanguard,
    // Turn Evil. Rows are in the world table eternity_spell_override
    // (aura_spell, replaced_spell, replacement_spell), read once on first use.
    // Returns the spell to cast in place of spellInfo, or null for no change.
    // The 3.3.5 client keeps showing the button of the spell it sent.
    TC_GAME_API SpellInfo const* GetOverrideSpell(Player const* caster, SpellInfo const* spellInfo);

    // Lingering Rage (warrior talent 1323964 and its ranks): rage does not
    // start to decay until the talent's time after combat has passed. On
    // Forever the talent gives a hidden aura (1323966) on entering combat that
    // drops on leaving it; 3.3.5 has no proc on entering combat, so the rule
    // is taken at the moment combat ends instead. OnExitCombat starts the
    // time (kept as a server-side cooldown on the hidden spell, so no new
    // player field); HoldsRage is true while it runs. Both do nothing on a
    // realm that does not run Forever's classes.
    TC_GAME_API void OnExitCombat(Player* player);
    TC_GAME_API bool HoldsRage(Player* player);

    // A Forever spell can have more than three effects; the realm's data keeps
    // the first three in the spell and the rest in a hidden helper spell
    // (world table eternity_spell_helper: helper_spell, spell). Two things
    // follow, both read from world tables on first use:
    //  - 3.3.5's "effect 1 / 2 / 3" spell modifiers go by effect position, so
    //    a talent that changes a spell's first effect would also change its
    //    helper's first effect, which is the spell's fourth. They are not
    //    applied to helper spells.
    //  - Forever's modifiers for the fourth and fifth effect, and for a proc's
    //    cooldown, have no 3.3.5 number. They are rows of
    //    eternity_spell_effect_mod (aura_spell, target_spell, target_effect,
    //    pct, value): while aura_spell is on the player, effect target_effect
    //    of target_spell changes by value (percent when pct is 1), or
    //    target_spell's proc cooldown does when target_effect is 255.
    // ApplyHelperEffectMods returns true when spellId is a helper spell: the
    // caller then skips the by-position modifiers.
    TC_GAME_API bool ApplyHelperEffectMods(Player const* modOwner, uint32 spellId, uint8 effIndex, float& value);
    TC_GAME_API void ApplyProcCooldownMods(Unit const* owner, uint32 spellId, Milliseconds& cooldown);

    // Forever's "auto-attack damage done, percent" aura (its aura 344: Hunter
    // Pet Scaling, Warlock Pet Scaling) has no 3.3.5 aura. Rows of the world
    // table eternity_spell_autoattack_mod (spell, pct), read once on first use:
    // while the unit has the spell's aura, its white melee damage changes by
    // pct. Called for swings only, never for abilities.
    TC_GAME_API void ApplyAutoAttackMods(Unit const* attacker, float& doneTotalMod);

    // Centurion's class rules that are the owner's call on Eternity: each has
    // its own key, default "as Centurion", so they can be decided one by one.
    //   Eternity.Rules.Centurion.HealPushbackImmunity   (default 1)
    //   Eternity.Rules.Centurion.NoCombatTraps          (default 1)
    // Healing Touch, Healing Wave, Holy Light and Greater Heal take no pushback.
    TC_GAME_API bool CenturionHealPushbackImmunity();
    // Freezing / Frost Trap, Earthbind Totem and Hunter's Mark do not put the
    // caster in combat.
    TC_GAME_API bool CenturionNoCombatTraps();
}

#endif
