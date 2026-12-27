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

#ifndef TRINITYCORE_ETERNITY_RACE_RULES_H
#define TRINITYCORE_ETERNITY_RACE_RULES_H

#include "Define.h"
#include "SpellAuraDefines.h"

class Aura;
class Creature;
class Player;

// WoW: Forever's Skyborne as a playable race on the Eternity realm (realm 9).
//
//     Eternity.Rules.Skyborne = 1      (tc-eternity's worldserver.conf only)
//
// Forever has two of them, one a side: the High Order (Alliance, race 95) and
// the Windshapers (Horde, race 96). 3.3.5 keeps a race in a 32-bit mask, so
// they are 23 and 24 here (SharedDefines.h). What makes them exist is data:
// ChrRaces.dbc, CharBaseInfo.dbc and playercreateinfo of that realm. Absent or
// 0, no character can be created as or changed to one of them, and nothing
// else below does anything. The key is read once, on first use.
namespace EternityRules
{
    TC_GAME_API bool Skyborne();
    TC_GAME_API bool IsSkyborne(uint8 race);

    // False for a race this realm does not offer: asked before a character is
    // created as or changed to a race.
    TC_GAME_API bool IsRaceOpen(uint8 race);

    // The look of a Skyborne druid in cat, bear and travel form. 0: as for
    // everyone else (not a Skyborne, another form, or a client table without
    // the look).
    TC_GAME_API uint32 GetSkyborneFormDisplay(Player const* player, ShapeshiftForm form);

    // Walk on Air pushes its caster forward and ends on landing. On level
    // ground the push itself is a landing, so it holds for its first second.
    TC_GAME_API bool HoldsThroughLanding(Aura const* aura);

    // Forever counts "speak with ..." goals when the player opens the talk
    // window. Rows of the world table eternity_talk_credit (quest, creature),
    // read once on first use: a player with the quest under way gets the
    // creature's credit when they talk to it.
    TC_GAME_API void CreditTalk(Player* player, Creature const* creature);
}

#endif
