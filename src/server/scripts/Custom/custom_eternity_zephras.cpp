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

/*
 * The story scenes of Zephras Isle, home of Forever's Skyborne (Eternity realm, map 2991), and the airships that call there.
 * Every script here is inert until creature_template / transports names it, and only Eternity's world database does.
 * What is said is in creature_text, who offers which line in gossip_menu_option; here is only what happens when.
 * Scriptnames in this file are prefixed with "npc_ety_" and "transport_ety_".
 */

#include "ScriptMgr.h"
#include "Creature.h"
#include "CreatureAIImpl.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "QuestDef.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "TemporarySummon.h"
#include "Transport.h"
#include "WaypointDefines.h"
#include <algorithm>
#include <iterator>
#include <list>
#include <vector>

namespace
{
    enum class SceneDo : uint8
    {
        Say,                                        // Actor says text group What
        Act                                         // the scene's own step What
    };

    struct SceneStep
    {
        uint32 At;                                  // milliseconds after the start, in rising order
        uint32 Actor;                               // creature entry; 0: the creature that plays the scene
        SceneDo Do;
        uint32 What;
    };

    constexpr float SceneRange = 120.0f;            // how far off an actor may stand
}

// A creature that plays a scene from a list of timed steps. Whom it summons for the scene are actors too.
class EtySceneAI : public ScriptedAI
{
public:
    explicit EtySceneAI(Creature* creature) : ScriptedAI(creature), _cast(creature) { }

    void JustAppeared() override
    {
        ScriptedAI::JustAppeared();
        Cut();
        _cast.DespawnAll();
    }

    void JustSummoned(Creature* summon) override
    {
        _cast.Summon(summon);
        OnActorEnters(summon);
    }

    void SummonedCreatureDespawn(Creature* summon) override { _cast.Despawn(summon); }

    // a fight that breaks out in the middle of the scene does not send it home when it is over
    void EnterEvadeMode(EvadeReason why) override
    {
        if (!Playing())
            ScriptedAI::EnterEvadeMode(why);
    }

    void UpdateAI(uint32 diff) override
    {
        Advance(diff);
        if (UpdateVictim())
            DoMeleeAttackIfReady();
    }

protected:
    template<size_t N>
    void Play(SceneStep const (&steps)[N])
    {
        _next = std::begin(steps);
        _end = std::end(steps);
        _clock = 0;
    }

    void Cut() { _next = _end = nullptr; }
    bool Playing() const { return _next != _end; }

    virtual void OnStep(uint32 /*step*/) { }
    virtual void OnActorEnters(Creature* /*actor*/) { }

    Creature* FindSummoned(uint32 entry) const
    {
        for (ObjectGuid const& guid : _cast)
            if (guid.GetEntry() == entry)
                if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
                    return summon;
        return nullptr;
    }

    Creature* FindActor(uint32 entry) const
    {
        if (!entry || entry == me->GetEntry())
            return me;
        if (Creature* summon = FindSummoned(entry))
            return summon;
        return me->FindNearestCreature(entry, SceneRange);
    }

    std::vector<Creature*> GetSummoned() const
    {
        std::vector<Creature*> summons;
        for (ObjectGuid const& guid : _cast)
            if (Creature* summon = ObjectAccessor::GetCreature(*me, guid))
                summons.push_back(summon);
        return summons;
    }

    // everyone near the scene who has the quest under way has seen it
    void CreditWitnesses(uint32 quest, uint32 credit, float range) const
    {
        std::list<Player*> players;
        me->GetPlayerListInGrid(players, range);
        for (Player* player : players)
            if (player->GetQuestStatus(quest) == QUEST_STATUS_INCOMPLETE)
                player->KilledMonsterCredit(credit);
    }

    SummonList _cast;

private:
    void Advance(uint32 diff)
    {
        if (!Playing())
            return;

        _clock += diff;
        while (Playing() && _next->At <= _clock)
        {
            SceneStep const& step = *_next++;       // a step may cut the scene or start another one
            if (step.Do == SceneDo::Act)
                OnStep(step.What);
            else if (Creature* actor = FindActor(step.Actor))
                if (actor->IsAlive() && actor->AI())
                    actor->AI()->Talk(uint8(step.What));
        }
    }

    SceneStep const* _next = nullptr;
    SceneStep const* _end = nullptr;
    uint32 _clock = 0;
};

/*
 * Standing Our Ground (92693), the apple orchard. "I'm ready to fight, Aamelia.": Aamelia runs to the orchard's edge, Ferauu
 * the Bludgeon and his henchmen come down the road, and the old construct that wanders there turns out to work after all.
 */
enum OrchardCreatures
{
    NPC_ETY_CYCLONE_CONSTRUCT       = 250929,
    NPC_ETY_AAMELIA_WINDFIELD       = 252800,
    NPC_ETY_FERAUU_THE_BLUDGEON     = 252863,
    NPC_ETY_BANDIT_HENCHMAN         = 252875
};

enum OrchardMisc
{
    SPELL_ETY_CONSTRUCT_LIGHTNING   = 1257106,
    SPELL_ETY_MAKE_YOUR_STAND       = 1257130,

    QUEST_ETY_STANDING_OUR_GROUND   = 92693,
    MENU_ETY_AAMELIA                = 40780,

    ACTION_ETY_ORCHARD_BEGIN        = 1,
    ACTION_ETY_ORCHARD_OVER         = 2,

    STEP_ETY_BANDITS_COME           = 1,
    STEP_ETY_CONSTRUCT_COMES,
    STEP_ETY_CONSTRUCT_STRIKES,
    STEP_ETY_CONSTRUCT_LEAVES,
    STEP_ETY_AAMELIA_GIVES_UP,
    STEP_ETY_AAMELIA_LEAVES,

    POINT_ETY_CONSTRUCT_STRIKE      = 1,
    POINT_ETY_CONSTRUCT_HOME        = 2,
    POINT_ETY_AAMELIA_HOME          = 100
};

namespace
{
    constexpr float ConstructWander = 15.0f;
    constexpr float OrchardRange = 250.0f;

    Position const ConstructStrikePos = { 2069.0f, 1557.4f, 655.2f, 1.6f };

    struct BanditPath { uint32 Entry; Position From; Position To; };
    BanditPath const Bandits[] =
    {
        { NPC_ETY_FERAUU_THE_BLUDGEON, { 2110.0f, 1543.5f, 664.7f, 3.6f }, { 2071.0f, 1571.1f, 655.7f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2115.7f, 1548.3f, 665.8f, 3.6f }, { 2078.6f, 1573.9f, 657.0f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2117.1f, 1550.8f, 666.7f, 3.6f }, { 2075.6f, 1575.6f, 656.5f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2114.5f, 1550.3f, 666.0f, 3.6f }, { 2074.4f, 1572.8f, 656.0f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2106.5f, 1535.5f, 664.9f, 3.6f }, { 2073.2f, 1559.9f, 656.2f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2108.4f, 1537.7f, 665.1f, 3.6f }, { 2070.3f, 1562.3f, 655.9f, 3.6f } },
        { NPC_ETY_BANDIT_HENCHMAN,     { 2105.8f, 1537.8f, 664.6f, 3.6f }, { 2068.4f, 1560.0f, 654.7f, 3.6f } }
    };

    // to the orchard's edge
    Position const AameliaPath[] =
    {
        { 1939.4f, 1615.4f, 647.4f }, { 1950.4f, 1609.0f, 647.2f }, { 1965.9f, 1603.3f, 647.1f },
        { 1974.1f, 1600.9f, 647.3f }, { 1984.5f, 1599.6f, 647.5f }, { 2003.9f, 1598.9f, 648.7f },
        { 2023.8f, 1595.1f, 650.3f }, { 2034.4f, 1592.7f, 651.5f }, { 2045.7f, 1588.5f, 652.5f }
    };

    constexpr SceneStep OrchardArrival[] =
    {
        {  1000, 0, SceneDo::Act, STEP_ETY_BANDITS_COME },
        {  1000, NPC_ETY_FERAUU_THE_BLUDGEON, SceneDo::Say, 0 },
        { 21000, 0, SceneDo::Act, STEP_ETY_CONSTRUCT_COMES }
    };
    constexpr SceneStep OrchardStrike[] =
    {
        {     0, 0, SceneDo::Say, 0 },
        {  3000, 0, SceneDo::Act, STEP_ETY_CONSTRUCT_STRIKES },
        {  6000, 0, SceneDo::Say, 1 },
        {  6000, 0, SceneDo::Act, STEP_ETY_CONSTRUCT_LEAVES }
    };
    constexpr SceneStep AameliaWaits[] = { { 90000, 0, SceneDo::Act, STEP_ETY_AAMELIA_GIVES_UP } };
    constexpr SceneStep AameliaDone[] = { { 5000, 0, SceneDo::Act, STEP_ETY_AAMELIA_LEAVES } };
}

// 250929 - Malfunctioning Cyclone Construct
struct npc_ety_cyclone_construct : public EtySceneAI
{
    npc_ety_cyclone_construct(Creature* creature) : EtySceneAI(creature) { }

    void JustAppeared() override
    {
        EtySceneAI::JustAppeared();
        _busy = false;
        me->GetMotionMaster()->MoveRandom(ConstructWander);
    }

    void DoAction(int32 action) override
    {
        if (action != ACTION_ETY_ORCHARD_BEGIN || _busy)
            return;

        _busy = true;
        Play(OrchardArrival);
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE)
            return;

        if (id == POINT_ETY_CONSTRUCT_STRIKE)
            Play(OrchardStrike);
        else if (id == POINT_ETY_CONSTRUCT_HOME)
        {
            _busy = false;
            me->GetMotionMaster()->MoveRandom(ConstructWander);
        }
    }

    void OnStep(uint32 step) override
    {
        switch (step)
        {
            case STEP_ETY_BANDITS_COME:
                _cast.DespawnAll();
                for (BanditPath const& path : Bandits)
                    if (Creature* bandit = me->SummonCreature(path.Entry, path.From, TEMPSUMMON_TIMED_DESPAWN, 2min))
                        bandit->GetMotionMaster()->MovePoint(0, path.To);
                break;
            case STEP_ETY_CONSTRUCT_COMES:
                me->GetMotionMaster()->Clear();
                me->GetMotionMaster()->MovePoint(POINT_ETY_CONSTRUCT_STRIKE, ConstructStrikePos);
                break;
            case STEP_ETY_CONSTRUCT_STRIKES:
                if (Creature* ferauu = FindSummoned(NPC_ETY_FERAUU_THE_BLUDGEON))
                    me->CastSpell(ferauu, SPELL_ETY_CONSTRUCT_LIGHTNING, true);
                for (Creature* bandit : GetSummoned())
                {
                    if (bandit->IsAlive())
                        bandit->KillSelf();
                    bandit->DespawnOrUnsummon(10s);
                }
                break;
            case STEP_ETY_CONSTRUCT_LEAVES:
                me->GetMotionMaster()->MovePoint(POINT_ETY_CONSTRUCT_HOME, me->GetHomePosition());
                if (Creature* aamelia = me->FindNearestCreature(NPC_ETY_AAMELIA_WINDFIELD, OrchardRange))
                    if (aamelia->AI())
                        aamelia->AI()->DoAction(ACTION_ETY_ORCHARD_OVER);
                break;
            default:
                break;
        }
    }

private:
    bool _busy = false;
};

// 252800 - Aamelia Windfield
struct npc_ety_aamelia_windfield : public EtySceneAI
{
    npc_ety_aamelia_windfield(Creature* creature) : EtySceneAI(creature) { }

    void JustAppeared() override
    {
        EtySceneAI::JustAppeared();
        _fighters.clear();
        _state = AT_HOME;
    }

    bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        if (menuId != MENU_ETY_AAMELIA || gossipListId != 0)
            return false;

        CloseGossipMenuFor(player);
        player->KilledMonsterCredit(NPC_ETY_AAMELIA_WINDFIELD);
        _fighters.insert(player->GetGUID());
        if (_state == AT_HOME)
            Run();
        return true;
    }

    void MovementInform(uint32 type, uint32 id) override
    {
        if (type != POINT_MOTION_TYPE)
            return;

        if (id == POINT_ETY_AAMELIA_HOME)
        {
            _state = AT_HOME;
            me->SetFacingTo(me->GetHomePosition().GetOrientation());
            if (!_fighters.empty())                 // someone got ready while she was on her way back
                Run();
        }
        else if (id + 1 < std::size(AameliaPath))
            me->GetMotionMaster()->MovePoint(id + 1, AameliaPath[id + 1]);
        else
        {
            _state = AT_ORCHARD;
            Play(AameliaWaits);
            if (Creature* construct = me->FindNearestCreature(NPC_ETY_CYCLONE_CONSTRUCT, OrchardRange))
                if (construct->AI())
                    construct->AI()->DoAction(ACTION_ETY_ORCHARD_BEGIN);
        }
    }

    void DoAction(int32 action) override
    {
        if (action != ACTION_ETY_ORCHARD_OVER || _state != AT_ORCHARD)
            return;

        DoCastSelf(SPELL_ETY_MAKE_YOUR_STAND, true);
        for (ObjectGuid const& guid : _fighters)
            if (Player* player = ObjectAccessor::GetPlayer(*me, guid))
                if (player->IsWithinDistInMap(me, 100.0f) && player->GetQuestStatus(QUEST_ETY_STANDING_OUR_GROUND) == QUEST_STATUS_INCOMPLETE)
                    player->KilledMonsterCredit(NPC_ETY_FERAUU_THE_BLUDGEON);
        _fighters.clear();
        Play(AameliaDone);
    }

    void OnStep(uint32 step) override
    {
        if (step == STEP_ETY_AAMELIA_GIVES_UP)      // the construct is gone; whoever waits has to ask again
            _fighters.clear();

        _state = ON_THE_WAY;
        me->GetMotionMaster()->MovePoint(POINT_ETY_AAMELIA_HOME, me->GetHomePosition());
    }

private:
    enum State { AT_HOME, ON_THE_WAY, AT_ORCHARD };

    void Run()
    {
        _state = ON_THE_WAY;
        Talk(0);
        me->GetMotionMaster()->MovePoint(0, AameliaPath[0]);
    }

    GuidSet _fighters;
    State _state = AT_HOME;
};

/*
 * A Firm Response (93746), Gustberry Lowlands. The player puts the Windshapers' question to Belathaan; High Priestess Lorthuna
 * comes down with two storms, has him struck dead and leaves the storms to the player.
 */
enum FirmResponse
{
    NPC_ETY_BELATHAAN_BRIGHTWISH    = 256247,
    NPC_ETY_LORTHUNA_LOWLANDS       = 256249,
    NPC_ETY_LIVING_STORM            = 256250,

    SPELL_ETY_FROM_THE_SKY          = 414887,
    SPELL_ETY_STORM_STRIKE          = 1268650,

    MENU_ETY_BELATHAAN              = 41553,

    STEP_ETY_STORMS_COME            = 1,
    STEP_ETY_STORMS_STRIKE,
    STEP_ETY_BELATHAAN_FALLS
};

namespace
{
    Position const LorthunaLowlandsPos = { 2853.2f, 896.5f, 773.2f, 3.1f };
    Position const LivingStormPos[] = { { 2853.7f, 890.9f, 773.1f, 2.5f }, { 2852.4f, 901.7f, 773.4f, 3.6f } };

    constexpr SceneStep FirmResponseScene[] =
    {
        {  5700, 0, SceneDo::Act, STEP_ETY_STORMS_COME },
        { 17900, 0, SceneDo::Say, 0 },
        { 23400, NPC_ETY_LORTHUNA_LOWLANDS, SceneDo::Say, 0 },
        { 32400, 0, SceneDo::Say, 1 },
        { 36200, NPC_ETY_LORTHUNA_LOWLANDS, SceneDo::Say, 1 },
        { 36500, 0, SceneDo::Act, STEP_ETY_STORMS_STRIKE },
        { 37500, 0, SceneDo::Act, STEP_ETY_BELATHAAN_FALLS }
    };
}

// 256247 - Belathaan Brightwish
struct npc_ety_belathaan_brightwish : public EtySceneAI
{
    npc_ety_belathaan_brightwish(Creature* creature) : EtySceneAI(creature) { }

    void JustAppeared() override
    {
        EtySceneAI::JustAppeared();
        _askers.clear();
    }

    void OnActorEnters(Creature* actor) override
    {
        actor->SetImmuneToPC(true);                 // they hang in the air next to him until they strike; Lorthuna never fights
        actor->SetReactState(REACT_PASSIVE);
        actor->SetFacingToObject(me);
        actor->CastSpell(actor, SPELL_ETY_FROM_THE_SKY, true);
    }

    bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        if (menuId != MENU_ETY_BELATHAAN || gossipListId != 0)
            return false;

        CloseGossipMenuFor(player);
        _askers.insert(player->GetGUID());
        if (!Playing())
            Play(FirmResponseScene);
        return true;
    }

    void OnStep(uint32 step) override
    {
        switch (step)
        {
            case STEP_ETY_STORMS_COME:
                me->SummonCreature(NPC_ETY_LORTHUNA_LOWLANDS, LorthunaLowlandsPos, TEMPSUMMON_TIMED_DESPAWN, 75s);
                for (Position const& pos : LivingStormPos)
                    me->SummonCreature(NPC_ETY_LIVING_STORM, pos, TEMPSUMMON_TIMED_DESPAWN_OUT_OF_COMBAT, 60s);
                break;
            case STEP_ETY_STORMS_STRIKE:
            {
                Player* prey = nullptr;
                for (ObjectGuid const& guid : _askers)
                {
                    Player* player = ObjectAccessor::GetPlayer(*me, guid);
                    if (!player || !player->IsWithinDistInMap(me, 60.0f))
                        continue;

                    player->KilledMonsterCredit(NPC_ETY_BELATHAAN_BRIGHTWISH);
                    if (!prey && player->IsAlive())
                        prey = player;
                }
                _askers.clear();

                for (Creature* storm : GetSummoned())
                {
                    if (storm->GetEntry() != NPC_ETY_LIVING_STORM)
                        continue;

                    storm->CastSpell(me, SPELL_ETY_STORM_STRIKE, true);
                    storm->SetImmuneToPC(false);
                    storm->SetReactState(REACT_AGGRESSIVE);
                    if (prey && storm->AI())
                        storm->AI()->AttackStart(prey);
                }
                break;
            }
            case STEP_ETY_BELATHAAN_FALLS:          // the lightning alone may not do it; he is back with his spawn's time
                if (me->IsAlive())
                    me->KillSelf();
                break;
            default:
                break;
        }
    }

private:
    GuidSet _askers;
};

/*
 * The cult's plans (94568), the call for help (92640) and the muster in Valanaar (92947): the elders talk it over.
 */
enum Elders
{
    NPC_ETY_TALAANIS_SHADOWSONG     = 252476,
    NPC_ETY_VALENNIA_STORMFIST      = 252383,
    NPC_ETY_CRYSTAL_LORTHUNA        = 264712,
    NPC_ETY_CRYSTAL_HAALIEN         = 264713,
    NPC_ETY_MUSTER_ELAADRIN         = 253812,
    NPC_ETY_MUSTER_AYESSA           = 253813,

    SPELL_ETY_CRYSTAL_PROJECTION    = 1269135,
    SPELL_ETY_CRYSTAL_FADE          = 1292781,

    QUEST_ETY_THE_CULTS_TRUE_PLANS  = 94568,
    QUEST_ETY_MAKING_OUR_MOVE       = 92947,

    MENU_ETY_TALAANIS_CRYSTAL       = 42169,
    MENU_ETY_VALENNIA_NOD           = 41312,

    STEP_ETY_CRYSTAL_PLAYS          = 1,
    STEP_ETY_CRYSTAL_FADES,
    STEP_ETY_CRYSTAL_ENDS
};

namespace
{
    Position const CrystalLorthunaPos = { 2114.7f, 545.6f, 735.4f, 0.0f };
    Position const CrystalHaalienPos = { 2118.8f, 546.1f, 735.4f, 3.19f };

    constexpr SceneStep RecallCrystalScene[] =
    {
        {   900, 0, SceneDo::Say, 0 },
        {  4800, NPC_ETY_VALENNIA_STORMFIST, SceneDo::Say, 3 },
        {  9100, 0, SceneDo::Say, 1 },
        { 15200, NPC_ETY_VALENNIA_STORMFIST, SceneDo::Say, 4 },
        { 22900, 0, SceneDo::Say, 2 },
        { 24000, 0, SceneDo::Act, STEP_ETY_CRYSTAL_PLAYS },
        { 29000, NPC_ETY_CRYSTAL_LORTHUNA, SceneDo::Say, 0 },
        { 38700, NPC_ETY_CRYSTAL_LORTHUNA, SceneDo::Say, 1 },
        { 45400, NPC_ETY_CRYSTAL_LORTHUNA, SceneDo::Say, 2 },
        { 49100, 0, SceneDo::Act, STEP_ETY_CRYSTAL_FADES },
        { 50400, 0, SceneDo::Act, STEP_ETY_CRYSTAL_ENDS },
        { 53500, NPC_ETY_VALENNIA_STORMFIST, SceneDo::Say, 5 },
        { 59500, 0, SceneDo::Say, 3 },
        { 63700, NPC_ETY_VALENNIA_STORMFIST, SceneDo::Say, 6 },
        { 73700, 0, SceneDo::Say, 4 }
    };

    constexpr SceneStep DesperateTimesScene[] =
    {
        {   500, 0, SceneDo::Say, 0 },
        { 10400, 0, SceneDo::Say, 1 },
        { 24600, 0, SceneDo::Say, 2 }
    };

    constexpr SceneStep MusterScene[] =
    {
        {   900, NPC_ETY_MUSTER_ELAADRIN, SceneDo::Say, 0 },
        {  7000, NPC_ETY_MUSTER_AYESSA, SceneDo::Say, 0 },
        { 12100, 0, SceneDo::Say, 0 },
        { 21700, NPC_ETY_MUSTER_AYESSA, SceneDo::Say, 1 },
        { 32600, 0, SceneDo::Say, 1 },
        { 39000, NPC_ETY_MUSTER_ELAADRIN, SceneDo::Say, 1 },
        { 43900, 0, SceneDo::Say, 2 }
    };
}

// 252476 - Talaanis Shadowsong: "High Elder, what about this crystal?"
struct npc_ety_talaanis_shadowsong : public EtySceneAI
{
    npc_ety_talaanis_shadowsong(Creature* creature) : EtySceneAI(creature) { }

    void OnActorEnters(Creature* actor) override
    {
        actor->SetReactState(REACT_PASSIVE);
        actor->CastSpell(actor, SPELL_ETY_CRYSTAL_PROJECTION, true);
    }

    bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        if (menuId != MENU_ETY_TALAANIS_CRYSTAL || gossipListId != 0)
            return false;

        CloseGossipMenuFor(player);
        if (!Playing())
            Play(RecallCrystalScene);
        return true;
    }

    void OnStep(uint32 step) override
    {
        switch (step)
        {
            case STEP_ETY_CRYSTAL_PLAYS:
                me->SummonCreature(NPC_ETY_CRYSTAL_LORTHUNA, CrystalLorthunaPos, TEMPSUMMON_TIMED_DESPAWN, 60s);
                me->SummonCreature(NPC_ETY_CRYSTAL_HAALIEN, CrystalHaalienPos, TEMPSUMMON_TIMED_DESPAWN, 60s);
                break;
            case STEP_ETY_CRYSTAL_FADES:
                for (Creature* image : GetSummoned())
                    image->CastSpell(image, SPELL_ETY_CRYSTAL_FADE, true);
                CreditWitnesses(QUEST_ETY_THE_CULTS_TRUE_PLANS, NPC_ETY_CRYSTAL_LORTHUNA, 40.0f);
                break;
            case STEP_ETY_CRYSTAL_ENDS:
                _cast.DespawnAll();
                break;
            default:
                break;
        }
    }
};

// 252383 - Valennia Stormfist: "<Nod at Valennia.>"
struct npc_ety_valennia_stormfist : public EtySceneAI
{
    npc_ety_valennia_stormfist(Creature* creature) : EtySceneAI(creature) { }

    bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        if (menuId != MENU_ETY_VALENNIA_NOD || gossipListId != 0)
            return false;

        CloseGossipMenuFor(player);
        player->KilledMonsterCredit(NPC_ETY_VALENNIA_STORMFIST);
        if (!Playing())
            Play(DesperateTimesScene);
        return true;
    }
};

// 253844 - Valennia Stormfist at the muster
struct npc_ety_valennia_muster : public EtySceneAI
{
    npc_ety_valennia_muster(Creature* creature) : EtySceneAI(creature) { }

    void OnQuestAccept(Player* /*player*/, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_ETY_MAKING_OUR_MOVE && !Playing())
            Play(MusterScene);
    }
};

/*
 * Confront Lorthuna (92646, 93835), the spire. Ayessa and Elaadrin cross the bridge of wind with their people. Lorthuna's call
 * brings Rohash, Lord of the East Wind, who throws her off the spire, sets his storms on the allies and stays to gloat until
 * the Earthen Ring and the Kirin Tor come through a rift. When he has gone the leaders open the way back to Valanaar.
 */
enum ConfrontLorthuna
{
    NPC_ETY_SPIRE_ELAADRIN          = 253847,
    NPC_ETY_SPIRE_AYESSA            = 253849,
    NPC_ETY_SPIRE_LORTHUNA          = 252957,
    NPC_ETY_SPIRE_SHAMAN            = 256618,
    NPC_ETY_SPIRE_MAGE              = 256619,
    NPC_ETY_ROHASH                  = 255833,
    NPC_ETY_DUKE_ANVILLAXX          = 256617,
    NPC_ETY_MALEVOLENT_STORM        = 255830,
    NPC_ETY_MULN_EARTHFURY          = 256620,
    NPC_ETY_ANSIREM_RUNEWEAVER      = 256621,
    NPC_ETY_EARTHEN_RING_SHAMAN     = 257862,
    NPC_ETY_KIRIN_TOR_MAGE          = 257866,
    NPC_ETY_CONFRONT_CREDIT         = 256634,

    GO_ETY_TRANSPLANAR_RIFT         = 617075,
    GO_ETY_PORTAL_TO_VALANAAR       = 617084,

    SPELL_ETY_TELEPORT_VISUAL       = 364884,
    SPELL_ETY_LORTHUNA_RITUAL       = 1265896,
    SPELL_ETY_STORM_ARRIVAL         = 1269456,
    SPELL_ETY_ELAADRIN_OPENS_PORTAL = 1269466,

    QUEST_ETY_CONFRONT_LORTHUNA     = 92646,
    QUEST_ETY_CONFRONT_LORTHUNA_2   = 93835,        // the same on the other side's story line

    MENU_ETY_SPIRE_AYESSA           = 63999,

    STEP_ETY_SPIRE_MARCH            = 1,
    STEP_ETY_SPIRE_FACE,
    STEP_ETY_SPIRE_ROHASH,
    STEP_ETY_SPIRE_THROW,
    STEP_ETY_SPIRE_LORTHUNA_GONE,
    STEP_ETY_SPIRE_ATTACK,
    STEP_ETY_SPIRE_STORMS,
    STEP_ETY_SPIRE_RIFT,
    STEP_ETY_SPIRE_GUARDS,
    STEP_ETY_SPIRE_BLAST,
    STEP_ETY_SPIRE_ROHASH_LEAVES,
    STEP_ETY_SPIRE_PORTAL,
    STEP_ETY_SPIRE_LEAVE,
    STEP_ETY_SPIRE_RESET
};

namespace
{
    constexpr SceneStep SpireScene[] =
    {
        {   2000, 0, SceneDo::Act, STEP_ETY_SPIRE_MARCH },
        {  25400, 0, SceneDo::Act, STEP_ETY_SPIRE_FACE },
        {  25900, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 0 },
        {  31100, 0, SceneDo::Say, 0 },
        {  38300, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 1 },
        {  46500, NPC_ETY_SPIRE_ELAADRIN, SceneDo::Say, 0 },
        {  55600, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 2 },
        {  65700, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 3 },
        {  66400, 0, SceneDo::Act, STEP_ETY_SPIRE_ROHASH },
        {  70900, NPC_ETY_ROHASH, SceneDo::Say, 0 },
        {  76500, NPC_ETY_ROHASH, SceneDo::Say, 1 },
        {  82500, NPC_ETY_ROHASH, SceneDo::Say, 2 },
        {  90600, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 4 },
        {  99000, NPC_ETY_ROHASH, SceneDo::Say, 3 },
        { 103300, 0, SceneDo::Act, STEP_ETY_SPIRE_THROW },
        { 103800, NPC_ETY_SPIRE_LORTHUNA, SceneDo::Say, 5 },
        { 105300, NPC_ETY_ROHASH, SceneDo::Say, 4 },
        { 107000, 0, SceneDo::Act, STEP_ETY_SPIRE_LORTHUNA_GONE },
        { 108800, NPC_ETY_ROHASH, SceneDo::Say, 5 },
        { 116600, NPC_ETY_ROHASH, SceneDo::Say, 6 },
        { 117000, 0, SceneDo::Act, STEP_ETY_SPIRE_ATTACK },
        { 145700, 0, SceneDo::Act, STEP_ETY_SPIRE_STORMS },
        { 153000, 0, SceneDo::Act, STEP_ETY_SPIRE_RIFT },
        { 154200, 0, SceneDo::Act, STEP_ETY_SPIRE_GUARDS },
        { 159000, 0, SceneDo::Act, STEP_ETY_SPIRE_BLAST },
        { 162000, NPC_ETY_MULN_EARTHFURY, SceneDo::Say, 0 },
        { 166100, NPC_ETY_ANSIREM_RUNEWEAVER, SceneDo::Say, 0 },
        { 172700, NPC_ETY_SPIRE_ELAADRIN, SceneDo::Say, 1 },
        { 178000, 0, SceneDo::Say, 1 },
        { 181600, NPC_ETY_ROHASH, SceneDo::Say, 7 },
        { 186500, NPC_ETY_MULN_EARTHFURY, SceneDo::Say, 1 },
        { 189900, NPC_ETY_ROHASH, SceneDo::Say, 8 },
        { 198300, 0, SceneDo::Act, STEP_ETY_SPIRE_ROHASH_LEAVES },
        { 204500, NPC_ETY_ANSIREM_RUNEWEAVER, SceneDo::Say, 1 },
        { 209200, 0, SceneDo::Say, 2 },
        { 214900, NPC_ETY_SPIRE_ELAADRIN, SceneDo::Say, 2 },
        { 220200, 0, SceneDo::Act, STEP_ETY_SPIRE_PORTAL },
        { 223500, 0, SceneDo::Act, STEP_ETY_SPIRE_LEAVE },
        { 226000, 0, SceneDo::Act, STEP_ETY_SPIRE_RESET }
    };

    // the leaders' way over the bridge to Lorthuna's spire
    Position const SpireAyessaWay[] =
    {
        { 2977.6f, 103.1f, 1170.2f }, { 2967.0f, 97.3f, 1175.8f }, { 2954.3f, 83.1f, 1181.0f },
        { 2952.4f,  74.3f, 1181.9f }, { 2952.8f, 59.9f, 1182.0f }, { 2957.9f, 50.8f, 1182.0f },
        { 2962.7f,  44.0f, 1182.0f }, { 2971.7f, 45.2f, 1182.0f }, { 2986.4f, 51.7f, 1182.0f }
    };
    Position const SpireElaadrinWay[] =
    {
        { 2996.1f, 107.5f, 1164.7f }, { 2980.7f, 102.1f, 1169.2f }, { 2966.7f, 94.0f, 1176.8f },
        { 2957.4f,  83.5f, 1180.7f }, { 2954.8f,  75.6f, 1181.7f }, { 2954.7f, 64.8f, 1182.0f },
        { 2959.3f,  52.5f, 1182.0f }, { 2969.9f,  47.6f, 1182.0f }, { 2979.9f, 54.1f, 1182.0f }
    };

    Position const SpireLorthunaPos      = { 2986.6f, 59.9f, 1182.0f, 4.33f };
    Position const SpireLorthunaFallPos  = { 2965.4f, 9.5f, 1165.4f, 4.33f };
    Position const SpireRohashPos        = { 2991.8f, 70.8f, 1182.0f, 4.08f };
    Position const SpireDukePos          = { 2986.4f, 59.3f, 1182.0f, 4.28f };
    Position const SpireFirstStormPos[]  = { { 2978.8f, 60.2f, 1182.0f, 4.60f }, { 2991.2f, 54.2f, 1182.0f, 4.16f } };
    Position const SpireStormWavePos[]   =
    {
        { 2977.9f, 73.6f, 1182.0f, 5.59f }, { 2976.2f, 68.3f, 1182.0f, 5.78f }, { 3003.1f, 63.6f, 1182.0f, 3.31f },
        { 3002.0f, 69.2f, 1182.0f, 4.13f }, { 3001.3f, 58.8f, 1182.0f, 2.89f }, { 2981.5f, 77.2f, 1182.0f, 5.37f }
    };
    Position const SpireMulnPos          = { 2983.3f, 42.9f, 1182.0f, 1.12f };
    Position const SpireAnsiremPos       = { 2977.4f, 45.6f, 1182.0f, 1.16f };
    Position const SpireRingShamanPos    = { 2985.8f, 41.6f, 1182.0f, 1.25f };
    Position const SpireKirinTorPos      = { 2974.9f, 45.3f, 1182.0f, 1.25f };
    Position const SpireRiftPos          = { 2978.0f, 40.9f, 1181.9f, 1.05f };
    Position const SpirePortalPos        = { 2982.0f, 55.1f, 1181.9f, 1.18f };

    constexpr uint32 SPIRE_FIGHT_CHECK   = 1000;    // how often the attackers are looked after, in milliseconds
    constexpr Seconds SPIRE_BACK_AFTER   = 30s;     // the leaders are ready for the next group

    // The motion master keeps a pointer to the path it is given, so these live as long as the server.
    template<size_t N>
    WaypointPath MakeRunPath(Position const (&points)[N])
    {
        WaypointPath path;
        for (size_t i = 0; i < N; ++i)
        {
            WaypointNode node(uint32(i), points[i].GetPositionX(), points[i].GetPositionY(), points[i].GetPositionZ());
            node.moveType = WAYPOINT_MOVE_TYPE_RUN;
            path.nodes.push_back(node);
        }
        return path;
    }
}

// 253849 - Ayessa Dawnsinger on the spire
struct npc_ety_ayessa_spire : public EtySceneAI
{
    npc_ety_ayessa_spire(Creature* creature) : EtySceneAI(creature) { }

    void JustAppeared() override
    {
        EtySceneAI::JustAppeared();
        _fight = false;
    }

    bool OnGossipSelect(Player* player, uint32 menuId, uint32 gossipListId) override
    {
        if (menuId != MENU_ETY_SPIRE_AYESSA || gossipListId != 0)
            return false;

        CloseGossipMenuFor(player);
        if (!Playing())
        {
            me->SummonCreature(NPC_ETY_SPIRE_LORTHUNA, SpireLorthunaPos, TEMPSUMMON_TIMED_DESPAWN, 4min);
            Play(SpireScene);
        }
        return true;
    }

    // she has to live to end the scene and open the way back
    void DamageTaken(Unit* /*attacker*/, uint32& damage, DamageEffectType /*damageType*/, SpellInfo const* /*spellInfo*/) override
    {
        if (Playing() && damage >= me->GetHealth())
            damage = me->GetHealth() - 1;
    }

    void OnActorEnters(Creature* actor) override
    {
        switch (actor->GetEntry())
        {
            case NPC_ETY_SPIRE_LORTHUNA:
                Stage(actor, SPELL_ETY_LORTHUNA_RITUAL, true);
                break;
            case NPC_ETY_ROHASH:
                Stage(actor, SPELL_ETY_STORM_ARRIVAL, true);
                break;
            case NPC_ETY_MULN_EARTHFURY:
            case NPC_ETY_ANSIREM_RUNEWEAVER:
            case NPC_ETY_EARTHEN_RING_SHAMAN:
            case NPC_ETY_KIRIN_TOR_MAGE:
                Stage(actor, SPELL_ETY_TELEPORT_VISUAL, false);
                break;
            default:
                break;
        }
    }

    void UpdateAI(uint32 diff) override
    {
        EtySceneAI::UpdateAI(diff);

        if (!_fight)
            return;
        if (_fightTimer > diff)
        {
            _fightTimer -= diff;
            return;
        }
        _fightTimer = SPIRE_FIGHT_CHECK;
        KeepAttackersOnAllies();
    }

    void OnStep(uint32 step) override
    {
        switch (step)
        {
            case STEP_ETY_SPIRE_MARCH:
            {
                static WaypointPath ayessaPath = MakeRunPath(SpireAyessaWay);
                static WaypointPath elaadrinPath = MakeRunPath(SpireElaadrinWay);
                me->GetMotionMaster()->MovePath(ayessaPath, false);
                if (Creature* elaadrin = GetElaadrin())
                    elaadrin->GetMotionMaster()->MovePath(elaadrinPath, false);
                for (Creature* ally : GetAllies())
                    ally->GetMotionMaster()->MoveFollow(me, frand(3.0f, 8.0f), ChaseAngle(frand(2.4f, 3.9f)));
                break;
            }
            case STEP_ETY_SPIRE_FACE:
            {
                Creature* lorthuna = FindSummoned(NPC_ETY_SPIRE_LORTHUNA);
                for (Creature* leader : { static_cast<Creature*>(me), GetElaadrin() })
                    if (leader && lorthuna)
                        leader->SetFacingToObject(lorthuna);
                // whoever wins a fight up here stays up here
                for (Creature* ally : GetDefenders())
                    ally->SetHomePosition(ally->GetPosition());
                break;
            }
            case STEP_ETY_SPIRE_ROHASH:
                me->SummonCreature(NPC_ETY_ROHASH, SpireRohashPos, TEMPSUMMON_TIMED_DESPAWN, 3min);
                break;
            case STEP_ETY_SPIRE_THROW:
                if (Creature* lorthuna = FindSummoned(NPC_ETY_SPIRE_LORTHUNA))
                {
                    lorthuna->InterruptNonMeleeSpells(false);
                    lorthuna->GetMotionMaster()->MoveJump(SpireLorthunaFallPos, 20.0f, 6.0f);
                }
                break;
            case STEP_ETY_SPIRE_LORTHUNA_GONE:
                if (Creature* lorthuna = FindSummoned(NPC_ETY_SPIRE_LORTHUNA))
                    lorthuna->DespawnOrUnsummon(1s);
                break;
            case STEP_ETY_SPIRE_ATTACK:
                SummonAttacker(NPC_ETY_DUKE_ANVILLAXX, SpireDukePos);
                for (Position const& pos : SpireFirstStormPos)
                    SummonAttacker(NPC_ETY_MALEVOLENT_STORM, pos);
                _fight = true;
                _fightTimer = SPIRE_FIGHT_CHECK;
                KeepAttackersOnAllies();
                break;
            case STEP_ETY_SPIRE_STORMS:             // a ring of storms that only looks on
                for (Position const& pos : SpireStormWavePos)
                    if (Creature* storm = SummonAttacker(NPC_ETY_MALEVOLENT_STORM, pos))
                    {
                        storm->SetReactState(REACT_PASSIVE);
                        storm->SetImmuneToPC(true);
                    }
                break;
            case STEP_ETY_SPIRE_RIFT:
                me->SummonGameObject(GO_ETY_TRANSPLANAR_RIFT, SpireRiftPos, QuaternionData::fromEulerAnglesZYX(SpireRiftPos.GetOrientation(), 0.0f, 0.0f), 80s);
                me->SummonCreature(NPC_ETY_MULN_EARTHFURY, SpireMulnPos, TEMPSUMMON_TIMED_DESPAWN, 75s);
                me->SummonCreature(NPC_ETY_ANSIREM_RUNEWEAVER, SpireAnsiremPos, TEMPSUMMON_TIMED_DESPAWN, 75s);
                break;
            case STEP_ETY_SPIRE_GUARDS:
                me->SummonCreature(NPC_ETY_EARTHEN_RING_SHAMAN, SpireRingShamanPos, TEMPSUMMON_TIMED_DESPAWN, 74s);
                me->SummonCreature(NPC_ETY_KIRIN_TOR_MAGE, SpireKirinTorPos, TEMPSUMMON_TIMED_DESPAWN, 74s);
                break;
            case STEP_ETY_SPIRE_BLAST:              // Muln holds the storms, Ansirem blasts them
                _fight = false;
                for (Creature* attacker : GetSummoned())
                    if (attacker->IsAlive() && IsAttacker(attacker))
                        attacker->KillSelf();
                break;
            case STEP_ETY_SPIRE_ROHASH_LEAVES:
                CreditWitnesses(QUEST_ETY_CONFRONT_LORTHUNA, NPC_ETY_CONFRONT_CREDIT, SceneRange);
                CreditWitnesses(QUEST_ETY_CONFRONT_LORTHUNA_2, NPC_ETY_CONFRONT_CREDIT, SceneRange);
                if (Creature* rohash = FindSummoned(NPC_ETY_ROHASH))
                {
                    rohash->CastSpell(rohash, SPELL_ETY_STORM_ARRIVAL, true);
                    rohash->DespawnOrUnsummon(2s);
                }
                break;
            case STEP_ETY_SPIRE_PORTAL:             // it outlasts the leaders, so nobody is left up here
                if (Creature* elaadrin = GetElaadrin())
                    elaadrin->CastSpell(elaadrin, SPELL_ETY_ELAADRIN_OPENS_PORTAL, true);
                me->SummonGameObject(GO_ETY_PORTAL_TO_VALANAAR, SpirePortalPos, QuaternionData::fromEulerAnglesZYX(SpirePortalPos.GetOrientation(), 0.0f, 0.0f),
                    2min, GO_SUMMON_TIMED_DESPAWN);
                break;
            case STEP_ETY_SPIRE_LEAVE:
                for (Creature* ally : GetDefenders())
                {
                    ally->CastSpell(ally, SPELL_ETY_TELEPORT_VISUAL, true);
                    if (ally != me)
                        ally->DespawnOrUnsummon(2s, SPIRE_BACK_AFTER);
                }
                break;
            case STEP_ETY_SPIRE_RESET:
                me->DespawnOrUnsummon(0s, SPIRE_BACK_AFTER);
                break;
            default:
                break;
        }
    }

private:
    static bool IsAttacker(Creature const* creature)
    {
        return creature->GetEntry() == NPC_ETY_DUKE_ANVILLAXX || creature->GetEntry() == NPC_ETY_MALEVOLENT_STORM;
    }

    static void Stage(Creature* actor, uint32 entrance, bool untouchable)
    {
        actor->SetReactState(REACT_PASSIVE);
        if (untouchable)
            actor->SetImmuneToAll(true);
        actor->CastSpell(actor, entrance, true);
    }

    Creature* SummonAttacker(uint32 entry, Position const& pos)
    {
        Creature* attacker = me->SummonCreature(entry, pos, TEMPSUMMON_TIMED_OR_DEAD_DESPAWN, 2min);
        if (attacker)
            attacker->CastSpell(attacker, SPELL_ETY_STORM_ARRIVAL, true);
        return attacker;
    }

    Creature* GetElaadrin() const { return me->FindNearestCreature(NPC_ETY_SPIRE_ELAADRIN, SceneRange); }

    std::vector<Creature*> GetAllies() const
    {
        std::list<Creature*> found;
        me->GetCreatureListWithEntryInGrid(found, NPC_ETY_SPIRE_SHAMAN, 60.0f);
        me->GetCreatureListWithEntryInGrid(found, NPC_ETY_SPIRE_MAGE, 60.0f);
        std::vector<Creature*> allies;
        std::copy_if(found.begin(), found.end(), std::back_inserter(allies), [](Creature* ally) { return ally->IsAlive(); });
        return allies;
    }

    // the allies first, then the leaders
    std::vector<Creature*> GetDefenders() const
    {
        std::vector<Creature*> defenders = GetAllies();
        if (Creature* elaadrin = GetElaadrin())
            defenders.push_back(elaadrin);
        defenders.push_back(me);
        return defenders;
    }

    // Rohash sends the storms at Ayessa's people, not at the players: an attacker whose opponent has fallen, or who has turned on
    // a player, goes for the next of them. The players fight beside the allies and are never left alone with an elite storm.
    void KeepAttackersOnAllies()
    {
        std::vector<Creature*> const defenders = GetDefenders();
        size_t next = 0;
        for (Creature* attacker : GetSummoned())
        {
            if (!attacker->IsAlive() || !IsAttacker(attacker) || attacker->HasReactState(REACT_PASSIVE) || !attacker->AI())
                continue;

            Unit* victim = attacker->GetVictim();
            if (victim && victim->IsAlive() && victim->GetTypeId() == TYPEID_UNIT)
                continue;

            Creature* defender = defenders[next++ % defenders.size()];
            if (victim)
                attacker->GetThreatManager().ResetThreat(victim);
            attacker->GetThreatManager().AddThreat(defender, 1000.0f, nullptr, true, true);
            attacker->AI()->AttackStart(defender);
            if (!defender->IsInCombat() && defender->AI())
                defender->AI()->AttackStart(attacker);
        }
    }

    uint32 _fightTimer = 0;
    bool _fight = false;
};

/*
 * The skycutters between Zephras Isle and the mainland: whoever stands watch at the dock calls out the arrival.
 */
class transport_ety_skycutter : public TransportScript
{
public:
    transport_ety_skycutter() : TransportScript("transport_ety_skycutter") { }

    void OnRelocate(Transport* transport, uint32 waypointId, uint32 /*mapId*/, float /*x*/, float /*y*/, float /*z*/) override
    {
        // what the ship's taxi path calls the arrival -> who announces it (text group 0)
        static constexpr struct { uint32 Event; uint32 Creature; } Docks[] =
        {
            { 105988, 275269 },                     // Zephras Isle: High Order Dockmaster
            { 103315, 256306 }                      // Dalaran, Lordamere Lake: Arcanist Laurain
        };

        uint32 const pathId = transport->GetGOInfo()->moTransport.taxiPathId;
        if (pathId >= sTaxiPathNodesByPath.size() || waypointId >= sTaxiPathNodesByPath[pathId].size())
            return;

        uint32 const event = sTaxiPathNodesByPath[pathId][waypointId]->ArrivalEventID;
        for (auto const& dock : Docks)
            if (event == dock.Event)
                if (Creature* announcer = transport->FindNearestCreature(dock.Creature, SceneRange))
                    if (announcer->AI())
                        announcer->AI()->Talk(0);
    }
};

void AddSC_custom_eternity_zephras()
{
    RegisterCreatureAI(npc_ety_cyclone_construct);
    RegisterCreatureAI(npc_ety_aamelia_windfield);
    RegisterCreatureAI(npc_ety_belathaan_brightwish);
    RegisterCreatureAI(npc_ety_talaanis_shadowsong);
    RegisterCreatureAI(npc_ety_valennia_stormfist);
    RegisterCreatureAI(npc_ety_valennia_muster);
    RegisterCreatureAI(npc_ety_ayessa_spire);
    new transport_ety_skycutter();
}
