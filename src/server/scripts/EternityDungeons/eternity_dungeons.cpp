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

#include "eternity_dungeons.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "TemporarySummon.h"

EternityDungeonInstance::EternityDungeonInstance(InstanceMap* map, std::span<EternityBoss const> bosses)
    : InstanceScript(map), _bossEntries(bosses), _bossGuids(bosses.size())
{
}

void EternityDungeonInstance::OnCreatureCreate(Creature* creature)
{
    InstanceScript::OnCreatureCreate(creature);

    for (std::size_t i = 0; i < _bossEntries.size(); ++i)
        if (_bossEntries[i].Entry == creature->GetEntry())
            _bossGuids[i] = creature->GetGUID();
}

void EternityDungeonInstance::OnUnitDeath(Unit* unit)
{
    InstanceScript::OnUnitDeath(unit);

    for (std::size_t i = 0; i < _bossEntries.size(); ++i)
        if (_bossEntries[i].Entry == unit->GetEntry() && unit->GetTypeId() == TYPEID_UNIT)
            SetBossState(_bossEntries[i].BossId, DONE);
}

void EternityDungeonInstance::Update(uint32 diff)
{
    InstanceScript::Update(diff);

    _sinceLook += diff;
    if (_sinceLook < IN_MILLISECONDS)
        return;

    _sinceLook = 0;
    for (std::size_t i = 0; i < _bossEntries.size(); ++i)
    {
        uint32 const bossId = _bossEntries[i].BossId;
        if (_bossGuids[i].IsEmpty() || GetBossState(bossId) == DONE)
            continue;

        Creature* boss = instance->GetCreature(_bossGuids[i]);
        SetBossState(bossId, boss && boss->IsAlive() && boss->IsEngaged() ? IN_PROGRESS : NOT_STARTED);
    }
}

void EternityWave::Call(WorldObject* caller, uint32 entry, Position const& where)
{
    // left alone for two minutes they go away again
    TempSummon* summon = caller->SummonCreature(entry, where, TEMPSUMMON_TIMED_DESPAWN_OUT_OF_COMBAT, 2min);
    if (!summon)
        return;

    _guids.push_back(summon->GetGUID());
    if (CreatureAI* ai = summon->AI())
        ai->SetData(2, 1);                      // their SmartAI attacks the nearest player on this
}

bool EternityWave::IsAlive(WorldObject const* caller) const
{
    for (ObjectGuid const& guid : _guids)
        if (Creature* creature = ObjectAccessor::GetCreature(*caller, guid))
            if (creature->IsAlive())
                return true;

    return false;
}
