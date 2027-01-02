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

#ifndef TRINITYCORE_KNOWN_COMPANIONS_H
#define TRINITYCORE_KNOWN_COMPANIONS_H

#include "Define.h"

class Item;
class Player;

// An item that teaches a companion its owner knows already cannot teach anything. The Pet Garden takes it all the same: one more of
// that kind lives there from then on. It is a script, and game/ never links against scripts/, so it registers here.
namespace KnownCompanions
{
    // True when the item was for it: it is used up, or the player has been told why not.
    using Handler = bool (*)(Player* player, Item* item);

    // Called from a script's AddSC_, before any session exists.
    TC_GAME_API void Register(Handler handler);

    bool Use(Player* player, Item* item);
}

#endif
