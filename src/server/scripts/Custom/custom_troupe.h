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

#ifndef CUSTOM_TROUPE_H
#define CUSTOM_TROUPE_H

#include "Define.h"
#include "ObjectGuid.h"

#include <string>
#include <vector>

class Player;

// Bots borrowed for a small part: the two who gossip in an inn (custom_gossip.cpp), the one who paints
// (custom_painter.cpp). While one is borrowed nobody else gets it, it is at peace with everybody near it, and nothing that
// lives there bites it. It is not protected from people: whoever strikes it has a fight, and the part is over.
//
// The tales (custom_tales.cpp) have the same for themselves, and much more of it. What is borrowed there is never taken
// here, nor the other way round.
//
// World thread only, like everything that moves bots about.
namespace Troupe
{
    // Somebody who plays, and not staff at work: with .gm on nobody is one.
    bool IsPerson(Player const* player);
    // Out in the world or in an inn, and with time to look around.
    bool IsAtEase(Player* person);
    // In sight for others: not in stealth, not invisible, not a ghost.
    bool IsSeen(Player const* person);
    // A tale is being told within so many yards.
    bool TaleNear(Player const* person, float yards);

    // Up to so many bots of this person's side with nothing to do and nobody looking, borrowed. Those of about its level
    // come first, and among them `first`, when it is free. Fewer than `least`: none.
    std::vector<ObjectGuid> Borrow(Player* person, size_t least, size_t most, ObjectGuid first = ObjectGuid::Empty);
    bool IsBorrowed(ObjectGuid bot);
    // Back to its own life. It stays at peace for two minutes more, unless it is to fight back.
    void Return(ObjectGuid bot, bool fights = false);

    Player* Find(ObjectGuid guid);
    // Alive, in the world and not in a fight.
    bool IsWell(ObjectGuid bot);
    void Say(Player* bot, std::string const& text);
    void Gesture(Player* bot, uint32 emote);

    // On its way there, to stand facing that way.
    void Send(ObjectGuid bot, float x, float y, float z, float o, bool walk, float reach = 1.0f);
    bool IsThere(ObjectGuid bot);

    // Everybody borrowed goes home.
    void ReturnAll();
    void Tick();
}

#endif
