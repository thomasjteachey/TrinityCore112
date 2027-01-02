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

#ifndef CUSTOM_ODD_GEAR_H
#define CUSTOM_ODD_GEAR_H

#include "Define.h"

class Player;

namespace Tales
{
    enum class Tale : uint8;
}

// Things to wear that nobody sells, and that do something nobody asked for.
// The tales leave them behind (custom_tales_gifts.inl, custom_tales_adventures.inl).
namespace OddGear
{
    // Ids the client has always known, that no item of the game ever used: it
    // can show and wear them as it is. tools/tales/odd_gear.py writes the items.
    enum Piece : uint32
    {
        FACE        = 43483,    // Hunt: lie down, and you are mud
        RING        = 24535,    // Family: people kneel
        OAR         = 26602,    // Family: they only go in circles now
        OAR_FOLDED  = 25798,    //      for those who cannot swing one
        HAND        = 25801,    // Machine: comes apart instead of dying, and gets up
        CHEESE      = 29455,    // Witness: what the miller was hit with
        CHEESE_END  = 18438,    //      for those who cannot swing it either
        GLASSES     = 33799,    // Agents: does not look round at explosions
        GAUNTLET    = 24566,    // Flesh: the less there is of you, the harder it hits
        SWORD       = 38693,    // Blade: it talks, and it starts without you
        CLOAK       = 13472,    // Double: you look like whatever hit you
        BELT        = 38738,    // Statue: stand still, and something lands on you
        LAUNCHER    = 35485,    // Kingpin: its little friend
        HEN         = 21759,    // Beastmaster: there was a chicken in it
        TANKARD     = 33162,    // Drunk: drinks by itself, and sways
        BOOK        = 32191,    // LastWords: takes down what they say
        BOOTS       = 3896,     // Coward: leave, and take you with them
        BOW         = 21036     // Sisters: whoever it hits has to dance
    };

    // What this tale may leave instead of its usual, that they have not got and
    // could wear; or 0.
    uint32 For(Tales::Tale tale, Player const* person);

    // This piece, or what does the same for somebody who cannot hold it.
    uint32 Fitting(uint32 piece, Player const* person);
}

#endif
