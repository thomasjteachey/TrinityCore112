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

#ifndef TRINITY_PLAYERBOT_FOREVER_H
#define TRINITY_PLAYERBOT_FOREVER_H

#include "Define.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include <vector>

class Pet;
class Player;
class Unit;

// Bots on a realm that runs Forever's classes (Eternity.Rules.ForeverClasses,
// EternityClassRules.h). The bot code names Centurion's spells and talents;
// everything a bot needs to know about Forever's instead is here and in
// PlayerbotForeverSelectors.inl (what it casts in a fight). With the switch off
// Active() is false and nothing in either file runs.
namespace playerbot::Forever
{
    constexpr uint8 NO_TREE = 255;
    // Pause after a warlock sacrificed its demon for Demonic Pact. Among the
    // playerbot cooldown tokens (900004-900010 are in PlayerbotPvpCore.cpp).
    constexpr uint32 DEMON_SACRIFICE_TOKEN = 900021;

    bool Active();

    // All ranks of a class spell, highest first; null for a spell that is no
    // class or pet ability. By family and name, not by spell_ranks: that table
    // has no rows on Eternity for Holy Light, Flash of Light, Flash Heal, Heal
    // and Lesser Healing Wave, and incomplete chains for Healing Wave, Healing
    // Touch and Holy Shock, so walking the chain finds rank 1 only.
    std::vector<uint32> const* RanksOf(uint32 spellId);

    // The highest rank of spellId that satisfies the predicate, or 0.
    template <class Predicate>
    uint32 FindRank(uint32 spellId, Predicate&& matches)
    {
        if (std::vector<uint32> const* ranks = RanksOf(spellId))
        {
            for (uint32 const rank : *ranks)
                if (matches(rank))
                    return rank;
            return 0;
        }

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        for (SpellInfo const* rank = spellInfo && spellInfo->ChainEntry ? spellInfo->ChainEntry->last : spellInfo;
            rank; rank = rank->ChainEntry ? rank->ChainEntry->prev : nullptr)
            if (matches(rank->Id))
                return rank->Id;

        return 0;
    }

    uint32 KnownRank(Player const* player, uint32 spellId);
    uint32 KnownPetRank(Player const* player, uint32 spellId);
    // Whether the two ids are ranks of one ability.
    bool IsRankOf(uint32 spellId, uint32 otherRankId);

    // What the cast of spellInfo really is for this player: Vanguard's Charge,
    // Improved Slam, Exorcist, Turn Evil (EternityRules::GetOverrideSpell).
    // spellInfo itself when nothing replaces it.
    SpellInfo const* EffectiveSpell(Player const* player, SpellInfo const* spellInfo);

    // Preview a known rank with its replacement, spell modifiers and haste.
    // Keep the original base time on realms without Forever classes.
    int32 CastTimeMs(Player const* player, SpellInfo const* spellInfo);

    // Positive proc limits describe the cast before general haste or slows.
    // Check at both selection and execution, using the current speed each time.
    bool MeetsCastTimeLimit(Player const* player, int32 castTimeMs, int32 limitMs);

    // Only takes magic, curses, poison or disease off. Shield Slam also strips
    // a buff on Forever, but it is an attack first: it needs nothing to strip
    // and does not wait for the bots' shared dispel pause.
    bool IsPureDispel(SpellInfo const* spellInfo);

    // The talent tree holding most of the bot's points: 0, 1 or 2 in the order
    // of the client's tabs (druid: Balance, Feral Combat, Restoration), or
    // NO_TREE with no point spent.
    uint8 TalentTree(Player const* player);

    // The talent that names a tree, for the greedy fill after the build.
    uint32 TreeSignatureSpell(uint8 classId, uint8 tree);

    // Spends the bot's free points on the build of that tree. Every build
    // reaches its 31-point talent at level 40 and places all 51 points of level
    // 60. Returns how many points went in.
    uint32 SpendTalents(Player* bot, uint8 tree);

    // Rank 1 of what a class starts with. Trainers sell everything else.
    std::vector<uint32> const& StartingSpells(uint8 classId);

    // An item Upkeep hands this bot: nothing to throw away or sell.
    bool IsSupply(Player const* bot, uint32 itemId);

    // Channels a bot must not walk out of.
    bool IsStationaryChannel(uint32 spellId);

    // Starts no global cooldown and is no next-swing attack or auto shot: the
    // bot may go on to its next action at once. Always false with the switch off.
    bool IsOffGlobalCooldown(uint32 spellId);

    // Out of combat: the reagents, soul shards and totems the bot's spells ask
    // for, its weapon poisons or imbues, and a Demonic Pact warlock's
    // sacrifice. Cheap to call often.
    void Upkeep(Player* bot);
}

#endif
