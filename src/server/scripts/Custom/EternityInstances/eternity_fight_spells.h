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

#ifndef ETERNITY_FIGHT_SPELLS_H
#define ETERNITY_FIGHT_SPELLS_H

#include "Define.h"
#include <array>

// A web, bubble or bramble that holds a player until the group breaks it: the aura on the player and the creature around them.
struct EternityPrison
{
    uint32 Aura;
    uint32 Creature;
};

constexpr std::array<EternityPrison, 5> EternityPrisons =
{{
    { 1282843, 260150 },    // Captain Dreadrise, Embrine: Abyssal Bubble
    { 1292098, 264341 },    // Khalith the Dreadspinner, Coiled Gallows
    { 1301177, 268428 },    // Elder Tangleclaw, Crushing Waters
    { 1269767, 256746 },    // the Wild King, Silken Tomb
    { 1271000, 256746 }     // Nythus the Dreambound, Crushing Brambles (its own creature 257210 is in no data we have)
}};

#endif
