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

// Classic 1.60 (Forever): The Shaper's Terrace (map 3001, levels 58-60). Encounters from the 70938 DungeonEncounter.db2 (map 3001,
// in their journal order): 3498 Titanosaur, 3499 Tor'Rel and Izha'Rel, 3500 Thunderhoof, 3501 Venomridge, 3507 the Direhorn
// Matriarch, 3503 Cinder, 3504 King Op, 3597 Snowtalon, 3505 Bolt, 3600 Vitrix, 3502 Nanaya.
//
// Which spells each boss casts was first from Everlake's Forever dungeon work (github.com/buildthehomelab, GPL), which takes them from
// the public dungeon guides; every spell id was checked in our 70938 client and is cast with the client's values (the spells new to
// Forever scale with the caster's level by themselves). This file is our own code.
// LIVE (Karrz's full clear of 1 December 2026 20:23, client 1.60.1.71139, sniff-1201-2023-facts): each boss's first cast after the
// pull and the gap between casts, Tor'Rel's Berserk, Nanaya's Root Self / Energize / Energized turns, the four Archival Panels and the
// bosses they call, where those appear, and their emotes. Still INFERRED, where one fight of 40-70 s shows a spell only once: the
// gap after Titanosaur's Mighty Blow and Nanaya's Powerful Slam, Izha'Rel's Chilled, the green and yellow turns of Nanaya (the fight
// ended before them: their order and their spells' timing are ours, like the blue and red ones she showed), and Thunderhoof's gap
// after his one Lightning Cloud. Also live (the same capture, read again): the two area triggers (Lightning Cloud 44156, Nanaya's
// Blizzard 43329; world 2026_12_01_61), Bolt's way down from his cliff, and Nanaya's four lines before the pull.
//
// The Archival Panels: yellow 672255 calls Bolt, fire 673520 Cinder, ice 672256 Snowtalon, green 650303 Vitrix. On live each boss is
// a new creature that appears about 4 s after a panel is used, with the emote, and comes to the group. They have no standing spawn
// (world 2026_12_01_60 removes ours). What a panel takes from the player is not in the capture (no item left Karrz's bags), so a
// panel calls its boss on any use while the boss is neither dead nor already called.
//
//   Titanosaur: Mighty Blow on the tank (knocks back), Terrifying Roar (fear around him).
//   Tor'Rel and Izha'Rel (one encounter, both must die): pulling one brings the other. Tor'Rel claws the tank with Fiery Talons,
//     Izha'Rel puts Chilled and Frost Shock on others. Tor'Rel goes Berserk 19.4 s into the fight ("%s becomes enraged!").
//   Thunderhoof: Thunderclap, Shock and Chain Lightning, and Lightning Cloud 6535 at a player's spot (3 s cast, at 11 s): a 7 y
//     sphere for 15 s (area trigger 44156) that puts 1301404 on whoever stands in it.
//   Venomridge: Tendon Rip on the tank, Poison Bolt Volley.
//   Direhorn Matriarch: Tail Lash (stun around her), Puncture on the tank, Trihorn Charge at someone else.
//   Cinder: Radiating Heat (burns around him, on him from the moment he appears), Conflagration on someone (it then burns the
//     players next to them). He appears roaring (1310251).
//   King Op: Shock; the Eastgrotto gorillas around him join.
//   Snowtalon: Frost Nova, Howling Blast at someone.
//   Bolt: Thunderclap, Chain Lightning. He appears on the cliff west of his panel, comes down it (a run and two jumps, live's
//     splines), walks up to the panel and casts Lightning Strike (1310516).
//   Vitrix: Leech Poison and Poison Shock at someone.
//   Nanaya: Powerful Slam (stun around her), Sonic Screech (cone), and the powers of the four crystals beside her pillar in turn:
//     every 17 s from 18 s she roots herself (1290732) and Energizes from one crystal (1 s cast at the Blue, Red, Green or Yellow
//     Crystal 272458/272457/272459/272460), then carries its Energized aura and its spell: blue Blizzard on someone, red Blast Wave
//     (every 6 s), green Poison Cloud, yellow Chain Lightning. Live showed blue at 18 s and red at 35 s.
//     Her Blizzard is her own 1291167 at a player's spot: a 10 y sphere with no end (area trigger 43329; on live it outlived her)
//     that puts 1291168 on whoever stands in it. Her Poison Cloud makes area trigger 42526, which no capture shows yet: she casts
//     Poison Cloud 3815 instead.
//     Before the pull she speaks four lines: "Assimilation protocol activated.", 4.6 s later "Indexing.", at 8.7 s "Prismatic
//     conflux aligned.", at 14.3 s "Security breach detected in site K-001. Engagement protocols initiated." (live: from her
//     appearance; ours, standing, from the first player in sight within 50 y).

#include "ScriptMgr.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MovementTypedefs.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellInfo.h"
#include "TemporarySummon.h"
#include "eternity_encounter_tracker.h"
#include <array>
#include <iterator>
#include <list>
#include <span>

namespace
{
constexpr uint32 ETERNITY_ST_MAP_ID = 3001;

enum EternityShapersBosses : uint32
{
    CST_ENC_TITANOSAUR = 0,
    CST_ENC_RAVASAUR_HUNTERS = 1,
    CST_ENC_THUNDERHOOF = 2,
    CST_ENC_VENOMRIDGE = 3,
    CST_ENC_DIREHORN_MATRIARCH = 4,
    CST_ENC_CINDER = 5,
    CST_ENC_KING_OP = 6,
    CST_ENC_SNOWTALON = 7,
    CST_ENC_BOLT = 8,
    CST_ENC_VITRIX = 9,
    CST_ENC_NANAYA = 10,
    CST_ENC_MAX
};

enum EternityShapersCreatures : uint32
{
    NPC_CST_TITANOSAUR = 253201,
    NPC_CST_IZHAREL = 253218,
    NPC_CST_NANAYA = 261809,
    NPC_CST_TORREL = 261811,
    NPC_CST_THUNDERHOOF = 261812,
    NPC_CST_VENOMRIDGE = 261813,
    NPC_CST_CINDER = 261974,
    NPC_CST_KING_OP = 261993,
    NPC_CST_BOLT = 262081,
    NPC_CST_DIREHORN_MATRIARCH = 262127,
    NPC_CST_SNOWTALON = 262297,
    NPC_CST_VITRIX = 272561,
    NPC_CST_EASTGROTTO_GORILLA = 262299,
    NPC_CST_EASTGROTTO_DWELLER = 262300,
    NPC_CST_EASTGROTTO_SILVERBACK = 262301
};

enum EternityShapersObjects : uint32
{
    GO_CST_PANEL_YELLOW = 672255,   // Bolt
    GO_CST_PANEL_FIRE = 673520,     // Cinder
    GO_CST_PANEL_ICE = 672256,      // Snowtalon
    GO_CST_PANEL_GREEN = 650303     // Vitrix
};

enum EternityShapersTexts : uint8
{
    TEXT_CST_ARRIVAL = 0,           // Bolt, Snowtalon, Vitrix: the emote as they appear
    TEXT_CST_TORREL_ENRAGE = 0,     // Tor'Rel: "%s becomes enraged!"
    TEXT_CST_NANAYA_GREET = 0,      // Nanaya: "Assimilation protocol activated."
    TEXT_CST_NANAYA_BREACH = 1,     // Nanaya: "Security breach detected in site K-001. Engagement protocols initiated."
    TEXT_CST_NANAYA_INDEXING = 2,   // Nanaya: "Indexing."
    TEXT_CST_NANAYA_CONFLUX = 3     // Nanaya: "Prismatic conflux aligned."
};

// a panel's boss is told who called it
constexpr int32 ACTION_CST_PANEL_CALL = 1;
// Bolt's way down from his cliff (live's splines, 1 Dec 2026)
enum EternityShapersBoltPoints : uint32
{
    POINT_CST_BOLT_EDGE = 1,
    POINT_CST_BOLT_JUMP_1,
    POINT_CST_BOLT_JUMP_2,
    POINT_CST_BOLT_PANEL
};

enum EternityShapersSpells : uint32
{
    // all present in the 70938 client
    SPELL_CST_MIGHTY_BLOW = 1294312,
    SPELL_CST_TERRIFYING_ROAR = 1294313,
    SPELL_CST_BERSERK = 1287747,
    SPELL_CST_FIERY_TALONS = 1287756,
    SPELL_CST_CHILLED = 6136,
    SPELL_CST_FROST_SHOCK = 15089,
    SPELL_CST_THUNDERCLAP_HOOF = 8078,
    SPELL_CST_LIGHTNING_CLOUD = 6535,          // area trigger 44156 (create properties 43486)
    SPELL_CST_SHOCK = 12553,
    SPELL_CST_CHAIN_LIGHTNING = 1310513,
    SPELL_CST_TENDON_RIP = 3604,
    SPELL_CST_POISON_BOLT_VOLLEY = 1310365,
    SPELL_CST_TAIL_LASH = 1287872,
    SPELL_CST_TRIHORN_CHARGE = 1287876,
    SPELL_CST_PUNCTURE = 1287886,
    SPELL_CST_RADIATING_HEAT = 1310267,
    SPELL_CST_CONFLAGRATION = 1310512,
    SPELL_CST_FROST_NOVA = 1310354,
    SPELL_CST_HOWLING_BLAST = 1310514,
    SPELL_CST_THUNDERCLAP_BOLT = 15588,
    SPELL_CST_LEECH_POISON = 1312869,
    SPELL_CST_POISON_SHOCK = 1312870,
    SPELL_CST_POWERFUL_SLAM = 1290463,
    SPELL_CST_SONIC_SCREECH = 1290464,
    SPELL_CST_NANAYA_BLIZZARD = 1291167,       // area trigger 43329 (create properties 42519)
    SPELL_CST_BLAST_WAVE = 1291176,
    SPELL_CST_NANAYA_POISON_CLOUD = 3815,      // Poison Cloud around the caster (her own 1291274 needs area trigger 42526)
    SPELL_CST_NANAYA_CHAIN_LIGHTNING = 1291380,
    SPELL_CST_NANAYA_ROOT_SELF = 1290732,
    SPELL_CST_ENERGIZE_RED = 1290506,          // Energize X: 1 s cast at the crystal (conditions, world 2026_12_01_60)
    SPELL_CST_ENERGIZE_BLUE = 1290507,
    SPELL_CST_ENERGIZE_GREEN = 1290508,
    SPELL_CST_ENERGIZE_YELLOW = 1290509,
    SPELL_CST_ENERGIZED_RED = 1290510,         // Energized X: the crystal's power on Nanaya (the icons: Qiraji crystals 02 red,
    SPELL_CST_ENERGIZED_BLUE = 1290511,        // 04 blue, 03 green, 01 yellow)
    SPELL_CST_ENERGIZED_GREEN = 1290512,
    SPELL_CST_ENERGIZED_YELLOW = 1290513,
    SPELL_CST_BOLT_LIGHTNING_STRIKE = 1310516, // Bolt, as he comes in
    SPELL_CST_CINDER_ROAR = 1310251            // Cinder, as he appears
};

constexpr EternityBossEntry EternityShapersBossEntries[] =
{
    { CST_ENC_TITANOSAUR, NPC_CST_TITANOSAUR },
    { CST_ENC_RAVASAUR_HUNTERS, NPC_CST_TORREL },
    { CST_ENC_RAVASAUR_HUNTERS, NPC_CST_IZHAREL },
    { CST_ENC_THUNDERHOOF, NPC_CST_THUNDERHOOF },
    { CST_ENC_VENOMRIDGE, NPC_CST_VENOMRIDGE },
    { CST_ENC_DIREHORN_MATRIARCH, NPC_CST_DIREHORN_MATRIARCH },
    { CST_ENC_CINDER, NPC_CST_CINDER },
    { CST_ENC_KING_OP, NPC_CST_KING_OP },
    { CST_ENC_SNOWTALON, NPC_CST_SNOWTALON },
    { CST_ENC_BOLT, NPC_CST_BOLT },
    { CST_ENC_VITRIX, NPC_CST_VITRIX },
    { CST_ENC_NANAYA, NPC_CST_NANAYA }
};

// who an ability goes at
enum class CstTarget : uint8
{
    Self,       // the spell picks its targets around the boss
    Tank,       // the boss's victim
    Anyone,     // someone of the group at random
    NotTank,    // someone at random but the tank (falls back to the tank when alone)
    Spot,       // the ground under someone at random
    Away        // someone at least 10 yards off
};

struct CstAbility
{
    uint32 Spell;
    CstTarget Target;
    Milliseconds First;
    Milliseconds RepeatMin;
    Milliseconds RepeatMax;
};

// A boss of the terrace: its abilities on their own timers (live's, see the top of the file), and the creatures that join it when it
// is pulled.
struct eternity_shapers_boss : public ScriptedAI
{
    eternity_shapers_boss(Creature* creature, std::span<CstAbility const> abilities) : ScriptedAI(creature), _abilities(abilities) { }

    void Reset() override { _events.Reset(); }

    void JustEngagedWith(Unit* who) override
    {
        for (uint32 i = 0; i < _abilities.size(); ++i)
            _events.ScheduleEvent(i + 1, _abilities[i].First);
        CallHelpers(who);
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
            if (ev > _abilities.size())
            {
                OnExtraEvent(ev);
                if (me->HasUnitState(UNIT_STATE_CASTING))
                    return;
                continue;
            }
            CstAbility const& ability = _abilities[ev - 1];
            // refused, or nobody where it can reach: again shortly, not a whole gap later
            if (CanUse(ability) && Use(ability) != SPELL_CAST_OK)
                _events.Repeat(1500ms);
            else
                _events.Repeat(ability.RepeatMin, ability.RepeatMax);
            if (me->HasUnitState(UNIT_STATE_CASTING))
                return;
        }

        DoMeleeAttackIfReady();
    }

protected:
    // the creatures standing near the boss that join its fight
    virtual void CallHelpers(Unit* /*who*/) { }
    // events past the ability list
    virtual void OnExtraEvent(uint32 /*ev*/) { }
    // whether an ability may be used now (Nanaya: only her current panel's)
    virtual bool CanUse(CstAbility const& /*ability*/) const { return true; }

    SpellCastResult Use(CstAbility const& ability)
    {
        switch (ability.Target)
        {
            case CstTarget::Self:
                return DoCastSelf(ability.Spell);
            case CstTarget::Tank:
                return DoCastVictim(ability.Spell);
            case CstTarget::Anyone:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                    return DoCast(target, ability.Spell);
                break;
            case CstTarget::NotTank:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 1, 40.0f, true))
                    return DoCast(target, ability.Spell);
                return DoCastVictim(ability.Spell);
            case CstTarget::Spot:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, 40.0f, true))
                    return me->CastSpell(target->GetPosition(), ability.Spell, CastSpellExtraArgs());
                break;
            case CstTarget::Away:
                if (Unit* target = SelectTarget(SelectTargetMethod::Random, 0, -10.0f, true))
                    return DoCast(target, ability.Spell);
                return SPELL_FAILED_BAD_TARGETS;
        }
        return SPELL_CAST_OK;
    }

    void CallNear(uint32 entry, float range, Unit* who)
    {
        if (!who)
            return;
        std::list<Creature*> near;
        me->GetCreatureListWithEntryInGrid(near, entry, range);
        for (Creature* c : near)
            if (c->IsAlive() && !c->IsEngaged() && c->AI())
                c->AI()->AttackStart(who);
    }

    EventMap _events;

private:
    std::span<CstAbility const> _abilities;
};

// Live first casts and gaps (1 Dec 2026). Where a fight showed a spell only once, the gap is marked INFERRED.
constexpr CstAbility CstTitanosaurAbilities[] =
{
    { SPELL_CST_TERRIFYING_ROAR, CstTarget::Self, 17s, 38s, 38s },
    { SPELL_CST_MIGHTY_BLOW, CstTarget::Away, 57s, 57s, 57s }               // reaches 10 to 30 yd; once at 57 s of 70, two seconds after the roar; the gap INFERRED
};

constexpr CstAbility CstTorRelAbilities[] =
{
    { SPELL_CST_FIERY_TALONS, CstTarget::Tank, 3600ms, 6s, 10s }
};

constexpr CstAbility CstIzhaRelAbilities[] =
{
    { SPELL_CST_FROST_SHOCK, CstTarget::Anyone, 12s, 17s, 19s },
    { SPELL_CST_CHILLED, CstTarget::NotTank, 4s, 12s, 15s }                // live casts it, its timing not read: INFERRED
};

constexpr CstAbility CstThunderhoofAbilities[] =
{
    { SPELL_CST_THUNDERCLAP_HOOF, CstTarget::Self, 10s, 13s, 14s },
    { SPELL_CST_CHAIN_LIGHTNING, CstTarget::Anyone, 15s, 13s, 15s },
    { SPELL_CST_SHOCK, CstTarget::Anyone, 17s, 17s, 17s },
    { SPELL_CST_LIGHTNING_CLOUD, CstTarget::Spot, 11s, 35s, 35s }          // once at 11 s of 45; the gap INFERRED
};

constexpr CstAbility CstVenomridgeAbilities[] =
{
    { SPELL_CST_POISON_BOLT_VOLLEY, CstTarget::Self, 7s, 18s, 18s },
    { SPELL_CST_TENDON_RIP, CstTarget::Tank, 13s, 22s, 22s }
};

constexpr CstAbility CstDirehornAbilities[] =
{
    { SPELL_CST_PUNCTURE, CstTarget::Tank, 4600ms, 11s, 13s },
    { SPELL_CST_TAIL_LASH, CstTarget::Self, 13s, 23s, 23s },
    { SPELL_CST_TRIHORN_CHARGE, CstTarget::NotTank, 18s, 29s, 29s }          // its hit (1287879) is the charge's own trigger
};

constexpr CstAbility CstCinderAbilities[] =
{
    { SPELL_CST_CONFLAGRATION, CstTarget::NotTank, 11s, 25500ms, 25500ms }   // Radiating Heat is on him from his arrival
};

constexpr CstAbility CstKingOpAbilities[] =
{
    { SPELL_CST_SHOCK, CstTarget::Anyone, 4s, 7s, 10s }                     // not fought on 1 Dec: INFERRED
};

constexpr CstAbility CstSnowtalonAbilities[] =
{
    { SPELL_CST_HOWLING_BLAST, CstTarget::Anyone, 3600ms, 5s, 7s },
    { SPELL_CST_FROST_NOVA, CstTarget::Self, 8400ms, 13s, 15s }
};

constexpr CstAbility CstBoltAbilities[] =
{
    { SPELL_CST_CHAIN_LIGHTNING, CstTarget::Anyone, 5s, 6s, 11s },
    { SPELL_CST_THUNDERCLAP_BOLT, CstTarget::Self, 7s, 13400ms, 13400ms }
};

constexpr CstAbility CstVitrixAbilities[] =
{
    { SPELL_CST_POISON_SHOCK, CstTarget::Anyone, 4500ms, 12s, 15s },
    { SPELL_CST_LEECH_POISON, CstTarget::Anyone, 12s, 11s, 13s }
};

// Nanaya: the first two all fight; the other four are one crystal each, used only while that crystal's power is hers (the first
// cast of each comes 6 s after she takes the power, NanayaEnergized; until then they wait).
constexpr Milliseconds CST_NANAYA_UNPOWERED = 3600s;
constexpr CstAbility CstNanayaAbilities[] =
{
    { SPELL_CST_POWERFUL_SLAM, CstTarget::Self, 52s, 30s, 30s },                                    // once at 52 s of 58; gap INFERRED
    { SPELL_CST_SONIC_SCREECH, CstTarget::Tank, 9700ms, 16s, 18s },
    { SPELL_CST_NANAYA_BLIZZARD, CstTarget::Spot, CST_NANAYA_UNPOWERED, 12s, 12s },               // blue: 6 s after; gap INFERRED
    { SPELL_CST_BLAST_WAVE, CstTarget::Self, CST_NANAYA_UNPOWERED, 6s, 6s },                      // red: 6 s after, every 6 s
    { SPELL_CST_NANAYA_POISON_CLOUD, CstTarget::Self, CST_NANAYA_UNPOWERED, 9s, 11s },            // green: INFERRED
    { SPELL_CST_NANAYA_CHAIN_LIGHTNING, CstTarget::Anyone, CST_NANAYA_UNPOWERED, 6s, 8s }         // yellow: INFERRED
};

// Nanaya's crystals in the order she takes them (blue at 18 s and red at 35 s on live; green then yellow ours), 1:1 with the four
// crystal abilities above.
struct CstNanayaCrystal
{
    uint32 Energize;
    uint32 Energized;
};

constexpr CstNanayaCrystal CstNanayaCrystals[] =
{
    { SPELL_CST_ENERGIZE_BLUE, SPELL_CST_ENERGIZED_BLUE },
    { SPELL_CST_ENERGIZE_RED, SPELL_CST_ENERGIZED_RED },
    { SPELL_CST_ENERGIZE_GREEN, SPELL_CST_ENERGIZED_GREEN },
    { SPELL_CST_ENERGIZE_YELLOW, SPELL_CST_ENERGIZED_YELLOW }
};

// The Archival Panels and the boss each one calls: where live's boss appeared (1 Dec 2026), and its encounter.
struct CstPanelBoss
{
    uint32 Panel;
    uint32 Boss;
    uint32 Encounter;
    Position Spot;
};

CstPanelBoss const CstPanelBosses[] =
{
    { GO_CST_PANEL_YELLOW, NPC_CST_BOLT, CST_ENC_BOLT, { -5990.94f, -1203.45f, 78.59f, 0.0f } },        // on the cliff west of his panel
    { GO_CST_PANEL_FIRE, NPC_CST_CINDER, CST_ENC_CINDER, { -5890.99f, -880.32f, 110.97f, 0.0f } },
    { GO_CST_PANEL_ICE, NPC_CST_SNOWTALON, CST_ENC_SNOWTALON, { -5481.14f, -810.88f, 20.03f, 0.0f } },
    { GO_CST_PANEL_GREEN, NPC_CST_VITRIX, CST_ENC_VITRIX, { -5606.12f, -1318.06f, 37.22f, 0.0f } }     // 96 y west of her panel
};

// how long after the panel's use the boss appears (live: about 4 s, all four)
constexpr Milliseconds CST_PANEL_SUMMON_DELAY = 4s;
}

class eternity_instance_shapers_terrace : public InstanceMapScript
{
public:
    eternity_instance_shapers_terrace() : InstanceMapScript("eternity_instance_shapers_terrace", ETERNITY_ST_MAP_ID) { }

    struct eternity_instance_shapers_terrace_InstanceScript : public InstanceScript
    {
        eternity_instance_shapers_terrace_InstanceScript(InstanceMap* map) : InstanceScript(map)
        {
            SetHeaders("CST");
            SetBossNumber(CST_ENC_MAX);
        }

        EternityEncounterTracker _encounterTracker{ *this, EternityShapersBossEntries };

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

            _panelEvents.Update(diff);
            while (uint32 ev = _panelEvents.ExecuteEvent())
                SummonPanelBoss(ev - 1);
        }

        // An Archival Panel was used (eternity_go_shapers_archival_panel): its boss appears after CST_PANEL_SUMMON_DELAY, unless it is
        // dead, already called (alive in the instance), or on its way.
        void SetGuidData(uint32 type, ObjectGuid data) override
        {
            for (uint8 i = 0; i < std::size(CstPanelBosses); ++i)
            {
                CstPanelBoss const& pb = CstPanelBosses[i];
                if (pb.Panel != type)
                    continue;
                if (GetBossState(pb.Encounter) == DONE)
                    return;
                if (_panelPending[i])
                    return;
                if (Creature* boss = instance->GetCreature(_panelBoss[i]); boss && boss->IsAlive())
                    return;
                _panelCaller[i] = data;
                _panelPending[i] = true;
                _panelEvents.ScheduleEvent(i + 1, CST_PANEL_SUMMON_DELAY);
                return;
            }
        }

    private:
        void SummonPanelBoss(uint32 index)
        {
            if (index >= std::size(CstPanelBosses))
                return;
            _panelPending[index] = false;
            CstPanelBoss const& pb = CstPanelBosses[index];
            if (GetBossState(pb.Encounter) == DONE)
                return;
            Position spot = pb.Spot;
            Player* caller = ObjectAccessor::GetPlayer(instance, _panelCaller[index]);
            if (caller)
                spot.SetOrientation(spot.GetAbsoluteAngle(caller));
            TempSummon* boss = instance->SummonCreature(pb.Boss, spot);
            if (!boss)
                return;
            _panelBoss[index] = boss->GetGUID();
            if (boss->AI())
                boss->AI()->SetGUID(_panelCaller[index], ACTION_CST_PANEL_CALL);
        }

        EventMap _panelEvents;
        std::array<ObjectGuid, std::size(CstPanelBosses)> _panelBoss = { };
        std::array<ObjectGuid, std::size(CstPanelBosses)> _panelCaller = { };
        std::array<bool, std::size(CstPanelBosses)> _panelPending = { };
    };

    InstanceScript* GetInstanceScript(InstanceMap* map) const override
    {
        return new eternity_instance_shapers_terrace_InstanceScript(map);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// A boss an Archival Panel calls (the instance script summons it and passes who used the panel): it arrives (its emote, its arrival
// spells) and goes for that player, as live's came to the group that called them.
struct eternity_shapers_panel_boss : public eternity_shapers_boss
{
    eternity_shapers_panel_boss(Creature* creature, std::span<CstAbility const> abilities, bool hasArrivalText)
        : eternity_shapers_boss(creature, abilities), _hasArrivalText(hasArrivalText) { }

    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        if (id != ACTION_CST_PANEL_CALL)
            return;
        _caller = guid;
        if (_hasArrivalText)
            Talk(TEXT_CST_ARRIVAL);
        Arrive();
    }

protected:
    // the boss's own arrival; by default it goes straight for the caller
    virtual void Arrive() { GoForCaller(); }

    void GoForCaller()
    {
        if (me->IsEngaged())
            return;
        Player* target = ObjectAccessor::GetPlayer(*me, _caller);
        if (!target || !target->IsAlive() || !me->IsValidAttackTarget(target))
            target = me->SelectNearestPlayer(100.0f);
        if (target)
            AttackStart(target);
    }

private:
    ObjectGuid _caller;
    bool _hasArrivalText;
};

struct eternity_boss_shapers_titanosaur : public eternity_shapers_boss
{
    eternity_boss_shapers_titanosaur(Creature* creature) : eternity_shapers_boss(creature, CstTitanosaurAbilities) { }
};

// Tor'Rel and Izha'Rel, the Ravasaur Hunters: pulled together. Tor'Rel goes Berserk 19.4 s into the fight (live).
struct eternity_shapers_ravasaur_hunter : public eternity_shapers_boss
{
    eternity_shapers_ravasaur_hunter(Creature* creature, std::span<CstAbility const> abilities, uint32 mate)
        : eternity_shapers_boss(creature, abilities), _mate(mate) { }

protected:
    void CallHelpers(Unit* who) override { CallNear(_mate, 40.0f, who); }

private:
    uint32 _mate;
};

struct eternity_boss_shapers_torrel : public eternity_shapers_ravasaur_hunter
{
    eternity_boss_shapers_torrel(Creature* creature) : eternity_shapers_ravasaur_hunter(creature, CstTorRelAbilities, NPC_CST_IZHAREL) { }

    static constexpr uint32 EV_BERSERK = std::size(CstTorRelAbilities) + 1;

    void JustEngagedWith(Unit* who) override
    {
        eternity_shapers_ravasaur_hunter::JustEngagedWith(who);
        _events.ScheduleEvent(EV_BERSERK, 19400ms);
    }

protected:
    void OnExtraEvent(uint32 ev) override
    {
        if (ev != EV_BERSERK)
            return;
        DoCastSelf(SPELL_CST_BERSERK);
        Talk(TEXT_CST_TORREL_ENRAGE);
    }
};

struct eternity_boss_shapers_izharel : public eternity_shapers_ravasaur_hunter
{
    eternity_boss_shapers_izharel(Creature* creature) : eternity_shapers_ravasaur_hunter(creature, CstIzhaRelAbilities, NPC_CST_TORREL) { }
};

struct eternity_boss_shapers_thunderhoof : public eternity_shapers_boss
{
    eternity_boss_shapers_thunderhoof(Creature* creature) : eternity_shapers_boss(creature, CstThunderhoofAbilities) { }
};

struct eternity_boss_shapers_venomridge : public eternity_shapers_boss
{
    eternity_boss_shapers_venomridge(Creature* creature) : eternity_shapers_boss(creature, CstVenomridgeAbilities) { }
};

struct eternity_boss_shapers_direhorn_matriarch : public eternity_shapers_boss
{
    eternity_boss_shapers_direhorn_matriarch(Creature* creature) : eternity_shapers_boss(creature, CstDirehornAbilities) { }
};

// Cinder (fire panel): appears roaring with Radiating Heat already burning round him, and keeps it (put back after an evade).
struct eternity_boss_shapers_cinder : public eternity_shapers_panel_boss
{
    eternity_boss_shapers_cinder(Creature* creature) : eternity_shapers_panel_boss(creature, CstCinderAbilities, false) { }

    void JustAppeared() override
    {
        eternity_shapers_panel_boss::JustAppeared();
        DoCastSelf(SPELL_CST_RADIATING_HEAT, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void JustReachedHome() override
    {
        eternity_shapers_panel_boss::JustReachedHome();
        if (!me->HasAura(SPELL_CST_RADIATING_HEAT))
            DoCastSelf(SPELL_CST_RADIATING_HEAT, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

protected:
    void Arrive() override
    {
        DoCastSelf(SPELL_CST_CINDER_ROAR);
        GoForCaller();
    }
};

// King Op: the gorillas of the east grotto come to his call.
struct eternity_boss_shapers_king_op : public eternity_shapers_boss
{
    eternity_boss_shapers_king_op(Creature* creature) : eternity_shapers_boss(creature, CstKingOpAbilities) { }

protected:
    void CallHelpers(Unit* who) override
    {
        CallNear(NPC_CST_EASTGROTTO_GORILLA, 30.0f, who);
        CallNear(NPC_CST_EASTGROTTO_DWELLER, 30.0f, who);
        CallNear(NPC_CST_EASTGROTTO_SILVERBACK, 30.0f, who);
    }
};

// Snowtalon (ice panel).
struct eternity_boss_shapers_snowtalon : public eternity_shapers_panel_boss
{
    eternity_boss_shapers_snowtalon(Creature* creature) : eternity_shapers_panel_boss(creature, CstSnowtalonAbilities, true) { }
};

// Bolt (yellow panel): appears on the cliff west of his panel and comes down to it as on live: 3.2 s after he appears he runs to the
// cliff's edge, jumps twice (2.04 s and 2.14 s, the client's gravity) to the floor by the panel, walks to it, casts Lightning Strike
// and goes for whoever used the panel. The panel's floor is his home.
struct eternity_boss_shapers_bolt : public eternity_shapers_panel_boss
{
    eternity_boss_shapers_bolt(Creature* creature) : eternity_shapers_panel_boss(creature, CstBoltAbilities, true) { }

    inline static Position const BoltEdge = { -5981.33f, -1213.36f, 72.71f };
    inline static Position const BoltJump1 = { -5938.48f, -1217.27f, 49.18f };
    inline static Position const BoltJump2 = { -5906.81f, -1216.99f, 8.88f };
    inline static Position const BoltPanel = { -5899.69f, -1218.61f, 8.87f };

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE && type != EFFECT_MOTION_TYPE)
            return;
        switch (id)
        {
            case POINT_CST_BOLT_EDGE:
                JumpTo(BoltJump1, 2.04f, POINT_CST_BOLT_JUMP_1);
                break;
            case POINT_CST_BOLT_JUMP_1:
                JumpTo(BoltJump2, 2.14f, POINT_CST_BOLT_JUMP_2);
                break;
            case POINT_CST_BOLT_JUMP_2:
                me->SetWalk(true);
                me->GetMotionMaster()->MovePoint(POINT_CST_BOLT_PANEL, BoltPanel, false);
                break;
            case POINT_CST_BOLT_PANEL:
                me->SetWalk(false);
                me->SetHomePosition(me->GetPosition());
                DoCastSelf(SPELL_CST_BOLT_LIGHTNING_STRIKE);
                GoForCaller();
                break;
            default:
                break;
        }
    }

    void UpdateAI(uint32 diff) override
    {
        if (_descendIn > 0ms)
        {
            _descendIn -= Milliseconds(diff);
            if (_descendIn <= 0ms)
            {
                _descendIn = 0ms;
                me->GetMotionMaster()->MovePoint(POINT_CST_BOLT_EDGE, BoltEdge, false);
            }
        }
        eternity_shapers_panel_boss::UpdateAI(diff);
    }

protected:
    void Arrive() override { _descendIn = 3200ms; }

private:
    // a jump that takes `seconds`, as high as the client's gravity makes it in that time
    void JumpTo(Position const& to, float seconds, uint32 point)
    {
        me->GetMotionMaster()->MoveJump(to, me->GetExactDist(to) / seconds, float(Movement::gravity) * seconds / 2.0f, point);
    }

    Milliseconds _descendIn = 0ms;
};

// Vitrix (green panel): appears 96 y west of her panel, by the way back to Tor'Rel.
struct eternity_boss_shapers_vitrix : public eternity_shapers_panel_boss
{
    eternity_boss_shapers_vitrix(Creature* creature) : eternity_shapers_panel_boss(creature, CstVitrixAbilities, true) { }
};

// Nanaya: Powerful Slam and Sonic Screech all fight, and one crystal's power at a time. Every 17 s from 18 s she roots herself and
// Energizes from the next crystal (blue, red, green, yellow); once the cast is done she carries that crystal's Energized aura and its
// spell, first 6 s later. An Energize that is interrupted is tried again on the next turn.
struct eternity_boss_shapers_nanaya : public eternity_shapers_boss
{
    eternity_boss_shapers_nanaya(Creature* creature) : eternity_shapers_boss(creature, CstNanayaAbilities) { }

    static constexpr uint32 EV_ENERGIZE = std::size(CstNanayaAbilities) + 1;
    static constexpr uint8 FIRST_CRYSTAL_ABILITY = 2;
    static constexpr uint8 CRYSTALS = std::size(CstNanayaCrystals);
    static_assert(FIRST_CRYSTAL_ABILITY + CRYSTALS == std::size(CstNanayaAbilities));

    void Reset() override
    {
        eternity_shapers_boss::Reset();
        _crystal = -1;
        _nextCrystal = 0;
        for (CstNanayaCrystal const& c : CstNanayaCrystals)
            me->RemoveAurasDueToSpell(c.Energized);
        me->RemoveAllDynObjects();   // her Blizzards: no end of their own, gone with a reset (on live they outlast her death)
    }

    void MoveInLineOfSight(Unit* who) override
    {
        if (!_greeted && who->GetTypeId() == TYPEID_PLAYER && me->IsWithinDistInMap(who, 50.0f) && me->IsWithinLOSInMap(who))
        {
            // live: from her appearance; ours stands, so from the first player in sight within 50 y (INFERRED)
            _greeted = true;
            Talk(TEXT_CST_NANAYA_GREET);
            _intro.ScheduleEvent(TEXT_CST_NANAYA_INDEXING + 1, 4600ms);
            _intro.ScheduleEvent(TEXT_CST_NANAYA_CONFLUX + 1, 8700ms);
            _intro.ScheduleEvent(TEXT_CST_NANAYA_BREACH + 1, 14300ms);
        }
        eternity_shapers_boss::MoveInLineOfSight(who);
    }

    void JustEngagedWith(Unit* who) override
    {
        eternity_shapers_boss::JustEngagedWith(who);
        // pulled before her lines were done: the breach line now, the rest left out
        if (!_intro.Empty())
        {
            _intro.Reset();
            Talk(TEXT_CST_NANAYA_BREACH);
        }
        _events.ScheduleEvent(EV_ENERGIZE, 18s);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!_intro.Empty())
        {
            _intro.Update(diff);
            while (uint32 ev = _intro.ExecuteEvent())
                Talk(uint8(ev - 1));
        }
        eternity_shapers_boss::UpdateAI(diff);
    }

    void OnSpellCast(SpellInfo const* spell) override
    {
        for (uint8 i = 0; i < CRYSTALS; ++i)
        {
            if (CstNanayaCrystals[i].Energize != spell->Id)
                continue;
            for (CstNanayaCrystal const& c : CstNanayaCrystals)
                me->RemoveAurasDueToSpell(c.Energized);
            DoCastSelf(CstNanayaCrystals[i].Energized, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
            _crystal = i;
            _nextCrystal = (i + 1) % CRYSTALS;
            _events.RescheduleEvent(FIRST_CRYSTAL_ABILITY + i + 1, 6s);
            return;
        }
    }

protected:
    void OnExtraEvent(uint32 ev) override
    {
        if (ev != EV_ENERGIZE)
            return;
        DoCastSelf(SPELL_CST_NANAYA_ROOT_SELF, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        DoCastAOE(CstNanayaCrystals[_nextCrystal].Energize);
        _events.Repeat(17s);
    }

    bool CanUse(CstAbility const& ability) const override
    {
        for (uint8 i = 0; i < CRYSTALS; ++i)
            if (CstNanayaAbilities[FIRST_CRYSTAL_ABILITY + i].Spell == ability.Spell)
                return i == _crystal;
        return true;
    }

private:
    int8 _crystal = -1;
    uint8 _nextCrystal = 0;
    bool _greeted = false;
    EventMap _intro;
};

// The Archival Panels: a use calls the panel's boss (the instance script decides whether it comes). The panel's own text still shows.
struct eternity_go_shapers_archival_panel : public GameObjectAI
{
    eternity_go_shapers_archival_panel(GameObject* go) : GameObjectAI(go) { }

    bool OnGossipHello(Player* player) override
    {
        if (InstanceScript* instance = me->GetInstanceScript())
            instance->SetGuidData(me->GetEntry(), player->GetGUID());
        return false;
    }
};

void AddSC_eternity_instance_shapers_terrace()
{
    new eternity_instance_shapers_terrace();
    RegisterCreatureAI(eternity_boss_shapers_titanosaur);
    RegisterCreatureAI(eternity_boss_shapers_torrel);
    RegisterCreatureAI(eternity_boss_shapers_izharel);
    RegisterCreatureAI(eternity_boss_shapers_thunderhoof);
    RegisterCreatureAI(eternity_boss_shapers_venomridge);
    RegisterCreatureAI(eternity_boss_shapers_direhorn_matriarch);
    RegisterCreatureAI(eternity_boss_shapers_cinder);
    RegisterCreatureAI(eternity_boss_shapers_king_op);
    RegisterCreatureAI(eternity_boss_shapers_snowtalon);
    RegisterCreatureAI(eternity_boss_shapers_bolt);
    RegisterCreatureAI(eternity_boss_shapers_vitrix);
    RegisterCreatureAI(eternity_boss_shapers_nanaya);
    RegisterGameObjectAI(eternity_go_shapers_archival_panel);
}
