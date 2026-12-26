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

#ifndef TRINITY_PLAYERBOT_TANARIS_WAR_DRIVER_H
#define TRINITY_PLAYERBOT_TANARIS_WAR_DRIVER_H

namespace playerbot
{
// Seats the War for Tanaris' soldiers (TanarisWar, BattlegroundTRTWar.h).
//
// The war decides who is hired, as what, and where they walk out, but cannot
// make a playerbot: that is done here in the scripts library. Each world tick
// this visits the wars in progress, copies a bot character of the right level
// and talents for every recruit waiting, and takes the fallen off the field.
//
// The bots are the ones every battleground is filled with: the PvP-only
// accounts at the level cap, the random population below it.
class PlayerbotTanarisWarDriver
{
public:
    static void OnWorldUpdate();
};
}

#endif
