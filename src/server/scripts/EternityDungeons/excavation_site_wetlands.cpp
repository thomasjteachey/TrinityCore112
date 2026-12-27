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

// Excavation Site: Wetlands (map 2998). Saltspine, Shadetooth and the quest
// boss fight by SmartAI. The Relic Guardian sleeps in the last hall until
// somebody uses the Archival Panel beside it.

#include "ScriptMgr.h"
#include "eternity_dungeons.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"

enum ExcavationSite
{
    BOSS_SALTSPINE              = 0,
    BOSS_SHADETOOTH             = 1,
    BOSS_HIGHLAND_HORROR        = 2,
    BOSS_RELIC_GUARDIAN         = 3,
    MAX_EXCAVATION_SITE_BOSS    = 4,

    NPC_RELIC_GUARDIAN          = 260326,

    SAY_STABILIZATION           = 0,
    SAY_REACTIVATED             = 1,

    SPELL_ARCING_SMASH          = 8374,
    SPELL_KNOCK_AWAY            = 10101,
    SPELL_THUNDERCLAP           = 8078,
    SPELL_WAR_STOMP             = 11876,

    EVENT_ARCING_SMASH          = 1,
    EVENT_KNOCK_AWAY,
    EVENT_THUNDERCLAP,
    EVENT_WAR_STOMP
};

EternityBoss const ExcavationSiteBosses[] =
{
    { BOSS_SALTSPINE,       260322 },
    { BOSS_SHADETOOTH,      260325 },
    { BOSS_HIGHLAND_HORROR, 260808 }
};

class instance_eternity_excavation_site_wetlands : public InstanceMapScript
{
    public:
        instance_eternity_excavation_site_wetlands() : InstanceMapScript("instance_eternity_excavation_site_wetlands", MAP_EXCAVATION_SITE) { }

        struct instance_eternity_excavation_site_wetlands_InstanceMapScript : public EternityDungeonInstance
        {
            instance_eternity_excavation_site_wetlands_InstanceMapScript(InstanceMap* map) : EternityDungeonInstance(map, ExcavationSiteBosses)
            {
                SetHeaders("EESW");
                SetBossNumber(MAX_EXCAVATION_SITE_BOSS);
            }
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_eternity_excavation_site_wetlands_InstanceMapScript(map);
        }
};

// 260326 - Relic Guardian
// Wakes in two steps, both from the live capture: 7.7 seconds after the panel is
// used it can be fought, 8.7 seconds later it goes for the one who used it.
struct eternity_boss_relic_guardian : public BossAI
{
    eternity_boss_relic_guardian(Creature* creature) : BossAI(creature, BOSS_RELIC_GUARDIAN) { }

    void Reset() override
    {
        _Reset();
        _waker.Clear();
        me->SetReactState(REACT_PASSIVE);
        me->SetUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
    }

    void SetGUID(ObjectGuid const& guid, int32 /*id*/) override
    {
        if (!_waker.IsEmpty() || !me->IsAlive() || me->IsEngaged())
            return;

        _waker = guid;
        Talk(SAY_STABILIZATION);
        scheduler.Schedule(7700ms, [this](TaskContext context)
        {
            Talk(SAY_REACTIVATED);
            me->RemoveUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
            context.Schedule(8700ms, [this](TaskContext /*context*/) { Attack(); });
        });
    }

    void JustEngagedWith(Unit* who) override
    {
        me->SetReactState(REACT_AGGRESSIVE);    // a player may strike first
        scheduler.CancelAll();
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_ARCING_SMASH, 1500ms, 2500ms);
        events.ScheduleEvent(EVENT_KNOCK_AWAY, 16s, 18s);
        events.ScheduleEvent(EVENT_THUNDERCLAP, 20s, 22s);
        events.ScheduleEvent(EVENT_WAR_STOMP, 28s, 31s);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_ARCING_SMASH:
                DoCastVictim(SPELL_ARCING_SMASH);
                events.Repeat(10s, 24s);
                break;
            case EVENT_KNOCK_AWAY:
                DoCastVictim(SPELL_KNOCK_AWAY);
                events.Repeat(34s, 37s);
                break;
            case EVENT_THUNDERCLAP:
                DoCastSelf(SPELL_THUNDERCLAP);
                events.Repeat(16s, 18s);
                break;
            case EVENT_WAR_STOMP:
                DoCastSelf(SPELL_WAR_STOMP);
                events.Repeat(30s, 35s);
                break;
            default:
                break;
        }
    }

    void UpdateAI(uint32 diff) override
    {
        scheduler.Update(diff);
        BossAI::UpdateAI(diff);
    }

private:
    void Attack()
    {
        me->SetReactState(REACT_AGGRESSIVE);

        Unit* target = ObjectAccessor::GetPlayer(*me, _waker);
        if (!target || !target->IsAlive() || !me->IsWithinDistInMap(target, 100.0f))
            target = me->SelectNearestPlayer(40.0f);

        if (target)
            AttackStart(target);
        else
            Reset();                            // nobody is there: it sleeps again
    }

    ObjectGuid _waker;
};

// 640041 - Archival Panel
struct eternity_go_archival_panel : public GameObjectAI
{
    eternity_go_archival_panel(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* player) override
    {
        if (Creature* guardian = me->FindNearestCreature(NPC_RELIC_GUARDIAN, 60.0f))
            if (guardian->AI())
                guardian->AI()->SetGUID(player->GetGUID());

        // a button without a closing time stays pressed for good; a group that
        // lost the fight has to be able to press it again
        me->UseDoorOrButton(IN_MILLISECONDS * MINUTE);
        return true;
    }
};

void AddSC_eternity_excavation_site_wetlands()
{
    new instance_eternity_excavation_site_wetlands();
    RegisterCreatureAI(eternity_boss_relic_guardian);
    RegisterGameObjectAI(eternity_go_archival_panel);
}
