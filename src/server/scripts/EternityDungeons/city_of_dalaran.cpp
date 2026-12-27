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

// The City of Dalaran (map 2959). Timers, summoning places and the order of the
// abilities are read from combat logs of the live game by Efficient Games
// (https://efficient.games, CC BY 4.0); where no source gives a number the
// comment says "guess". The way in is a grate outside the crater, on map 0.

#include "ScriptMgr.h"
#include "eternity_dungeons.h"
#include "Containers.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <cmath>
#include <list>
#include <sstream>
#include <vector>

enum CityOfDalaran
{
    BOSS_ARCANE_ANOMALY         = 0,
    BOSS_FEL_ANCIENT            = 1,
    BOSS_MANA_DEVOURER          = 2,
    BOSS_ARCANIC_ENIGMA         = 3,
    BOSS_UNSTABLE_SENTINEL      = 4,
    BOSS_LYN_THE_IGNORED        = 5,
    BOSS_ATREXIS                = 6,
    BOSS_SHADE_OF_THE_ARCHMAGE  = 7,
    MAX_CITY_OF_DALARAN_BOSS    = 8,

    DATA_BARRIER                = 1,            // the Prismatic Doors around the Fel Ancient are gone
    DATA_UPPER_PORTAL           = 2,            // Modera has opened the way to the last boss

    NPC_LYN_THE_IGNORED         = 247032,
    NPC_RAISED_SKELETON         = 269133,
    NPC_ARCANE_MANALING         = 269467,
    NPC_SPHERE_OF_MANA          = 15214,        // Invisible Stalker, wearing SPELL_SPHERE_LOOK

    GO_PRISMATIC_DOOR           = 555247,
    GO_CITY_DOOR                = 665036,
    GO_SUMMONING_CIRCLE         = 665209,

    ITEM_DALARAN_SEWER_KEY      = 277507,

    EVENT_RITUAL_BURN           = 105218,       // sent by the Tome of Dalaran

    SPELL_RITUAL_CIRCLE         = 1303315,
    SPELL_UPPER_PORTAL          = 1263296
};

DoorData const CityOfDalaranDoors[] =
{
    { GO_CITY_DOOR, BOSS_ATREXIS, DOOR_TYPE_PASSAGE },  // guess: from the sewers into the city once he is dead
    { 0,            0,            DOOR_TYPE_ROOM    }   // END
};

Position const LynPlace = { 226.93f, 175.73f, 59.29f, 5.79f };
WorldLocation const SewerEntrance(MAP_CITY_OF_DALARAN, 309.8f, 384.0f, 67.5f, 3.90f);

constexpr float RITUAL_CIRCLE_RADIUS = 5.0f;    // guess

class instance_eternity_city_of_dalaran : public InstanceMapScript
{
    public:
        instance_eternity_city_of_dalaran() : InstanceMapScript("instance_eternity_city_of_dalaran", MAP_CITY_OF_DALARAN) { }

        struct instance_eternity_city_of_dalaran_InstanceMapScript : public InstanceScript
        {
            instance_eternity_city_of_dalaran_InstanceMapScript(InstanceMap* map) : InstanceScript(map)
            {
                SetHeaders("ECOD");
                SetBossNumber(MAX_CITY_OF_DALARAN_BOSS);
                LoadDoorData(CityOfDalaranDoors);
            }

            void OnGameObjectCreate(GameObject* go) override
            {
                InstanceScript::OnGameObjectCreate(go);

                if (go->GetEntry() == GO_PRISMATIC_DOOR)
                {
                    _barrier.push_back(go->GetGUID());
                    if (_barrierDown)
                        go->DespawnOrUnsummon(100ms, 24h * 30);
                }
                else if (go->GetEntry() == GO_SUMMONING_CIRCLE)
                    _circle = go->GetGUID();
            }

            void SetData(uint32 type, uint32 /*data*/) override
            {
                if (type == DATA_BARRIER && !_barrierDown)
                {
                    _barrierDown = true;
                    for (ObjectGuid const& guid : _barrier)
                        if (GameObject* door = instance->GetGameObject(guid))
                            door->DespawnOrUnsummon(0ms, 24h * 30);     // longer than any instance lives
                }
                else if (type == DATA_UPPER_PORTAL && !_upperPortal)
                    _upperPortal = true;
                else
                    return;

                SaveToDB();
            }

            uint32 GetData(uint32 type) const override
            {
                switch (type)
                {
                    case DATA_BARRIER:      return _barrierDown;
                    case DATA_UPPER_PORTAL: return _upperPortal;
                    default:                return 0;
                }
            }

            // The Tome of Dalaran, burnt in the circle, calls Lyn the Ignored.
            // The object given here is what the spell was aimed at, which is
            // nothing: so look whether somebody stands there.
            void ProcessEvent(WorldObject* /*target*/, uint32 eventId) override
            {
                if (eventId != EVENT_RITUAL_BURN || GetBossState(BOSS_LYN_THE_IGNORED) == DONE)
                    return;

                GameObject* circle = instance->GetGameObject(_circle);
                if (!circle || !AnyPlayerNear(circle, RITUAL_CIRCLE_RADIUS + 3.0f))
                    return;

                if (Creature* lyn = instance->GetCreature(_lyn))
                    if (lyn->IsAlive())
                        return;

                if (TempSummon* lyn = instance->SummonCreature(NPC_LYN_THE_IGNORED, LynPlace))
                    _lyn = lyn->GetGUID();
            }

            // Whoever stands in the circle is shown so
            void Update(uint32 diff) override
            {
                InstanceScript::Update(diff);

                _sinceLook += diff;
                if (_sinceLook < IN_MILLISECONDS)
                    return;

                _sinceLook = 0;
                GameObject* circle = instance->GetGameObject(_circle);
                if (!circle)
                    return;

                for (MapReference const& ref : instance->GetPlayers())
                {
                    Player* player = ref.GetSource();
                    if (!player)
                        continue;

                    bool const inside = player->IsAlive() && player->IsWithinDist(circle, RITUAL_CIRCLE_RADIUS);
                    if (inside == player->HasAura(SPELL_RITUAL_CIRCLE))
                        continue;

                    if (inside)
                        player->CastSpell(player, SPELL_RITUAL_CIRCLE, true);
                    else
                        player->RemoveAurasDueToSpell(SPELL_RITUAL_CIRCLE);
                }
            }

            void OnPlayerLeave(Player* player) override
            {
                player->RemoveAurasDueToSpell(SPELL_RITUAL_CIRCLE);
            }

            void WriteSaveDataMore(std::ostringstream& data) override
            {
                data << uint32(_barrierDown) << ' ' << uint32(_upperPortal);
            }

            void ReadSaveDataMore(std::istringstream& data) override
            {
                uint32 barrierDown = 0, upperPortal = 0;
                data >> barrierDown >> upperPortal;
                _barrierDown = barrierDown != 0;
                _upperPortal = upperPortal != 0;
            }

        private:
            bool AnyPlayerNear(WorldObject const* object, float distance) const
            {
                for (MapReference const& ref : instance->GetPlayers())
                    if (Player* player = ref.GetSource())
                        if (player->IsAlive() && player->IsWithinDist(object, distance))
                            return true;

                return false;
            }

            std::vector<ObjectGuid> _barrier;
            ObjectGuid _circle;
            ObjectGuid _lyn;
            bool _barrierDown = false;
            bool _upperPortal = false;
            uint32 _sinceLook = 0;
        };

        InstanceScript* GetInstanceScript(InstanceMap* map) const override
        {
            return new instance_eternity_city_of_dalaran_InstanceMapScript(map);
        }
};

// ---------------------------------------------------------------- bosses

// How many of them the boss may have before it stops calling more
static uint32 CountAlive(Creature const* boss, SummonList const& summons, uint32 entry)
{
    uint32 count = 0;
    for (ObjectGuid const& guid : summons)
        if (guid.GetEntry() == entry)
            if (Creature* summon = ObjectAccessor::GetCreature(*boss, guid))
                if (summon->IsAlive())
                    ++count;
    return count;
}

// 247126 - Atrexis the Grave Knight
struct eternity_boss_atrexis : public BossAI
{
    enum
    {
        SAY_WORK                = 0,            // five lines while he works, groups 0 to 4
        SAY_AGGRO               = 5,
        SAY_DEATH               = 6,

        SPELL_THRASH            = 3391,
        SPELL_DISARM            = 6713,
        SPELL_STRIKE            = 12057,
        SPELL_UNHOLY_FRENZY     = 1303264,
        SPELL_RAISE_DEAD        = 1303266,

        EVENT_RAISE_DEAD        = 1,
        EVENT_STRIKE,
        EVENT_THRASH,
        EVENT_UNHOLY_FRENZY,
        EVENT_DISARM,

        MAX_SKELETONS           = 6             // guess
    };

    eternity_boss_atrexis(Creature* creature) : BossAI(creature, BOSS_ATREXIS) { }

    void Reset() override
    {
        _Reset();
        scheduler.Schedule(10s, 20s, [this](TaskContext context)
        {
            Talk(SAY_WORK + _line);
            _line = (_line + 1) % SAY_AGGRO;
            context.Repeat(30s, 60s);           // guess
        });
    }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        scheduler.CancelAll();
        Talk(SAY_AGGRO);
        events.ScheduleEvent(EVENT_RAISE_DEAD, 5s);
        events.ScheduleEvent(EVENT_STRIKE, 7s);
        events.ScheduleEvent(EVENT_THRASH, 7500ms);
        events.ScheduleEvent(EVENT_UNHOLY_FRENZY, 10700ms);
        events.ScheduleEvent(EVENT_DISARM, 15500ms);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _JustDied();
        Talk(SAY_DEATH);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_RAISE_DEAD:
                if (CountAlive(me, summons, NPC_RAISED_SKELETON) < MAX_SKELETONS)
                    DoCastSelf(SPELL_RAISE_DEAD);
                events.Repeat(15700ms);
                break;
            case EVENT_STRIKE:
                DoCastVictim(SPELL_STRIKE);
                events.Repeat(2400ms, 4900ms);
                break;
            case EVENT_THRASH:
                DoCastSelf(SPELL_THRASH);
                events.Repeat(3600ms, 4900ms);
                break;
            case EVENT_UNHOLY_FRENZY:
                for (ObjectGuid const& guid : summons)
                {
                    Creature* skeleton = ObjectAccessor::GetCreature(*me, guid);
                    if (skeleton && skeleton->IsAlive() && !skeleton->HasAura(SPELL_UNHOLY_FRENZY))
                    {
                        DoCast(skeleton, SPELL_UNHOLY_FRENZY);
                        break;
                    }
                }
                events.Repeat(13400ms);
                break;
            case EVENT_DISARM:
                DoCastVictim(SPELL_DISARM);
                events.Repeat(45s, 50s);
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
    uint8 _line = 0;
};

// 247032 - Lyn the Ignored
struct eternity_boss_lyn : public BossAI
{
    enum
    {
        SPELL_SHADOW_BOLT_VOLLEY = 17228,
        SPELL_RAISE_DEAD        = 1303266,
        SPELL_CURSE_OF_THORNS   = 1304473,

        EVENT_CURSE_OF_THORNS   = 1,
        EVENT_SHADOW_BOLT_VOLLEY,
        EVENT_RAISE_DEAD
    };

    eternity_boss_lyn(Creature* creature) : BossAI(creature, BOSS_LYN_THE_IGNORED) { }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_CURSE_OF_THORNS, 3s);
        events.ScheduleEvent(EVENT_SHADOW_BOLT_VOLLEY, 8s);
        events.ScheduleEvent(EVENT_RAISE_DEAD, 12s);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_CURSE_OF_THORNS:
                DoCastVictim(SPELL_CURSE_OF_THORNS);
                events.Repeat(35s, 40s);
                break;
            case EVENT_SHADOW_BOLT_VOLLEY:
                DoCastSelf(SPELL_SHADOW_BOLT_VOLLEY);
                events.Repeat(15s, 18s);
                break;
            case EVENT_RAISE_DEAD:
                DoCastSelf(SPELL_RAISE_DEAD);
                events.Repeat(35s, 40s);
                break;
            default:
                break;
        }
    }
};

// 245999 - Arcane Anomaly
// Focal Blast: three seconds of warning, then six seconds of a beam that sweeps
// the room while the boss stands still.
struct eternity_boss_arcane_anomaly : public BossAI
{
    enum
    {
        SPELL_ARCANE_BOLT       = 1240682,
        SPELL_FOCAL_BLAST       = 1241501,

        EVENT_ARCANE_BOLT       = 1,
        EVENT_FOCAL_BLAST
    };

    eternity_boss_arcane_anomaly(Creature* creature) : BossAI(creature, BOSS_ARCANE_ANOMALY)
    {
        scheduler.ClearValidator();             // BossAI holds its tasks back during a cast, but the beam is one
    }

    void Reset() override
    {
        _Reset();
        EndBeam();
    }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_ARCANE_BOLT, 7s);
        events.ScheduleEvent(EVENT_FOCAL_BLAST, 10600ms);
    }

    void OnSpellCast(SpellInfo const* spell) override
    {
        if (spell->Id != SPELL_FOCAL_BLAST)
            return;

        // it turns either way by some 40 degrees a second (guess)
        float const step = (roll_chance_i(50) ? 10.0f : -10.0f) * float(M_PI) / 180.0f;
        me->SetReactState(REACT_PASSIVE);
        me->AttackStop();
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MoveIdle();
        scheduler.Schedule(250ms, [this, step](TaskContext context)
        {
            float const facing = Position::NormalizeOrientation(me->GetOrientation() + step);
            me->SetFacingTo(facing);
            me->UpdateOrientation(facing);
            if (context.GetRepeatCounter() < 23)
                context.Repeat(250ms);
            else
                EndBeam();
        });
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_ARCANE_BOLT:
                DoCastVictim(SPELL_ARCANE_BOLT);
                events.Repeat(13400ms, 19600ms);
                break;
            case EVENT_FOCAL_BLAST:
                DoCastSelf(SPELL_FOCAL_BLAST);
                events.Repeat(19600ms);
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
    void EndBeam()
    {
        me->SetReactState(REACT_AGGRESSIVE);
    }
};

// 246016 - Arcanic Enigma
struct eternity_boss_arcanic_enigma : public BossAI
{
    enum
    {
        SPELL_SILENCE           = 8988,
        SPELL_MANAMORPH         = 1240869,
        SPELL_SUMMON_MANALING   = 1304455,

        EVENT_SILENCE           = 1,
        EVENT_MANAMORPH,
        EVENT_SUMMON_MANALING,

        MAX_MANALINGS           = 10            // guess
    };

    eternity_boss_arcanic_enigma(Creature* creature) : BossAI(creature, BOSS_ARCANIC_ENIGMA) { }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        me->CallForHelp(20.0f);                 // the two Mana Phantoms beside it
        events.ScheduleEvent(EVENT_SILENCE, 5500ms);
        events.ScheduleEvent(EVENT_SUMMON_MANALING, 11s);
        events.ScheduleEvent(EVENT_MANAMORPH, 11s, 12s);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_SILENCE:
                DoCastSelf(SPELL_SILENCE);
                events.Repeat(37s);
                break;
            case EVENT_MANAMORPH:
                // never the one it is fighting, unless he is alone
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 30.0f, true, false))
                    DoCast(target, SPELL_MANAMORPH);
                else
                    DoCastVictim(SPELL_MANAMORPH);
                events.Repeat(16900ms, 19500ms);
                break;
            case EVENT_SUMMON_MANALING:
                if (CountAlive(me, summons, NPC_ARCANE_MANALING) < MAX_MANALINGS)
                    DoCastSelf(SPELL_SUMMON_MANALING);
                events.Repeat(15700ms, 16100ms);
                break;
            default:
                break;
        }
    }
};

// 246017 - Unstable Sentinel
struct eternity_boss_unstable_sentinel : public BossAI
{
    enum
    {
        SPELL_ARCING_SMASH      = 16169,
        SPELL_MALFUNCTION       = 1241329,

        EVENT_ARCING_SMASH      = 1,
        EVENT_MALFUNCTION
    };

    eternity_boss_unstable_sentinel(Creature* creature) : BossAI(creature, BOSS_UNSTABLE_SENTINEL) { }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_ARCING_SMASH, 5s);
        events.ScheduleEvent(EVENT_MALFUNCTION, 11s);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_ARCING_SMASH:
                DoCastVictim(SPELL_ARCING_SMASH);
                events.Repeat(11s, 16s);
                break;
            case EVENT_MALFUNCTION:
                DoCastSelf(SPELL_MALFUNCTION);
                events.Repeat(25600ms, 28100ms);
                break;
            default:
                break;
        }
    }
};

// 246008 - Mana Devourer
struct eternity_boss_mana_devourer : public BossAI
{
    enum
    {
        SPELL_DRAIN_VITALITY    = 1240738,
        SPELL_DEBILITATE        = 1240750,

        EVENT_DRAIN_VITALITY    = 1,
        EVENT_DEBILITATE
    };

    eternity_boss_mana_devourer(Creature* creature) : BossAI(creature, BOSS_MANA_DEVOURER) { }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        me->CallForHelp(35.0f);                 // every guide says: clear the room first
        events.ScheduleEvent(EVENT_DRAIN_VITALITY, 6s);
        events.ScheduleEvent(EVENT_DEBILITATE, 20600ms);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_DRAIN_VITALITY:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 30.0f, true))
                    DoCast(target, SPELL_DRAIN_VITALITY);
                events.Repeat(10200ms, 15800ms);
                break;
            case EVENT_DEBILITATE:
                DoCastSelf(SPELL_DEBILITATE);
                events.Repeat(17100ms);
                break;
            default:
                break;
        }
    }
};

// 246003 - Fel Ancient
struct eternity_boss_fel_ancient : public BossAI
{
    enum
    {
        SPELL_TRAMPLE           = 1240687,
        SPELL_ENTANGLE          = 1240688,
        SPELL_FEL_TIMBERS       = 1240692,

        EVENT_ENTANGLE          = 1,
        EVENT_TRAMPLE,
        EVENT_FEL_TIMBERS
    };

    eternity_boss_fel_ancient(Creature* creature) : BossAI(creature, BOSS_FEL_ANCIENT) { }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_ENTANGLE, 5300ms);
        events.ScheduleEvent(EVENT_TRAMPLE, 10100ms);
        events.ScheduleEvent(EVENT_FEL_TIMBERS, 15s);
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_ENTANGLE:
                DoCastSelf(SPELL_ENTANGLE);
                events.Repeat(15800ms);
                break;
            case EVENT_TRAMPLE:
                DoCastSelf(SPELL_TRAMPLE);
                events.Repeat(11s, 12300ms);
                break;
            case EVENT_FEL_TIMBERS:
                DoCastSelf(SPELL_FEL_TIMBERS);
                events.Repeat(25700ms);
                break;
            default:
                break;
        }
    }
};

// 1240692 - Fel Timbers
// Two of the players are chosen; three seconds later the timbers strike where
// they stood and the place stays poisoned.
class spell_eternity_fel_timbers : public SpellScript
{
    PrepareSpellScript(spell_eternity_fel_timbers);

    enum
    {
        SPELL_FEL_TIMBERS_STRIKE = 1240706,
        SPELL_FEL_TIMBERS_FUMES = 1240707
    };

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_FEL_TIMBERS_STRIKE, SPELL_FEL_TIMBERS_FUMES });
    }

    void SelectTargets(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* target) { return target->GetTypeId() != TYPEID_PLAYER; });
        Trinity::Containers::RandomResize(targets, 2);
    }

    void HandleHit(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Position const place = GetHitUnit()->GetPosition();
        caster->m_Events.AddEventAtOffset([caster, place]()
        {
            if (!caster->IsAlive())
                return;

            caster->CastSpell(place, SPELL_FEL_TIMBERS_STRIKE, true);
            caster->CastSpell(place, SPELL_FEL_TIMBERS_FUMES, true);
        }, 3s);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_eternity_fel_timbers::SelectTargets, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget += SpellEffectFn(spell_eternity_fel_timbers::HandleHit, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 246020 - Shade of the Archmage
// Bounding Mana: a sphere flies from the Shade to where its target stood and
// back; whoever it touches on the way takes the damage and is silenced.
struct eternity_boss_shade_of_the_archmage : public BossAI
{
    enum
    {
        SPELL_ARCANE_BOLT       = 1241506,
        SPELL_BOUNDING_MANA     = 1241515,
        SPELL_BOUNDING_MANA_HIT = 1241523,
        SPELL_SLOW              = 1303350,
        SPELL_MASS_POLYMORPH    = 1303598,
        SPELL_EVOCATION         = 1303599,
        SPELL_ARCANE_EXPLOSION  = 1304398,
        SPELL_SPHERE_LOOK       = 1603001,

        EVENT_ARCANE_BOLT       = 1,
        EVENT_BOUNDING_MANA,
        EVENT_ARCANE_EXPLOSION,
        EVENT_SLOW,
        EVENT_MASS_POLYMORPH,
        EVENT_EVOCATION
    };

    static constexpr float ROOM_RADIUS = 32.0f;
    static constexpr float SPHERE_SPEED = 14.0f;    // yards a second, guess
    static constexpr float SPHERE_RADIUS = 2.5f;    // guess

    eternity_boss_shade_of_the_archmage(Creature* creature) : BossAI(creature, BOSS_SHADE_OF_THE_ARCHMAGE)
    {
        scheduler.ClearValidator();             // BossAI holds its tasks back during a cast, and the Shade casts all the time
    }

    void Reset() override
    {
        _Reset();
        _hit.clear();
    }

    // it fights from where it stands and closes in only on those out of reach
    void AttackStart(Unit* who) override
    {
        AttackStartCaster(who, 25.0f);
    }

    void JustEngagedWith(Unit* who) override
    {
        _JustEngagedWith(who);
        events.ScheduleEvent(EVENT_ARCANE_BOLT, 500ms);
        events.ScheduleEvent(EVENT_ARCANE_EXPLOSION, 6s, 19500ms);
        events.ScheduleEvent(EVENT_BOUNDING_MANA, 12200ms);
        events.ScheduleEvent(EVENT_SLOW, 20700ms);
        events.ScheduleEvent(EVENT_MASS_POLYMORPH, 45s);
    }

    void JustSummoned(Creature* summon) override
    {
        if (summon->GetEntry() == NPC_SPHERE_OF_MANA)
            summons.Summon(summon);             // not one to fight
        else
            BossAI::JustSummoned(summon);
    }

    void SpellHitTarget(WorldObject* target, SpellInfo const* spell) override
    {
        if (spell->Id == SPELL_BOUNDING_MANA)
            SendSphere(target->GetPosition());
    }

    void ExecuteEvent(uint32 eventId) override
    {
        switch (eventId)
        {
            case EVENT_ARCANE_BOLT:
                DoCastVictim(SPELL_ARCANE_BOLT);
                events.Repeat(2400ms);
                break;
            case EVENT_BOUNDING_MANA:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                    DoCast(target, SPELL_BOUNDING_MANA);
                events.Repeat(23100ms, 24300ms);
                break;
            case EVENT_ARCANE_EXPLOSION:
                DoCastSelf(SPELL_ARCANE_EXPLOSION);
                events.Repeat(11s, 20700ms);
                break;
            case EVENT_SLOW:
                DoCastSelf(SPELL_SLOW);
                events.Repeat(30500ms, 34100ms);
                break;
            case EVENT_MASS_POLYMORPH:
                DoCastSelf(SPELL_MASS_POLYMORPH);
                events.ScheduleEvent(EVENT_EVOCATION, 2400ms);
                events.Repeat(45s);
                break;
            case EVENT_EVOCATION:
                DoCastSelf(SPELL_EVOCATION);
                break;
            default:
                break;
        }
    }

    void UpdateAI(uint32 diff) override
    {
        // the room is its prison: whoever leaves it ends the fight
        if (me->IsEngaged() && !me->IsInEvadeMode() && me->GetDistance(me->GetHomePosition()) > ROOM_RADIUS)
        {
            EnterEvadeMode(EVADE_REASON_BOUNDARY);
            return;
        }

        scheduler.Update(diff);
        BossAI::UpdateAI(diff);
    }

private:
    void SendSphere(Position const& target)
    {
        Position start = me->GetPosition();
        start.m_positionZ += 1.0f;
        Position turn = target;
        turn.m_positionZ += 1.0f;

        Milliseconds const way(uint32(start.GetExactDist(turn) / SPHERE_SPEED * 1000.0f) + 100);
        TempSummon* sphere = me->SummonCreature(NPC_SPHERE_OF_MANA, start, TEMPSUMMON_TIMED_DESPAWN, way * 2 + 200ms);
        if (!sphere)
            return;

        sphere->SetReactState(REACT_PASSIVE);
        sphere->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE);
        sphere->SetDisableGravity(true);
        sphere->SetSpeed(MOVE_RUN, SPHERE_SPEED);
        sphere->SetSpeed(MOVE_WALK, SPHERE_SPEED);
        sphere->CastSpell(sphere, SPELL_SPHERE_LOOK, true);
        sphere->GetMotionMaster()->MovePoint(1, turn, false);

        ObjectGuid const guid = sphere->GetGUID();
        _hit.clear();
        scheduler.Schedule(way, [this, guid, start](TaskContext /*context*/)
        {
            if (Creature* returning = ObjectAccessor::GetCreature(*me, guid))
                returning->GetMotionMaster()->MovePoint(2, start, false);
            _hit.clear();                       // it can touch the same player again on the way back
        });
        scheduler.Schedule(100ms, [this, guid](TaskContext context)
        {
            if (TouchPlayers(guid))
                context.Repeat(100ms);
        });
    }

    bool TouchPlayers(ObjectGuid const& guid)
    {
        Creature* sphere = ObjectAccessor::GetCreature(*me, guid);
        if (!sphere || !me->IsAlive())
            return false;

        std::vector<Player*> touched;
        for (MapReference const& ref : me->GetMap()->GetPlayers())
            if (Player* player = ref.GetSource())
                if (player->IsAlive() && !player->IsGameMaster() && !_hit.count(player->GetGUID())
                    && player->GetExactDist2d(sphere) <= SPHERE_RADIUS && std::fabs(player->GetPositionZ() - sphere->GetPositionZ()) < 5.0f)
                    touched.push_back(player);

        for (Player* player : touched)
        {
            _hit.insert(player->GetGUID());
            me->CastSpell(player, SPELL_BOUNDING_MANA_HIT, true);
        }
        return true;
    }

    GuidSet _hit;
};

// ---------------------------------------------------------------- people

// What an NPC says when it has nothing more to offer
static void ShowTextOnly(Player* player, Creature* creature)
{
    ClearGossipMenuFor(player);
    if (creature->IsQuestGiver())
        player->PrepareQuestMenu(creature->GetGUID());
    SendGossipMenuFor(player, player->GetGossipTextId(creature), creature);
}

// 246694, 246704, 246708, 246736 - the mages who hold the barrier around the Fel Ancient
struct eternity_npc_barrier_mage : public ScriptedAI
{
    eternity_npc_barrier_mage(Creature* creature) : ScriptedAI(creature) { }

    bool OnGossipHello(Player* player) override
    {
        InstanceScript* instance = me->GetInstanceScript();
        if (instance && !instance->GetData(DATA_BARRIER))
            return false;                       // the menu of the database, with its option

        ShowTextOnly(player, me);
        return true;
    }

    bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 /*gossipListId*/) override
    {
        CloseGossipMenuFor(player);
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->SetData(DATA_BARRIER, 1);
        return true;
    }
};

// 246748 - Archmage Modera
// Opens the portal to the upper level. Of the logged runs only one left a boss
// other than Lyn alive, the Arcanic Enigma; so she asks (guess) for the two that
// guard the way to her.
struct eternity_npc_archmage_modera : public ScriptedAI
{
    eternity_npc_archmage_modera(Creature* creature) : ScriptedAI(creature) { }

    void JustAppeared() override
    {
        // an instance loaded again: the portal was open
        InstanceScript* instance = me->GetInstanceScript();
        if (instance && instance->GetData(DATA_UPPER_PORTAL))
            _scheduler.Schedule(2s, [this](TaskContext /*context*/) { DoCastSelf(SPELL_UPPER_PORTAL); });
    }

    bool OnGossipHello(Player* player) override
    {
        InstanceScript* instance = me->GetInstanceScript();
        if (instance && !instance->GetData(DATA_UPPER_PORTAL) && instance->GetBossState(BOSS_MANA_DEVOURER) == DONE
            && instance->GetBossState(BOSS_FEL_ANCIENT) == DONE)
            return false;

        ShowTextOnly(player, me);
        return true;
    }

    bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 /*gossipListId*/) override
    {
        CloseGossipMenuFor(player);
        InstanceScript* instance = me->GetInstanceScript();
        if (!instance || instance->GetData(DATA_UPPER_PORTAL))
            return true;

        instance->SetData(DATA_UPPER_PORTAL, 1);
        DoCastSelf(SPELL_UPPER_PORTAL);
        return true;
    }

    void UpdateAI(uint32 diff) override
    {
        _scheduler.Update(diff);
        ScriptedAI::UpdateAI(diff);
    }

private:
    TaskScheduler _scheduler;
};

// ---------------------------------------------------------------- the way in

// 656283 - Sewer Grate, on map 0
// One key opens it for the group. The dead whose body lies inside only have to
// walk up to it, as they walk into the portal of any other dungeon.
struct eternity_go_dalaran_sewer_grate : public GameObjectAI
{
    eternity_go_dalaran_sewer_grate(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* player) override
    {
        if (player->IsAlive() && !HasKey(player))
        {
            player->GetSession()->SendNotification("Requires Dalaran Sewer Key");
            return true;
        }

        Enter(player);
        return false;
    }

    void UpdateAI(uint32 diff) override
    {
        _sinceLook += diff;
        if (_sinceLook < IN_MILLISECONDS)
            return;

        _sinceLook = 0;
        std::list<Player*> players;
        me->GetPlayerListInGrid(players, 5.0f, false);
        for (Player* player : players)
            if (!player->IsAlive() && player->HasCorpse() && player->GetCorpseLocation().GetMapId() == MAP_CITY_OF_DALARAN)
                player->m_Events.AddEventAtOffset([player]() { Enter(player); }, 1ms);
    }

private:
    bool HasKey(Player* player) const
    {
        if (player->IsGameMaster() || player->HasItemCount(ITEM_DALARAN_SEWER_KEY))
            return true;

        if (Group* group = player->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->GetSource())
                    if (member->IsInMap(player) && member->IsWithinDist(me, 40.0f) && member->HasItemCount(ITEM_DALARAN_SEWER_KEY))
                        return true;

        return false;
    }

    static void Enter(Player* player)
    {
        if (!player->IsAlive() && player->HasCorpse() && player->GetCorpseLocation().GetMapId() == MAP_CITY_OF_DALARAN)
        {
            player->ResurrectPlayer(0.5f);
            player->SpawnCorpseBones();
        }

        if (player->IsAlive())
            player->TeleportTo(SewerEntrance);
    }

    uint32 _sinceLook = 0;
};

void AddSC_eternity_city_of_dalaran()
{
    new instance_eternity_city_of_dalaran();
    RegisterCreatureAI(eternity_boss_atrexis);
    RegisterCreatureAI(eternity_boss_lyn);
    RegisterCreatureAI(eternity_boss_arcane_anomaly);
    RegisterCreatureAI(eternity_boss_arcanic_enigma);
    RegisterCreatureAI(eternity_boss_unstable_sentinel);
    RegisterCreatureAI(eternity_boss_mana_devourer);
    RegisterCreatureAI(eternity_boss_fel_ancient);
    RegisterCreatureAI(eternity_boss_shade_of_the_archmage);
    RegisterCreatureAI(eternity_npc_barrier_mage);
    RegisterCreatureAI(eternity_npc_archmage_modera);
    RegisterGameObjectAI(eternity_go_dalaran_sewer_grate);
    RegisterSpellScript(spell_eternity_fel_timbers);
}
