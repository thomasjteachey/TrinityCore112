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

// Eternity: what the creature spells of Forever's new dungeons and raids do that 3.3.5 has no effect for. The spells are bound by
// spell_script_names and creature_template.ScriptName in Eternity's own database, so no other realm runs any of this.

#include "eternity_fight_spells.h"
#include "ScriptMgr.h"
#include "Containers.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "TemporarySummon.h"

// Damage as a share of the target's health (Forever's effect 165). The row carries it as plain damage with the percent as its amount.
class eternity_spell_health_percent_damage : public SpellScript
{
    PrepareSpellScript(eternity_spell_health_percent_damage);

    void ShareOfHealth(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            SetHitDamage(int32(target->CountPctFromMaxHealth(GetEffectInfo().CalcValue(GetCaster()))));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(eternity_spell_health_percent_damage::ShareOfHealth, EFFECT_ALL, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// A dummy on every enemy around that ends up on one of them (two for Silken Tomb): never one who is already held, and not the
// one the caster is fighting while there is anyone else.
class eternity_spell_pick_player : public SpellScript
{
    PrepareSpellScript(eternity_spell_pick_player);

    static uint32 Holds(uint32 spellId)
    {
        switch (spellId)
        {
            case 1282842: return 1282843;   // Embrine
            case 1269632: return 1269767;   // Silken Tomb
            case 1270998: return 1271000;   // Crushing Brambles
            case 1301174: return 1301177;   // Crushing Waters
            default:      return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ Holds(spellInfo->Id) });
    }

    void Pick(std::list<WorldObject*>& targets)
    {
        uint32 const aura = Holds(GetSpellInfo()->Id);
        targets.remove_if([aura](WorldObject* target) { return target->GetTypeId() != TYPEID_PLAYER || target->ToPlayer()->HasAura(aura); });
        if (targets.size() > 1)
            if (Unit* victim = GetCaster()->GetVictim())
                targets.remove(victim);
        std::size_t const count = GetSpellInfo()->Id == 1269632 ? 2 : 1;
        if (targets.size() > count)
            Trinity::Containers::RandomResize(targets, count);
    }

    void Hold(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, Holds(GetSpellInfo()->Id), true);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(eternity_spell_pick_player::Pick, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnEffectHitTarget += SpellEffectFn(eternity_spell_pick_player::Hold, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Held in a web, a bubble, brambles (EternityPrisons): the thing stands around the player as long as the aura lasts, and killing it
// ends the aura. Embrine's bubble is water: live gives the player a breath bar and they drown when it is empty. Our row ticks once a
// second for that, and from the sixteenth second on (the client's own 15) every tick is a drowning tick.
class eternity_aura_prison : public AuraScript
{
    PrepareAuraScript(eternity_aura_prison);

    static constexpr uint32 SPELL_EMBRINE = 1282843;
    static constexpr uint32 BREATH_SECONDS = 15;

    void Close(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        for (EternityPrison const& prison : EternityPrisons)
        {
            if (prison.Aura != GetId())
                continue;
            // without a duration of its own the thing stands until the aura goes
            Milliseconds const stay = GetDuration() > 0 ? Milliseconds(GetDuration() + 1000) : Milliseconds(10min);
            if (TempSummon* web = target->SummonCreature(prison.Creature, target->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, stay))
            {
                _web = web->GetGUID();
                if (web->AI())
                    web->AI()->SetGUID(target->GetGUID(), int32(GetId()));
            }
            return;
        }
    }

    void Open(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Creature* web = ObjectAccessor::GetCreature(*GetTarget(), _web))
            if (web->IsAlive())
                web->DespawnOrUnsummon();
    }

    void Drown(AuraEffect const* aurEff)
    {
        if (GetId() != SPELL_EMBRINE || aurEff->GetTickNumber() <= BREATH_SECONDS)
            return;
        if (Player* player = GetTarget()->ToPlayer())
            player->EnvironmentalDamage(DAMAGE_DROWNING, player->GetMaxHealth() / 5);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(eternity_aura_prison::Close, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(eternity_aura_prison::Open, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        OnEffectPeriodic += AuraEffectPeriodicFn(eternity_aura_prison::Drown, EFFECT_0, SPELL_AURA_ANY);
    }

    ObjectGuid _web;
};

// Grievous Garrote: "until healed past 90% of their maximum health"
class eternity_aura_bleed_until_healed : public AuraScript
{
    PrepareAuraScript(eternity_aura_bleed_until_healed);

    void Healed(AuraEffect const* /*aurEff*/)
    {
        if (GetTarget()->HealthAbovePct(90))
        {
            PreventDefaultAction();
            Remove();
        }
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(eternity_aura_bleed_until_healed::Healed, EFFECT_1, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// The web, bubble or bramble itself: stands still, does nothing, and lets its prisoner go when it is destroyed.
struct eternity_npc_prison : public ScriptedAI
{
    explicit eternity_npc_prison(Creature* creature) : ScriptedAI(creature) { }

    void InitializeAI() override
    {
        me->SetReactState(REACT_PASSIVE);
        me->SetControlled(true, UNIT_STATE_ROOT);
        ScriptedAI::InitializeAI();
    }

    void SetGUID(ObjectGuid const& guid, int32 id) override
    {
        _prisoner = guid;
        _aura = uint32(id);
    }

    void EnterEvadeMode(EvadeReason /*why*/) override { }

    void JustDied(Unit* /*killer*/) override
    {
        if (Unit* prisoner = ObjectAccessor::GetUnit(*me, _prisoner))
            prisoner->RemoveAurasDueToSpell(_aura);
    }

    void UpdateAI(uint32 diff) override
    {
        _checkTimer += diff;
        if (_checkTimer < 1000 || _prisoner.IsEmpty())
            return;
        _checkTimer = 0;
        Unit* prisoner = ObjectAccessor::GetUnit(*me, _prisoner);
        Aura* hold = prisoner ? prisoner->GetAura(_aura) : nullptr;
        if (hold && hold->GetMaxDuration() == -1 && hold->GetCasterGUID() != _prisoner)
        {
            // a hold without an end of its own (Embrine) goes with the fight it belongs to
            Unit* holder = hold->GetCaster();
            if (!holder || !holder->IsAlive() || !holder->IsInCombat())
            {
                prisoner->RemoveAurasDueToSpell(_aura);
                hold = nullptr;
            }
        }
        if (!hold)
            me->DespawnOrUnsummon();
    }

private:
    ObjectGuid _prisoner;
    uint32 _aura = 0;
    uint32 _checkTimer = 0;
};

void AddSC_eternity_fight_spells()
{
    RegisterSpellScript(eternity_spell_health_percent_damage);
    RegisterSpellScript(eternity_spell_pick_player);
    RegisterSpellScript(eternity_aura_prison);
    RegisterSpellScript(eternity_aura_bleed_until_healed);
    RegisterCreatureAI(eternity_npc_prison);
}
