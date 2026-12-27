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

// Classic 1.60 (Forever): Blackmaw Hold (map 2974, levels 55-60). Encounters from the 70938 DungeonEncounter.db2 (map 2974,
// in their journal order): 3315 Withermaw, 3316 Impaan the Imprisoner, 3327 Elder Shaman Bloodmane, 3322 Bonesnout the
// Unbroken, 3334 Varrox Bleakhoof, 3323 Blackmaw Behemoth, 3336 Unbound Spirit.
//
// Which spells each boss casts and what each fight does are from Everlake's Forever dungeon work (github.com/buildthehomelab,
// GPL), which takes them from the public dungeon guides; every spell id was checked in our 70938 client. This file is our own
// code. Many of these spells hit for a share of the target's health (effect 165), and the other new ones are a share of the
// expected creature spell damage at the caster's level, so all are cast with the client's values. INFERRED (no sniff or combat
// log exists yet): every timer and threshold, and the add counts.
//
//   Withermaw: Maul on the tank, Intimidating Roar (fear around him); Flesh Maggots drop around him all the time (live).
//   Bonesnout the Unbroken: each living Legashi Ritualist near him takes a quarter off the damage he takes (Profane Bulwark;
//     four make him untouchable), Stomp and Trample. His Ritualists join the fight.
//   Impaan the Imprisoner: one of his nineteen Shadowbolts at someone, and now and then "Imps!!" (imps join the fight).
//   Elder Shaman Bloodmane: Chain Lightning, Purge, two Feral Spirits; his Blackmaw Devotees join the fight.
//   Unbound Spirit: untouchable (Profane Protection) until Elder Bramblesnap has purified and broken the three Profane
//     Totems; timed waves of spiders, wolves and a bear come out of it meanwhile (live capture, see the Spirit's script).
//   Blackmaw Behemoth with Clawbert (live capture 27 Nov): Clawbert casts Lightning Bolt and Restore (heals the Behemoth to
//     full) on timers and cannot die; at 1 health the Behemoth eats him (Best Served Cold, heals to full), then Thunder Roar.
//   Varrox Bleakhoof: Shadow Bolt Volley, Fear, and Crimson Wrest: a player is seized and a few seconds later Nightmare
//     Detonation bursts around them.
// Fear, Crimson Wrest, Nightmare Detonation, Thunder Roar, Purify, Bestial Roar and Restore pick their targets by conditions
// (2026_11_19_71_world_forever_blackmaw_hold_fights.sql).

#include "ScriptMgr.h"
#include "Creature.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellInfo.h"
#include "TemporarySummon.h"
#include "eternity_encounter_tracker.h"
#include <algorithm>
#include <array>
#include <list>
#include <vector>

namespace
{
constexpr uint32 ETERNITY_BMH_MAP_ID = 2974;

enum EternityBlackmawBosses : uint32
{
    CBMH_ENC_WITHERMAW = 0,
    CBMH_ENC_IMPAAN = 1,
    CBMH_ENC_BLOODMANE = 2,
    CBMH_ENC_BONESNOUT = 3,
    CBMH_ENC_VARROX = 4,
    CBMH_ENC_BEHEMOTH = 5,
    CBMH_ENC_SPIRIT = 6,
    CBMH_ENC_MAX
};

enum EternityBlackmawCreatures : uint32
{
    NPC_BMH_WITHERMAW = 247195,
    NPC_BMH_BONESNOUT = 247198,
    NPC_BMH_IMPAAN = 247206,
    NPC_BMH_BEHEMOTH = 247207,
    NPC_BMH_BLOODMANE = 247209,
    NPC_BMH_SPIRIT = 247231,
    NPC_BMH_VARROX = 247234,
    NPC_BMH_IMP = 247432,
    NPC_BMH_CLAWBERT = 247996,
    NPC_BMH_FERAL_SPIRIT = 248216,
    NPC_BMH_BRAMBLESNAP = 248765,
    NPC_BMH_ETHEREAL_WOLF = 249061,
    NPC_BMH_ETHEREAL_SPIDER = 249064,
    NPC_BMH_ETHEREAL_BEAR = 249065,
    NPC_BMH_RITUALIST = 258668,
    NPC_BMH_FLESH_MAGGOT = 268878,
    NPC_BMH_DEVOTEE = 277474,
    NPC_BMH_STALKER = 255435        // Invisible Stalker (2026_11_14_40): where Nightmare Detonation bursts
};

enum EternityBlackmawSpells : uint32
{
    // all present in the 70938 client
    SPELL_BMH_MAUL = 1242907,                // 25% of the target's health
    SPELL_BMH_INTIMIDATING_ROAR = 1242884,   // fear around the caster
    SPELL_BMH_WRITHING_MASS = 1302783,       // Withermaw: missile 1302785 summons a Flesh Maggot 5-15 y away
    SPELL_BMH_STOMP = 1244416,               // stun and 20% of health around the caster
    SPELL_BMH_TRAMPLE = 5568,
    SPELL_BMH_PROFANE_BULWARK = 1277406,     // -25% damage taken per living Ritualist (the amount is set when cast)
    SPELL_BMH_CHAIN_LIGHTNING = 1245324,
    SPELL_BMH_PURGE = 1245883,
    SPELL_BMH_PROFANE_PROTECTION = 1247237,  // immune to all schools
    SPELL_BMH_PURIFY = 1247252,              // removes 1247237
    SPELL_BMH_FIREBALL = 1248131,            // 30% of the target's health
    SPELL_BMH_FIRE_NOVA = 1248008,
    SPELL_BMH_BESTIAL_ROAR = 1245119,
    SPELL_BMH_WHIRLWIND = 1244484,
    SPELL_BMH_THUNDER_ROAR = 1245154,
    SPELL_BMH_VICIOUS_MAUL = 1245164,        // 30% of the target's health and a bleed (10% a second), melee
    SPELL_BMH_BEST_SERVED_COLD = 1245095,    // 8 s cast: the Behemoth eats Clawbert and heals himself to full
    SPELL_BMH_IMPS = 1243312,                // Impaan, 4 s cast: three Imps (1243318, summon 247432)
    SPELL_BMH_FERAL_SPIRIT_SUMMON = 1245338, // Bloodmane, 3 s cast: two Feral Spirits (1245340, summon 248216)
    SPELL_BMH_RESTORE = 1244951,             // heals the Behemoth 100%
    SPELL_BMH_CLAWBERT_BOLT = 1244981,       // 35% of the target's health
    SPELL_BMH_SHADOW_BOLT_VOLLEY = 9081,
    SPELL_BMH_FEAR = 1247087,
    SPELL_BMH_CRIMSON_WREST = 1246456,       // fear and slow on the one seized
    SPELL_BMH_NIGHTMARE_DETONATION = 1246364 // 50% of health around the seized player
};

// Impaan's nineteen Shadowbolts (30% of the target's health each): one at random each time
constexpr std::array<uint32, 19> BmhImpaanBolts =
{
    1243064, 1243067, 1243068, 1243070, 1243071, 1243072, 1243073, 1243074, 1243076, 1243077,
    1243079, 1243080, 1243081, 1243082, 1243083, 1243084, 1243088, 1243089, 1243090
};

constexpr EternityBossEntry EternityBlackmawBossEntries[] =
{
    { CBMH_ENC_WITHERMAW, NPC_BMH_WITHERMAW },
    { CBMH_ENC_IMPAAN, NPC_BMH_IMPAAN },
    { CBMH_ENC_BLOODMANE, NPC_BMH_BLOODMANE },
    { CBMH_ENC_BONESNOUT, NPC_BMH_BONESNOUT },
    { CBMH_ENC_VARROX, NPC_BMH_VARROX },
    { CBMH_ENC_BEHEMOTH, NPC_BMH_BEHEMOTH },
    { CBMH_ENC_BEHEMOTH, NPC_BMH_CLAWBERT, ETERNITY_BOSS_ENGAGE_ONLY },
    { CBMH_ENC_SPIRIT, NPC_BMH_SPIRIT }
};

// the creatures standing near a boss join its fight
void BmhCallNear(Creature* me, uint32 entry, float range, Unit* who)
{
    if (!who)
        return;
    std::list<Creature*> near;
    me->GetCreatureListWithEntryInGrid(near, entry, range);
    for (Creature* c : near)
        if (c->IsAlive() && !c->IsEngaged() && c->AI())
            c->AI()->AttackStart(who);
}
}

class eternity_instance_blackmaw_hold : public InstanceMapScript
{
public:
    eternity_instance_blackmaw_hold() : InstanceMapScript("eternity_instance_blackmaw_hold", ETERNITY_BMH_MAP_ID) { }

    struct eternity_instance_blackmaw_hold_InstanceScript : public InstanceScript
    {
        eternity_instance_blackmaw_hold_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CBMH");
            SetBossNumber(CBMH_ENC_MAX);
        }

        EternityEncounterTracker _encounterTracker{ *this, EternityBlackmawBossEntries };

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

            if (_leashTimer > diff)
            {
                _leashTimer -= diff;
                return;
            }
            _leashTimer = 1000;
            LeashExteriorTrash();
        }

        // Blizzard, hotfix of 1 December 2026: "Blackmaw and Legashi creatures in the exterior portion" leash at a reasonable
        // distance. The core gives a dungeon creature no leash at all (Creature::CanCreatureAttack), so they chased a group through the
        // whole grove. Bonesnout's Ritualists belong to his fight and the hold's inside is not touched. The distance is INFERRED.
        void LeashExteriorTrash()
        {
            std::vector<Creature*> strayed;
            for (auto const& pair : instance->GetCreatureBySpawnIdStore())
            {
                Creature* creature = pair.second;
                if (!creature->IsAlive() || !creature->IsEngaged() || creature->IsInEvadeMode() || !IsExteriorTrash(creature->GetEntry()))
                    continue;
                if (creature->GetHomePosition().GetPositionY() < BmhExteriorMinY)
                    continue;
                if (creature->GetExactDist2d(creature->GetHomePosition()) > BmhExteriorLeash)
                    strayed.push_back(creature);
            }

            for (Creature* creature : strayed)
                if (CreatureAI* ai = creature->AI())
                    ai->EnterEvadeMode(CreatureAI::EVADE_REASON_BOUNDARY);
        }

        static bool IsExteriorTrash(uint32 entry)
        {
            switch (entry)
            {
                case 247235:    // Legashi Subjugator
                case 247237:    // Blackmaw Berserker
                case 247248:    // Legashi Summoner
                case 250023:    // Blackmaw Thrall
                case 250027:    // Blackmaw Headhunter
                case 255347:    // Legashi Slayer
                case 255394:    // Blackmaw Champion
                case 258152:    // Blackmaw Spearfisher
                case 258508:    // Blackmaw Shaman
                case 258516:    // Blackmaw Druid
                case 268864:    // Legashi Plaguebringer
                    return true;
                default:
                    return false;
            }
        }

        // the open-air part lies north of the hold's cave: live's spawns leave a gap there (caves below, groves above)
        static constexpr float BmhExteriorMinY = 3250.0f;
        static constexpr float BmhExteriorLeash = 100.0f;

        uint32 _leashTimer = 1000;
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new eternity_instance_blackmaw_hold_InstanceScript(map);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Withermaw (the Festering Grotto)
struct eternity_boss_blackmaw_withermaw : public ScriptedAI
{
    eternity_boss_blackmaw_withermaw(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_MAUL = 1, EV_ROAR };

    void Reset() override { _events.Reset(); _burst = false; }

    void JustEngagedWith(Unit* /*who*/) override
    {
        // live (Karrz's capture 27 Nov, one kill): Maul at 3.4, 15.6, 24.1, 30.2, 41.2 s; Intimidating Roar at 9.5 and 32.6 s
        _events.ScheduleEvent(EV_MAUL, 3s);
        _events.ScheduleEvent(EV_ROAR, 9s);
    }

    // live: six Writhing Masses at once as he dies (cast on the killing blow, while he still lives)
    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*type*/, SpellInfo const* /*spellInfo*/) override
    {
        if (_burst || damage < me->GetHealth())
            return;
        _burst = true;
        for (uint8 i = 0; i < 6; ++i)
            DoCastSelf(SPELL_BMH_WRITHING_MASS, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void UpdateAI(uint32 diff) override
    {
        // live: Writhing Mass every 2.5 s, in his fight and out of it (34 casts while the group fought Impaan nearby): a Flesh
        // Maggot drops 5-15 y from him, and Dying Throes kills it a few seconds later (~500 spawns, ~240 deaths a live run)
        _massTimer += diff;
        if (_massTimer >= 2500)
        {
            _massTimer = 0;
            if (me->IsInCombat() || me->SelectNearestPlayer(100.0f))
                DoCastSelf(SPELL_BMH_WRITHING_MASS, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        }

        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_MAUL: DoCastVictim(SPELL_BMH_MAUL); _events.Repeat(6s, 12s); break;
                case EV_ROAR: DoCastSelf(SPELL_BMH_INTIMIDATING_ROAR); _events.Repeat(23s); break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    uint32 _massTimer = 0;
    bool _burst = false;
};

// Bonesnout the Unbroken (Bonesnout's Thicket): a quarter less damage for each living Legashi Ritualist within 40 yards.
struct eternity_boss_blackmaw_bonesnout : public ScriptedAI
{
    eternity_boss_blackmaw_bonesnout(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_STOMP = 1, EV_TRAMPLE, EV_BULWARK };

    void Reset() override
    {
        _events.Reset();
        _ritualists = 0;
        me->RemoveAurasDueToSpell(SPELL_BMH_PROFANE_BULWARK);
    }

    void JustEngagedWith(Unit* who) override
    {
        BmhCallNear(me, NPC_BMH_RITUALIST, 40.0f, who);
        CountRitualists();
        _events.ScheduleEvent(EV_BULWARK, 1s);
        // live (one kill): Trample at 7.1, 15.6, 25.3, 33.8, 41.0 s; Stomp (2.8 s cast) at 11.9 and 27.7 s
        _events.ScheduleEvent(EV_TRAMPLE, 7s);
        _events.ScheduleEvent(EV_STOMP, 12s);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_BULWARK: CountRitualists(); _events.Repeat(1s); break;
                case EV_TRAMPLE: DoCastSelf(SPELL_BMH_TRAMPLE); _events.Repeat(7s, 10s); break;
                case EV_STOMP: DoCastSelf(SPELL_BMH_STOMP); _events.Repeat(16s); break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    // Profane Bulwark is the client's -25% damage taken; it is put on again with -25% per living Ritualist when the count changes
    void CountRitualists()
    {
        std::list<Creature*> ritualists;
        me->GetCreatureListWithEntryInGrid(ritualists, NPC_BMH_RITUALIST, 40.0f);
        uint32 alive = 0;
        for (Creature* r : ritualists)
            if (r->IsAlive())
                ++alive;
        alive = std::min<uint32>(alive, 4);
        if (alive == _ritualists && (alive == 0) == !me->HasAura(SPELL_BMH_PROFANE_BULWARK))
            return;
        _ritualists = alive;
        me->RemoveAurasDueToSpell(SPELL_BMH_PROFANE_BULWARK);
        if (alive)
            DoCastSelf(SPELL_BMH_PROFANE_BULWARK, CastSpellExtraArgs(TRIGGERED_FULL_MASK).AddSpellBP0(-25 * int32(alive)));
    }

    EventMap _events;
    uint32 _ritualists = 0;
};

// Impaan the Imprisoner (the Defiled Peak)
struct eternity_boss_blackmaw_impaan : public ScriptedAI
{
    eternity_boss_blackmaw_impaan(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_BOLT = 1, EV_IMPS };

    void Reset() override { _events.Reset(); }

    // live (a wipe and a kill): a pull yell, Shadowbolts (3 s casts) about every 11 s from about 10 s, and once a fight at
    // about 23 s the 4 s cast "Imps!!" (its own summon spell brings three Imps), with the yell as it ends
    void JustEngagedWith(Unit* /*who*/) override
    {
        me->Yell(urand(0, 1) ? "Impolite imposers!" : "Impatient imposters!", LANG_UNIVERSAL);
        _events.ScheduleEvent(EV_BOLT, 10s);
        _events.ScheduleEvent(EV_IMPS, 23s);
    }

    void JustSummoned(Creature* summon) override
    {
        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 60.0f, true))
            summon->AI()->AttackStart(target);
    }

    void OnSpellCast(SpellInfo const* spell) override
    {
        if (spell->Id == SPELL_BMH_IMPS)
            me->Yell("Imps!!", LANG_UNIVERSAL);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_BOLT:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, BmhImpaanBolts[urand(0, BmhImpaanBolts.size() - 1)]);
                    _events.Repeat(10s, 12s);
                    break;
                case EV_IMPS:
                    DoCastSelf(SPELL_BMH_IMPS);
                    break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// Elder Shaman Bloodmane (the low chamber of the hold)
struct eternity_boss_blackmaw_bloodmane : public ScriptedAI
{
    eternity_boss_blackmaw_bloodmane(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_CHAIN = 1, EV_PURGE, EV_SPIRITS };

    void Reset() override { _events.Reset(); }

    void JustEngagedWith(Unit* who) override
    {
        BmhCallNear(me, NPC_BMH_DEVOTEE, 30.0f, who);
        // live (one 26 s kill): the yell and Feral Spirit (3 s cast, its own summon spell) at the pull, Chain Lightning at 10.9 s,
        // Purge at 15.8 s. The repeats are INFERRED.
        me->Yell("By fang and claw!", LANG_UNIVERSAL);
        _events.ScheduleEvent(EV_SPIRITS, 0s);
        _events.ScheduleEvent(EV_CHAIN, 11s);
        _events.ScheduleEvent(EV_PURGE, 16s);
    }

    void JustSummoned(Creature* summon) override
    {
        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 60.0f, true))
            summon->AI()->AttackStart(target);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_CHAIN:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_BMH_CHAIN_LIGHTNING);
                    _events.Repeat(9s, 12s);
                    break;
                case EV_PURGE: DoCastSelf(SPELL_BMH_PURGE); _events.Repeat(18s, 22s); break;
                case EV_SPIRITS: DoCastSelf(SPELL_BMH_FERAL_SPIRIT_SUMMON); _events.Repeat(35s, 40s); break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
};

// The Unbound Spirit fight (encounter 3336) as Karrz's live capture of 27 Nov 23:32 has it (one kill, 168 s), with the
// live logs of three more runs for the cast counts:
//   0 s    Elder Bramblesnap: "With me, Pinguv! Let us begin the ritual!" and the encounter starts.
//   7.6 s  his Purify (3 s cast) lands on the first Profane Totem: its Profane Protection goes and it drains (2% a second)
//          while the group hits it. When it breaks it casts 1247916 and goes (live: no totem ever dies), and he Flame Shocks
//          the Spirit. About 7 s later he purifies the next one (live 51.2 s and 104.5 s); totems broke at 44.6, 97.1, 147.5 s.
//          After the first: "My magic is working, but there's more to do."; after the second: "Stay strong! We must
//          disrupt the ritual!"
//   The Spirit: Fire Nova every 15.7 s from 17.3 s (protected or not). Out of it come five Ethereal Spiders at 20.6 s and
//          every 41.2 s, two Ethereal Wolves at 41.2 s and every 60.5 s, an Ethereal Bear at 60.5 s and every 100.4 s.
//   With the third totem gone the Spirit can be hurt: Fireball every 13.4 s from 4.7 s on; Bramblesnap Frost Shocks it
//   every 15.7 s, Flame Shocks it, and Lightning Bolts the adds.
// INFERRED: Bramblesnap runs to each totem (Purify only reaches 15 y), the nearest totem first, a totem left alone breaks
// after 60 s at the latest, the Lightning Bolt timer, and that the adds come out of the Spirit (live has an unseen caster).
// The ritual starts when a player talks to Bramblesnap or comes near him (our choice, so a group of bots can start it too).
enum BmhSpiritActions : int32
{
    ACTION_BMH_RITUAL_START = 1,   // Bramblesnap -> Spirit: the ritual has begun
    ACTION_BMH_SPIRIT_FREE = 2,    // Bramblesnap -> Spirit: the last totem is gone
    ACTION_BMH_RITUAL_STOP = 3,    // Spirit -> Bramblesnap: the group wiped or left
    ACTION_BMH_TOTEM_BROKEN = 4,   // totem -> Bramblesnap
    ACTION_BMH_TOTEM_BREAK = 5,    // Bramblesnap -> totem: break now (left alone too long)
    ACTION_BMH_TOTEM_RESET = 6     // Bramblesnap -> totem: protected again
};

enum BmhBramblesnapTalk : uint8
{
    TALK_BRAMBLESNAP_START = 0,    // "With me, Pinguv! Let us begin the ritual!"
    TALK_BRAMBLESNAP_TOTEM_1 = 1,  // "My magic is working, but there's more to do."
    TALK_BRAMBLESNAP_TOTEM_2 = 2   // "Stay strong! We must disrupt the ritual!"
};

constexpr uint32 NPC_BMH_PROFANE_TOTEM = 248781;
constexpr uint32 SPELL_BMH_TOTEM_BREAK = 1247916;      // dummy, the totem as it breaks
constexpr uint32 SPELL_BMH_ETHEREAL_ARRIVE = 1248083;  // the adds as they come out
constexpr uint32 SPELL_BMH_FLAME_SHOCK = 1248000;
constexpr uint32 SPELL_BMH_FROST_SHOCK = 1248001;
constexpr uint32 SPELL_BMH_LIGHTNING_BOLT = 1247998;

// Unbound Spirit (the west room): untouchable until Elder Bramblesnap has broken the three Profane Totems.
struct eternity_boss_blackmaw_unbound_spirit : public ScriptedAI
{
    eternity_boss_blackmaw_unbound_spirit(Creature* creature) : ScriptedAI(creature), _summons(creature) { }

    enum : uint32 { EV_NOVA = 1, EV_SPIDERS, EV_WOLVES, EV_BEAR, EV_FIREBALL, EV_GUARD };

    void JustAppeared() override
    {
        ScriptedAI::JustAppeared();
        Protect();
    }

    void Reset() override
    {
        _events.Reset();
        _summons.DespawnAll();
        if (_ritual)
            if (Creature* bramblesnap = me->FindNearestCreature(NPC_BMH_BRAMBLESNAP, 100.0f))
                bramblesnap->AI()->DoAction(ACTION_BMH_RITUAL_STOP);
        _ritual = false;
        _free = false;
        Protect();
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_BMH_RITUAL_START && !_ritual && me->IsAlive())
        {
            _ritual = true;
            me->SetImmuneToPC(false);   // still immune to all schools: the group can not hurt it, but Fire Nova reaches them
            std::list<Player*> players;
            me->GetPlayerListInGrid(players, 60.0f);
            for (Player* player : players)
                if (player->IsAlive() && !player->IsGameMaster())
                    me->EngageWithTarget(player);
            _events.ScheduleEvent(EV_NOVA, 17300ms);
            _events.ScheduleEvent(EV_SPIDERS, 20600ms);
            _events.ScheduleEvent(EV_WOLVES, 41200ms);
            _events.ScheduleEvent(EV_BEAR, 60500ms);
        }
        else if (action == ACTION_BMH_SPIRIT_FREE && _ritual && !_free)
        {
            _free = true;
            me->RemoveAurasDueToSpell(SPELL_BMH_PROFANE_PROTECTION);
            me->SetControlled(false, UNIT_STATE_ROOT);
            me->SetReactState(REACT_AGGRESSIVE);
            _events.ScheduleEvent(EV_FIREBALL, 4700ms);
        }
    }

    void JustSummoned(Creature* summon) override
    {
        _summons.Summon(summon);
        summon->CastSpell(summon, SPELL_BMH_ETHEREAL_ARRIVE, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 60.0f, true))
            summon->AI()->AttackStart(target);
    }

    void JustDied(Unit* /*killer*/) override
    {
        _events.Reset();
        _summons.DespawnAll();
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_ritual)
        {
            // out of the fight: keep the protection on (the aura has a duration of its own in the client)
            _guardTimer += diff;
            if (_guardTimer >= 2000)
            {
                _guardTimer = 0;
                Protect();
            }
            return;
        }

        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_NOVA:
                    DoCastSelf(SPELL_BMH_FIRE_NOVA);
                    _events.Repeat(15700ms);
                    break;
                case EV_SPIDERS:
                    Wave(NPC_BMH_ETHEREAL_SPIDER, 5);
                    _events.Repeat(41200ms);
                    break;
                case EV_WOLVES:
                    Wave(NPC_BMH_ETHEREAL_WOLF, 2);
                    _events.Repeat(60500ms);
                    break;
                case EV_BEAR:
                    Wave(NPC_BMH_ETHEREAL_BEAR, 1);
                    _events.Repeat(100400ms);
                    break;
                case EV_FIREBALL:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_BMH_FIREBALL);
                    _events.Repeat(13400ms);
                    break;
                default: break;
            }
        }

        // while protected it stands in the ritual and only casts
        if (!_free)
        {
            if (!me->HasAura(SPELL_BMH_PROFANE_PROTECTION))
                DoCastSelf(SPELL_BMH_PROFANE_PROTECTION, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        }

        if (_free)
            DoMeleeAttackIfReady();
    }

private:
    void Wave(uint32 entry, uint8 count)
    {
        for (uint8 i = 0; i < count; ++i)
            me->SummonCreature(entry, me->GetRandomNearPosition(8.0f), TEMPSUMMON_CORPSE_TIMED_DESPAWN, 10s);
    }

    // the Spirit stays out of reach (players can neither hit nor pull it) until the ritual starts
    void Protect()
    {
        if (!me->IsAlive())
            return;
        if (!me->HasAura(SPELL_BMH_PROFANE_PROTECTION))
            DoCastSelf(SPELL_BMH_PROFANE_PROTECTION, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        me->SetImmuneToPC(true);
        me->SetReactState(REACT_PASSIVE);
        me->SetControlled(true, UNIT_STATE_ROOT);
    }

    EventMap _events;
    SummonList _summons;
    uint32 _guardTimer = 0;
    bool _ritual = false;
    bool _free = false;
};

// Profane Totem: protected until Bramblesnap's Purify lands on it, then it drains and the group can hit it. It never dies:
// at what would be the killing blow it breaks (1247916) and goes.
struct eternity_npc_blackmaw_profane_totem : public ScriptedAI
{
    eternity_npc_blackmaw_profane_totem(Creature* creature) : ScriptedAI(creature) { }

    void JustAppeared() override
    {
        ScriptedAI::JustAppeared();
        Guard();
    }

    void Reset() override
    {
        if (!_purified)
            Guard();
    }

    void SpellHit(WorldObject* /*caster*/, SpellInfo const* spellInfo) override
    {
        if (spellInfo->Id != SPELL_BMH_PURIFY || _purified || _broken)
            return;
        _purified = true;
        me->RemoveAurasDueToSpell(SPELL_BMH_PROFANE_PROTECTION);
        me->SetImmuneToPC(false);
    }

    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*type*/, SpellInfo const* /*spellInfo*/) override
    {
        if (_broken || damage < me->GetHealth())
            return;
        damage = me->GetHealth() > 1 ? me->GetHealth() - 1 : 0;
        Break();
    }

    void DoAction(int32 action) override
    {
        if (action == ACTION_BMH_TOTEM_BREAK)
            Break();
        else if (action == ACTION_BMH_TOTEM_RESET)
        {
            _purified = false;
            _broken = false;
            me->RemoveAllAuras();
            me->SetFullHealth();
            Guard();
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (_purified || _broken)
            return;
        _guardTimer += diff;
        if (_guardTimer >= 2000)
        {
            _guardTimer = 0;
            Guard();
        }
    }

private:
    void Guard()
    {
        if (!me->IsAlive())
            return;
        if (!me->HasAura(SPELL_BMH_PROFANE_PROTECTION))
            DoCastSelf(SPELL_BMH_PROFANE_PROTECTION, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        me->SetImmuneToPC(true);
        me->SetReactState(REACT_PASSIVE);
        me->SetControlled(true, UNIT_STATE_ROOT);
    }

    void Break()
    {
        if (_broken)
            return;
        _broken = true;
        DoCastSelf(SPELL_BMH_TOTEM_BREAK, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        me->SetImmuneToPC(true);
        me->CombatStop(true);
        if (Creature* bramblesnap = me->FindNearestCreature(NPC_BMH_BRAMBLESNAP, 100.0f))
            bramblesnap->AI()->DoAction(ACTION_BMH_TOTEM_BROKEN);
        // gone, not dead; Bramblesnap brings it back if the group wipes
        me->DespawnOrUnsummon(1s, Seconds(7 * DAY));
    }

    uint32 _guardTimer = 0;
    bool _purified = false;
    bool _broken = false;
};

// Elder Bramblesnap: leads the ritual, purifies the totems one by one, then helps against the Spirit.
struct eternity_npc_blackmaw_bramblesnap : public ScriptedAI
{
    eternity_npc_blackmaw_bramblesnap(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_NEXT_TOTEM = 1, EV_TOTEM_TIMEOUT, EV_FLAME_SHOCK, EV_FROST_SHOCK, EV_LIGHTNING_BOLT };
    static constexpr uint32 PointTotem = 1;

    void Reset() override
    {
        _events.Reset();
        _started = false;
        _broken = 0;
    }

    bool OnGossipHello(Player* player) override
    {
        CloseGossipMenuFor(player);
        StartRitual();
        return true;
    }

    // a player who comes close starts it too
    void MoveInLineOfSight(Unit* who) override
    {
        if (!_started && who->IsPlayer() && who->IsAlive() && !who->ToPlayer()->IsGameMaster() && me->IsWithinDistInMap(who, 15.0f))
            StartRitual();
    }

    void DoAction(int32 action) override
    {
        switch (action)
        {
            case ACTION_BMH_TOTEM_BROKEN:
                if (!_started)
                    return;
                _events.CancelEvent(EV_TOTEM_TIMEOUT);
                ++_broken;
                _events.ScheduleEvent(EV_FLAME_SHOCK, 500ms);
                if (_broken == 1)
                    Talk(TALK_BRAMBLESNAP_TOTEM_1);
                else if (_broken == 2)
                    Talk(TALK_BRAMBLESNAP_TOTEM_2);
                if (_broken < 3)
                    _events.ScheduleEvent(EV_NEXT_TOTEM, 3s);
                else
                {
                    if (Creature* spirit = Spirit())
                        spirit->AI()->DoAction(ACTION_BMH_SPIRIT_FREE);
                    _events.ScheduleEvent(EV_FROST_SHOCK, 1s);
                    _events.ScheduleEvent(EV_LIGHTNING_BOLT, 2s);
                }
                break;
            case ACTION_BMH_RITUAL_STOP:
                StopRitual();
                break;
            default: break;
        }
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE || id != PointTotem || !_started)
            return;
        if (Creature* totem = ObjectAccessor::GetCreature(*me, _currentGuid))
            me->SetFacingToObject(totem);
        DoCastSelf(SPELL_BMH_PURIFY);
        _events.ScheduleEvent(EV_TOTEM_TIMEOUT, 63s);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_started)
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_NEXT_TOTEM:
                    GoToNextTotem();
                    break;
                case EV_TOTEM_TIMEOUT:
                    // nobody hit it: it breaks anyway
                    if (Creature* totem = ObjectAccessor::GetCreature(*me, _currentGuid))
                        totem->AI()->DoAction(ACTION_BMH_TOTEM_BREAK);
                    break;
                case EV_FLAME_SHOCK:
                    if (Creature* spirit = Spirit())
                        DoCast(spirit, SPELL_BMH_FLAME_SHOCK, CastSpellExtraArgs(TRIGGERED_IGNORE_POWER_AND_REAGENT_COST_NO_TRIGGER));
                    if (_broken >= 3)
                        _events.Repeat(19400ms);
                    break;
                case EV_FROST_SHOCK:
                    if (Creature* spirit = Spirit())
                        DoCast(spirit, SPELL_BMH_FROST_SHOCK, CastSpellExtraArgs(TRIGGERED_IGNORE_POWER_AND_REAGENT_COST_NO_TRIGGER));
                    _events.Repeat(15700ms);
                    break;
                case EV_LIGHTNING_BOLT:
                    if (Creature* add = NearestAdd())
                        DoCast(add, SPELL_BMH_LIGHTNING_BOLT, CastSpellExtraArgs(TRIGGERED_IGNORE_POWER_AND_REAGENT_COST_NO_TRIGGER));
                    _events.Repeat(6s, 8s);
                    break;
                default: break;
            }
        }

        // the Spirit is dead: the ritual is over
        if (_broken >= 3 && !Spirit())
        {
            _events.Reset();
            _started = false;
            me->GetMotionMaster()->MoveTargetedHome();
        }
    }

private:
    Creature* Spirit() const
    {
        Creature* spirit = me->FindNearestCreature(NPC_BMH_SPIRIT, 100.0f);
        return spirit && spirit->IsAlive() ? spirit : nullptr;
    }

    Creature* NearestAdd() const
    {
        for (uint32 entry : { NPC_BMH_ETHEREAL_SPIDER, NPC_BMH_ETHEREAL_WOLF, NPC_BMH_ETHEREAL_BEAR })
            if (Creature* add = me->FindNearestCreature(entry, 40.0f))
                return add;
        return nullptr;
    }

    void StartRitual()
    {
        if (_started)
            return;
        Creature* spirit = Spirit();
        if (!spirit || !spirit->HasAura(SPELL_BMH_PROFANE_PROTECTION) || spirit->IsEngaged())
            return;
        std::list<Creature*> totems;
        me->GetCreatureListWithEntryInGrid(totems, NPC_BMH_PROFANE_TOTEM, 100.0f);
        totems.remove_if([](Creature* t) { return !t->IsAlive(); });
        if (totems.empty())
            return;
        _totemSpawns.clear();
        for (Creature* t : totems)
            _totemSpawns.push_back(t->GetSpawnId());
        _started = true;
        _broken = 3 - std::min<uint32>(3, uint32(totems.size()));   // a totem missing for any reason counts as broken
        Talk(TALK_BRAMBLESNAP_START);
        spirit->AI()->DoAction(ACTION_BMH_RITUAL_START);
        _events.ScheduleEvent(EV_NEXT_TOTEM, 1s);
    }

    void GoToNextTotem()
    {
        std::list<Creature*> totems;
        me->GetCreatureListWithEntryInGrid(totems, NPC_BMH_PROFANE_TOTEM, 100.0f);
        Creature* next = nullptr;
        for (Creature* t : totems)
            if (t->IsAlive() && t->HasAura(SPELL_BMH_PROFANE_PROTECTION) && (!next || me->GetDistance(t) < me->GetDistance(next)))
                next = t;
        if (!next)
        {
            // nothing left to purify: the Spirit is open
            _broken = 3;
            if (Creature* spirit = Spirit())
                spirit->AI()->DoAction(ACTION_BMH_SPIRIT_FREE);
            _events.ScheduleEvent(EV_FROST_SHOCK, 1s);
            _events.ScheduleEvent(EV_LIGHTNING_BOLT, 2s);
            return;
        }
        _currentGuid = next->GetGUID();
        me->GetMotionMaster()->MovePoint(PointTotem, next->GetNearPosition(5.0f, next->GetAbsoluteAngle(me)));
    }

    // the group wiped or left: the totems come back protected, and the ritual can run again
    void StopRitual()
    {
        _events.Reset();
        _started = false;
        _broken = 0;
        me->InterruptNonMeleeSpells(false);
        std::list<Creature*> totems;
        me->GetCreatureListWithEntryInGrid(totems, NPC_BMH_PROFANE_TOTEM, 100.0f);
        for (Creature* t : totems)
            if (t->IsAlive())
                t->AI()->DoAction(ACTION_BMH_TOTEM_RESET);
        for (ObjectGuid::LowType spawnId : _totemSpawns)
            me->GetMap()->Respawn(SPAWN_TYPE_CREATURE, spawnId);
        me->GetMotionMaster()->MoveTargetedHome();
    }

    EventMap _events;
    ObjectGuid _currentGuid;
    std::vector<ObjectGuid::LowType> _totemSpawns;
    uint32 _broken = 0;
    bool _started = false;
};

// Clawbert, the Behemoth's keeper. As Karrz's live capture of 27 Nov 23:25 (one kill, encounter 3323) has it: Lightning Bolt about
// every 11 s from 6 s, Restore on the Behemoth on a timer (13 s, then about every 11 s; it heals him to full whatever his
// health), and he cannot die: at 1 health the Behemoth eats him (Best Served Cold) and he goes. All six lines are his.
enum BmhClawbertTalk : uint8
{
    TALK_CLAWBERT_PULL = 0,      // "Kill the intruders, you half-wit!"
    TALK_CLAWBERT_RESTORE = 1,   // "What would you do without me?"
    TALK_CLAWBERT_ROAR = 2,      // "I'm not a club, you imbecile!" (live: with Improvised Weapon at the second Bestial Roar)
    TALK_CLAWBERT_WHIRL = 3,     // "Aaaaaaaaaaaaaargh!!!" (at a Whirlwind with him low)
    TALK_CLAWBERT_EATEN = 4,     // "Wait, no! Stop!"
    TALK_CLAWBERT_EATEN_2 = 5    // "Noooooooooooooooo!"
};

enum BmhBehemothAction : int32
{
    ACTION_BMH_CLAWBERT_SPENT = 1   // Clawbert is down to 1 health: the Behemoth eats him
};

struct eternity_npc_blackmaw_clawbert : public ScriptedAI
{
    eternity_npc_blackmaw_clawbert(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_BOLT = 1, EV_RESTORE };

    void Reset() override
    {
        _events.Reset();
        _spent = false;
    }

    void JustEngagedWith(Unit* who) override
    {
        BmhCallNear(me, NPC_BMH_BEHEMOTH, 30.0f, who);
        Talk(TALK_CLAWBERT_PULL);
        TC_LOG_INFO("scripts", "Blackmaw Hold {}: Clawbert engaged by {}", me->GetMap()->GetInstanceId(), who ? who->GetName() : "nobody");
        _events.ScheduleEvent(EV_BOLT, 6s);              // live: 6.2, 16.6, 30.0, 40.8 s
        _events.ScheduleEvent(EV_RESTORE, 13s);          // live: 13.4 and 24.3 s
    }

    // He is not killed: the Behemoth eats him once he is spent (live: his health stopped at 1, then he was removed).
    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*type*/, SpellInfo const* /*spellInfo*/) override
    {
        if (damage < me->GetHealth())
            return;
        damage = me->GetHealth() > 1 ? me->GetHealth() - 1 : 0;
        if (_spent)
            return;
        _spent = true;
        _events.Reset();
        TC_LOG_INFO("scripts", "Blackmaw Hold {}: Clawbert is spent (1 health), calling the Behemoth", me->GetMap()->GetInstanceId());
        me->InterruptNonMeleeSpells(false);
        if (Creature* behemoth = me->FindNearestCreature(NPC_BMH_BEHEMOTH, 60.0f); behemoth && behemoth->IsAlive() && behemoth->IsAIEnabled())
            behemoth->AI()->DoAction(ACTION_BMH_CLAWBERT_SPENT);
        else
            TC_LOG_INFO("scripts", "Blackmaw Hold {}: Clawbert is spent but no living Behemoth within 60 y", me->GetMap()->GetInstanceId());
    }

    // he should never die (the Behemoth eats him); a death here came by a path that is not damage
    void JustDied(Unit* killer) override
    {
        TC_LOG_INFO("scripts", "Blackmaw Hold {}: Clawbert died (killer {}), spent={}", me->GetMap()->GetInstanceId(),
            killer ? killer->GetName() : "none", _spent);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_BOLT:
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                        DoCast(target, SPELL_BMH_CLAWBERT_BOLT);
                    _events.Repeat(10s, 13s);
                    break;
                case EV_RESTORE:
                    // on the timer, not held for a share of his health: live started it with the Behemoth at 68% and 77%
                    if (Creature* behemoth = me->FindNearestCreature(NPC_BMH_BEHEMOTH, 40.0f); behemoth && behemoth->IsAlive())
                    {
                        Talk(TALK_CLAWBERT_RESTORE);
                        DoCast(behemoth, SPELL_BMH_RESTORE);
                    }
                    _events.Repeat(10s, 12s);
                    break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    EventMap _events;
    bool _spent = false;
};

// Blackmaw Behemoth (the east cave), as the live capture has it: Bestial Roar about every 17 s from 11 s and Whirlwind about
// every 28-30 s from 20 s; Vicious Maul on his target every 11-16 s from 14 s, the whole fight. When Clawbert is spent the
// Behemoth casts Best Served Cold (8 s; the spell heals him to full at the end), Clawbert yells and goes, and from then on the
// Behemoth uses Thunder Roar (about every 17-19 s) in place of Bestial Roar. INFERRED: the timers come from one kill.
struct eternity_boss_blackmaw_behemoth : public ScriptedAI
{
    eternity_boss_blackmaw_behemoth(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_ROAR = 1, EV_WHIRLWIND, EV_MAUL, EV_THUNDER, EV_EATEN_2, EV_CLAWBERT_GONE };

    void Reset() override
    {
        _events.Reset();
        _ate = false;
        _roars = 0;
        _clawbert.Clear();
        // a group that wipes after the eat finds Clawbert back with him, as at the first pull
        if (_clawbertSpawnId)
        {
            me->GetMap()->Respawn(SPAWN_TYPE_CREATURE, _clawbertSpawnId);
            _clawbertSpawnId = 0;
        }
    }

    void JustEngagedWith(Unit* who) override
    {
        BmhCallNear(me, NPC_BMH_CLAWBERT, 30.0f, who);
        _events.ScheduleEvent(EV_ROAR, 11s);             // live: 11.0, 27.9, 44.9 s
        _events.ScheduleEvent(EV_WHIRLWIND, 20s);        // live: 20.3, 48.1, 78.4 s
        _events.ScheduleEvent(EV_MAUL, 14s);             // live: 14.6, 30.0, 40.8, 61.8, 76.0, 91.7 s
    }

    void JustDied(Unit* /*killer*/) override
    {
        Creature* clawbert = me->FindNearestCreature(NPC_BMH_CLAWBERT, 60.0f, false);
        TC_LOG_INFO("scripts", "Blackmaw Hold {}: the Behemoth died, ate={}, Clawbert {}", me->GetMap()->GetInstanceId(), _ate,
            !clawbert ? "not near" : clawbert->IsAlive() ? fmt::format("alive at {:.0f}% health, in combat={}", clawbert->GetHealthPct(), clawbert->IsInCombat()) : std::string("dead"));
    }

    void DoAction(int32 action) override
    {
        if (action != ACTION_BMH_CLAWBERT_SPENT || _ate)
            return;
        Creature* clawbert = me->FindNearestCreature(NPC_BMH_CLAWBERT, 60.0f);
        if (!clawbert)
            return;
        _ate = true;
        _clawbert = clawbert->GetGUID();
        _clawbertSpawnId = clawbert->GetSpawnId();
        _events.CancelEvent(EV_ROAR);
        clawbert->AI()->Talk(TALK_CLAWBERT_EATEN);
        me->InterruptNonMeleeSpells(false);
        SpellCastResult const r = DoCastSelf(SPELL_BMH_BEST_SERVED_COLD);
        TC_LOG_INFO("scripts", "Blackmaw Hold {}: the Behemoth eats Clawbert at {:.0f}% health (Best Served Cold result {})",
            me->GetMap()->GetInstanceId(), me->GetHealthPct(), uint32(r));
        _events.ScheduleEvent(EV_EATEN_2, 3800ms);      // live: line 5 at +3.9 s
        _events.ScheduleEvent(EV_CLAWBERT_GONE, 7300ms);  // live: removed at +7.3 s, the cast ends at +8 s
        _events.ScheduleEvent(EV_THUNDER, 9700ms);      // live: first Thunder Roar 1.7 s after the cast
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);

        // the eat's lines and Clawbert leaving run while the Behemoth is casting
        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_EATEN_2:
                    if (Creature* clawbert = ObjectAccessor::GetCreature(*me, _clawbert))
                        clawbert->AI()->Talk(TALK_CLAWBERT_EATEN_2);
                    break;
                case EV_CLAWBERT_GONE:
                    if (Creature* clawbert = ObjectAccessor::GetCreature(*me, _clawbert))
                        clawbert->DespawnOrUnsummon();
                    break;
                default:
                    if (me->HasUnitState(UNIT_STATE_CASTING))
                    {
                        _events.Repeat(500ms);
                        break;
                    }
                    Cast(ev);
                    break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    void Cast(uint32 ev)
    {
        switch (ev)
        {
            case EV_ROAR:
                DoCastSelf(SPELL_BMH_BESTIAL_ROAR);
                if (++_roars == 2)
                    if (Creature* clawbert = me->FindNearestCreature(NPC_BMH_CLAWBERT, 60.0f); clawbert && clawbert->IsAlive())
                        clawbert->AI()->Talk(TALK_CLAWBERT_ROAR);
                _events.Repeat(16s, 18s);
                break;
            case EV_WHIRLWIND:
                DoCastSelf(SPELL_BMH_WHIRLWIND);
                if (!_ate)
                    if (Creature* clawbert = me->FindNearestCreature(NPC_BMH_CLAWBERT, 60.0f); clawbert && clawbert->IsAlive() && clawbert->HealthBelowPct(30))
                        clawbert->AI()->Talk(TALK_CLAWBERT_WHIRL);
                _events.Repeat(28s, 30s);
                break;
            case EV_MAUL:
                DoCastVictim(SPELL_BMH_VICIOUS_MAUL);
                _events.Repeat(11s, 16s);
                break;
            case EV_THUNDER:
                DoCastSelf(SPELL_BMH_THUNDER_ROAR);
                _events.Repeat(17s, 19s);
                break;
            default: break;
        }
    }

    EventMap _events;
    ObjectGuid _clawbert;
    ObjectGuid::LowType _clawbertSpawnId = 0;
    uint8 _roars = 0;
    bool _ate = false;
};

// Varrox Bleakhoof (the end of the hold)
struct eternity_boss_blackmaw_varrox : public ScriptedAI
{
    eternity_boss_blackmaw_varrox(Creature* creature) : ScriptedAI(creature) { }

    enum : uint32 { EV_CALL = 1, EV_VOLLEY, EV_FEAR, EV_WREST, EV_DETONATE };

    void Reset() override
    {
        _events.Reset();
        _seized.Clear();
    }

    // live (one kill, Karrz's capture 27 Nov): a fixed 24.7 s cycle. "The shadows call!" at 11.0 s, Crimson Wrest at 13.4, Fear
    // at 21.9, the Nightmare Detonation burst at 23.0, Shadow Bolt Volley at 24.4, then again from 35.7.
    void JustEngagedWith(Unit* /*who*/) override
    {
        me->Yell("Ha! You stand against me?", LANG_UNIVERSAL);
        ScheduleCycle(11000ms);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        _events.Update(diff);
        if (me->HasUnitState(UNIT_STATE_CASTING))
            return;

        while (uint32 ev = _events.ExecuteEvent())
        {
            switch (ev)
            {
                case EV_CALL:
                    me->Yell("The shadows call!", LANG_UNIVERSAL);
                    ScheduleCycle(24700ms);
                    break;
                case EV_VOLLEY: DoCastSelf(SPELL_BMH_SHADOW_BOLT_VOLLEY); break;
                case EV_FEAR: DoCastSelf(SPELL_BMH_FEAR); break;
                case EV_WREST:
                    // one player is seized (the spell's own fear and slow on that player only)
                    if (Unit* target = SelectTarget(SelectTargetMethod::Random, 1, 40.0f, true))
                    {
                        me->AddAura(SPELL_BMH_CRIMSON_WREST, target);
                        _seized = target->GetGUID();
                    }
                    break;
                case EV_DETONATE:
                    // the burst comes from where the seized player stands: a stalker there casts it for Varrox
                    if (Unit* seized = ObjectAccessor::GetUnit(*me, _seized))
                        if (Creature* stalker = me->SummonCreature(NPC_BMH_STALKER, seized->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 5s))
                        {
                            stalker->SetFaction(me->GetFaction());
                            stalker->CastSpell(stalker, SPELL_BMH_NIGHTMARE_DETONATION, CastSpellExtraArgs(TRIGGERED_FULL_MASK).SetOriginalCaster(me->GetGUID()));
                        }
                    _seized.Clear();
                    break;
                default: break;
            }
        }

        DoMeleeAttackIfReady();
    }

private:
    // one cycle from its "The shadows call!" (the times are from it); the next call comes 24.7 s after this one
    void ScheduleCycle(Milliseconds call)
    {
        _events.ScheduleEvent(EV_CALL, call);
        _events.ScheduleEvent(EV_WREST, call + 2400ms);
        _events.ScheduleEvent(EV_FEAR, call + 10900ms);
        _events.ScheduleEvent(EV_DETONATE, call + 12000ms);
        _events.ScheduleEvent(EV_VOLLEY, call + 13400ms);
    }

    EventMap _events;
    ObjectGuid _seized;
};

void AddSC_eternity_instance_blackmaw_hold()
{
    new eternity_instance_blackmaw_hold();
    RegisterCreatureAI(eternity_boss_blackmaw_withermaw);
    RegisterCreatureAI(eternity_boss_blackmaw_bonesnout);
    RegisterCreatureAI(eternity_boss_blackmaw_impaan);
    RegisterCreatureAI(eternity_boss_blackmaw_bloodmane);
    RegisterCreatureAI(eternity_boss_blackmaw_unbound_spirit);
    RegisterCreatureAI(eternity_npc_blackmaw_bramblesnap);
    RegisterCreatureAI(eternity_npc_blackmaw_profane_totem);
    RegisterCreatureAI(eternity_npc_blackmaw_clawbert);
    RegisterCreatureAI(eternity_boss_blackmaw_behemoth);
    RegisterCreatureAI(eternity_boss_blackmaw_varrox);
}
