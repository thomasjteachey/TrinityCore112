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

#ifndef TRINITYCORE_BODY_SHAPE_H
#define TRINITYCORE_BODY_SHAPE_H

#include "DatabaseEnvFwd.h"
#include "Define.h"
#include "ObjectGuid.h"

// The body shape a character was made with: 0 (as the model is) to MaxStep, picked on the Mados client's character
// creation screen. A woman's chest or a man's bulge; which of the two is the client's business.
//
// CMSG_CHAR_CREATE carries it in the outfit byte, which nothing else uses and older clients send as 0. The paid changes
// carry it as one more byte behind the stock fields. The character list sends it in bits 24-27 of the customize flags, and
// everyone near sees it in the low three bits of the second byte of PLAYER_BYTES_2. The other five bits hold eye
// color (EyeColor.h). The first byte of CORPSE_FIELD_BYTES_1 carries both values and is saved with the corpse.
//
// Kept in the characters table `character_body_shape`, which only has rows for the shapes that are not 0. A realm without
// the table has no shapes. World thread only.
namespace BodyShape
{
    constexpr uint8 MaxStep = 4;

    // Startup. Probes for the table before reading it.
    void Load();

    uint8 Get(ObjectGuid::LowType guid);
    // What a player asked for, made valid for the race.
    uint8 Allowed(uint8 step, uint8 race);
    // Remembers and saves it with the transaction; 0 forgets it.
    void Set(ObjectGuid::LowType guid, uint8 step, CharacterDatabaseTransaction trans);
}

#endif
