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

// Classic 1.60 (Forever): the two raids live opened on 9 Dec 2026, Hyjal Summit (map 2981, 20 players, 13 bosses) and
// The Barrow Deeps (map 3052, 10 players, 8 bosses). EARLY VERSION: no sniff of either raid exists yet, so the bosses are
// simple stand-ins (their own SmartAI: melee plus the few spells the client and DBM name for them) that drop the loot the
// public loot reads list. These scripts only keep the boss states, so kills save to the weekly raid lock and the client gets
// ENCOUNTER_START / ENCOUNTER_END / BOSS_KILL. Replace the stand-ins boss by boss as live data appears.
//
// Encounter ids: client 71346 DungeonEncounter (opened by the live keys, raidkeys-1210; Hyjal 3337-3349 also in the live
// hotfix cache, push 114938). 3488 Umbrinoth is in the client too but not on live yet; since
// 2026_12_16_82 he is the last boss; live id 259913 since 2026_12_19_80. Creature ids: DBM-Vanilla for Chillhowl 259867 /
// Well of Sorrow 259866; every other boss is a stand-in entry 8387000-8387027 (2026_12_10_90 world SQL) until the live
// creature is known. Live ids (world 2026_12_10_97, ForeverDB loot
// lists): Bandalar 249790, Old Gloomlurker 250070, Tracker Stillwind 250074, Gharalis 250075, Ancient of Decay 250076,
// Kathris 250077, Khalith 259902, Elder Tangleclaw 259904; part 2 (world 2026_12_10_98): Time-Lost Battalion 263564,
// Sylvestris 257638, Anara 249787, Elder Minderel 253861, Nythus 250078, Amethrax 259907.

#include "ScriptMgr.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "SpellAuraEffects.h"
#include "TemporarySummon.h"
#include "SpellScript.h"
#include "Unit.h"
#include "eternity_encounter_tracker.h"
#include "Containers.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "Spell.h"
#include "SpellInfo.h"

namespace
{
constexpr uint32 ETERNITY_HYJAL_SUMMIT_MAP_ID = 2981;
constexpr uint32 ETERNITY_BARROW_DEEPS_MAP_ID = 3052;

enum EternityHyjalSummitBosses : uint32
{
    CHS_BANDALAR = 0,           // 3337 Bandalar, Summit Guardian
    CHS_OLD_GLOOMLURKER,        // 3338
    CHS_TIME_LOST_BATTALION,    // 3339
    CHS_SYLVESTRIS,             // 3340 Sylvestris and Stormwraith
    CHS_PRIESTESS_ECLIPSE,      // 3341 Priestess of the Eclipse (Anara Chillwind)
    CHS_RESTORATION_ALARO,      // 3342 The Restoration of Ala'ro (Elder Minderel)
    CHS_TRACKER_STILLWIND,      // 3343
    CHS_ANCIENT_OF_DECAY,       // 3344
    CHS_GHARALIS,               // 3345 Gharalis the Abyssal
    CHS_KATHRIS,                // 3346 Kathris the Haunted
    CHS_COUNCIL_OF_THORNS,      // 3347
    CHS_NYTHUS,                 // 3348 Nythus the Dreambound
    CHS_WILD_KING,              // 3349 The Wild King
    CHS_MAX
};

enum EternityBarrowDeepsBosses : uint32
{
    CBD_CHILLHOWL = 0,          // 3491 Yeti (Chillhowl)
    CBD_ELDER_TANGLECLAW,       // 3486 Furbolg Shaman (Elder Tangleclaw)
    CBD_KHALITH,                // 3489 Khalith the Dreadspinner
    CBD_WELL_OF_SORROW,         // 3483
    CBD_AMETHRAX,               // 3484
    CBD_DELLYNAR,               // 3487 Del'lynar Songwood
    CBD_RAVUS_DARLISSA,         // 3485 Torment of the Sayaad (Ravus and Darlissa)
    CBD_SONYA,                  // 3490 The Fallen Warden (Sonya Darkhallow)
    CBD_UMBRINOTH,              // 3488 Umbrinoth 259913 (live id from wowsims logs, world 2026_12_19_80)
    CBD_MAX
};

constexpr EternityBossEntry EternityHyjalSummitBossEntries[] =
{
    { CHS_BANDALAR, 249790 },
    { CHS_OLD_GLOOMLURKER, 250070 },
    { CHS_TIME_LOST_BATTALION, 250081 },    // Vaelorian (live id; was 263564, world 2026_12_17_86): the three hand over by health,
    { CHS_TIME_LOST_BATTALION, 250080 },    // Basaltus                                         all three must die
    { CHS_TIME_LOST_BATTALION, 261790 },    // Astraea
    { CHS_SYLVESTRIS, 257638 },            // Sylvestris Dusksong
    { CHS_SYLVESTRIS, 250071 },             // Stormwraith, her hippogryph (live id, world 2026_12_17_81): both must die
    { CHS_PRIESTESS_ECLIPSE, 249787 },
    { CHS_RESTORATION_ALARO, 253861 },
    { CHS_RESTORATION_ALARO, 254160, ETERNITY_BOSS_ENGAGE_ONLY },   // Huntress Aelandra, Huntress Sylandris: event adds
    { CHS_RESTORATION_ALARO, 254161, ETERNITY_BOSS_ENGAGE_ONLY },
    { CHS_TRACKER_STILLWIND, 250074 },
    { CHS_ANCIENT_OF_DECAY, 250076 },
    { CHS_GHARALIS, 250075 },
    { CHS_GHARALIS, 254472, ETERNITY_BOSS_ENGAGE_ONLY },  // Kathris's spirit: keeps the fight going while Gharalis is down
    { CHS_KATHRIS, 250077 },
    { CHS_COUNCIL_OF_THORNS, 250082 },      // Elder Sendariel: the four live council members (world 2026_12_17_81), all must die
    { CHS_COUNCIL_OF_THORNS, 250083 },      // Lady Starsong
    { CHS_COUNCIL_OF_THORNS, 250084 },      // Baelin Ashleaf
    { CHS_COUNCIL_OF_THORNS, 250085 },      // Mave Whisperwind
    { CHS_NYTHUS, 250078 },
    { CHS_WILD_KING, 250079 }              // Valdrus Blackthorne, the Wild King (live id, world 2026_12_17_84)
};

constexpr EternityBossEntry EternityBarrowDeepsBossEntries[] =
{
    { CBD_CHILLHOWL, 259867 },
    { CBD_ELDER_TANGLECLAW, 259904 },
    { CBD_KHALITH, 259902 },
    { CBD_KHALITH, 271308 },                // Broodweaver Arrax (world 2026_12_14_81): both must die
    { CBD_WELL_OF_SORROW, 259866 },
    { CBD_AMETHRAX, 259907 },
    { CBD_DELLYNAR, 259911 },               // live ids for the four (world 2026_12_16_83)
    { CBD_RAVUS_DARLISSA, 259905 },         // Ravus
    { CBD_RAVUS_DARLISSA, 259906 },         // Darlissa: both must die
    { CBD_SONYA, 259912 },
    { CBD_UMBRINOTH, 259913 }
};

// one Server.log line per boss state change, so a test run can check pulls, wipes and kills without a client
void EternityForeverRaidLogBossState(InstanceScript const& script, char const* raid, uint32 bossId, EncounterState state)
{
    TC_LOG_INFO("server.raids", "[raids] {} instance {} boss {} state {}", raid, script.instance->GetInstanceId(), bossId, InstanceScript::GetBossStateName(state));
}
}

// The portal between the Council's room and the Dreambound Pinnacle, both ends: a click takes the player to the other one.
struct EternityHyjalDreamPortal
{
    uint32 Entry;
    Position Place;
    Position Arrival;
};

EternityHyjalDreamPortal const EternityHyjalDreamPortals[] =
{
    { 3400001, { -5049.9f, 5038.7f, 1042.1f, 4.71f }, { -4791.0f, 14242.0f, 916.6f, 1.57f } },
    { 3400002, { -4791.0f, 14236.0f, 916.5f, 1.57f }, { -5049.9f, 5030.0f, 1042.3f, 4.71f } }
};

struct eternity_go_hyjal_dream_portal : public GameObjectAI
{
    eternity_go_hyjal_dream_portal(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* player) override
    {
        for (EternityHyjalDreamPortal const& portal : EternityHyjalDreamPortals)
            if (portal.Entry == me->GetEntry() && !player->IsInCombat())
                player->TeleportTo(WorldLocation(me->GetMapId(), portal.Arrival));
        return true;
    }
};

class eternity_instance_hyjal_summit : public InstanceMapScript
{
public:
    eternity_instance_hyjal_summit() : InstanceMapScript("eternity_instance_hyjal_summit", ETERNITY_HYJAL_SUMMIT_MAP_ID) { }

    struct eternity_instance_hyjal_summit_InstanceScript : public InstanceScript
    {
        eternity_instance_hyjal_summit_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CHS");
            SetBossNumber(CHS_MAX);
        }

        EternityEncounterTracker _encounterTracker{ *this, EternityHyjalSummitBossEntries };

        bool SetBossState(uint32 id, EncounterState state) override
        {
            EncounterState const old = GetBossState(id);
            if (!InstanceScript::SetBossState(id, state))
                return false;
            if (old != state)
                EternityForeverRaidLogBossState(*this, "Hyjal Summit", id, state);
            UpdateRootspireGate();
            UpdateDreamPortal();
            return true;
        }

        void OnPlayerEnter(Player* player) override
        {
            InstanceScript::OnPlayerEnter(player);
            UpdateDreamPortal();                                       // a saved raid that has killed Nythus before
        }

        // Live: Nythus' death opens a portal to the Wild King. Forever's sound table places its hum ("Nythus the Dreambound -
        // Portal to the Emerald Dream - Loop") above the collapsed half of the Council's room, and the only platform of the map
        // that no road reaches is the Dreambound Pinnacle. The way back is ours, so that nobody is left behind there.
        void UpdateDreamPortal()
        {
            if (_dreamPortal || GetBossState(CHS_NYTHUS) != DONE)
                return;
            _dreamPortal = true;
            for (EternityHyjalDreamPortal const& portal : EternityHyjalDreamPortals)
            {
                // made here and not summoned by a player: a player's own objects go when they leave
                GameObject* go = new GameObject();
                if (!go->Create(instance->GenerateLowGuid<HighGuid::GameObject>(), portal.Entry, instance, PHASEMASK_NORMAL, portal.Place,
                    QuaternionData::fromEulerAnglesZYX(portal.Place.GetOrientation(), 0.f, 0.f), 255, GO_STATE_READY))
                {
                    delete go;
                    continue;
                }
                go->SetRespawnTime(0);
                go->SetSpawnedByDefault(false);
                instance->AddToMap(go);
            }
        }

        bool _dreamPortal = false;

        void OnCreatureCreate(Creature* creature) override
        {
            InstanceScript::OnCreatureCreate(creature);
            _encounterTracker.OnCreatureCreate(creature);
            if (IsRootspireBoss(creature->GetEntry()))
            {
                _rootspireBosses.push_back(creature->GetGUID());
                if (!WingsCleared())
                    creature->SetImmuneToPC(true, false);
            }
        }

        // Live: the three wings (north Undergrove, east Verdant Labyrinth, south Southern Peaks; nine bosses) must all be
        // cleared before "the circle under Bandalar" opens the way to the last three (Council of Thorns, Nythus, the Wild
        // King; Warcraft Tavern's guide). No door or object for it is known, so until then the last three cannot be attacked.
        // GMs: .instance setbossstate <id> 3 marks a boss done.
        static bool IsRootspireBoss(uint32 entry)
        {
            switch (entry)
            {
                case 250082: case 250083: case 250084: case 250085:    // Council of Thorns
                case 250078:                                           // Nythus the Dreambound
                case 250079:                                           // the Wild King
                    return true;
                default:
                    return false;
            }
        }

        bool WingsCleared() const
        {
            for (uint32 bossId : { CHS_OLD_GLOOMLURKER, CHS_TIME_LOST_BATTALION, CHS_SYLVESTRIS, CHS_PRIESTESS_ECLIPSE, CHS_RESTORATION_ALARO,
                                   CHS_TRACKER_STILLWIND, CHS_ANCIENT_OF_DECAY, CHS_GHARALIS, CHS_KATHRIS })
                if (GetBossState(bossId) != DONE)
                    return false;
            return true;
        }

        void UpdateRootspireGate()
        {
            if (_rootspireOpen || !WingsCleared())
                return;
            _rootspireOpen = true;
            for (ObjectGuid const& guid : _rootspireBosses)
                if (Creature* boss = instance->GetCreature(guid))
                    boss->SetImmuneToPC(false, false);
        }

        GuidVector _rootspireBosses;
        bool _rootspireOpen = false;

        void OnCreatureRemove(Creature* creature) override
        {
            InstanceScript::OnCreatureRemove(creature);
            _encounterTracker.OnCreatureRemove(creature);
            std::erase(_rootspireBosses, creature->GetGUID());
        }

        void OnUnitDeath(Unit* unit) override
        {
            _encounterTracker.OnUnitDeath(unit);
        }

        void Update(uint32 diff) override
        {
            _encounterTracker.Update(diff);
        }
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new eternity_instance_hyjal_summit_InstanceScript(map);
    }
};

class eternity_instance_barrow_deeps : public InstanceMapScript
{
public:
    eternity_instance_barrow_deeps() : InstanceMapScript("eternity_instance_barrow_deeps", ETERNITY_BARROW_DEEPS_MAP_ID) { }

    struct eternity_instance_barrow_deeps_InstanceScript : public InstanceScript
    {
        eternity_instance_barrow_deeps_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CBD");
            SetBossNumber(CBD_MAX);
        }

        EternityEncounterTracker _encounterTracker{ *this, EternityBarrowDeepsBossEntries };

        bool SetBossState(uint32 id, EncounterState state) override
        {
            EncounterState const old = GetBossState(id);
            if (!InstanceScript::SetBossState(id, state))
                return false;
            if (old != state)
                EternityForeverRaidLogBossState(*this, "Barrow Deeps", id, state);
            return true;
        }

        void OnCreatureCreate(Creature* creature) override
        {
            InstanceScript::OnCreatureCreate(creature);
            _encounterTracker.OnCreatureCreate(creature);
        }

        void OnCreatureRemove(Creature* creature) override
        {
            InstanceScript::OnCreatureRemove(creature);
            _encounterTracker.OnCreatureRemove(creature);
        }

        void OnUnitDeath(Unit* unit) override
        {
            _encounterTracker.OnUnitDeath(unit);
        }

        void Update(uint32 diff) override
        {
            _encounterTracker.Update(diff);
        }
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new eternity_instance_barrow_deeps_InstanceScript(map);
    }
};

// Ancient of Decay (250076), Putrefaction. Client spell data: the 8 s channel 1258974 ticks 1259290 every second; 1259290 is a
// dummy on up to 3 enemies within 28 yd. Each hit sends the missile 1259678 at that player, which lands as 1315449 and summons
// a Fungi (274411) on the spot; the Fungi casts Spore Explosion 1315458 (world SQL 2026_12_10_99). The dummy has no effect of
// its own, so this script does that step. 1315449 is cast straight at the player (it is a missile itself, speed 1000): our core
// hands 1259678's trigger the boss as target, and 1315449 is flagged only-on-player, so that chain summoned nothing (r9 test).
class eternity_spell_ancient_of_decay_putrefaction : public SpellScript
{
    PrepareSpellScript(eternity_spell_ancient_of_decay_putrefaction);

    static constexpr uint32 SPELL_PUTREFACTION_SUMMON_FUNGI = 1315449;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_PUTREFACTION_SUMMON_FUNGI });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target)
            return;

        TC_LOG_DEBUG("server.raids", "[raids] Putrefaction: Fungi at {}", target->GetName());
        caster->CastSpell(target, SPELL_PUTREFACTION_SUMMON_FUNGI, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(eternity_spell_ancient_of_decay_putrefaction::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Putrefaction channel 1258974: effect 1 is a stun on the boss itself (it stands still for the 8 s). Our core stops every
// current cast when a stun lands (Unit::SetStunned -> CastStop), which would end this channel the moment it starts, even
// though the spell is flagged usable while stunned. So the stun's default handler is skipped here; a channelling creature
// neither moves nor swings anyway, so the fight looks the same.
class eternity_aura_ancient_of_decay_putrefaction_channel : public AuraScript
{
    PrepareAuraScript(eternity_aura_ancient_of_decay_putrefaction_channel);

    void PreventSelfStun(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        OnEffectApply += AuraEffectApplyFn(eternity_aura_ancient_of_decay_putrefaction_channel::PreventSelfStun, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove += AuraEffectRemoveFn(eternity_aura_ancient_of_decay_putrefaction_channel::PreventSelfStun, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }
};

// Chillhowl (259867), Stalagmite Upheaval. Client spell data (71346): 1302987 is a dummy on the enemies around him, and its
// tooltip says it "summons a stalagmite at an enemy's location, inflicting Frost damage to that enemy and all enemies within
// 5 yds". The 5 yd damage is 1305105 (area enemy around a destination, 5 yd) and 1310274 is the short dummy aura that marks the
// player first. So this script picks one player, marks them, and when the mark runs out the stalagmite lands where they stand
// then (players who move off the spot dodge it). Live combat logs (EG Link, CC BY 4.0) show about 23 casts per pull; the
// timer is in world SQL 2026_12_14_84 (INFERRED from that count).
class eternity_spell_chillhowl_stalagmite_upheaval : public SpellScript
{
    PrepareSpellScript(eternity_spell_chillhowl_stalagmite_upheaval);

    static constexpr uint32 SPELL_STALAGMITE_UPHEAVAL_MARK = 1310274;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_STALAGMITE_UPHEAVAL_MARK });
    }

    void PickOnePlayer(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* target) { return !target->IsPlayer(); });
        if (targets.size() > 1)
            Trinity::Containers::RandomResize(targets, 1);
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, SPELL_STALAGMITE_UPHEAVAL_MARK, true);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(eternity_spell_chillhowl_stalagmite_upheaval::PickOnePlayer, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget += SpellEffectFn(eternity_spell_chillhowl_stalagmite_upheaval::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class eternity_aura_chillhowl_stalagmite_upheaval_mark : public AuraScript
{
    PrepareAuraScript(eternity_aura_chillhowl_stalagmite_upheaval_mark);

    static constexpr uint32 SPELL_STALAGMITE_UPHEAVAL_DAMAGE = 1305105;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_STALAGMITE_UPHEAVAL_DAMAGE });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        Unit* caster = GetCaster();
        if (!caster || !caster->IsAlive())
            return;

        Position const spot = GetTarget()->GetPosition();
        caster->CastSpell(spot, SPELL_STALAGMITE_UPHEAVAL_DAMAGE, CastSpellExtraArgs(true));
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(eternity_aura_chillhowl_stalagmite_upheaval_mark::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// Umbrinoth (259913), Barrow Deeps. Live behaviour from wowsims/forever docs/evidence/EV-0317-umbrinoth-tank-encounter.md (MIT,
// build 71427 logs, facts only).
// Infernal Slash (1295687): 10,048 damage split between everyone in the cone (spell_custom_attr share damage, world
// 2026_12_19_81). Each hit leaves a 20 s stack; live multiplies a player's share by 1 + 0.50 x stacks / previous soak size, so
// a big soak barely grows. The client aura gives +50% per stack whatever the soak size: this scales it back by the current
// soak size (the previous one is not kept; soaks are steady in the logs).
class eternity_spell_barrow_umbrinoth_infernal_slash : public SpellScript
{
    PrepareSpellScript(eternity_spell_barrow_umbrinoth_infernal_slash);

    static constexpr uint32 SPELL_INFERNAL_SLASH = 1295687;

    void CountSoak(std::list<WorldObject*>& targets)
    {
        _soak = std::max<std::size_t>(1, targets.size());
    }

    void ScaleStacks(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        // the stacks from the hits before this one: the aura of this hit is not on them yet
        if (Aura const* stacks = target->GetAura(SPELL_INFERNAL_SLASH, GetCaster() ? GetCaster()->GetGUID() : ObjectGuid::Empty))
            SetHitDamage(int32(GetHitDamage() * (1.0f + 0.5f * float(stacks->GetStackAmount()) / float(_soak))));
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(eternity_spell_barrow_umbrinoth_infernal_slash::CountSoak, EFFECT_0, TARGET_UNIT_CONE_ENEMY_104);
        OnEffectHitTarget += SpellEffectFn(eternity_spell_barrow_umbrinoth_infernal_slash::ScaleStacks, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }

    std::size_t _soak = 1;
};

// Mark of Doom (1295704): a 10 s mark on one player; when it runs out a splash lands around them. The client makes the marked
// player cast 1295713 (600 points, about 20,000 from a level 63 caster), which would hit the boss and his adds. The live logs
// only show Mark of Doom 1296053 hitting players, at 2,304-2,532 before mitigation, which is what 1296053's 65 points give.
// So Umbrinoth casts 1296053 at the player's spot instead, and it hits the raid around them.
class eternity_aura_barrow_umbrinoth_mark_of_doom : public AuraScript
{
    PrepareAuraScript(eternity_aura_barrow_umbrinoth_mark_of_doom);

    static constexpr uint32 SPELL_MARK_OF_DOOM_SPLASH = 1296053;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MARK_OF_DOOM_SPLASH });
    }

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        PreventDefaultAction();

        Unit* caster = GetCaster();
        if (!caster || !caster->IsAlive())
            return;

        Position const spot = GetTarget()->GetPosition();
        caster->CastSpell(spot, SPELL_MARK_OF_DOOM_SPLASH, CastSpellExtraArgs(true));
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(eternity_aura_barrow_umbrinoth_mark_of_doom::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

// Torment of the Sayaad, Barrow Deeps: Ravus (259905) and Darlissa (259906). Out With a Bang (Ravus 1292397, Darlissa 1292407)
// marks one player, who has to run out (DBM-Raids-Forever, DBM-Vanilla f986c0eca, facts only). The mark itself only grows the
// player; the blast is Out With a Bang 1292406 (damage around a spot, plus the Wicked Discharge pool area trigger 42623, which
// we have no data for). Best guess: the blast lands on the player's spot when the mark runs out, cast by the boss who marked them.
class eternity_aura_barrow_sayaad_out_with_a_bang : public AuraScript
{
    PrepareAuraScript(eternity_aura_barrow_sayaad_out_with_a_bang);

    static constexpr uint32 SPELL_OUT_WITH_A_BANG_BLAST = 1292406;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_OUT_WITH_A_BANG_BLAST });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        Unit* caster = GetCaster();
        if (!caster || !caster->IsAlive())
            return;

        Position const spot = GetTarget()->GetPosition();
        caster->CastSpell(spot, SPELL_OUT_WITH_A_BANG_BLAST, CastSpellExtraArgs(true));
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(eternity_aura_barrow_sayaad_out_with_a_bang::HandleRemove, EFFECT_0, SPELL_AURA_MOD_SCALE, AURA_EFFECT_HANDLE_REAL);
    }
};

// Khalith the Dreadspinner (259902), with Broodweaver Arrax (271308, SmartAI). From DBM-Raids-Forever (DBM-Vanilla, facts only)
// and the client spell data: Khalith does no damage himself. 1.2-2.4 s into the pull he casts Fixate (1308207: 1.0 s cast, then
// a 20 s channel on a random player that he may move during; its aura fixes his threat on that player). If he reaches the
// player he stops the channel and casts Coiled Gallows (1308194, 4.0 s) on them; a player who gets away interrupts it. After a
// full channel, a Gallows or an escape he fixates again (channel start to the next: 21.0-21.9 s). Gallows makes the player cast
// 1292098 on themselves: pacified, no actions, 25 damage a second, and a web the raid kills to free them (eternity_aura_prison)
// (the web's death casts 1292326, which removes 1292098). The spell's vehicle ride (1292100) has no vehicle data, so the
// "immobilized" part of its tooltip is done here as a root. Arrax tells Khalith when it is pulled (data 1) and when it dies
// (data 2: Enrage 1303979, guides). The webs are cleared from every player on a wipe or a kill.
struct eternity_boss_khalith_dreadspinner : public ScriptedAI
{
    enum
    {
        NPC_BROODWEAVER_ARRAX = 271308,
        SPELL_FIXATE          = 1308207,
        SPELL_COILED_GALLOWS  = 1308194,
        SPELL_GALLOWS_WEB     = 1292098,
        SPELL_KHALITH_ENRAGE  = 1303979,
        EVENT_FIXATE          = 1,
        EVENT_CHECK_REACH     = 2,
        DATA_BOND_PULLED      = 1,
        DATA_ARRAX_DIED       = 2
    };

    explicit eternity_boss_khalith_dreadspinner(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        ScriptedAI::InitializeAI();
    }

    void Reset() override
    {
        _events.Reset();
        _fixateTarget.Clear();
        _gallowsTarget.Clear();
    }

    void JustEngagedWith(Unit* who) override
    {
        ScriptedAI::JustEngagedWith(who);
        DoZoneInCombat();
        if (Creature* arrax = me->FindNearestCreature(NPC_BROODWEAVER_ARRAX, 60.0f))
            if (!arrax->IsInCombat() && arrax->AI())
                arrax->AI()->SetData(DATA_BOND_PULLED, DATA_BOND_PULLED);
        _events.ScheduleEvent(EVENT_FIXATE, 1200ms, 2400ms);
        _events.ScheduleEvent(EVENT_CHECK_REACH, 250ms);
    }

    void SetData(uint32 id, uint32 value) override
    {
        if (id == DATA_BOND_PULLED && value == DATA_BOND_PULLED && !me->IsInCombat() && me->IsAlive())
            DoZoneInCombat();
        else if (id == DATA_ARRAX_DIED && value == DATA_ARRAX_DIED && me->IsAlive())
            DoCastSelf(SPELL_KHALITH_ENRAGE, true);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        ClearWebs();
        ScriptedAI::EnterEvadeMode(why);
    }

    void JustDied(Unit* /*killer*/) override
    {
        ClearWebs();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_FIXATE:
                    if (me->HasUnitState(UNIT_STATE_CASTING))
                    {
                        _events.Repeat(500ms);
                        break;
                    }
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 0.0f, true))
                    {
                        _fixateTarget = target->GetGUID();
                        me->GetThreatManager().FixateTarget(target);      // Fixate's own aura for this has no 3.3.5 twin
                        DoCast(target, SPELL_FIXATE);
                        TC_LOG_DEBUG("server.raids", "[raids] Khalith fixates {}", target->GetName());
                    }
                    _events.Repeat(21000ms, 21900ms);
                    break;
                case EVENT_CHECK_REACH:
                    CheckReach();
                    _events.Repeat(250ms);
                    break;
                default:
                    break;
            }
        }
    }

private:
    void CheckReach()
    {
        // Gallows cast running: a player who got out of reach breaks it, then he fixates again.
        if (!_gallowsTarget.IsEmpty())
        {
            Spell* spell = me->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!spell || spell->GetSpellInfo()->Id != SPELL_COILED_GALLOWS)
            {
                _gallowsTarget.Clear();
                _events.RescheduleEvent(EVENT_FIXATE, 500ms);
                return;
            }
            Unit* target = ObjectAccessor::GetUnit(*me, _gallowsTarget);
            if (!target || !target->IsAlive() || !me->IsWithinMeleeRange(target))
            {
                me->InterruptSpell(CURRENT_GENERIC_SPELL);
                _gallowsTarget.Clear();
                _events.RescheduleEvent(EVENT_FIXATE, 500ms);
            }
            return;
        }

        if (_fixateTarget.IsEmpty())
            return;

        Spell* channel = me->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (!channel || channel->GetSpellInfo()->Id != SPELL_FIXATE)
            return;

        Unit* target = ObjectAccessor::GetUnit(*me, _fixateTarget);
        if (!target || !target->IsAlive() || target->HasAura(SPELL_GALLOWS_WEB) || !me->IsWithinMeleeRange(target))
            return;

        me->InterruptSpell(CURRENT_CHANNELED_SPELL);
        _fixateTarget.Clear();
        me->GetThreatManager().ClearFixate();
        _gallowsTarget = target->GetGUID();
        DoCast(target, SPELL_COILED_GALLOWS);
        _events.RescheduleEvent(EVENT_FIXATE, 4500ms);
        TC_LOG_DEBUG("server.raids", "[raids] Khalith casts Coiled Gallows on {}", target->GetName());
    }

    void ClearWebs()
    {
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->DoRemoveAurasDueToSpellOnPlayers(SPELL_GALLOWS_WEB);
    }

    EventMap _events;
    ObjectGuid _fixateTarget;
    ObjectGuid _gallowsTarget;
};

// ---------------------------------------------------------------------------------------------------------------------------
// Hyjal Summit best-guess fights (Karrz 16 Dec: "make the raids to your best guess"; world 2026_12_17_81). Live has these three
// fights, but nobody has logged them for us: the spells, their numbers and their tooltips are the client's (71346), the order
// of spells comes from Warcraft Logs cast lists of top kills (lorrgs) where there are any, and the rest is a guess. Every guess
// is listed in RAID-GUESSES-1216.md, so a later sniff can replace it.
// ---------------------------------------------------------------------------------------------------------------------------
namespace EternityHyjalBestGuess
{
// Units of a fight close to the caller (same map and phase), alive or not.
std::vector<Creature*> FindFightUnits(Creature const* me, std::initializer_list<uint32> entries, float range = 120.0f)
{
    std::vector<Creature*> units;
    for (uint32 entry : entries)
    {
        std::list<Creature*> found;
        me->GetCreatureListWithEntryInGrid(found, entry, range);
        units.insert(units.end(), found.begin(), found.end());
    }
    return units;
}

// Puts a short copy of an aura on a unit, refreshed by the caller every second: the client spell is endless (its own area
// trigger normally keeps it up only while the unit stands close), so here it lasts 3 s and fades soon after the unit leaves.
void RefreshProximityAura(Unit* caster, Unit* target, uint32 spellId)
{
    if (Aura* aura = caster->AddAura(spellId, target))
    {
        aura->SetMaxDuration(3000);
        aura->SetDuration(3000);
    }
}

void RemoveAuraFromPlayers(Creature* me, std::initializer_list<uint32> spellIds)
{
    if (InstanceScript* instance = me->GetInstanceScript())
        for (uint32 spellId : spellIds)
            instance->DoRemoveAurasDueToSpellOnPlayers(spellId);
}
}

// Council of Thorns (encounter 3347): Elder Sendariel 250082, Lady Starsong 250083, Baelin Ashleaf 250084 and Mave Whisperwind
// 250085 (live ids, names, displays and health from EG Link 71427). All four fight at once and share one health pool: each
// puts Emerald Communion (1289122, 100% of damage taken is copied to the caster) on the other three when the fight starts, so
// a hit on one hits all four, and they die together.
// Proximity buffs, the heart of the fight (client spells 1289126-1289139; 20 yd per the mobalytics guide of the live fight;
// the live logs show Savage Guidance on Sendariel, Starsong and Mave and Lunar Guidance on Baelin):
//   Mave:     players within 20 yd take 15% less healing (Emerald Weakness 1289126).
//   Starsong: players within 20 yd take 25% more damage (Astral Weakness 1289131); members within 20 yd deal 15% more damage
//             (Lunar Guidance 1289135).
//   Baelin:   members within 20 yd take 5% less damage (Savage Guidance 1289139).
// So the raid pulls them apart. The tanks hold Starsong and Baelin away from the others, the healers stay out of Mave's 20 yd.
// Spells and timers (INFERRED, client spells only):
//   Sendariel: Barkskin 1289128 (-75% damage taken, 30 s) on one member from 10 s, then every 20 s (live; with the shared
//              pool the raid switches to another member); Entangling Roots 1281781 on a random player every 18-22 s; Hurricane
//              1289129 (area trigger, 45 nature every 2 s and -50% speed) at a random player every 28-32 s; Force of Nature:
//              6 Treants (275929, live count) at a random player every 35-40 s, gone 30 s later.
//   Starsong:  Arcane Wrath 1280471 at her target as filler, Starsurge 1280472 every 8-10 s, Moonfire 1280468 on a random
//              player every 12-15 s, Mass Insect Swarm 1289133 (raid damage over time) every 25-30 s.
//   Mave:      Sunfire 1280669 at her target as filler, Rejuvenation 1280564 on the council every 15-18 s, Tranquility 1280634
//              (8 s channel, heals the council) every 45-50 s.
//   Baelin:    Dire Bear Form 1289137 and Dire Cat Form 1289136, 30 s each in turn (live). Bear: Maul 1289144 every 6-8 s,
//              Empowering Roar 1289145 once a bear phase (removed when he turns cat); at the end of bear he stuns himself for
//              10 s and takes 25% more damage (Stun 1289143, live). Cat: Tiger's Fury 1289238, Rake 1289140, Rip 1289141,
//              Ferocious Bite 1289142.
//   All four:  Berserk 1289125 at 9 minutes.
struct eternity_boss_hyjal_council_of_thorns : public ScriptedAI
{
    enum
    {
        NPC_SENDARIEL           = 250082,
        NPC_STARSONG            = 250083,
        NPC_BAELIN              = 250084,
        NPC_MAVE                = 250085,
        NPC_THORNS_TREANT       = 275929,

        SPELL_EMERALD_COMMUNION = 1289122,
        SPELL_EMERALD_WEAKNESS  = 1289126,
        SPELL_ASTRAL_WEAKNESS   = 1289131,
        SPELL_LUNAR_GUIDANCE    = 1289135,
        SPELL_SAVAGE_GUIDANCE   = 1289139,
        SPELL_BERSERK           = 1289125,

        SPELL_ENTANGLING_ROOTS  = 1281781,
        SPELL_HURRICANE         = 1289129,
        SPELL_ARCANE_WRATH      = 1280471,
        SPELL_STARSURGE         = 1280472,
        SPELL_MOONFIRE          = 1280468,
        SPELL_MASS_INSECT_SWARM = 1289133,
        SPELL_SUNFIRE           = 1280669,
        SPELL_REJUVENATION      = 1280564,
        SPELL_TRANQUILITY       = 1280634,
        SPELL_DIRE_BEAR_FORM    = 1289137,
        SPELL_DIRE_CAT_FORM     = 1289136,
        SPELL_MAUL              = 1289144,
        SPELL_EMPOWERING_ROAR   = 1289145,
        SPELL_RAKE              = 1289140,
        SPELL_RIP               = 1289141,
        SPELL_FEROCIOUS_BITE    = 1289142,
        SPELL_BARKSKIN          = 1289128,
        SPELL_BAELIN_STUN       = 1289143,
        SPELL_TIGERS_FURY       = 1289238,

        EVENT_PROXIMITY = 1,
        EVENT_BERSERK,
        EVENT_ROOTS,
        EVENT_HURRICANE,
        EVENT_FORCE_OF_NATURE,
        EVENT_FILLER,
        EVENT_STARSURGE,
        EVENT_MOONFIRE,
        EVENT_INSECT_SWARM,
        EVENT_REJUVENATION,
        EVENT_TRANQUILITY,
        EVENT_FORM_SWAP,
        EVENT_MAUL,
        EVENT_ROAR,
        EVENT_RAKE,
        EVENT_RIP,
        EVENT_BITE,
        EVENT_BARKSKIN,

        DATA_COUNCIL_PULLED = 1
    };

    explicit eternity_boss_hyjal_council_of_thorns(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
        _bear = false;
        _formsDone = 0;
    }

    void JustEngagedWith(Unit* who) override
    {
        ScriptedAI::JustEngagedWith(who);
        DoZoneInCombat();
        for (Creature* member : Members())
        {
            if (member == me || !member->IsAlive())
                continue;
            if (!member->IsInCombat() && member->AI())
                member->AI()->SetData(DATA_COUNCIL_PULLED, DATA_COUNCIL_PULLED);
            // damage taken by the other member is copied to me: with all four doing this, the pool is shared
            me->AddAura(SPELL_EMERALD_COMMUNION, member);
        }

        _events.ScheduleEvent(EVENT_PROXIMITY, 1s);
        _events.ScheduleEvent(EVENT_BERSERK, 9min);
        switch (me->GetEntry())
        {
            case NPC_SENDARIEL:
                _events.ScheduleEvent(EVENT_ROOTS, 10s, 14s);
                _events.ScheduleEvent(EVENT_HURRICANE, 16s, 20s);
                _events.ScheduleEvent(EVENT_FORCE_OF_NATURE, 25s, 30s);
                _events.ScheduleEvent(EVENT_BARKSKIN, 10s);
                break;
            case NPC_STARSONG:
                _events.ScheduleEvent(EVENT_FILLER, 2s);
                _events.ScheduleEvent(EVENT_STARSURGE, 6s, 8s);
                _events.ScheduleEvent(EVENT_MOONFIRE, 4s, 6s);
                _events.ScheduleEvent(EVENT_INSECT_SWARM, 15s, 20s);
                break;
            case NPC_MAVE:
                _events.ScheduleEvent(EVENT_FILLER, 2s);
                _events.ScheduleEvent(EVENT_REJUVENATION, 10s, 12s);
                _events.ScheduleEvent(EVENT_TRANQUILITY, 40s, 45s);
                break;
            case NPC_BAELIN:
                _events.ScheduleEvent(EVENT_FORM_SWAP, 1s);
                break;
            default:
                break;
        }
    }

    void SetData(uint32 id, uint32 value) override
    {
        if (id == DATA_COUNCIL_PULLED && value == DATA_COUNCIL_PULLED && me->IsAlive() && !me->IsInCombat())
            DoZoneInCombat();
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 60.0f, true))
            summon->AI()->AttackStart(target);
    }

    void JustDied(Unit* killer) override
    {
        _summons.DespawnAll();
        // the shared pool: whoever dies first takes the others along (a sliver of health can be left after healing drift)
        for (Creature* member : Members())
        {
            if (member == me || !member->IsAlive())
                continue;
            // one pool: the raid that has earned one of them has earned them all (Elder Sendariel holds the loot of the four)
            if (me->IsDamageEnoughForLootingAndReward())
                member->LowerPlayerDamageReq(member->GetMaxHealth());
            if (!member->hasLootRecipient())
                member->SetLootRecipient(me->GetLootRecipient());
            Unit::Kill(killer ? killer : me, member);
        }
        EternityHyjalBestGuess::RemoveAuraFromPlayers(me, { SPELL_EMERALD_WEAKNESS, SPELL_ASTRAL_WEAKNESS });
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        _summons.DespawnAll();
        EternityHyjalBestGuess::RemoveAuraFromPlayers(me, { SPELL_EMERALD_WEAKNESS, SPELL_ASTRAL_WEAKNESS });
        ScriptedAI::EnterEvadeMode(why);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_PROXIMITY:
                    PulseProximityAuras();
                    _events.Repeat(1s);
                    break;
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    break;
                case EVENT_ROOTS:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 1, 40.0f, true))
                        DoCast(target, SPELL_ENTANGLING_ROOTS);
                    _events.Repeat(18s, 22s);
                    break;
                case EVENT_HURRICANE:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        me->CastSpell(target->GetPosition(), SPELL_HURRICANE, CastSpellExtraArgs());
                    _events.Repeat(28s, 32s);
                    break;
                case EVENT_FORCE_OF_NATURE:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        for (uint8 i = 0; i < 6; ++i)
                            me->SummonCreature(NPC_THORNS_TREANT, target->GetRandomNearPosition(5.0f), TEMPSUMMON_TIMED_DESPAWN, 30s);
                    _events.Repeat(35s, 40s);
                    break;
                case EVENT_BARKSKIN:
                {
                    std::vector<Creature*> alive;
                    for (Creature* member : Members())
                        if (member->IsAlive())
                            alive.push_back(member);
                    if (!alive.empty())
                        me->AddAura(SPELL_BARKSKIN, Trinity::Containers::SelectRandomContainerElement(alive));
                    _events.Repeat(20s);
                    break;
                }
                case EVENT_FILLER:
                    DoCastVictim(me->GetEntry() == NPC_STARSONG ? SPELL_ARCANE_WRATH : SPELL_SUNFIRE);
                    _events.Repeat(3s);
                    break;
                case EVENT_STARSURGE:
                    DoCastVictim(SPELL_STARSURGE);
                    _events.Repeat(8s, 10s);
                    break;
                case EVENT_MOONFIRE:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_MOONFIRE);
                    _events.Repeat(12s, 15s);
                    break;
                case EVENT_INSECT_SWARM:
                    DoCastVictim(SPELL_MASS_INSECT_SWARM);
                    _events.Repeat(25s, 30s);
                    break;
                case EVENT_REJUVENATION:
                    DoCastSelf(SPELL_REJUVENATION);
                    _events.Repeat(15s, 18s);
                    break;
                case EVENT_TRANQUILITY:
                    DoCastSelf(SPELL_TRANQUILITY);
                    _events.Repeat(45s, 50s);
                    break;
                case EVENT_FORM_SWAP:
                    SwapForm();
                    _events.Repeat(30s);
                    break;
                case EVENT_MAUL:
                    if (_bear)
                    {
                        DoCastVictim(SPELL_MAUL);
                        _events.Repeat(6s, 8s);
                    }
                    break;
                case EVENT_ROAR:
                    if (_bear)
                        DoCastSelf(SPELL_EMPOWERING_ROAR);
                    break;
                case EVENT_RAKE:
                    if (!_bear)
                    {
                        DoCastVictim(SPELL_RAKE);
                        _events.Repeat(9s, 11s);
                    }
                    break;
                case EVENT_RIP:
                    if (!_bear)
                    {
                        DoCastVictim(SPELL_RIP);
                        _events.Repeat(14s, 16s);
                    }
                    break;
                case EVENT_BITE:
                    if (!_bear)
                    {
                        DoCastVictim(SPELL_FEROCIOUS_BITE);
                        _events.Repeat(10s, 12s);
                    }
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    std::vector<Creature*> Members() const
    {
        return EternityHyjalBestGuess::FindFightUnits(me, { NPC_SENDARIEL, NPC_STARSONG, NPC_BAELIN, NPC_MAVE });
    }

    void PulseProximityAuras()
    {
        uint32 playerAura = 0;
        uint32 allyAura = 0;
        switch (me->GetEntry())
        {
            case NPC_MAVE:     playerAura = SPELL_EMERALD_WEAKNESS; break;
            case NPC_STARSONG: playerAura = SPELL_ASTRAL_WEAKNESS; allyAura = SPELL_LUNAR_GUIDANCE; break;
            case NPC_BAELIN:   allyAura = SPELL_SAVAGE_GUIDANCE; break;
            default: return;
        }

        if (playerAura)
        {
            std::list<Player*> players;
            me->GetPlayerListInGrid(players, 20.0f);
            for (Player* player : players)
                if (!player->IsGameMaster())
                    EternityHyjalBestGuess::RefreshProximityAura(me, player, playerAura);
        }

        if (allyAura)
            for (Creature* member : Members())
                if (member != me && member->IsAlive() && me->IsWithinDist(member, 20.0f))
                    EternityHyjalBestGuess::RefreshProximityAura(me, member, allyAura);
    }

    void SwapForm()
    {
        _bear = !_bear;
        me->RemoveAurasDueToSpell(_bear ? SPELL_DIRE_CAT_FORM : SPELL_DIRE_BEAR_FORM);
        if (!_bear)
            for (Creature* member : Members())
                member->RemoveAurasDueToSpell(SPELL_EMPOWERING_ROAR);
        DoCastSelf(_bear ? SPELL_DIRE_BEAR_FORM : SPELL_DIRE_CAT_FORM, true);
        if (_bear)
        {
            _events.RescheduleEvent(EVENT_MAUL, 3s);
            _events.RescheduleEvent(EVENT_ROAR, 5s, 8s);
        }
        else
        {
            // the end of bear: he stuns himself for 10 s (taking 25% more damage), then fights as a cat
            if (_formsDone > 0)
                DoCastSelf(SPELL_BAELIN_STUN, true);
            DoCastSelf(SPELL_TIGERS_FURY, true);
            Milliseconds const delay = _formsDone > 0 ? 10s : 0s;
            _events.RescheduleEvent(EVENT_RAKE, delay + 2s);
            _events.RescheduleEvent(EVENT_RIP, delay + 6s);
            _events.RescheduleEvent(EVENT_BITE, delay + 10s);
        }
        ++_formsDone;
    }

    EventMap _events;
    SummonList _summons;
    bool _bear = false;
    uint32 _formsDone = 0;
};

// Sylvestris and Stormwraith (encounter 3340): Sylvestris Dusksong 257638 and her hippogryph Stormwraith 250071 (live ids and
// health from EG Link 71427). Everlasting Bond (1272446 / 1272371, 100% of damage shared) ties them into one health pool. The
// phases follow the method.gg guide of the live fight (health of the pool):
//   100-80%: Sylvestris alone; Stormwraith stays out of it (Elune's Grace 1272804: -99% damage taken, silenced; no melee).
//   80-60%:  Stormwraith fights; Sylvestris is under Elune's Grace 1272794 (-99%, stunned).
//   60-0%:   she mounts him: no grace on either, both fight, Stormwraith pulses Lightning Aura 1307008 (10 yd) every 2 s.
// Sylvestris when free: Charged Shot 1272771 at her target every 11.8-17.9 s (DBM 12-18), Ruination 1272973 on the raid about every
// 20 s (live), Ricochet 1272758 on a random player every 6.5-11.3 s (DBM 12-18), Rain of Arrows (area trigger of 1272594) at a random player
// every 20-24 s. Stormwraith when active: Storm Leap 1272959 at a random player every 18-22 s, Rupture 1272982 at its target
// every 9-12 s. Both: Berserk 1289125 at 8 minutes.
// INFERRED: Ricochet, Rain of Arrows, Storm Leap and Rupture timers, the berserk, how "alone" is done (grace and no melee).
struct eternity_boss_hyjal_sylvestris_stormwraith : public ScriptedAI
{
    enum
    {
        NPC_SYLVESTRIS          = 257638,
        NPC_STORMWRAITH         = 250071,

        SPELL_BOND_SYLVESTRIS   = 1272446,  // cast by Sylvestris on Stormwraith
        SPELL_BOND_STORMWRAITH  = 1272371,  // cast by Stormwraith on Sylvestris
        SPELL_GRACE_SYLVESTRIS  = 1272794,
        SPELL_GRACE_STORMWRAITH = 1272804,
        SPELL_RICOCHET          = 1272758,
        SPELL_CHARGED_SHOT      = 1272771,
        SPELL_RAIN_OF_ARROWS    = 1323240,
        SPELL_RUINATION         = 1272973,
        SPELL_STORM_LEAP        = 1272959,
        SPELL_RUPTURE           = 1272982,
        SPELL_LIGHTNING_AURA    = 1307008,
        SPELL_BERSERK           = 1289125,

        EVENT_BERSERK = 1,
        EVENT_RICOCHET,
        EVENT_CHARGED_SHOT,
        EVENT_RAIN_OF_ARROWS,
        EVENT_RUINATION,
        EVENT_STORM_LEAP,
        EVENT_RUPTURE,
        EVENT_LIGHTNING_AURA,

        DATA_BOND_PULLED = 1,

        PHASE_ALONE   = 1,  // 100-80%
        PHASE_SWAP    = 2,  // 80-60%
        PHASE_MOUNTED = 3   // 60-0%
    };

    explicit eternity_boss_hyjal_sylvestris_stormwraith(Creature* creature) : ScriptedAI(creature) { }

    bool IsSylvestris() const { return me->GetEntry() == NPC_SYLVESTRIS; }

    void Reset() override
    {
        _events.Reset();
        _phase = PHASE_ALONE;
        _melee = true;
    }

    void JustEngagedWith(Unit* who) override
    {
        ScriptedAI::JustEngagedWith(who);
        DoZoneInCombat();
        if (Creature* partner = me->FindNearestCreature(IsSylvestris() ? NPC_STORMWRAITH : NPC_SYLVESTRIS, 80.0f))
        {
            if (!partner->IsInCombat() && partner->AI())
                partner->AI()->SetData(DATA_BOND_PULLED, DATA_BOND_PULLED);
            me->AddAura(IsSylvestris() ? SPELL_BOND_SYLVESTRIS : SPELL_BOND_STORMWRAITH, partner);
        }

        _phase = PHASE_ALONE;
        _events.ScheduleEvent(EVENT_BERSERK, 8min);
        if (IsSylvestris())
        {
            _events.ScheduleEvent(EVENT_RICOCHET, 5s, 8s);
            _events.ScheduleEvent(EVENT_CHARGED_SHOT, 10s, 12s);
            _events.ScheduleEvent(EVENT_RAIN_OF_ARROWS, 15s, 18s);
            _events.ScheduleEvent(EVENT_RUINATION, 18s, 22s);
        }
        else
        {
            _melee = false;
            DoCastSelf(SPELL_GRACE_STORMWRAITH, true);
        }
    }

    void SetData(uint32 id, uint32 value) override
    {
        if (id == DATA_BOND_PULLED && value == DATA_BOND_PULLED && me->IsAlive() && !me->IsInCombat())
            DoZoneInCombat();
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        // the pool is shared, so both see the same health and change phase together
        if (_phase == PHASE_ALONE && me->HealthBelowPctDamaged(80, damage))
            EnterPhase(PHASE_SWAP);
        else if (_phase == PHASE_SWAP && me->HealthBelowPctDamaged(60, damage))
            EnterPhase(PHASE_MOUNTED);
    }

    void JustDied(Unit* killer) override
    {
        if (Creature* partner = me->FindNearestCreature(IsSylvestris() ? NPC_STORMWRAITH : NPC_SYLVESTRIS, 120.0f))
            Unit::Kill(killer ? killer : me, partner);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        bool const sylvestrisFree = !me->HasAura(SPELL_GRACE_SYLVESTRIS);
        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    break;
                case EVENT_RICOCHET:
                    if (sylvestrisFree)
                        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                            DoCast(target, SPELL_RICOCHET);
                    _events.Repeat(6500ms, 11300ms);    // DBM 12-18
                    break;
                case EVENT_CHARGED_SHOT:
                    if (sylvestrisFree)
                        DoCastVictim(SPELL_CHARGED_SHOT);
                    _events.Repeat(11800ms, 17900ms);   // DBM 12-18
                    break;
                case EVENT_RAIN_OF_ARROWS:
                    if (sylvestrisFree)
                        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                            me->CastSpell(target->GetPosition(), SPELL_RAIN_OF_ARROWS, CastSpellExtraArgs());
                    _events.Repeat(20s, 24s);
                    break;
                case EVENT_RUINATION:
                    if (sylvestrisFree)
                        DoCastSelf(SPELL_RUINATION);
                    _events.Repeat(19s, 22s);
                    break;
                case EVENT_STORM_LEAP:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_STORM_LEAP);
                    _events.Repeat(18s, 22s);
                    break;
                case EVENT_RUPTURE:
                    DoCastVictim(SPELL_RUPTURE);
                    _events.Repeat(9s, 12s);
                    break;
                case EVENT_LIGHTNING_AURA:
                    DoCastSelf(SPELL_LIGHTNING_AURA, true);
                    _events.Repeat(2s);
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        if (_melee && sylvestrisFree)
            DoMeleeAttackIfReady();
    }

private:
    void EnterPhase(uint8 phase)
    {
        _phase = phase;
        if (phase == PHASE_SWAP)
        {
            if (IsSylvestris())
                DoCastSelf(SPELL_GRACE_SYLVESTRIS, true);
            else
            {
                me->RemoveAurasDueToSpell(SPELL_GRACE_STORMWRAITH);
                _melee = true;
                _events.ScheduleEvent(EVENT_STORM_LEAP, 4s, 6s);
                _events.ScheduleEvent(EVENT_RUPTURE, 2s, 4s);
            }
        }
        else if (phase == PHASE_MOUNTED)
        {
            if (IsSylvestris())
                me->RemoveAurasDueToSpell(SPELL_GRACE_SYLVESTRIS);
            else
                _events.ScheduleEvent(EVENT_LIGHTNING_AURA, 1s);
        }
    }

    EventMap _events;
    uint8 _phase = PHASE_ALONE;
    bool _melee = true;
};

// The Wild King (encounter 3349): Valdrus Blackthorne 250079 (live id from Wowhead's Forever NPC page, 17 Dec; was stand-in
// 8387015). His client spells give the fight; the phases follow the mobalytics guide of the live fight:
//   Phase 1 (100-45%): animal forms of 30 s in random order, never the same twice in a row: Dread Raven 1268774 (Dreadful
//     Screech 1269585 fear about 15 s in), Spider 1268815 (Malignancy 1269624 on the raid, Silken Tomb 1269767 cocoons on two
//     non-tanks near the end of the form; the web 256746 must be killed to free them), Thunder Lizard 1268826 (Savage Slam:
//     charges a random player, then 1269877 hits and stuns everyone within 8 yd; Chain Lightning 1269904).
//     From 85%: Dreamfall 1269185 on the raid every 2 s, to the end. From 65%: Convoke the Spirits, a Wild Spirit 256654 every
//     8 s from the edge of the room that fixates a player and detonates (1269508) on reaching them.
//   Phase 2 (45%): Wild Form 1269150 (15 s cast, Kingly Conviction 1294510 makes him immune while he casts), permanent; he
//     keeps Malignancy, Screech, Dire Laceration and Chain Lightning, and Assimilation drops 3 pools (1269525) that drain
//     players to heal him.
//   Dire Laceration 1269603 (tank bleed, -50% healing taken) every 12-14 s all fight. Berserk 1289125 at 10 minutes.
// INFERRED: every timer inside a form, the Wild Form rotation (Screech, Tomb, Slam every 12 s; Assimilation every 15 s),
// Chain Lightning 9-11 s, the berserk.
struct eternity_boss_hyjal_wild_king : public ScriptedAI
{
    enum
    {
        NPC_WILD_SPIRIT         = 256654,

        SPELL_RAVEN_FORM        = 1268774,
        SPELL_SPIDER_FORM       = 1268815,
        SPELL_LIZARD_FORM       = 1268826,
        SPELL_WILD_FORM         = 1269150,
        SPELL_KINGLY_CONVICTION = 1294510,
        SPELL_DREAMFALL_DAMAGE  = 1269185,
        SPELL_ASSIMILATION_POOL = 1269525,
        SPELL_ASSIMILATION_DOT  = 1269532,
        SPELL_DREADFUL_SCREECH  = 1269585,
        SPELL_DIRE_LACERATION   = 1269603,
        SPELL_MALIGNANCY        = 1269624,
        SPELL_SILKEN_TOMB       = 1269767,
        SPELL_SAVAGE_SLAM       = 1269877,
        SPELL_CHAIN_LIGHTNING   = 1269904,
        SPELL_BERSERK           = 1289125,

        EVENT_NEXT_FORM = 1,
        EVENT_WILD_FORM_CAST,
        EVENT_WILD_FORM_DONE,
        EVENT_CONVOKE,
        EVENT_LACERATION,
        EVENT_SCREECH,
        EVENT_SILKEN_TOMB,
        EVENT_MALIGNANCY,
        EVENT_SAVAGE_SLAM,
        EVENT_CHAIN_LIGHTNING,
        EVENT_DREAMFALL,
        EVENT_ASSIMILATION,
        EVENT_WILD_ROTATION,
        EVENT_BERSERK,

        POINT_SAVAGE_SLAM = 1
    };

    enum Form : uint8
    {
        FORM_NONE,
        FORM_RAVEN,
        FORM_SPIDER,
        FORM_LIZARD,
        FORM_WILD
    };

    explicit eternity_boss_hyjal_wild_king(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
        _form = FORM_NONE;
        _lastAnimalForm = FORM_NONE;
        _wildRotation = 0;
        _wildFormStarted = false;
        _dreamfallStarted = false;
        _convokeStarted = false;
    }

    void JustEngagedWith(Unit* who) override
    {
        ScriptedAI::JustEngagedWith(who);
        DoZoneInCombat();
        _events.ScheduleEvent(EVENT_NEXT_FORM, 1s);
        _events.ScheduleEvent(EVENT_LACERATION, 8s, 10s);
        _events.ScheduleEvent(EVENT_BERSERK, 10min);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (!_dreamfallStarted && me->HealthBelowPctDamaged(85, damage))
        {
            _dreamfallStarted = true;
            _events.ScheduleEvent(EVENT_DREAMFALL, 1s);
        }
        if (!_convokeStarted && me->HealthBelowPctDamaged(65, damage))
        {
            _convokeStarted = true;
            _events.ScheduleEvent(EVENT_CONVOKE, 1s);
        }
        if (!_wildFormStarted && me->HealthBelowPctDamaged(45, damage))
        {
            _wildFormStarted = true;
            _events.ScheduleEvent(EVENT_WILD_FORM_CAST, 0s);
        }
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        _summons.Despawn(summon);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE && type != EFFECT_MOTION_TYPE)
            return;
        if (id != POINT_SAVAGE_SLAM)
            return;

        std::list<Player*> players;
        me->GetPlayerListInGrid(players, 8.0f);
        for (Player* player : players)
            if (!player->IsGameMaster())
                me->CastSpell(player, SPELL_SAVAGE_SLAM, true);
        if (Unit* victim = me->GetVictim())
            me->GetMotionMaster()->MoveChase(victim);
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        Cleanup();
        ScriptedAI::EnterEvadeMode(why);
    }

    void JustDied(Unit* /*killer*/) override
    {
        Cleanup();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_NEXT_FORM:
                    NextAnimalForm();
                    break;
                case EVENT_WILD_FORM_CAST:
                    _events.CancelEvent(EVENT_NEXT_FORM);
                    ClearFormEvents();
                    RemoveAnimalForms();
                    _form = FORM_NONE;
                    DoCastSelf(SPELL_KINGLY_CONVICTION, true);
                    DoCastSelf(SPELL_WILD_FORM);
                    _events.ScheduleEvent(EVENT_WILD_FORM_DONE, 1s);
                    break;
                case EVENT_WILD_FORM_DONE:
                    // the cast is over (or was stopped): he is in Wild Form from here on
                    if (!me->HasAura(SPELL_WILD_FORM))
                        DoCastSelf(SPELL_WILD_FORM, true);
                    me->RemoveAurasDueToSpell(SPELL_KINGLY_CONVICTION);
                    _form = FORM_WILD;
                    _events.ScheduleEvent(EVENT_ASSIMILATION, 4s);
                    _events.ScheduleEvent(EVENT_WILD_ROTATION, 8s);
                    _events.ScheduleEvent(EVENT_CHAIN_LIGHTNING, 6s);
                    _events.ScheduleEvent(EVENT_MALIGNANCY, 10s);
                    break;
                case EVENT_CONVOKE:
                    // from the edge of the fight: 20-30 yd out (INFERRED, kept on his platform)
                    me->SummonCreature(NPC_WILD_SPIRIT, me->GetRandomNearPosition(frand(20.0f, 30.0f)), TEMPSUMMON_TIMED_DESPAWN_OUT_OF_COMBAT, 5s);
                    _events.Repeat(8s);
                    break;
                case EVENT_LACERATION:
                    DoCastVictim(SPELL_DIRE_LACERATION);
                    _events.Repeat(12s, 14s);
                    break;
                case EVENT_SCREECH:
                    DoCastSelf(SPELL_DREADFUL_SCREECH);
                    break;
                case EVENT_SILKEN_TOMB:
                    for (uint8 i = 0; i < 2; ++i)
                        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 1, 40.0f, true, true, -int32(SPELL_SILKEN_TOMB)))
                            DoCast(target, SPELL_SILKEN_TOMB, true);
                    break;
                case EVENT_MALIGNANCY:
                    DoCastSelf(SPELL_MALIGNANCY);
                    if (_form == FORM_WILD)
                        _events.Repeat(25s, 30s);
                    break;
                case EVENT_SAVAGE_SLAM:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        me->GetMotionMaster()->MoveCharge(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), SPEED_CHARGE, POINT_SAVAGE_SLAM, true);
                    break;
                case EVENT_CHAIN_LIGHTNING:
                    if (_form == FORM_LIZARD || _form == FORM_WILD)
                    {
                        DoCastVictim(SPELL_CHAIN_LIGHTNING);
                        _events.Repeat(9s, 11s);
                    }
                    break;
                case EVENT_DREAMFALL:
                    DoCastSelf(SPELL_DREAMFALL_DAMAGE, true);
                    _events.Repeat(2s);
                    break;
                case EVENT_ASSIMILATION:
                    for (uint8 i = 0; i < 3; ++i)
                        me->CastSpell(me->GetRandomNearPosition(30.0f), SPELL_ASSIMILATION_POOL, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
                    _events.Repeat(15s);
                    break;
                case EVENT_WILD_ROTATION:
                    switch (_wildRotation++ % 3)
                    {
                        case 0: _events.ScheduleEvent(EVENT_SCREECH, 0s); break;
                        case 1: _events.ScheduleEvent(EVENT_SILKEN_TOMB, 0s); break;
                        default: _events.ScheduleEvent(EVENT_SAVAGE_SLAM, 0s); break;
                    }
                    _events.Repeat(12s);
                    break;
                case EVENT_BERSERK:
                    DoCastSelf(SPELL_BERSERK, true);
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    void NextAnimalForm()
    {
        ClearFormEvents();
        RemoveAnimalForms();

        std::vector<Form> choices;
        for (Form form : { FORM_RAVEN, FORM_SPIDER, FORM_LIZARD })
            if (form != _lastAnimalForm)
                choices.push_back(form);
        _form = Trinity::Containers::SelectRandomContainerElement(choices);
        _lastAnimalForm = _form;

        switch (_form)
        {
            case FORM_RAVEN:
                DoCastSelf(SPELL_RAVEN_FORM, true);
                _events.ScheduleEvent(EVENT_SCREECH, 15s);
                break;
            case FORM_SPIDER:
                DoCastSelf(SPELL_SPIDER_FORM, true);
                _events.ScheduleEvent(EVENT_MALIGNANCY, 6s);
                _events.ScheduleEvent(EVENT_SILKEN_TOMB, 24s);
                break;
            default:
                DoCastSelf(SPELL_LIZARD_FORM, true);
                _events.ScheduleEvent(EVENT_SAVAGE_SLAM, 6s);
                _events.ScheduleEvent(EVENT_CHAIN_LIGHTNING, 3s);
                _events.ScheduleEvent(EVENT_SAVAGE_SLAM, 21s);
                break;
        }
        _events.ScheduleEvent(EVENT_NEXT_FORM, 30s);
    }

    void ClearFormEvents()
    {
        _events.CancelEvent(EVENT_SCREECH);
        _events.CancelEvent(EVENT_SILKEN_TOMB);
        _events.CancelEvent(EVENT_MALIGNANCY);
        _events.CancelEvent(EVENT_SAVAGE_SLAM);
        _events.CancelEvent(EVENT_CHAIN_LIGHTNING);
    }

    void RemoveAnimalForms()
    {
        me->RemoveAurasDueToSpell(SPELL_RAVEN_FORM);
        me->RemoveAurasDueToSpell(SPELL_SPIDER_FORM);
        me->RemoveAurasDueToSpell(SPELL_LIZARD_FORM);
    }

    void Cleanup()
    {
        _summons.DespawnAll();
        EternityHyjalBestGuess::RemoveAuraFromPlayers(me, { SPELL_SILKEN_TOMB, SPELL_ASSIMILATION_DOT, SPELL_MALIGNANCY, SPELL_DIRE_LACERATION });
    }

    EventMap _events;
    SummonList _summons;
    Form _form = FORM_NONE;
    Form _lastAnimalForm = FORM_NONE;
    uint32 _wildRotation = 0;
    bool _wildFormStarted = false;
    bool _dreamfallStarted = false;
    bool _convokeStarted = false;
};

// Wild Spirit (256654), summoned by Convoke the Spirits: "these spirits will close in on the Wild King's enemies and
// detonate". It picks a random player, follows only them at a slow run (INFERRED 70%, so it can be outrun or killed), and
// detonates (1269508: nature damage within 10 yd, kills the spirit) when it reaches them.
struct eternity_npc_hyjal_wild_spirit : public ScriptedAI
{
    enum
    {
        SPELL_DETONATE = 1269508
    };

    explicit eternity_npc_hyjal_wild_spirit(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetSpeedRate(MOVE_RUN, 0.7f);
        ScriptedAI::InitializeAI();
    }

    void IsSummonedBy(WorldObject* /*summoner*/) override
    {
        PickTarget();
    }

    void UpdateAI(uint32 /*diff*/) override
    {
        if (_detonated)
            return;

        Unit* target = ObjectAccessor::GetUnit(*me, _target);
        if (!target || !target->IsAlive())
        {
            PickTarget();
            return;
        }

        if (me->IsWithinDist(target, 4.0f))
        {
            _detonated = true;
            DoCastSelf(SPELL_DETONATE, true);
        }
    }

private:
    void PickTarget()
    {
        std::list<Player*> players;
        me->GetPlayerListInGrid(players, 80.0f);
        players.remove_if([](Player const* player) { return player->IsGameMaster() || !player->IsAlive(); });
        if (players.empty())
            return;

        Player* target = Trinity::Containers::SelectRandomContainerElement(players);
        _target = target->GetGUID();
        me->GetThreatManager().AddThreat(target, 100000.0f, nullptr, true, true);
        me->GetThreatManager().FixateTarget(target);
        AttackStart(target);
    }

    ObjectGuid _target;
    bool _detonated = false;
};

// Assimilation pool damage (1269532): "inflicts nature damage every 2 sec, transferring that much health to the Wild King".
// The client spell has only the damage; the heal for the same amount goes to the caster here.
class eternity_aura_hyjal_assimilation : public AuraScript
{
    PrepareAuraScript(eternity_aura_hyjal_assimilation);

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->IsAlive() || aurEff->GetAmount() <= 0)
            return;

        HealInfo healInfo(caster, caster, uint32(aurEff->GetAmount()), GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        caster->HealBySpell(healInfo);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(eternity_aura_hyjal_assimilation::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// Time-Lost Battalion (encounter 3339): Vaelorian 250081, Basaltus 250080 and Astraea 261790 (live ids and displays,
// Wowhead's WoW Forever NPC pages). Health handover, per the method.gg and mobalytics guides of the live fight: one fights at
// a time, Vaelorian first. At 50% the next one joins; at 40% the current one leaves the fight (immune, back to its spot). Order
// Vaelorian -> Basaltus -> Astraea -> Vaelorian. On the second lap each one fights from its 40% to death, and the next one joins
// when it reaches 10%. All three must die. A wipe resets all three (and brings back any that died).
// Spells (client 71346; timers INFERRED):
//   Vaelorian: Chaos Brand 1290793 on the tank every 12-16 s; Fel Kindling 1290729 (magic debuff on players near him) every
//              20-25 s; Metamorphosis 1291019 every 40-45 s, 10 s in demon form with Chaotic Attack 1291026 at random players
//              every 2 s, then a threat wipe.
//   Basaltus:  Curse of the Mountain 1313152 (root) on a random player every 25-30 s; Avalanche Wave 1291107 every 20-25 s.
//              Boulder Toss is left out: it summons the boulder through summon data we do not have.
//   Astraea:   Phasic Rend 1291146 on the tank every 12-16 s; Prismatic Aegis 1291148 (shield and arcane pulses) every 30-35 s.
//              Arcane Bloom is left out (endless aura, see world 2026_12_12_88).
// Left out (no data): the small waves of adds through the fight.
namespace EternityHyjalBattalion
{
enum : uint32
{
    NPC_VAELORIAN = 250081,
    NPC_BASALTUS  = 250080,
    NPC_ASTRAEA   = 261790
};

uint32 NextOf(uint32 entry)
{
    switch (entry)
    {
        case NPC_VAELORIAN: return NPC_BASALTUS;
        case NPC_BASALTUS:  return NPC_ASTRAEA;
        default:            return NPC_VAELORIAN;
    }
}
}

// Basaltus's boulder (263934, live id and display 143912 x3, EG Link 71427). Boulder Toss: "he drops his target and throws at a
// spot on the ground; the boulder rolls through 1-2 players 3.1-3.6 s after the start" (DBM). It rolls from him through the
// spot and on for 25 yd (INFERRED), and every player it passes within 3.5 yd (INFERRED) takes Boulder Toss 1291088 (damage
// and knock back) once.
struct eternity_npc_hyjal_basaltus_boulder : public ScriptedAI
{
    static constexpr uint32 SPELL_BOULDER_HIT = 1291088;

    explicit eternity_npc_hyjal_basaltus_boulder(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetUnitFlag(UNIT_FLAG_UNINTERACTIBLE);
        me->SetSpeedRate(MOVE_RUN, 2.0f);
        ScriptedAI::InitializeAI();
    }

    void Roll(Position const& end)
    {
        _rolling = true;
        me->GetMotionMaster()->MovePoint(POINT_END, end, true);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type == POINT_MOTION_TYPE && id == POINT_END)
        {
            _rolling = false;
            me->DespawnOrUnsummon(500ms);
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_rolling)
            return;

        _checkTimer += diff;
        if (_checkTimer < 200)
            return;
        _checkTimer = 0;

        std::list<Player*> players;
        me->GetPlayerListInGrid(players, 3.5f);
        for (Player* player : players)
        {
            if (!player->IsAlive() || player->IsGameMaster() || !_hit.insert(player->GetGUID()).second)
                continue;
            me->CastSpell(player, SPELL_BOULDER_HIT, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        }
    }

private:
    static constexpr uint32 POINT_END = 1;

    GuidSet _hit;
    uint32 _checkTimer = 0;
    bool _rolling = false;
};

struct eternity_boss_hyjal_time_lost_battalion : public ScriptedAI
{
    enum
    {
        SPELL_CHAOS_BRAND           = 1290793,
        SPELL_FEL_KINDLING          = 1290729,
        SPELL_METAMORPHOSIS         = 1291019,
        SPELL_CHAOTIC_ATTACK        = 1291026,
        SPELL_CURSE_OF_THE_MOUNTAIN = 1313152,
        SPELL_AVALANCHE_WAVE        = 1291107,
        SPELL_PHASIC_REND           = 1291146,
        SPELL_PRISMATIC_AEGIS       = 1291148,
        SPELL_BOULDER_TOSS          = 1291080,

        NPC_BOULDER = 263934,

        EVENT_CHAOS_BRAND = 1,
        EVENT_FEL_KINDLING,
        EVENT_METAMORPHOSIS,
        EVENT_CHAOTIC_ATTACK,
        EVENT_META_END,
        EVENT_CURSE,
        EVENT_AVALANCHE,
        EVENT_PHASIC_REND,
        EVENT_PRISMATIC_AEGIS,
        EVENT_BOULDER_TOSS,

        ACTION_ACTIVATE        = 1,
        ACTION_GROUP_RESET     = 2,
        ACTION_BOULDER_RELEASE = 3
    };

    explicit eternity_boss_hyjal_time_lost_battalion(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
        me->SetRegenerateHealth(false);
        me->SetFullHealth();
        _calledNext = false;
        if (me->GetEntry() == EternityHyjalBattalion::NPC_VAELORIAN)
        {
            _lap = 1;
            SetInactive(false);
        }
        else
        {
            _lap = 0;
            SetInactive(true);
        }
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        ScheduleSpells();
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (_inactive)
            return;
        ScriptedAI::EnterEvadeMode(why);
        ResetGroup();
    }

    // All three carry the fight's list, and only the last one to die may be looted (the core does the same for the Assembly of
    // Iron): a wipe brings the dead ones back, so whoever falls earlier would pay the raid again on every try.
    void JustDied(Unit* /*killer*/) override
    {
        _events.Reset();
        for (Creature* member : EternityHyjalBestGuess::FindFightUnits(me, { EternityHyjalBattalion::NPC_VAELORIAN, EternityHyjalBattalion::NPC_BASALTUS,
            EternityHyjalBattalion::NPC_ASTRAEA }, 200.0f))
        {
            if (member != me && member->IsAlive())
            {
                me->SetLootRecipient(nullptr);
                return;
            }
        }
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_ACTIVATE)
        {
            if (!_inactive || !me->IsAlive())
                return;
            _lap = _lap == 0 ? 1 : 2;
            _calledNext = false;
            SetInactive(false);
            DoZoneInCombat();
            ScheduleSpells();
        }
        else if (action == ACTION_GROUP_RESET && me->IsAlive())
        {
            // the base evade (not ours, which ignores evades while out of the fight): leaves combat, ends the engagement,
            // walks home and calls Reset()
            _inactive = false;
            ScriptedAI::EnterEvadeMode(CreatureAI::EVADE_REASON_OTHER);
            if (!me->IsInEvadeMode())
                Reset();
        }
        else if (action == ACTION_BOULDER_RELEASE && me->IsAlive())
            ReleaseBoulder();
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (_inactive)
        {
            damage = 0;
            return;
        }

        uint64 const health = me->GetHealth();
        uint64 const maxHealth = std::max<uint64>(me->GetMaxHealth(), 1);
        if (_lap == 1)
        {
            uint64 const floor = me->CountPctFromMaxHealth(40);
            if (health <= floor)
                damage = 0;
            else if (damage > health - floor)
                damage = uint32(health - floor);
        }

        uint64 const after = health > damage ? health - damage : 0;
        float const pctAfter = float(after) * 100.0f / float(maxHealth);
        if (!_calledNext && pctAfter <= (_lap == 1 ? 50.0f : 10.0f))
        {
            _calledNext = true;
            if (Creature* next = me->FindNearestCreature(EternityHyjalBattalion::NextOf(me->GetEntry()), 150.0f, true))
                next->AI()->DoAction(ACTION_ACTIVATE);
        }

        if (_lap == 1 && after <= me->CountPctFromMaxHealth(40))
            Leave();
    }

    void UpdateAI(uint32 diff) override
    {
        if (_inactive || !UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_CHAOS_BRAND:
                    DoCastVictim(SPELL_CHAOS_BRAND);
                    _events.Repeat(12s, 16s);
                    break;
                case EVENT_FEL_KINDLING:
                    DoCastSelf(SPELL_FEL_KINDLING);
                    _events.Repeat(20s, 25s);
                    break;
                case EVENT_METAMORPHOSIS:
                    DoCastSelf(SPELL_METAMORPHOSIS);
                    for (uint32 i = 0; i < 5; ++i)
                        _events.ScheduleEvent(EVENT_CHAOTIC_ATTACK, Milliseconds(2000 * (i + 1)));
                    _events.ScheduleEvent(EVENT_META_END, 11s);
                    _events.Repeat(40s, 45s);
                    break;
                case EVENT_CHAOTIC_ATTACK:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 30.0f, true))
                        DoCast(target, SPELL_CHAOTIC_ATTACK, true);
                    break;
                case EVENT_META_END:
                    ResetThreatList();
                    break;
                case EVENT_CURSE:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 60.0f, true))
                        DoCast(target, SPELL_CURSE_OF_THE_MOUNTAIN);
                    _events.Repeat(25s, 30s);
                    break;
                case EVENT_AVALANCHE:
                    DoCastSelf(SPELL_AVALANCHE_WAVE);
                    _events.Repeat(20s, 25s);
                    break;
                case EVENT_PHASIC_REND:
                    DoCastVictim(SPELL_PHASIC_REND);
                    _events.Repeat(12s, 16s);
                    break;
                case EVENT_PRISMATIC_AEGIS:
                    DoCastSelf(SPELL_PRISMATIC_AEGIS);
                    _events.Repeat(30s, 35s);
                    break;
                case EVENT_BOULDER_TOSS:
                {
                    // not at the tank when anyone else is near (DBM: he drops his target and throws at a spot)
                    Unit* target = SelectTarget(SelectTargetMethod::Random, 1, 40.0f, true);
                    if (!target)
                        target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true);
                    if (target)
                    {
                        _boulderSpot = target->GetPosition();
                        DoCastSelf(SPELL_BOULDER_TOSS);
                    }
                    _events.Repeat(14s, 17s);
                    break;
                }
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    void ScheduleSpells()
    {
        _events.Reset();
        switch (me->GetEntry())
        {
            case EternityHyjalBattalion::NPC_VAELORIAN:
                _events.ScheduleEvent(EVENT_CHAOS_BRAND, 5s, 8s);
                _events.ScheduleEvent(EVENT_FEL_KINDLING, 8s, 12s);
                _events.ScheduleEvent(EVENT_METAMORPHOSIS, 25s);
                break;
            case EternityHyjalBattalion::NPC_BASALTUS:
                _events.ScheduleEvent(EVENT_AVALANCHE, 5s, 10s);
                _events.ScheduleEvent(EVENT_CURSE, 10s, 15s);
                _events.ScheduleEvent(EVENT_BOULDER_TOSS, 8s, 11s);
                break;
            case EternityHyjalBattalion::NPC_ASTRAEA:
                _events.ScheduleEvent(EVENT_PHASIC_REND, 3s, 7s);
                _events.ScheduleEvent(EVENT_PRISMATIC_AEGIS, 12s, 15s);
                break;
            default:
                break;
        }
    }

    void SetInactive(bool inactive)
    {
        _inactive = inactive;
        me->SetReactState(inactive ? REACT_PASSIVE : REACT_AGGRESSIVE);
        me->SetImmuneToPC(inactive, false);
    }

    // At 40% on the first lap: out of the fight until the one before it reaches 50% again on its own turn.
    void Leave()
    {
        _events.Reset();
        me->InterruptNonMeleeSpells(false);
        me->AttackStop();
        SetInactive(true);
        me->GetMotionMaster()->Clear();
        me->GetMotionMaster()->MovePoint(0, me->GetHomePosition());
    }

    // Boulder Toss 1291080 has finished its cast (its summon effect is replaced, see eternity_spell_hyjal_basaltus_boulder_toss).
    void ReleaseBoulder()
    {
        float const angle = me->GetAbsoluteAngle(_boulderSpot);
        float const length = std::max(me->GetExactDist2d(_boulderSpot), 5.0f) + 25.0f;
        Position start = me->GetPosition();
        me->MovePosition(start, 3.0f, angle - me->GetOrientation());
        start.SetOrientation(angle);
        Position end(me->GetPositionX() + length * std::cos(angle), me->GetPositionY() + length * std::sin(angle), _boulderSpot.GetPositionZ());
        me->UpdateGroundPositionZ(end.m_positionX, end.m_positionY, end.m_positionZ);
        if (TempSummon* boulder = me->SummonCreature(NPC_BOULDER, start, TEMPSUMMON_TIMED_DESPAWN, 8s))
            if (eternity_npc_hyjal_basaltus_boulder* script = CAST_AI(eternity_npc_hyjal_basaltus_boulder, boulder->AI()))
                script->Roll(end);
    }

    void ResetGroup()
    {
        for (uint32 entry : { EternityHyjalBattalion::NPC_VAELORIAN, EternityHyjalBattalion::NPC_BASALTUS, EternityHyjalBattalion::NPC_ASTRAEA })
        {
            if (entry == me->GetEntry())
                continue;
            for (Creature* other : EternityHyjalBestGuess::FindFightUnits(me, { entry }, 200.0f))
            {
                if (!other->IsAlive())
                    other->Respawn(true);
                else
                    other->AI()->DoAction(ACTION_GROUP_RESET);
            }
        }
    }

    EventMap _events;
    Position _boulderSpot;
    uint8 _lap = 0;
    bool _inactive = false;
    bool _calledNext = false;
};

// Boulder Toss 1291080: its summon effect uses SummonProperties 64, which is not in our data, so Basaltus rolls the boulder
// himself once the cast completes.
class eternity_spell_hyjal_basaltus_boulder_toss : public SpellScript
{
    PrepareSpellScript(eternity_spell_hyjal_basaltus_boulder_toss);

    void HandleSummon(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);
        if (Creature* caster = GetCaster()->ToCreature())
            if (caster->IsAIEnabled())
                caster->AI()->DoAction(3 /*ACTION_BOULDER_RELEASE*/);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(eternity_spell_hyjal_basaltus_boulder_toss::HandleSummon, EFFECT_0, SPELL_EFFECT_SUMMON);
    }
};

// Gharalis the Abyssal (encounter 3345) and Kathris's spirit 254472 (live id, display 136184), per the method.gg guide of the
// live fight: when Gharalis falls, Kathris's spirit rises and fights for 30 s. If the raid takes her to 40% in that time the
// fight is won (Gharalis dies for good). If not, she goes back into him and Gharalis gets up at full health with Unstable
// Possession 1287664 (+5% damage done, +20% damage taken) and the fight goes on; her health stays where the raid left it.
// Gharalis's spells and timers are the ones from world 2026_12_12_81 (DBM first casts): Rotting Spit 1263726, Boiling
// Scream 1263086, Reeking Miasma 1298627 (at his target, world 2026_12_12_86), Vicious Bite 1263129. The spirit casts Piercing
// Wail 1287735 (stun around her) every 10-12 s (INFERRED).
// Left out (no data): the opening with four Pearls of Elune collected under water past Underdusk Frenzy packs.
struct eternity_boss_hyjal_gharalis : public ScriptedAI
{
    enum
    {
        SPELL_ROTTING_SPIT       = 1263726,
        SPELL_BOILING_SCREAM     = 1263086,
        SPELL_REEKING_MIASMA     = 1298627,
        SPELL_VICIOUS_BITE       = 1263129,
        SPELL_UNSTABLE_POSSESSION = 1287664,

        NPC_KATHRIS_SPIRIT = 254472,

        EVENT_ROTTING_SPIT = 1,
        EVENT_BOILING_SCREAM,
        EVENT_REEKING_MIASMA,
        EVENT_VICIOUS_BITE,
        EVENT_SPIRIT_RETURNS,

        ACTION_WIPE = 1
    };

    explicit eternity_boss_hyjal_gharalis(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
        EndSpiritLook();
        _spiritPhase = false;
        _spiritHealthPct = 100.0f;
        me->RemoveAurasDueToSpell(SPELL_UNSTABLE_POSSESSION);
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        ScheduleSpells();
    }

    void EnterEvadeMode(EvadeReason why) override
    {
        if (_spiritPhase)
            return;
        ScriptedAI::EnterEvadeMode(why);
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        _summons.Despawn(summon);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _summons.DespawnAll();
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_WIPE && _spiritPhase)
        {
            _spiritPhase = false;
            EndSpiritLook();
            ScriptedAI::EnterEvadeMode(CreatureAI::EVADE_REASON_OTHER);
        }
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (_spiritPhase)
        {
            damage = 0;
            return;
        }
        if (damage >= me->GetHealth())
        {
            damage = uint32(me->GetHealth() - 1);
            StartSpiritPhase();
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (_spiritPhase)
        {
            _events.Update(diff);
            if (_events.ExecuteEvent() == EVENT_SPIRIT_RETURNS)
                Revive();
            return;
        }

        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_ROTTING_SPIT:
                    DoCastSelf(SPELL_ROTTING_SPIT);
                    _events.Repeat(15800ms, 19400ms);
                    break;
                case EVENT_BOILING_SCREAM:
                    DoCastSelf(SPELL_BOILING_SCREAM);
                    _events.Repeat(20s, 30s);
                    break;
                case EVENT_REEKING_MIASMA:
                    DoCastVictim(SPELL_REEKING_MIASMA);
                    _events.Repeat(16900ms, 22800ms);
                    break;
                case EVENT_VICIOUS_BITE:
                    DoCastVictim(SPELL_VICIOUS_BITE);
                    _events.Repeat(10s, 14s);
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    void ScheduleSpells()
    {
        _events.Reset();
        _events.ScheduleEvent(EVENT_ROTTING_SPIT, 8100ms, 8400ms);
        _events.ScheduleEvent(EVENT_BOILING_SCREAM, 11800ms, 12100ms);
        _events.ScheduleEvent(EVENT_REEKING_MIASMA, 14000ms, 15700ms);
        _events.ScheduleEvent(EVENT_VICIOUS_BITE, 6s, 9s);
    }

    void StartSpiritPhase()
    {
        _spiritPhase = true;
        _events.Reset();
        me->InterruptNonMeleeSpells(false);
        me->AttackStop();
        me->SetReactState(REACT_PASSIVE);
        me->SetImmuneToPC(true, true);
        me->SetStandState(UNIT_STAND_STATE_DEAD);
        if (Creature* spirit = me->SummonCreature(NPC_KATHRIS_SPIRIT, me->GetPosition(), TEMPSUMMON_MANUAL_DESPAWN))
        {
            spirit->SetHealth(std::max<uint64>(spirit->CountPctFromMaxHealth(int32(_spiritHealthPct)), 1));
            spirit->AI()->DoZoneInCombat();
        }
        _events.ScheduleEvent(EVENT_SPIRIT_RETURNS, 30s);
    }

    void EndSpiritLook()
    {
        me->SetStandState(UNIT_STAND_STATE_STAND);
        me->SetImmuneToPC(false, true);
        me->SetReactState(REACT_AGGRESSIVE);
    }

    void Revive()
    {
        for (ObjectGuid const& guid : _summons)
            if (Creature* spirit = ObjectAccessor::GetCreature(*me, guid))
                if (spirit->GetEntry() == NPC_KATHRIS_SPIRIT && spirit->IsAlive())
                    _spiritHealthPct = std::max(spirit->GetHealthPct(), 41.0f);
        _summons.DespawnEntry(NPC_KATHRIS_SPIRIT);
        _spiritPhase = false;
        EndSpiritLook();
        me->SetFullHealth();
        DoCastSelf(SPELL_UNSTABLE_POSSESSION, true);
        DoZoneInCombat();
        ScheduleSpells();
    }

    EventMap _events;
    SummonList _summons;
    bool _spiritPhase = false;
    float _spiritHealthPct = 100.0f;
};

struct eternity_npc_hyjal_kathris_spirit : public ScriptedAI
{
    enum
    {
        SPELL_PIERCING_WAIL = 1287735,
        NPC_GHARALIS        = 250075,
        ACTION_WIPE         = 1,
        EVENT_PIERCING_WAIL = 1
    };

    explicit eternity_npc_hyjal_kathris_spirit(Creature* creature) : ScriptedAI(creature) { }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_PIERCING_WAIL, 5s, 7s);
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        // a wipe while she is up: Gharalis resets the fight
        if (Creature* gharalis = Gharalis())
            gharalis->AI()->DoAction(ACTION_WIPE);
        me->DespawnOrUnsummon();
    }

    void DamageTaken(Unit* attacker, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (_done)
        {
            damage = 0;
            return;
        }
        uint64 const floor = me->CountPctFromMaxHealth(40);
        if (me->GetHealth() <= floor || damage >= me->GetHealth() - floor)
        {
            damage = me->GetHealth() > floor ? uint32(me->GetHealth() - floor) : 0;
            _done = true;
            if (Creature* gharalis = Gharalis())
                Unit::Kill(attacker ? attacker : me, gharalis);
            me->DespawnOrUnsummon(1s);
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (_done || !UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        if (_events.ExecuteEvent() == EVENT_PIERCING_WAIL)
        {
            DoCastSelf(SPELL_PIERCING_WAIL);
            _events.Repeat(10s, 12s);
        }

        DoMeleeAttackIfReady();
    }

private:
    Creature* Gharalis() const
    {
        if (TempSummon const* summon = me->ToTempSummon())
            if (Unit* summoner = summon->GetSummonerUnit())
                return summoner->ToCreature();
        return me->FindNearestCreature(NPC_GHARALIS, 100.0f, true);
    }

    EventMap _events;
    bool _done = false;
};

// Bandalar's Thorns Aura 1250462 (client: a dummy aura that procs on melee and melee spells taken): the live hit it deals is
// Thorns Aura 1330887 (Wowhead lists both on Bandalar), so the proc casts that at the attacker.
class eternity_aura_hyjal_bandalar_thorns : public AuraScript
{
    PrepareAuraScript(eternity_aura_hyjal_bandalar_thorns);

    static constexpr uint32 SPELL_THORNS_DAMAGE = 1330887;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_THORNS_DAMAGE });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* attacker = eventInfo.GetActor();
        Unit* owner = GetTarget();
        if (attacker && attacker != owner && attacker->IsAlive())
            owner->CastSpell(attacker, SPELL_THORNS_DAMAGE, CastSpellExtraArgs(aurEff));
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(eternity_aura_hyjal_bandalar_thorns::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Elder Minderel, the Restoration of Ala'ro (encounter 3342), per the mobalytics guide of the live fight; ids, displays and
// spell lists from Wowhead's WoW Forever NPC pages.
// Phase 1: Minderel holds Ala'ro 250073 down. He is rooted, passive and takes 99% less damage (Debilitate 1288447). The raid
//   heals Ala'ro (starts at 25%, no regeneration) to full while two Huntresses (Aelandra 254160, Sylandris 254161) fight them
//   and waves of adds come: Blackthorne Sentinels 270731, Druids of the Talon 270764 (channel Debilitate 1307882 on Ala'ro)
//   and Druids of the Claw 270765 (Berserk 1331089: kite them). If Ala'ro dies the event fails and resets.
// Phase 2 (Ala'ro at full health): Minderel fights. Faerie Fire 1288561 on the tank, Moonfire 1331079, Enfeeble 1288558 and
//   Cyclonic Winds 1289941 (the live Cyclone's hit) on a random player; Ala'ro stuns him and the adds with Crystallize
//   1315286 (+25% fire damage taken).
// Huntresses: Glaive 1288471, Lucent Beam 1300821, Lunar Rage 1306794 once at 50%; Strength of the Moon 1307848 (+15% damage)
//   while the two stand within 30 yd of each other (live: keep them 30 yd apart).
// INFERRED: Ala'ro's health and start at 25%, the wave make-up and timers (every 20 s in phase 1, 30 s in phase 2; two
// Sentinels and a Talon; a Claw every 60.7 s is DBM's bear timer, first at 30 s), every spell timer, the Huntresses' spots (25 yd to his sides).
namespace EternityHyjalMinderel
{
enum : uint32
{
    NPC_MINDEREL  = 253861,
    NPC_ALARO     = 250073,
    NPC_AELANDRA  = 254160,
    NPC_SYLANDRIS = 254161,
    NPC_SENTINEL  = 270731,
    NPC_TALON     = 270764,
    NPC_CLAW      = 270765,

    ACTION_ALARO_DIED  = 1,
    ACTION_ALARO_RESET = 2,
    ACTION_ALARO_FREED = 3
};
}

struct eternity_boss_hyjal_elder_minderel : public ScriptedAI
{
    enum
    {
        SPELL_DEBILITATE     = 1288447,
        SPELL_FAERIE_FIRE    = 1288561,
        SPELL_MOONFIRE       = 1331079,
        SPELL_ENFEEBLE       = 1288558,
        SPELL_CYCLONIC_WINDS = 1289941,

        EVENT_WAVE = 1,
        EVENT_CHECK_ALARO,
        EVENT_FAERIE_FIRE,
        EVENT_MOONFIRE,
        EVENT_ENFEEBLE,
        EVENT_CYCLONIC_WINDS,
        EVENT_CLAW
    };

    explicit eternity_boss_hyjal_elder_minderel(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
        _phase = 0;
        _wave = 0;
        me->SetReactState(REACT_PASSIVE);
        me->RemoveAurasDueToSpell(SPELL_DEBILITATE);
        if (Creature* alaro = Alaro())
        {
            if (!alaro->IsAlive())
                alaro->Respawn(true);
            else
                alaro->AI()->DoAction(EternityHyjalMinderel::ACTION_ALARO_RESET);
        }
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (_phase != 0 || !who->IsPlayer() || who->ToPlayer()->IsGameMaster() || !who->IsAlive())
            return;
        if (me->IsWithinDistInMap(who, 30.0f) && me->IsValidAttackTarget(who))
            StartEvent();
    }

    void JustEngagedWith(Unit* /*who*/) override
    {
        if (_phase == 0)
            StartEvent();
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
        summon->AI()->DoZoneInCombat();
    }

    void SummonedCreatureDespawn(Creature* summon) override
    {
        _summons.Despawn(summon);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _summons.DespawnAll();
    }

    void DoAction(int32 action) override
    {
        if (action == EternityHyjalMinderel::ACTION_ALARO_DIED && _phase != 0)
            EnterEvadeMode(CreatureAI::EVADE_REASON_OTHER);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_CHECK_ALARO:
                {
                    Creature* alaro = Alaro();
                    if (alaro && alaro->IsAlive() && alaro->IsFullHealth())
                        StartPhaseTwo();
                    else
                        _events.Repeat(1s);
                    break;
                }
                case EVENT_CLAW:
                    me->SummonCreature(EternityHyjalMinderel::NPC_CLAW, me->GetFirstCollisionPosition(30.0f, frand(0.0f, 2.0f * float(M_PI))),
                        TEMPSUMMON_CORPSE_TIMED_DESPAWN, 15s);
                    _events.Repeat(60700ms);            // DBM 12-18: bears every 60.7 s
                    break;
                case EVENT_WAVE:
                    SpawnWave();
                    _events.Repeat(_phase == 1 ? 20s : 30s);
                    break;
                case EVENT_FAERIE_FIRE:
                    DoCastVictim(SPELL_FAERIE_FIRE);
                    _events.Repeat(25s, 30s);
                    break;
                case EVENT_MOONFIRE:
                    DoCastSelf(SPELL_MOONFIRE);
                    _events.Repeat(18s, 22s);
                    break;
                case EVENT_ENFEEBLE:
                    DoCastSelf(SPELL_ENFEEBLE);
                    _events.Repeat(30s, 35s);
                    break;
                case EVENT_CYCLONIC_WINDS:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_CYCLONIC_WINDS);
                    _events.Repeat(22200ms, 25500ms);   // DBM 12-18 Cyclone
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    // the search finds either the living or the dead, never both
    Creature* Alaro() const
    {
        if (Creature* alaro = me->FindNearestCreature(EternityHyjalMinderel::NPC_ALARO, 60.0f, true))
            return alaro;
        return me->FindNearestCreature(EternityHyjalMinderel::NPC_ALARO, 60.0f, false);
    }

    void StartEvent()
    {
        _phase = 1;
        me->AddAura(SPELL_DEBILITATE, me);
        DoZoneInCombat();
        me->SummonCreature(EternityHyjalMinderel::NPC_AELANDRA, me->GetFirstCollisionPosition(25.0f, float(M_PI) / 2.0f),
            TEMPSUMMON_CORPSE_TIMED_DESPAWN, 15s);
        me->SummonCreature(EternityHyjalMinderel::NPC_SYLANDRIS, me->GetFirstCollisionPosition(25.0f, -float(M_PI) / 2.0f),
            TEMPSUMMON_CORPSE_TIMED_DESPAWN, 15s);
        _events.ScheduleEvent(EVENT_WAVE, 10s);
        _events.ScheduleEvent(EVENT_CLAW, 30s);
        _events.ScheduleEvent(EVENT_CHECK_ALARO, 1s);
    }

    void StartPhaseTwo()
    {
        _phase = 2;
        me->RemoveAurasDueToSpell(SPELL_DEBILITATE);
        me->SetReactState(REACT_AGGRESSIVE);
        if (Creature* alaro = Alaro())
            alaro->AI()->DoAction(EternityHyjalMinderel::ACTION_ALARO_FREED);
        _events.ScheduleEvent(EVENT_FAERIE_FIRE, 5s, 8s);
        _events.ScheduleEvent(EVENT_MOONFIRE, 10s, 14s);
        _events.ScheduleEvent(EVENT_ENFEEBLE, 20s, 25s);
        _events.ScheduleEvent(EVENT_CYCLONIC_WINDS, 15s, 18s);
        if (Unit* target = SelectTarget(SelectTargetMethod::MaxThreat, 0, 0.0f, true))
            AttackStart(target);
    }

    void SpawnWave()
    {
        ++_wave;
        float const angle = frand(0.0f, 2.0f * float(M_PI));
        std::vector<uint32> wave = { EternityHyjalMinderel::NPC_SENTINEL, EternityHyjalMinderel::NPC_SENTINEL, EternityHyjalMinderel::NPC_TALON };
        for (size_t i = 0; i < wave.size(); ++i)
            me->SummonCreature(wave[i], me->GetFirstCollisionPosition(30.0f, angle + 0.25f * float(i)), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 15s);
    }

    EventMap _events;
    SummonList _summons;
    uint8 _phase = 0;
    uint32 _wave = 0;
};

// Ala'ro 250073: friendly to players (escortee faction, so the adds can hurt her), passive, no regeneration.
struct eternity_npc_hyjal_alaro : public ScriptedAI
{
    enum
    {
        SPELL_CRYSTALLIZE = 1315286,
        EVENT_CRYSTALLIZE = 1
    };

    explicit eternity_npc_hyjal_alaro(Creature* creature) : ScriptedAI(creature) { }

    void Reset() override
    {
        _events.Reset();
        me->SetReactState(REACT_PASSIVE);
        me->SetRegenerateHealth(false);
        me->SetHealth(me->CountPctFromMaxHealth(25));
    }

    void EnterEvadeMode(EvadeReason /*why*/) override
    {
        // stays where she is and keeps her health; Minderel resets her when his fight resets
    }

    void DoAction(int32 action) override
    {
        if (action == EternityHyjalMinderel::ACTION_ALARO_RESET)
            Reset();
        else if (action == EternityHyjalMinderel::ACTION_ALARO_FREED)
            _events.ScheduleEvent(EVENT_CRYSTALLIZE, 5s);
    }

    void JustDied(Unit* /*killer*/) override
    {
        if (Creature* minderel = me->FindNearestCreature(EternityHyjalMinderel::NPC_MINDEREL, 60.0f, true))
            minderel->AI()->DoAction(EternityHyjalMinderel::ACTION_ALARO_DIED);
    }

    void UpdateAI(uint32 diff) override
    {
        _events.Update(diff);
        if (_events.ExecuteEvent() != EVENT_CRYSTALLIZE)
            return;

        Creature* minderel = me->FindNearestCreature(EternityHyjalMinderel::NPC_MINDEREL, 60.0f, true);
        if (!minderel || !minderel->IsEngaged())
            return;
        me->CastSpell(minderel, SPELL_CRYSTALLIZE, true);
        for (Creature* add : EternityHyjalBestGuess::FindFightUnits(me, { EternityHyjalMinderel::NPC_SENTINEL, EternityHyjalMinderel::NPC_TALON,
            EternityHyjalMinderel::NPC_CLAW }, 60.0f))
            if (add->IsAlive())
                me->CastSpell(add, SPELL_CRYSTALLIZE, true);
        _events.Repeat(25s, 30s);
    }

private:
    EventMap _events;
};

// The two Huntresses of Minderel's event.
struct eternity_npc_hyjal_minderel_huntress : public ScriptedAI
{
    enum
    {
        SPELL_GLAIVE              = 1288471,
        SPELL_LUCENT_BEAM         = 1300821,
        SPELL_LUNAR_RAGE          = 1306794,
        SPELL_STRENGTH_OF_THE_MOON = 1307848,

        EVENT_GLAIVE = 1,
        EVENT_LUCENT_BEAM,
        EVENT_STRENGTH
    };

    explicit eternity_npc_hyjal_minderel_huntress(Creature* creature) : ScriptedAI(creature) { }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_GLAIVE, 4s, 6s);
        _events.ScheduleEvent(EVENT_LUCENT_BEAM, 8s, 10s);
        _events.ScheduleEvent(EVENT_STRENGTH, 1s);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (!_lunarRage && me->HealthBelowPctDamaged(50, damage))
        {
            _lunarRage = true;
            DoCastSelf(SPELL_LUNAR_RAGE);
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_GLAIVE:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_GLAIVE);
                    _events.Repeat(8s, 10s);
                    break;
                case EVENT_LUCENT_BEAM:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_LUCENT_BEAM);
                    _events.Repeat(15s, 18s);
                    break;
                case EVENT_STRENGTH:
                {
                    uint32 const other = me->GetEntry() == EternityHyjalMinderel::NPC_AELANDRA ? EternityHyjalMinderel::NPC_SYLANDRIS
                        : EternityHyjalMinderel::NPC_AELANDRA;
                    if (me->FindNearestCreature(other, 30.0f, true))
                        EternityHyjalBestGuess::RefreshProximityAura(me, me, SPELL_STRENGTH_OF_THE_MOON);
                    _events.Repeat(1s);
                    break;
                }
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    bool _lunarRage = false;
};

// Druid of the Talon of Minderel's event: drains Ala'ro (Debilitate 1307882, channelled), Faerie Fire 1289452 on players.
struct eternity_npc_hyjal_minderel_talon : public ScriptedAI
{
    enum
    {
        SPELL_DEBILITATE  = 1307882,
        SPELL_FAERIE_FIRE = 1289452,
        EVENT_DEBILITATE  = 1,
        EVENT_FAERIE_FIRE
    };

    explicit eternity_npc_hyjal_minderel_talon(Creature* creature) : ScriptedAI(creature) { }

    void JustEngagedWith(Unit* /*who*/) override
    {
        _events.ScheduleEvent(EVENT_DEBILITATE, 2s);
        _events.ScheduleEvent(EVENT_FAERIE_FIRE, 6s, 9s);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;

        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 eventId = _events.ExecuteEvent())
        {
            switch (eventId)
            {
                case EVENT_DEBILITATE:
                    if (Creature* alaro = me->FindNearestCreature(EternityHyjalMinderel::NPC_ALARO, 60.0f, true))
                        DoCast(alaro, SPELL_DEBILITATE);
                    _events.Repeat(29900ms);            // DBM 12-18
                    break;
                case EVENT_FAERIE_FIRE:
                    DoCastVictim(SPELL_FAERIE_FIRE);
                    _events.Repeat(15s, 20s);
                    break;
                default:
                    break;
            }
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// Anara Chillwind's Starfall (1286114, 5.5 s cast, a dummy in the client; DBM 12-18: every 18.2-19.5 s in her lunar half).
// Live: stars fall on players, lethal within 3 yd, so the raid moves out. BEST GUESS (RAID-GUESSES-1216.md): at the end of
// the cast three random players are picked and a star (1294728) lands where each one stood 1.5 s later; it hits players
// within 3 yd of that spot (the client spell has no radius).
class eternity_spell_hyjal_anara_starfall : public SpellScript
{
    PrepareSpellScript(eternity_spell_hyjal_anara_starfall);

    static constexpr uint32 SPELL_STARFALL_STAR = 1294728;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_STARFALL_STAR });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        std::list<Player*> players;
        caster->GetPlayerListInGrid(players, 60.0f);
        players.remove_if([](Player const* player) { return !player->IsAlive() || player->IsGameMaster(); });
        Trinity::Containers::RandomResize(players, 3);
        for (Player const* player : players)
        {
            Position const spot = player->GetPosition();
            caster->m_Events.AddEventAtOffset([caster, spot]()
            {
                caster->CastSpell(spot, SPELL_STARFALL_STAR, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
            }, 1500ms);
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(eternity_spell_hyjal_anara_starfall::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

class eternity_spell_hyjal_anara_starfall_star : public SpellScript
{
    PrepareSpellScript(eternity_spell_hyjal_anara_starfall_star);

    void SelectTargets(std::list<WorldObject*>& targets)
    {
        targets.clear();
        WorldLocation const* dest = GetExplTargetDest();
        if (!dest)
            return;
        std::list<Player*> players;
        GetCaster()->GetPlayerListInGrid(players, 100.0f);
        for (Player* player : players)
            if (player->IsAlive() && player->GetExactDist(dest) <= 3.0f)
                targets.push_back(player);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(eternity_spell_hyjal_anara_starfall_star::SelectTargets, EFFECT_0, TARGET_UNIT_DEST_AREA_ENEMY);
    }
};

// Kathris: Soul Rip 1269555 / 1286298 / 1286299 (5 s). Client text: "After 5 sec you are stunned for 2 sec and create a
// Fragmented Soul". When it runs out the player casts Fractured Soul 1269557 (stun on them, 15% health damage to players
// within 8 yd). The Fragmented Soul add is left out: its creature has no data yet.
class eternity_aura_hyjal_kathris_soul_rip : public AuraScript
{
    PrepareAuraScript(eternity_aura_hyjal_kathris_soul_rip);

    static constexpr uint32 SPELL_FRACTURED_SOUL = 1269557;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_FRACTURED_SOUL });
    }

    void AfterRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;
        Unit* target = GetTarget();
        if (target->IsAlive())
            target->CastSpell(target, SPELL_FRACTURED_SOUL, CastSpellExtraArgs(TRIGGERED_FULL_MASK).SetOriginalCaster(GetCasterGUID()));
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(eternity_aura_hyjal_kathris_soul_rip::AfterRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_eternity_instance_forever_raids()
{
    new eternity_instance_hyjal_summit();
    new eternity_instance_barrow_deeps();
    RegisterGameObjectAI(eternity_go_hyjal_dream_portal);
    RegisterSpellScript(eternity_spell_ancient_of_decay_putrefaction);
    RegisterSpellScript(eternity_aura_ancient_of_decay_putrefaction_channel);
    RegisterSpellScript(eternity_spell_chillhowl_stalagmite_upheaval);
    RegisterSpellScript(eternity_aura_chillhowl_stalagmite_upheaval_mark);
    RegisterSpellScript(eternity_spell_barrow_umbrinoth_infernal_slash);
    RegisterSpellScript(eternity_aura_barrow_umbrinoth_mark_of_doom);
    RegisterSpellScript(eternity_aura_barrow_sayaad_out_with_a_bang);
    RegisterCreatureAI(eternity_boss_khalith_dreadspinner);
    RegisterCreatureAI(eternity_boss_hyjal_council_of_thorns);
    RegisterCreatureAI(eternity_boss_hyjal_sylvestris_stormwraith);
    RegisterCreatureAI(eternity_boss_hyjal_wild_king);
    RegisterCreatureAI(eternity_npc_hyjal_wild_spirit);
    RegisterSpellScript(eternity_aura_hyjal_assimilation);
    RegisterCreatureAI(eternity_boss_hyjal_time_lost_battalion);
    RegisterCreatureAI(eternity_boss_hyjal_gharalis);
    RegisterCreatureAI(eternity_npc_hyjal_kathris_spirit);
    RegisterSpellScript(eternity_aura_hyjal_bandalar_thorns);
    RegisterCreatureAI(eternity_boss_hyjal_elder_minderel);
    RegisterCreatureAI(eternity_npc_hyjal_alaro);
    RegisterCreatureAI(eternity_npc_hyjal_minderel_huntress);
    RegisterCreatureAI(eternity_npc_hyjal_minderel_talon);
    RegisterSpellScript(eternity_spell_hyjal_anara_starfall);
    RegisterSpellScript(eternity_spell_hyjal_anara_starfall_star);
    RegisterCreatureAI(eternity_npc_hyjal_basaltus_boulder);
    RegisterSpellScript(eternity_spell_hyjal_basaltus_boulder_toss);
    RegisterSpellScript(eternity_aura_hyjal_kathris_soul_rip);
}
