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

#ifndef TRINITYCORE_KINGS_MENAGERIE_H
#define TRINITYCORE_KINGS_MENAGERIE_H

#include "Define.h"

class Player;

// The King's Menagerie (scripts/Custom/kings_menagerie.cpp) was made for one person. Only the account Centurion.KingsMenagerie.Account can earn and wear it.
namespace KingsMenagerie
{
    constexpr uint32 FIRST_ITEM = 305920;
    constexpr uint32 LAST_ITEM = 305927;

    constexpr bool IsPiece(uint32 item) { return item >= FIRST_ITEM && item <= LAST_ITEM; }

    TC_GAME_API uint32 Account();
    TC_GAME_API bool IsFor(Player const* player);
}

#endif
