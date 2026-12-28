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

#ifndef ETERNITY_DUNGEONS_H
#define ETERNITY_DUNGEONS_H

#include "InstanceScript.h"
#include "Position.h"
#include <span>
#include <vector>

// World of Warcraft: Forever's own dungeons. Every script here belongs to one
// of these maps, which only the Eternity realm has in its tables; on any other
// realm the names are registered and never used.
enum EternityDungeonMaps
{
    MAP_CITY_OF_DALARAN         = 2959,
    MAP_EXCAVATION_SITE         = 2998,
    MAP_RUINS_OF_LORDAERON      = 2999,
    MAP_HALL_OF_THANES          = 3065
};

struct EternityBoss
{
    uint32 BossId;
    uint32 Entry;
};

// Most bosses of these dungeons fight by SmartAI, which knows nothing of boss
// states. This follows them instead: dead = DONE, in a fight = IN_PROGRESS
// (looked at once a second), otherwise NOT_STARTED.
class EternityDungeonInstance : public InstanceScript
{
    public:
        EternityDungeonInstance(InstanceMap* map, std::span<EternityBoss const> bosses);

        void OnCreatureCreate(Creature* creature) override;
        void OnUnitDeath(Unit* unit) override;
        void Update(uint32 diff) override;

    private:
        std::span<EternityBoss const> const _bossEntries;
        std::vector<ObjectGuid> _bossGuids;     // as _bossEntries
        uint32 _sinceLook = 0;
};

// The undead that come in waves out of nowhere: calls them, sends them into the
// fight and tells when none of them is left.
class EternityWave
{
    public:
        void Clear() { _guids.clear(); }
        void Call(WorldObject* caller, uint32 entry, Position const& where);
        bool IsAlive(WorldObject const* caller) const;

    private:
        std::vector<ObjectGuid> _guids;
};

#endif // ETERNITY_DUNGEONS_H
