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

#ifndef TRINITYCORE_HIRELINGS_H
#define TRINITYCORE_HIRELINGS_H

#include "Define.h"
#include "ObjectGuid.h"

class Group;
class Player;
class WorldObject;

// Fighters hired off a bounty board: a world bot paid for its time, or a copy
// of another player's character whose likeness is on offer. While hired, a
// fighter has no side of its own - it stands where its employer stands:
//
//   ALLY   Its employer, everybody in the employer's party or raid, and the
//          hirelings of any of them.
//   ENEMY  Whoever could fight the employer, by the ordinary rules between the
//          two employers' sides: War Mode, the fleet, a notice's feud.
//   PEACE  Everybody else. No blows and no help, in either direction.
//
// The scripts library decides who is hired and for how long
// (scripts/Custom/custom_hirelings.cpp). This library owns the rule because
// IsValidAttackTarget, GetReactionTo, the loot tag and the per-viewer faction
// render live here and cannot see scripts/.
//
// An employer is looked up on the hireling's own map, so every answer is safe
// to ask for on that map's thread. With the employer elsewhere the hireling is
// at peace with everybody.
namespace Hirelings
{
    enum class Relation : uint8
    {
        None  = 0,  // no hireling involved: the ordinary rules decide
        Ally  = 1,
        Enemy = 2,
        Peace = 3,
    };

    // World thread, maps idle.
    TC_GAME_API void Bind(ObjectGuid hireling, ObjectGuid employer);
    TC_GAME_API void Release(ObjectGuid hireling);

    // One relaxed atomic load; every hot path asks this first.
    TC_GAME_API bool Any();

    TC_GAME_API bool IsHireling(ObjectGuid who);
    TC_GAME_API bool IsHireling(Player const* player);
    // Empty for anybody who is not hired.
    TC_GAME_API ObjectGuid EmployerGuid(ObjectGuid hireling);
    // How many work for this person.
    TC_GAME_API uint32 CountOf(ObjectGuid employer);
    // The employer, if standing on the hireling's map. Null otherwise, and for
    // anybody who is not hired.
    TC_GAME_API Player* EmployerOf(Player const* hireling);

    // ---- in the employer's party or raid
    //
    // A fighter rides along in the group but takes nothing out of it: no share
    // of experience, honor or coin, no rolls and no turns at the loot, no lead.
    // And a "party" of one person and their fighters is that person alone for
    // everything a party is asked about: what they kill is theirs, and their
    // dungeons stay their own. All of it on the world thread, maps idle, except
    // the three questions.

    // People in this group, hired fighters not counted.
    TC_GAME_API uint32 PeopleIn(Group const* group);
    // The group this person shares with other people; null when they walk with
    // nobody but fighters.
    TC_GAME_API Group* SharedGroup(Player const* player);
    TC_GAME_API bool HasFighters(Group const* group);

    // Into the employer's group - a new one when they are in none - and out of
    // any other. Does nothing while the fighter was put out of it, the group is
    // full, or the employer is somewhere a party must be left alone.
    TC_GAME_API void KeepInParty(Player* hireling, Player* employer);
    TC_GAME_API void LeaveParty(ObjectGuid hireling);
    // Every fighter steps out: before a queue or an invitation that counts
    // heads. A person left alone by it is in no group any more. KeepInParty has
    // them back a moment later, where they may be.
    TC_GAME_API void StepOut(Player* person);
    // One of them gives up its place in a full group to a person.
    TC_GAME_API void MakeRoom(Group* group);

    // Somebody took the fighter out of the group. By its employer's hand it
    // stays out until invited back; by anybody else's, out of that group.
    TC_GAME_API void PutOut(ObjectGuid hireling, ObjectGuid by);
    TC_GAME_API void InviteBack(ObjectGuid hireling);
    TC_GAME_API bool IsPutOutByEmployer(ObjectGuid hireling);

    // Between the players behind two world objects - a pet, a totem or a trap
    // answers for its owner. Defined in Object.cpp, beside the open-world rules
    // it applies to the two employers.
    TC_GAME_API Relation Between(WorldObject const* a, WorldObject const* b);

    // Send a hireling's colours again to everybody near it. Unit::BuildValuesUpdate
    // computes them per viewer, and nothing dirties the fields when a viewer
    // joins or leaves the employer's party.
    TC_GAME_API void Recolour(Player* hireling);
}

#endif // TRINITYCORE_HIRELINGS_H
