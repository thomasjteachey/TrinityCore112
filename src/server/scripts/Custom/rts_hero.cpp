/*
 * The War for Tanaris: what the hero's spells do and how the neutral camps
 * fight. The rules and numbers are the battleground's (TanarisWarHero.cpp,
 * TanarisWarCamps.h); the spells' and creatures' rows are in
 * tools/tanaris/redesign/field.
 */

#include "Battlegrounds/Zones/BattlegroundTRT.h"
#include "Battlegrounds/Zones/TanarisWarCamps.h"
#include "Creature.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"

#include <cmath>

using namespace TanarisWarData;

namespace
{
    BattlegroundTRT* WarOf(Unit const* unit)
    {
        Player const* player = unit ? unit->ToPlayer() : nullptr;
        Battleground* bg = player ? player->GetBattleground() : nullptr;
        if (!bg || bg->GetTypeID(true) != BATTLEGROUND_TRT || player->FindMap() != bg->FindBgMap())
            return nullptr;
        BattlegroundTRT* tanaris = static_cast<BattlegroundTRT*>(bg);
        return tanaris->War().IsActive() ? tanaris : nullptr;
    }

    uint8 RankOf(Unit const* caster, uint32 spell)
    {
        BattlegroundTRT* bg = WarOf(caster);
        return bg ? bg->War().PowerRank(caster->GetGUID(), TanarisWarPower(spell - TRT_WAR_SPELL_POWER)) : 0;
    }

    // Soldiers, commanders and their pets: a building is no fighter.
    bool Fights(WorldObject const* object)
    {
        return object->GetTypeId() == TYPEID_PLAYER || (object->ToCreature() && object->ToCreature()->IsPet());
    }
}

// 95550-95553, the four powers: only whoever has learned one can use it.
class spell_rts_power : public SpellScript
{
    PrepareSpellScript(spell_rts_power);

    SpellCastResult CheckLearned()
    {
        return RankOf(GetCaster()->ToUnit(), GetSpellInfo()->Id) ? SPELL_CAST_OK : SPELL_FAILED_NOT_KNOWN;
    }

    void HandleCast()
    {
        Player* hero = GetCaster()->ToPlayer();
        BattlegroundTRT* bg = WarOf(hero);
        if (!bg)
            return;
        switch (GetSpellInfo()->Id - TRT_WAR_SPELL_POWER)
        {
            case TRT_WAR_POWER_BANNER:
                bg->War().PlantWarBanner(hero);
                break;
            case TRT_WAR_POWER_BOMBARD:
                if (WorldLocation const* dest = GetExplTargetDest())
                    bg->War().Bombard(hero, *dest);
                break;
            case TRT_WAR_POWER_RECALL:
                bg->War().RecallHome(*bg, hero);
                break;
            default:
                break;
        }
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_rts_power::CheckLearned);
        AfterCast += SpellCastFn(spell_rts_power::HandleCast);
    }
};

// Battle Cry and War Banner are as strong as the hero's rank.
class spell_rts_power_aura : public AuraScript
{
    PrepareAuraScript(spell_rts_power_aura);

    bool IsFighter(Unit* target)
    {
        return Fights(target);
    }

    void CalcAmount(AuraEffect const* /*effect*/, int32& amount, bool& canBeRecalculated)
    {
        uint8 const rank = RankOf(GetCaster(), GetId());
        if (rank)
            amount = GetId() == TRT_WAR_SPELL_POWER + TRT_WAR_POWER_CRY ? CRY_PERCENT[rank] : BANNER_PERCENT[rank];
        canBeRecalculated = false;
    }

    void Register() override
    {
        DoCheckAreaTarget += AuraCheckAreaTargetFn(spell_rts_power_aura::IsFighter);
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_rts_power_aura::CalcAmount, EFFECT_0, SPELL_AURA_ANY);
    }
};

// 95554 a shell of the bombardment: made for walls.
class spell_rts_shell : public SpellScript
{
    PrepareSpellScript(spell_rts_shell);

    void HandleHit()
    {
        Creature* wall = GetHitCreature();
        BattlegroundTRT* bg = wall ? WarOf(GetCaster()->ToUnit()) : nullptr;
        if (bg && bg->War().IsBuilding(wall->GetGUID()))
            SetHitDamage(GetHitDamage() * SHELL_AT_BUILDINGS);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_rts_shell::HandleHit);
    }
};

// 900140-900150. A camp fights as one: whoever is attacked, all are. The two
// casters throw fire from where they stand, the dune smasher shakes the ground.
struct npc_rts_camp : public ScriptedAI
{
    static constexpr uint32 SPELL_TRAMPLE = 5568;
    static constexpr float LEASH = 55.0f;
    static constexpr float BOLT_PER_LEVEL = 4.5f;
    static constexpr float TRAMPLE_PER_LEVEL = 9.0f;

    explicit npc_rts_camp(Creature* creature) : ScriptedAI(creature) { }

    bool IsCaster() const { return me->GetEntry() == CAMP_SHADOW_MAGE || me->GetEntry() == CAMP_OGRE_WARLOCK; }

    void Reset() override { _spellMs = 2000; }

    void AttackStart(Unit* who) override
    {
        if (IsCaster())
            AttackStartCaster(who, 25.0f);
        else
            ScriptedAI::AttackStart(who);
    }

    void JustEngagedWith(Unit* who) override
    {
        std::vector<Creature*> mates;
        for (uint32 entry = CAMP_HYENA; entry <= CAMP_DUNE_SMASHER; ++entry)
            me->GetCreatureListWithEntryInGrid(mates, entry, 40.0f);
        for (Creature* mate : mates)
            if (mate != me && mate->IsAlive() && !mate->IsInCombat() && !mate->IsInEvadeMode() && mate->IsAIEnabled())
                mate->AI()->AttackStart(who);
    }

    void UpdateAI(uint32 diff) override
    {
        if (!UpdateVictim())
            return;
        if (me->GetExactDist2d(me->GetHomePosition()) > LEASH)
        {
            EnterEvadeMode(EVADE_REASON_BOUNDARY);
            return;
        }
        _spellMs -= std::min(_spellMs, diff);
        if (!_spellMs && !me->HasUnitState(UNIT_STATE_CASTING))
        {
            float const level = float(me->GetLevel());
            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            if (IsCaster())
            {
                if (me->IsWithinLOSInMap(me->GetVictim()) && me->GetDistance(me->GetVictim()) <= 35.0f)
                    me->CastSpell(me->GetVictim(), TRT_WAR_SPELL_SHOT, args.AddSpellBP0(int32(BOLT_PER_LEVEL * level * frand(0.9f, 1.1f))));
                _spellMs = 2500;
            }
            else if (me->GetEntry() == CAMP_DUNE_SMASHER)
            {
                me->CastSpell(me, SPELL_TRAMPLE, args.AddSpellBP0(int32(TRAMPLE_PER_LEVEL * level * frand(0.9f, 1.1f))));
                _spellMs = 9000;
            }
        }
        if (!IsCaster())
            DoMeleeAttackIfReady();
    }

private:
    uint32 _spellMs = 2000;
};

void AddSC_rts_hero()
{
    RegisterSpellScript(spell_rts_power);
    RegisterSpellScript(spell_rts_power_aura);
    RegisterSpellScript(spell_rts_shell);
    RegisterCreatureAI(npc_rts_camp);
}
