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

// The Ruins of Lordaeron (map 2999). The bosses fight by SmartAI; this file
// holds the two events that call undead in waves: the Warm Kindling, whose last
// guest is Viktor, and the ambush in which the Abandoned comes. Waves, places
// and spells are from ForeverCore's live capture; written anew.

#include "ScriptMgr.h"
#include "eternity_dungeons.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include <array>

enum RuinsOfLordaeron
{
    BOSS_WITHERFANG             = 0,
    BOSS_RATHMAEL               = 1,
    BOSS_THE_BARON              = 2,
    BOSS_THE_ABANDONED          = 3,
    BOSS_BJORK                  = 4,
    BOSS_VIKTOR                 = 5,
    MAX_RUINS_OF_LORDAERON_BOSS = 6,

    NPC_THE_ABANDONED           = 250631,
    NPC_VIKTOR                  = 256035,

    NPC_UNDEAD_SMALL            = 250618,
    NPC_UNDEAD_1                = 250624,
    NPC_UNDEAD_2                = 250626,
    NPC_UNDEAD_SWARM            = 250627,
    NPC_UNDEAD_3                = 250630,

    SPELL_AMBUSH_OPEN           = 1265983,      // these four are only seen, they do nothing
    SPELL_AMBUSH_CALL           = 1264413,
    SPELL_AMBUSH_WAVE_1         = 1264377,
    SPELL_AMBUSH_WAVE_2         = 1264400,
    SPELL_AMBUSH_WAVE_3         = 1264401
};

EternityBoss const RuinsOfLordaeronBosses[] =
{
    { BOSS_WITHERFANG,    250483 },
    { BOSS_RATHMAEL,      250657 },
    { BOSS_THE_BARON,     250660 },
    { BOSS_THE_ABANDONED, NPC_THE_ABANDONED },
    { BOSS_BJORK,         256097 },
    { BOSS_VIKTOR,        NPC_VIKTOR }
};

class instance_eternity_ruins_of_lordaeron : public InstanceMapScript
{
    public:
        instance_eternity_ruins_of_lordaeron() : InstanceMapScript("instance_eternity_ruins_of_lordaeron", MAP_RUINS_OF_LORDAERON) { }

        struct instance_eternity_ruins_of_lordaeron_InstanceMapScript : public EternityDungeonInstance
        {
            instance_eternity_ruins_of_lordaeron_InstanceMapScript(InstanceMap* map) : EternityDungeonInstance(map, RuinsOfLordaeronBosses)
            {
                SetHeaders("EROL");
                SetBossNumber(MAX_RUINS_OF_LORDAERON_BOSS);
            }
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_eternity_ruins_of_lordaeron_InstanceMapScript(map);
        }
};

struct WaveMember
{
    uint32 Entry;
    Position Where;
};

Position const KindlingWest  = { 1467.52f, 384.40f, 61.75f, 0.09f };
Position const KindlingNorth = { 1505.89f, 349.03f, 61.72f, 1.571f };
Position const ViktorPlace   = { 1504.06f, 388.26f, 61.60f, 3.14f };

std::vector<WaveMember> const KindlingWaves[] =
{
    { { NPC_UNDEAD_SMALL, KindlingWest }, { NPC_UNDEAD_SMALL, KindlingWest }, { NPC_UNDEAD_SMALL, KindlingWest } },
    { { NPC_UNDEAD_SMALL, KindlingNorth }, { NPC_UNDEAD_SMALL, KindlingNorth }, { NPC_UNDEAD_SMALL, KindlingNorth } },
    { { NPC_UNDEAD_SMALL, KindlingWest }, { NPC_UNDEAD_SMALL, KindlingWest }, { NPC_UNDEAD_3, KindlingNorth } },
    { { NPC_UNDEAD_1, KindlingWest }, { NPC_UNDEAD_2, KindlingNorth }, { NPC_UNDEAD_SMALL, KindlingNorth } },
    { { NPC_UNDEAD_3, KindlingWest }, { NPC_UNDEAD_2, KindlingNorth }, { NPC_UNDEAD_1, KindlingNorth } },
    { { NPC_VIKTOR, ViktorPlace } }
};

// 616225 - Warm Kindling
// Five waves, then Viktor. The next one comes when a wave is dead, at the latest
// after 40 seconds.
struct eternity_go_warm_kindling : public GameObjectAI
{
    eternity_go_warm_kindling(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* /*player*/) override
    {
        InstanceScript* instance = me->GetInstanceScript();
        if (_running || !instance || instance->GetBossState(BOSS_VIKTOR) == DONE)
            return true;

        _running = true;
        _next = 0;
        CallNext();
        return false;                           // the fire is lit as a button is pressed
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_running)
            return;

        _sinceLook += diff;
        _sinceWave += diff;
        if (_sinceLook < IN_MILLISECONDS)
            return;

        _sinceLook = 0;
        bool const alive = _wave.IsAlive(me);
        if (_next < std::size(KindlingWaves))
        {
            if (!alive || _sinceWave >= 40 * IN_MILLISECONDS)
                CallNext();
        }
        else if (!alive)
        {
            // over: with Viktor dead for good, without him the fire can be lit again
            _running = false;
            if (InstanceScript* instance = me->GetInstanceScript())
                if (instance->GetBossState(BOSS_VIKTOR) != DONE)
                    me->ResetDoorOrButton();
        }
    }

private:
    void CallNext()
    {
        // nobody left to fight: the event ends
        if (_next && !me->SelectNearestPlayer(100.0f))
        {
            _next = std::size(KindlingWaves);
            return;
        }

        _wave.Clear();                          // those of an older wave fight on
        for (WaveMember const& member : KindlingWaves[_next])
            _wave.Call(me, member.Entry, member.Where);

        ++_next;
        _sinceWave = 0;
    }

    EternityWave _wave;
    bool _running = false;
    std::size_t _next = 0;
    uint32 _sinceWave = 0;
    uint32 _sinceLook = 0;
};

std::vector<WaveMember> const AmbushWaves[] =
{
    {
        { NPC_UNDEAD_SMALL, { 1548.99f, 343.74f, 61.76f, 0.341f } },
        { NPC_UNDEAD_SMALL, { 1551.02f, 346.38f, 61.76f, 0.341f } },
        { NPC_UNDEAD_SMALL, { 1553.99f, 342.22f, 61.79f, 0.136f } },
        { NPC_UNDEAD_SMALL, { 1558.84f, 344.20f, 61.76f, 0.233f } },
        { NPC_UNDEAD_SMALL, { 1619.32f, 393.05f, 62.49f, 4.073f } },
        { NPC_UNDEAD_SMALL, { 1621.65f, 391.09f, 62.69f, 4.437f } },
        { NPC_UNDEAD_SMALL, { 1622.90f, 396.84f, 62.49f, 4.180f } },
        { NPC_UNDEAD_SMALL, { 1626.79f, 392.83f, 62.49f, 3.155f } }
    },
    {
        { NPC_UNDEAD_SWARM, { 1585.65f, 364.27f, 61.72f, 0.0f   } },
        { NPC_UNDEAD_SWARM, { 1586.16f, 358.15f, 61.72f, 0.424f } },
        { NPC_UNDEAD_SWARM, { 1591.46f, 348.04f, 61.72f, 1.352f } },
        { NPC_UNDEAD_SWARM, { 1593.44f, 371.22f, 61.72f, 5.224f } }
    },
    {
        { NPC_UNDEAD_2,     { 1618.27f, 393.95f, 62.43f, 4.221f } },
        { NPC_UNDEAD_3,     { 1621.80f, 391.40f, 62.44f, 3.918f } },
        { NPC_UNDEAD_1,     { 1560.15f, 344.06f, 61.70f, 0.268f } }
    },
    {
        { NPC_THE_ABANDONED, { 1601.37f, 340.69f, 69.49f, 1.272f } }
    }
};

std::array<uint32, 4> const AmbushSpells = { SPELL_AMBUSH_WAVE_1, SPELL_AMBUSH_WAVE_2, SPELL_AMBUSH_WAVE_3, SPELL_AMBUSH_CALL };

// The invisible stalker at the statue (one spawn of 255159 has this script).
// Whoever comes near calls three waves and then the Abandoned.
struct eternity_npc_statue_stalker : public ScriptedAI
{
    eternity_npc_statue_stalker(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        me->SetReactState(REACT_PASSIVE);
    }

    void UpdateAI(uint32 diff) override
    {
        _scheduler.Update(diff);

        _sinceLook += diff;
        _sinceWave += diff;
        if (_sinceLook < IN_MILLISECONDS)
            return;

        _sinceLook = 0;
        InstanceScript* instance = me->GetInstanceScript();
        if (!instance || instance->GetBossState(BOSS_THE_ABANDONED) == DONE)
            return;

        if (!_running)
        {
            Player* player = me->SelectNearestPlayer(25.0f);
            if (!player || player->IsGameMaster())      // no line of sight: he stands inside the statue
                return;

            _running = true;
            _next = 0;
            DoCastSelf(SPELL_AMBUSH_OPEN);
            DoCastSelf(SPELL_AMBUSH_CALL);
            CallNext();
            return;
        }

        if (_calling)
            return;

        bool const alive = _wave.IsAlive(me);
        if (_next == std::size(AmbushWaves))
        {
            if (!alive)
                _running = false;               // he went away unbeaten: the trap is set again
        }
        else if (!alive || _sinceWave >= 90 * IN_MILLISECONDS)
        {
            if (me->SelectNearestPlayer(100.0f))
                CallNext();
            else
                _running = false;
        }
    }

private:
    void CallNext()
    {
        DoCastSelf(AmbushSpells[_next]);
        if (AmbushWaves[_next].front().Entry == NPC_THE_ABANDONED)
        {
            _calling = true;                    // the statue breaks before he is out
            _scheduler.Schedule(5700ms, [this](TaskContext /*context*/)
            {
                _calling = false;
                Summon();
            });
            return;
        }

        Summon();
    }

    void Summon()
    {
        _wave.Clear();
        for (WaveMember const& member : AmbushWaves[_next])
            _wave.Call(me, member.Entry, member.Where);

        ++_next;
        _sinceWave = 0;
    }

    TaskScheduler _scheduler;
    EternityWave _wave;
    bool _running = false;
    bool _calling = false;
    std::size_t _next = 0;
    uint32 _sinceWave = 0;
    uint32 _sinceLook = 0;
};

void AddSC_eternity_ruins_of_lordaeron()
{
    new instance_eternity_ruins_of_lordaeron();
    RegisterGameObjectAI(eternity_go_warm_kindling);
    RegisterCreatureAI(eternity_npc_statue_stalker);
}
