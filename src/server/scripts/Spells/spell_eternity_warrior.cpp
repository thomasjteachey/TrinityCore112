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
 * Scripts for the warrior spells of the Eternity realm (WoW: Forever class design).
 * Every script here is inert until `spell_script_names` binds it, and only Eternity's world database does.
 * Scriptnames in this file are prefixed with "spell_ety_warr_".
 * The racials, which no class owns, are at the end ("spell_ety_racial_").
 */

#include "ScriptMgr.h"
#include "Battleground.h"
#include "CellImpl.h"
#include "Containers.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "MovementTypedefs.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Unit.h"
#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <mutex>
#include <tuple>

namespace
{
enum EternityWarriorSpells
{
    SPELL_ETY_WARR_SWEEPING_STRIKES_DAMAGE      = 12723,    // Sweeping Strikes: copy of the damage dealt
    SPELL_ETY_WARR_SWEEPING_STRIKES_WEAPON      = 26654,    // Sweeping Strikes: one normalized weapon swing
    SPELL_ETY_WARR_DEEP_WOUND_BLEED             = 12721,    // Deep Wound (the bleed)
    SPELL_ETY_WARR_ENRAGE_BUFF                  = 12880,    // Enrage
    SPELL_ETY_WARR_FLURRY_BUFF                  = 12966,    // Flurry
    SPELL_ETY_WARR_BERSERKER_RAGE               = 18499,    // Berserker Rage
    SPELL_ETY_WARR_BLOODRAGE                    = 2687,     // Bloodrage
    SPELL_ETY_WARR_BLOODRAGE_PERIODIC           = 29131,    // Bloodrage (rage over time)
    SPELL_ETY_WARR_DEATH_WISH                   = 12328,    // Death Wish
    SPELL_ETY_WARR_RECKLESS_SWINGS              = 1329555,  // Reckless Swings
    SPELL_ETY_WARR_RAGING_BLOW                  = 402911,   // Raging Blow
    SPELL_ETY_WARR_VICTORIOUS                   = 402975,   // Victorious ("allowing the use of Victory Rush")
    SPELL_ETY_WARR_DEVASTATE                    = 403196,   // Devastate
    SPELL_ETY_WARR_WEAPONMASTER_SWORD_ATTACK    = 1257049,  // Sword Specialization (extra attack)
    SPELL_ETY_WARR_WEAPONMASTER_MACE            = 12284,    // Weaponmaster: Maces and Staves ignore armor
    SPELL_ETY_WARR_WEAPONMASTER_AXE             = 12700,    // Weaponmaster: Axes and Polearms critical strike chance
    SPELL_ETY_WARR_IMPROVED_WHIRLWIND_R1        = 1310315   // Improved Whirlwind (Rank 1)
};

// SpellFamilyFlags[0] of SPELLFAMILY_WARRIOR abilities, as the realm's Spell.dbc carries them
enum EternityWarriorFamilyFlags : uint32
{
    ETY_WARR_FLAG0_REND             = 0x00000020,
    ETY_WARR_FLAG0_SHIELD_BASH      = 0x00000800,
    ETY_WARR_FLAG0_SUNDER_ARMOR     = 0x00004000,
    ETY_WARR_FLAG0_BLOODTHIRST      = 0x02000000,
    ETY_WARR_FLAG0_BERSERKER_RAGE   = 0x10000000,
    ETY_WARR_FLAG0_EXECUTE          = 0x20000000
};

bool IsWarriorSpell(SpellInfo const* spellInfo, uint32 familyFlag0)
{
    return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_WARRIOR && (spellInfo->SpellFamilyFlags[0] & familyFlag0) != 0;
}

bool IsMeleeAttackEvent(ProcEventInfo const& eventInfo)
{
    return (eventInfo.GetTypeMask() & (PROC_FLAG_DONE_MELEE_AUTO_ATTACK | PROC_FLAG_DONE_SPELL_MELEE_DMG_CLASS)) != 0;
}
}

// 12292 - Sweeping Strikes
class spell_ety_warr_sweeping_strikes : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_sweeping_strikes);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_SWEEPING_STRIKES_DAMAGE, SPELL_ETY_WARR_SWEEPING_STRIKES_WEAPON });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage() || !IsMeleeAttackEvent(eventInfo))
            return false;

        // the extra strike itself never spends another charge
        if (SpellInfo const* spellInfo = damageInfo->GetSpellInfo())
            if (spellInfo->Id == SPELL_ETY_WARR_SWEEPING_STRIKES_DAMAGE || spellInfo->Id == SPELL_ETY_WARR_SWEEPING_STRIKES_WEAPON)
                return false;

        _procTarget = eventInfo.GetActor()->SelectNearbyTarget(eventInfo.GetProcTarget());
        return _procTarget != nullptr;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !_procTarget)
            return;

        // Execute against a second target that is not in Execute range is a plain weapon swing
        if (IsWarriorSpell(damageInfo->GetSpellInfo(), ETY_WARR_FLAG0_EXECUTE) && !_procTarget->HasAuraState(AURA_STATE_HEALTHLESS_20_PERCENT))
        {
            GetTarget()->CastSpell(_procTarget, SPELL_ETY_WARR_SWEEPING_STRIKES_WEAPON, aurEff);
            return;
        }

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(damageInfo->GetDamage());
        GetTarget()->CastSpell(_procTarget, SPELL_ETY_WARR_SWEEPING_STRIKES_DAMAGE, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_sweeping_strikes::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_sweeping_strikes::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

    Unit* _procTarget = nullptr;
};

// 12311, 12958 - Improved Shield Bash
class spell_ety_warr_improved_shield_bash : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_improved_shield_bash);

    bool CheckEffectProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        // only Shield Bash, and the chance is the effect's value (the row's own proc chance is 100)
        return IsWarriorSpell(eventInfo.GetSpellInfo(), ETY_WARR_FLAG0_SHIELD_BASH) && roll_chance_i(aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_warr_improved_shield_bash::CheckEffectProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 12317, 13045, 13046, 13047, 13048 - Enrage
class spell_ety_warr_enrage : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_enrage);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_ENRAGE_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        int32 bonus = 0;
        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
        {
            // victim of a critical strike: the row's proc chance, already rolled, and the larger bonus
            if (AuraEffect const* critBonus = GetEffect(EFFECT_2))
                bonus = critBonus->GetAmount();
        }
        else
        {
            AuraEffect const* chance = GetEffect(EFFECT_1);
            if (!chance || !roll_chance_i(chance->GetAmount()))
                return;

            bonus = aurEff->GetAmount();
        }

        if (bonus <= 0)
            return;

        // a weaker Enrage never replaces a stronger one, it only renews it
        if (Aura* enrage = target->GetAura(SPELL_ETY_WARR_ENRAGE_BUFF, target->GetGUID()))
        {
            AuraEffect const* current = enrage->GetEffect(EFFECT_0);
            if (current && current->GetAmount() > bonus)
            {
                enrage->RefreshDuration();
                return;
            }
        }

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(bonus);
        target->CastSpell(target, SPELL_ETY_WARR_ENRAGE_BUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_enrage::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_enrage::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 12319, 12971, 12972 - Flurry
class spell_ety_warr_flurry : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_flurry);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_FLURRY_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // melee critical strikes only (the critical part is also the spell_proc row's HitMask)
        return IsMeleeAttackEvent(eventInfo) && (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        target->CastSpell(target, SPELL_ETY_WARR_FLURRY_BUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_flurry::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_flurry::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 16487, 16489, 16492 - Blood Craze
class spell_ety_warr_blood_craze : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_blood_craze);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_1).TriggerSpell });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
            return true;

        // or one attack for more than $m2% of maximum health
        AuraEffect const* threshold = GetEffect(EFFECT_1);
        return threshold && damageInfo->GetDamage() > GetTarget()->CountPctFromMaxHealth(threshold->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        uint32 triggerSpell = GetEffectInfo(EFFECT_1).TriggerSpell;
        SpellInfo const* regeneration = sSpellMgr->AssertSpellInfo(triggerSpell);
        uint32 ticks = regeneration->GetMaxTicks();
        if (!ticks)
            return;

        // $m1% of total health over the whole duration
        int32 perTick = std::max<int32>(1, int32(target->CountPctFromMaxHealth(aurEff->GetAmount()) / ticks));
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(perTick);
        target->CastSpell(target, triggerSpell, args);
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well, over the scaled amount.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_blood_craze::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_blood_craze::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_blood_craze::Quiet, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 20500, 20501 - Improved Berserker Rage
class spell_ety_warr_improved_berserker_rage : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_improved_berserker_rage);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return IsWarriorSpell(eventInfo.GetSpellInfo(), ETY_WARR_FLAG0_BERSERKER_RAGE);
    }

    void HandleRage(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        // the value is in tenths of a point, as rage is stored
        Unit* target = GetTarget();
        target->EnergizeBySpell(target, GetId(), aurEff->GetAmount(), POWER_RAGE);
    }

    void HandleMovement(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        if (roll_chance_i(aurEff->GetAmount()))
            GetTarget()->RemoveMovementImpairingAuras(true);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_improved_berserker_rage::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_improved_berserker_rage::HandleRage, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_improved_berserker_rage::HandleMovement, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 402911 - Raging Blow, 402913 - Enraged Regeneration
class spell_ety_warr_raging_blow : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_raging_blow);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_ENRAGE_BUFF, SPELL_ETY_WARR_BERSERKER_RAGE, SPELL_ETY_WARR_BLOODRAGE_PERIODIC });
    }

    SpellCastResult CheckCast()
    {
        // "can only be used while Enrage, Berserker Rage, or Bloodrage is active"
        Unit* caster = GetCaster();
        if (caster->HasAura(SPELL_ETY_WARR_ENRAGE_BUFF) || caster->HasAura(SPELL_ETY_WARR_BERSERKER_RAGE) || caster->HasAura(SPELL_ETY_WARR_BLOODRAGE_PERIODIC))
            return SPELL_CAST_OK;

        return SPELL_FAILED_CASTER_AURASTATE;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_warr_raging_blow::CheckCast);
    }
};

// 12880 - Enrage, 18499 - Berserker Rage, 29131 - Bloodrage
// Raging Blow: "Each other melee ability used while Enrage, Berserker Rage, or Bloodrage is active reduces Raging
// Blow's remaining cooldown by $s3 sec." Raging Blow has no passive of its own to count the abilities, so the three
// buffs it names do: each needs a spell_proc row for melee abilities in the cast phase. The work is done in the check
// so it does not depend on the buff's own effects being able to proc (Berserker Rage's are immunities), and the check
// always fails so nothing else about the buff changes.
class spell_ety_warr_raging_blow_cooldown : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_raging_blow_cooldown);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_RAGING_BLOW, SPELL_ETY_WARR_ENRAGE_BUFF, SPELL_ETY_WARR_BERSERKER_RAGE, SPELL_ETY_WARR_BLOODRAGE_PERIODIC });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* target = GetTarget();
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || eventInfo.GetActor() != target)
            return false;

        if (spellInfo->Id == SPELL_ETY_WARR_RAGING_BLOW || spellInfo->DmgClass != SPELL_DAMAGE_CLASS_MELEE)
            return false;

        // one reduction per ability however many of the three buffs are up: the first one present does it
        for (uint32 spellId : { uint32(SPELL_ETY_WARR_ENRAGE_BUFF), uint32(SPELL_ETY_WARR_BERSERKER_RAGE), uint32(SPELL_ETY_WARR_BLOODRAGE_PERIODIC) })
        {
            if (spellId == GetId())
                break;

            if (target->HasAura(spellId))
                return false;
        }

        SpellHistory* history = target->GetSpellHistory();
        if (!history->HasCooldown(SPELL_ETY_WARR_RAGING_BLOW))
            return false;

        int32 seconds = sSpellMgr->AssertSpellInfo(SPELL_ETY_WARR_RAGING_BLOW)->GetEffect(EFFECT_2).CalcValue(target);
        if (seconds > 0)
            history->ModifyCooldown(SPELL_ETY_WARR_RAGING_BLOW, -seconds * IN_MILLISECONDS);

        return false;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_raging_blow_cooldown::CheckProc);
    }
};

// 402927 - Victory Rush
// "Only useable within $402975d after you kill a non-trivial enemy.": the cast uses Victorious up
// (after ForeverCore's classic_spell_warr_victory_rush).
class spell_ety_warr_victory_rush : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_victory_rush);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_VICTORIOUS });
    }

    void HandleDamage(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        // ${1+$AP*$m3/100}. Set on hit, as a whole, so the result does not depend on what the core's own Victory Rush
        // clause (SpellFamilyFlags[1] & 0x100 in Spell::EffectSchoolDMG) did to the launch value.
        SpellEffectInfo const& damageEffect = GetEffectInfo(effIndex);
        int32 damage = damageEffect.CalcValue(caster)
            + int32(CalculatePct(caster->GetTotalAttackPowerValue(BASE_ATTACK), GetEffectInfo(EFFECT_2).CalcValue(caster)));
        if (damage < 0)
            damage = 0;

        damage = caster->SpellDamageBonusDone(target, GetSpellInfo(), uint32(damage), SPELL_DIRECT_DAMAGE, damageEffect, {});
        damage = target->SpellDamageBonusTaken(caster, GetSpellInfo(), uint32(damage), SPELL_DIRECT_DAMAGE);
        SetHitDamage(damage);
    }

    void HandleAfterCast()
    {
        GetCaster()->RemoveAurasDueToSpell(SPELL_ETY_WARR_VICTORIOUS);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_warr_victory_rush::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        AfterCast += SpellCastFn(spell_ety_warr_victory_rush::HandleAfterCast);
    }
};

// 440488 - Shockwave
class spell_ety_warr_shockwave : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_shockwave);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        // ${$m3/100*$AP} damage
        Unit* caster = GetCaster();
        int32 pct = GetEffectInfo(EFFECT_2).CalcValue(caster);
        SetEffectValue(GetEffectValue() + int32(CalculatePct(caster->GetTotalAttackPowerValue(BASE_ATTACK), pct)));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_warr_shockwave::HandleDamage, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 403196 - Devastate
class spell_ety_warr_devastate : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_devastate);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        // the effect's value is a percentage of weapon damage (Sunder Armor passes it with the per-stack bonus in)
        Unit* caster = GetCaster();
        uint32 weaponDamage = caster->CalculateDamage(BASE_ATTACK, false, false);
        SetEffectValue(int32(CalculatePct(weaponDamage, GetEffectValue())));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_warr_devastate::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 7386, 7405, 8380, 11596, 11597 - Sunder Armor
// Devastate: "Sunder Armor also deals $s1% weapon damage, increased by $s2% per application of Sunder Armor already
// on the target."
class spell_ety_warr_sunder_armor_devastate : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_sunder_armor_devastate);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_DEVASTATE });
    }

    void RecordApplications(SpellMissInfo missInfo)
    {
        _applications = -1;
        Unit* target = GetHitUnit();
        if (missInfo != SPELL_MISS_NONE || !target)
            return;

        // counted before this Sunder Armor lands
        _applications = 0;
        if (AuraEffect const* sunder = target->GetAuraEffect(SPELL_AURA_MOD_RESISTANCE, SPELLFAMILY_WARRIOR, ETY_WARR_FLAG0_SUNDER_ARMOR, 0, 0))
            _applications = sunder->GetBase()->GetStackAmount();
    }

    void TriggerDevastate()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (_applications < 0 || !target || !caster->HasSpell(SPELL_ETY_WARR_DEVASTATE))
            return;

        SpellInfo const* devastate = sSpellMgr->AssertSpellInfo(SPELL_ETY_WARR_DEVASTATE);
        int32 pct = devastate->GetEffect(EFFECT_0).CalcValue(caster);
        AddPct(pct, devastate->GetEffect(EFFECT_1).CalcValue(caster) * _applications);

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(pct);
        caster->CastSpell(target, SPELL_ETY_WARR_DEVASTATE, args);
    }

    void Register() override
    {
        BeforeHit += BeforeSpellHitFn(spell_ety_warr_sunder_armor_devastate::RecordApplications);
        AfterHit += SpellHitFn(spell_ety_warr_sunder_armor_devastate::TriggerDevastate);
    }

    int32 _applications = -1;
};

// 1289682, 1400187 - Bloodthrill
class spell_ety_warr_bloodthrill : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_bloodthrill);

    bool CheckEffectProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        // main hand attacks against a target that carries this warrior's Rend, with the effect's value as the chance
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        Unit* victim = eventInfo.GetProcTarget();
        if (!damageInfo || !victim || damageInfo->GetAttackType() != BASE_ATTACK || !IsMeleeAttackEvent(eventInfo))
            return false;

        if (!victim->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARRIOR, ETY_WARR_FLAG0_REND, 0, 0, GetTarget()->GetGUID()))
            return false;

        return roll_chance_i(aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_warr_bloodthrill::CheckEffectProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 1290261, 1400176, 1400177, 1400178, 1400179 - Weaponmaster
// Axe/Polearm: critical strike chance (helper 12700). Mace/Staff: armor ignored (helper 12284). Sword: a chance for
// an extra attack. The talent row holds only the three numbers; the helpers are kept in step with the weapons in
// hand when the talent is applied and on every melee attack (a spell script has no equipment hook).
class spell_ety_warr_weaponmaster : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_weaponmaster);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_WEAPONMASTER_AXE, SPELL_ETY_WARR_WEAPONMASTER_MACE, SPELL_ETY_WARR_WEAPONMASTER_SWORD_ATTACK });
    }

    static bool IsWeaponOf(Player const* player, WeaponAttackType attackType, uint32 subclassMask)
    {
        Item const* weapon = player->GetWeaponForAttack(attackType, true);
        return weapon && weapon->GetTemplate()->Class == ITEM_CLASS_WEAPON && ((1u << weapon->GetTemplate()->SubClass) & subclassMask) != 0;
    }

    static bool Wields(Player const* player, uint32 subclassMask)
    {
        return IsWeaponOf(player, BASE_ATTACK, subclassMask) || IsWeaponOf(player, OFF_ATTACK, subclassMask);
    }

    void SyncHelper(Player* player, uint32 helperSpell, SpellEffIndex effIndex, bool wanted)
    {
        AuraEffect const* value = GetEffect(effIndex);
        AuraEffect const* helper = player->GetAuraEffect(helperSpell, EFFECT_0, player->GetGUID());
        if (!wanted || !value || value->GetAmount() <= 0)
        {
            if (helper)
                player->RemoveAurasDueToSpell(helperSpell, player->GetGUID());
            return;
        }

        if (helper && helper->GetAmount() == value->GetAmount())
            return;

        player->RemoveAurasDueToSpell(helperSpell, player->GetGUID());
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(value->GetAmount());
        player->CastSpell(player, helperSpell, args);
    }

    void Sync()
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;

        static constexpr uint32 AxeMask = (1u << ITEM_SUBCLASS_WEAPON_AXE) | (1u << ITEM_SUBCLASS_WEAPON_AXE2) | (1u << ITEM_SUBCLASS_WEAPON_POLEARM);
        static constexpr uint32 MaceMask = (1u << ITEM_SUBCLASS_WEAPON_MACE) | (1u << ITEM_SUBCLASS_WEAPON_MACE2) | (1u << ITEM_SUBCLASS_WEAPON_STAFF);

        SyncHelper(player, SPELL_ETY_WARR_WEAPONMASTER_AXE, EFFECT_0, Wields(player, AxeMask));
        SyncHelper(player, SPELL_ETY_WARR_WEAPONMASTER_MACE, EFFECT_1, Wields(player, MaceMask));
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Sync();
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->RemoveAurasDueToSpell(SPELL_ETY_WARR_WEAPONMASTER_AXE, target->GetGUID());
        target->RemoveAurasDueToSpell(SPELL_ETY_WARR_WEAPONMASTER_MACE, target->GetGUID());
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Sync();

        // the sword part: a successful melee attack made with a sword
        Player* player = GetTarget()->ToPlayer();
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!player || !damageInfo || !damageInfo->GetDamage() || !IsMeleeAttackEvent(eventInfo))
            return false;

        if (damageInfo->GetAttackType() != BASE_ATTACK && damageInfo->GetAttackType() != OFF_ATTACK)
            return false;

        static constexpr uint32 SwordMask = (1u << ITEM_SUBCLASS_WEAPON_SWORD) | (1u << ITEM_SUBCLASS_WEAPON_SWORD2);
        return IsWeaponOf(player, damageInfo->GetAttackType(), SwordMask);
    }

    void HandleSwordProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        if (!roll_chance_i(aurEff->GetAmount()))
            return;

        Unit* target = GetTarget();
        target->CastSpell(target, SPELL_ETY_WARR_WEAPONMASTER_SWORD_ATTACK, aurEff);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_warr_weaponmaster::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_warr_weaponmaster::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_weaponmaster::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_weaponmaster::HandleSwordProc, EFFECT_2, SPELL_AURA_DUMMY);
    }
};

// 1680, 44949 - Whirlwind
// Improved Whirlwind: "increases the damage it deals to the closest enemy by $s2%"
class spell_ety_warr_whirlwind : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_whirlwind);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_IMPROVED_WHIRLWIND_R1 });
    }

    void SelectClosest(std::list<WorldObject*>& targets)
    {
        _closest.Clear();
        Unit* caster = GetCaster();
        WorldObject* closest = nullptr;
        for (WorldObject* target : targets)
            if (!closest || caster->GetExactDistSq(target) < caster->GetExactDistSq(closest))
                closest = target;

        if (!closest)
            return;

        _closest = closest->GetGUID();

        // the target limit is applied at random after this hook: keep the closest enemy among those hit
        uint32 maxTargets = GetSpellValue()->MaxAffectedTargets;
        if (maxTargets && targets.size() > maxTargets)
        {
            targets.remove(closest);
            Trinity::Containers::RandomResize(targets, maxTargets - 1);
            targets.push_back(closest);
        }
    }

    void HandleHit()
    {
        Unit* target = GetHitUnit();
        if (!target || target->GetGUID() != _closest)
            return;

        if (AuraEffect const* improved = GetCaster()->GetAuraEffectOfRankedSpell(SPELL_ETY_WARR_IMPROVED_WHIRLWIND_R1, EFFECT_1))
        {
            int32 damage = GetHitDamage();
            AddPct(damage, improved->GetAmount());
            SetHitDamage(damage);
        }
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_warr_whirlwind::SelectClosest, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
        OnHit += SpellHitFn(spell_ety_warr_whirlwind::HandleHit);
    }

    ObjectGuid _closest;
};

// 1323967, 1400228 - Gore Drinker
// "Your Enrage, Berserker Rage, Bloodrage, Death Wish, Reckless Swings, and Bloodthirst abilities cause your next $m1
// melee attacks to restore ${$m2/10}% of your maximum Health." Forever's value is half a percent per rank, which an
// integer amount cannot hold: the realm's row keeps it in tenths of a percent. The realm has no buff spell for the
// count, so the talent's own aura keeps it.
class spell_ety_warr_gore_drinker : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_gore_drinker);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_ETY_WARR_ENRAGE_BUFF,
            SPELL_ETY_WARR_BERSERKER_RAGE,
            SPELL_ETY_WARR_BLOODRAGE,
            SPELL_ETY_WARR_DEATH_WISH,
            SPELL_ETY_WARR_RECKLESS_SWINGS
        });
    }

    static bool IsStarter(SpellInfo const* spellInfo)
    {
        if (!spellInfo)
            return false;

        switch (spellInfo->Id)
        {
            case SPELL_ETY_WARR_ENRAGE_BUFF:
            case SPELL_ETY_WARR_BERSERKER_RAGE:
            case SPELL_ETY_WARR_BLOODRAGE:
            case SPELL_ETY_WARR_DEATH_WISH:
            case SPELL_ETY_WARR_RECKLESS_SWINGS:
                return true;
            default:
                return IsWarriorSpell(spellInfo, ETY_WARR_FLAG0_BLOODTHIRST);
        }
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (eventInfo.GetActor() != GetTarget())
            return false;

        if (IsStarter(eventInfo.GetSpellInfo()))
            return true;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return _attacksLeft > 0 && IsMeleeAttackEvent(eventInfo) && damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        if (IsStarter(eventInfo.GetSpellInfo()))
        {
            _attacksLeft = aurEff->GetAmount();
            return;
        }

        if (_attacksLeft <= 0)
            return;

        --_attacksLeft;

        Unit* target = GetTarget();
        AuraEffect const* healPct = GetEffect(EFFECT_1);
        uint32 heal = healPct && healPct->GetAmount() > 0 ? uint32(uint64(target->GetMaxHealth()) * uint32(healPct->GetAmount()) / 1000) : 0;
        if (!heal)
            return;

        HealInfo healInfo(target, target, heal, GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        target->HealBySpell(healInfo);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_gore_drinker::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_gore_drinker::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

    int32 _attacksLeft = 0;
};

// 12834, 12849, 12867 - Deep Wounds
// "Your critical strikes cause your opponent to Bleed, dealing $m1% of your melee weapon's average damage over
// $412609d." All three ranks trigger the same dummy (12162), which carries no rank to tell them apart, so the talent
// does the work itself from its own value. The bleed is 12721: the realm's row for it is real periodic damage with
// 412609's duration and period, while 412609 is a periodic dummy whose tick spell (412613) the realm does not carry.
// A new critical strike replaces the bleed, it does not stack. After ForeverCore's classic_spell_warr_deep_wounds.
class spell_ety_warr_deep_wounds : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_deep_wounds);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARR_DEEP_WOUND_BLEED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* victim = eventInfo.GetProcTarget();
        return eventInfo.GetDamageInfo() && victim && victim != GetTarget() && victim->IsAlive()
            && (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* warrior = GetTarget();
        Unit* victim = eventInfo.GetProcTarget();
        uint32 const ticks = sSpellMgr->AssertSpellInfo(SPELL_ETY_WARR_DEEP_WOUND_BLEED)->GetMaxTicks();
        if (!ticks || aurEff->GetAmount() <= 0)
            return;

        // the average damage of the weapon that struck
        float average = 0.0f;
        if (eventInfo.GetDamageInfo()->GetAttackType() == OFF_ATTACK)
            average = (warrior->GetFloatValue(UNIT_FIELD_MINOFFHANDDAMAGE) + warrior->GetFloatValue(UNIT_FIELD_MAXOFFHANDDAMAGE)) / 2.0f;
        else
            average = (warrior->GetFloatValue(UNIT_FIELD_MINDAMAGE) + warrior->GetFloatValue(UNIT_FIELD_MAXDAMAGE)) / 2.0f;

        int32 perTick = std::max<int32>(1, int32(CalculatePct(average, aurEff->GetAmount()) / float(ticks)));

        victim->RemoveAurasDueToSpell(SPELL_ETY_WARR_DEEP_WOUND_BLEED, warrior->GetGUID());
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(perTick);
        warrior->CastSpell(victim, SPELL_ETY_WARR_DEEP_WOUND_BLEED, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warr_deep_wounds::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warr_deep_wounds::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 403228 - Meathook
// "Throw out a hooked chain to restrain the target and pull them toward you. May not be used on enemies higher than
// level ${$PL+1} or which are marked as boss enemies."
// After ForeverCore's classic_spell_warr_meathook. That one pulls with spell 403233, which the realm does not carry:
// the pull here is the core's own, as Spell::EffectPullTowards does it for a row that names no speed.
class spell_ety_warr_meathook : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_meathook);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target)
            return SPELL_FAILED_BAD_TARGETS;

        if (target->GetLevel() > caster->GetLevel() + 1)
            return SPELL_FAILED_HIGHLEVEL;

        if (Creature const* creature = target->ToCreature())
            if (creature->isWorldBoss() || creature->IsDungeonBoss())
                return SPELL_FAILED_BAD_TARGETS;

        return SPELL_CAST_OK;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || target == caster || !target->IsAlive())
            return;

        Position pos = caster->GetFirstCollisionPosition(caster->GetCombatReach(), caster->GetRelativeAngle(target));
        float const dist = target->GetExactDist(pos);
        if (dist < 0.001f)
            return;

        float const distZ = pos.GetPositionZ() - target->GetPositionZ();
        float const speedXY = 30.0f;    // the core's speed for a pull whose row gives none
        float const speedZ = (2 * speedXY * speedXY * distZ + Movement::gravity * dist * dist) / (2 * speedXY * dist);
        if (!std::isfinite(speedZ))
            return;

        target->JumpTo(speedXY, speedZ, true, pos);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_warr_meathook::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_warr_meathook::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 23881, 23892, 23893, 23894 - Bloodthirst
// "causing damage equal to $s2% of your Attack Power plus $s1". The row's own damage is
// effect index 0; the core's spell_warr_bloodthirst replaces it with a share of attack power alone.
class spell_ety_warr_bloodthirst : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_bloodthirst);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        int32 const pct = GetEffectInfo(EFFECT_1).CalcValue(GetCaster());
        SetEffectValue(GetEffectValue() + int32(CalculatePct(GetCaster()->GetTotalAttackPowerValue(BASE_ATTACK), pct)));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_warr_bloodthirst::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 23922, 23923, 23924, 23925 - Shield Slam
// "causing $s2 damage, increased by your Block Value". The core adds nine eighths of the block value to these
// four ids (a Centurion rule); the eighth too much is taken off before it does, with the core's own steps.
class spell_ety_warr_shield_slam : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_shield_slam);

    void HandleDamage(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        uint32 const cap = uint32(caster->GetLevel()) * 50;
        int32 const block = int32(caster->ApplyEffectModifiers(GetSpellInfo(), effIndex, float(caster->GetShieldBlockValue(cap, cap))));
        SetEffectValue(GetEffectValue() - (block * 9 / 8 - block));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_warr_shield_slam::HandleDamage, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 1310222 - Spearing Strike
// "Deals an additional ${$s2*$s3}% weapon damage against Giants, Dragonkin, mounted targets, and targets with an
// active Physical damage Absorb effect. Mounted targets are dismounted." $s3 is 1 and is not in the realm's row: the
// addition is the strike once more.
class spell_ety_warr_spearing_strike : public SpellScript
{
    PrepareSpellScript(spell_ety_warr_spearing_strike);

    static bool HasPhysicalAbsorb(Unit const* target)
    {
        for (AuraType type : { SPELL_AURA_SCHOOL_ABSORB, SPELL_AURA_MANA_SHIELD })
            for (AuraEffect const* absorb : target->GetAuraEffectsByType(type))
                if ((absorb->GetMiscValue() & SPELL_SCHOOL_MASK_NORMAL) && absorb->GetAmount() > 0)
                    return true;

        return false;
    }

    void HandleHit()
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        bool const mounted = target->IsMounted();
        uint32 const type = target->GetCreatureType();
        if (mounted || type == CREATURE_TYPE_GIANT || type == CREATURE_TYPE_DRAGONKIN || HasPhysicalAbsorb(target))
            SetHitDamage(GetHitDamage() * 2);

        if (mounted)
        {
            target->RemoveAurasByType(SPELL_AURA_MOUNTED);
            target->Dismount();
        }
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_warr_spearing_strike::HandleHit);
    }
};

/*
 * Racials
 */

namespace
{
enum EternityRacialSpells
{
    SPELL_ETY_RACIAL_BLOOD_FURY_SPELL_POWER     = 1419001,  // ours: the spell power half of Blood Fury
    SPELL_ETY_RACIAL_GRAVE_DRAIN                = 1260198,  // Touch of the Grave (the drain)
    SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED        = 1299038,  // Plainsrunning (one step of speed)
    SPELL_ETY_RACIAL_CULTIVATE_HERB             = 1312643,  // Cultivation (the cast on the herb)
    SPELL_ETY_RACIAL_WARSONG_FLAG               = 23333,
    SPELL_ETY_RACIAL_SILVERWING_FLAG            = 23335
};

constexpr int32 PLAINSRUNNING_STEPS_LOST_ON_HIT = 5;
constexpr int32 SHADOWMELD_IN_COMBAT_EXTRA_COOLDOWN = 110 * IN_MILLISECONDS;    // 10 seconds become 2 minutes
constexpr uint32 CULTIVATED_HERB_OFFSET = 9700000;                              // gameobject_template: herb -> its duplicate
constexpr float CULTIVATION_RANGE = 5.0f;
constexpr Seconds CULTIVATED_HERB_DURATION = 5min;

// "Each herb may only be cultivated once." The object is the same one when it has been picked and grown again, and does not say so, hence
// the time. Maps update in their own threads.
constexpr time_t CULTIVATED_HERB_MEMORY = 15 * MINUTE;
std::mutex CultivatedHerbsLock;
std::map<std::tuple<uint32, uint32, ObjectGuid>, time_t> CultivatedHerbs;       // map, instance, herb -> until

std::tuple<uint32, uint32, ObjectGuid> CultivatedHerbKey(GameObject const* herb)
{
    return { herb->GetMapId(), herb->GetInstanceId(), herb->GetGUID() };
}

void RememberCultivated(GameObject const* herb)
{
    time_t const now = GameTime::GetGameTime();
    std::lock_guard<std::mutex> guard(CultivatedHerbsLock);
    std::erase_if(CultivatedHerbs, [now](auto const& entry) { return entry.second < now; });
    CultivatedHerbs[CultivatedHerbKey(herb)] = now + std::max<time_t>(CULTIVATED_HERB_MEMORY, herb->GetRespawnDelay());
}

// A herb that can be duplicated: one that grew by itself and stands ready
bool CanCultivate(GameObject const* herb)
{
    if (!herb || herb->GetGoType() != GAMEOBJECT_TYPE_CHEST || !herb->isSpawned() || herb->getLootState() != GO_READY || herb->GetOwnerGUID()
        || !sObjectMgr->GetGameObjectTemplate(herb->GetEntry() + CULTIVATED_HERB_OFFSET))
        return false;

    std::lock_guard<std::mutex> guard(CultivatedHerbsLock);
    auto itr = CultivatedHerbs.find(CultivatedHerbKey(herb));
    return itr == CultivatedHerbs.end() || itr->second < GameTime::GetGameTime();
}

GameObject* FindHerbToCultivate(Unit* caster)
{
    std::list<GameObject*> objects;
    Trinity::AllWorldObjectsInRange check(caster, CULTIVATION_RANGE);
    Trinity::GameObjectListSearcher<Trinity::AllWorldObjectsInRange> searcher(caster, objects, check);
    Cell::VisitGridObjects(caster, searcher, CULTIVATION_RANGE);

    GameObject* nearest = nullptr;
    for (GameObject* object : objects)
        if (CanCultivate(object) && (!nearest || caster->GetExactDist2dSq(object) < caster->GetExactDist2dSq(nearest)))
            nearest = object;
    return nearest;
}
}

// 20572 - Blood Fury
// "Increases Attack Power and Spell Power by $s1%": attack power is in the row, 3.3.5 has no aura for a percentage of spell power
class spell_ety_racial_blood_fury : public AuraScript
{
    PrepareAuraScript(spell_ety_racial_blood_fury);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_RACIAL_BLOOD_FURY_SPELL_POWER });
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        // a bonus to one school alone is not spell power
        int32 damage = target->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_HOLY);
        for (uint32 school = SPELL_SCHOOL_FIRE; school < MAX_SPELL_SCHOOL; ++school)
            damage = std::min(damage, target->SpellBaseDamageBonusDone(SpellSchoolMask(1 << school)));

        damage = CalculatePct(damage, aurEff->GetAmount());
        int32 const healing = CalculatePct(target->SpellBaseHealingBonusDone(SPELL_SCHOOL_MASK_ALL), aurEff->GetAmount());
        if (damage > 0 || healing > 0)
        {
            CastSpellExtraArgs args(aurEff);
            args.AddSpellMod(SPELLVALUE_BASE_POINT0, std::max(damage, 0));
            args.AddSpellMod(SPELLVALUE_BASE_POINT1, std::max(healing, 0));
            target->CastSpell(target, SPELL_ETY_RACIAL_BLOOD_FURY_SPELL_POWER, args);
        }
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_ETY_RACIAL_BLOOD_FURY_SPELL_POWER);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_racial_blood_fury::HandleApply, EFFECT_2, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_racial_blood_fury::HandleRemove, EFFECT_2, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 20580 - Shadowmeld
// "Using this ability in combat discourages enemies from attacking you, but increases the cooldown to 2 min."
class spell_ety_racial_shadowmeld : public AuraScript
{
    PrepareAuraScript(spell_ety_racial_shadowmeld);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        _inCombat = GetTarget()->IsInCombat();
    }

    // the cooldown starts when the effect ends, just before this
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (_inCombat)
            GetTarget()->GetSpellHistory()->ModifyCooldown(GetId(), SHADOWMELD_IN_COMBAT_EXTRA_COOLDOWN);
    }

    void Register() override
    {
        OnEffectApply += AuraEffectApplyFn(spell_ety_racial_shadowmeld::HandleApply, EFFECT_0, SPELL_AURA_MOD_STEALTH, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_racial_shadowmeld::HandleRemove, EFFECT_0, SPELL_AURA_MOD_STEALTH, AURA_EFFECT_HANDLE_REAL);
    }

    bool _inCombat = false;
};

// 1260189, 1260201 - Touch of the Grave
// "Your spells and attacks have a chance to drain Health from the target, dealing up to $s1% and restoring ${$s1*1.25}% of your maximum
// Health." Chance and cooldown are in spell_proc, the 1.25 is the drain's own multiplier.
class spell_ety_racial_touch_of_the_grave : public AuraScript
{
    PrepareAuraScript(spell_ety_racial_touch_of_the_grave);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_RACIAL_GRAVE_DRAIN });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit const* target = eventInfo.GetActionTarget();
        return target && target != GetTarget() && target->IsAlive() && GetTarget()->IsValidAttackTarget(target);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* undead = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(int32(undead->CountPctFromMaxHealth(aurEff->GetAmount())));
        undead->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_RACIAL_GRAVE_DRAIN, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_racial_touch_of_the_grave::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_racial_touch_of_the_grave::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1259918 - Plainsrunning
// "Gain $s1% increased movement speed every $s2 sec spent moving, up to a maximum of $s3% increase. Taking damage or standing still will
// reduce this effect." The row ticks once a second. How much is lost is not in Forever's data: one step for each second standing still,
// five for a hit. No steps before a battleground opens, none for the carrier of a flag.
class spell_ety_racial_plainsrunning : public AuraScript
{
    PrepareAuraScript(spell_ety_racial_plainsrunning);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED });
    }

    void LoseSteps(Unit* target, int32 count)
    {
        _secondsMoving = 0;
        if (Aura* speed = target->GetAura(SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED))
        {
            if (int32(speed->GetStackAmount()) <= count)
                speed->Remove();
            else
                speed->ModStackAmount(-count);
        }
    }

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Unit* target = GetTarget();
        uint32 const health = target->GetHealth();
        bool const hit = health < _lastHealth;
        _lastHealth = health;

        if (target->HasAura(SPELL_ETY_RACIAL_WARSONG_FLAG) || target->HasAura(SPELL_ETY_RACIAL_SILVERWING_FLAG))
        {
            LoseSteps(target, 255);
            return;
        }

        if (Player* player = target->ToPlayer())
        {
            Battleground const* bg = player->GetBattleground();
            if (bg && bg->GetStatus() == STATUS_WAIT_JOIN)
            {
                _secondsMoving = 0;
                return;
            }
        }

        if (hit || !target->isMoving())
        {
            LoseSteps(target, hit ? PLAINSRUNNING_STEPS_LOST_ON_HIT : 1);
            return;
        }

        AuraEffect const* secondsPerStep = GetEffect(EFFECT_1);
        AuraEffect const* maximum = GetEffect(EFFECT_2);
        if (!secondsPerStep || !maximum || ++_secondsMoving < secondsPerStep->GetAmount())
            return;

        _secondsMoving = 0;
        Aura* speed = target->GetAura(SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED);
        if (!speed)
            target->CastSpell(target, SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED, true);
        else if (int32(speed->GetStackAmount()) < maximum->GetAmount() / std::max(1, aurEff->GetAmount()))
            speed->ModStackAmount(1);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_ETY_RACIAL_PLAINSRUNNING_SPEED);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_racial_plainsrunning::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_racial_plainsrunning::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    int32 _secondsMoving = 0;
    uint32 _lastHealth = 0;
};

// 20552 - Cultivation
// "Cultivate a nearby herb, growing a duplicate you can harvest without requiring Herbalism skill. Each herb may only be cultivated once."
// The spell in the book picks the nearest herb; the three second cast on it is a second spell, which carries the cooldown.
class spell_ety_racial_cultivation : public SpellScript
{
    PrepareSpellScript(spell_ety_racial_cultivation);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_RACIAL_CULTIVATE_HERB });
    }

    SpellCastResult CheckCast()
    {
        return FindHerbToCultivate(GetCaster()) ? SPELL_CAST_OK : SPELL_FAILED_NO_VALID_TARGETS;
    }

    void HandleAfterCast()
    {
        // once this cast is over: a unit has one cast at a time
        Unit* caster = GetCaster();
        caster->m_Events.AddEventAtOffset([caster, spellId = GetSpellInfo()->Id]()
        {
            caster->GetSpellHistory()->ResetCooldown(spellId, true);
            if (GameObject* herb = FindHerbToCultivate(caster))
                caster->CastSpell(herb, SPELL_ETY_RACIAL_CULTIVATE_HERB, CastSpellExtraArgs(TRIGGERED_IGNORE_GCD));
        }, 1ms);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_racial_cultivation::CheckCast);
        AfterCast += SpellCastFn(spell_ety_racial_cultivation::HandleAfterCast);
    }
};

// 1312643 - Cultivation (on the herb)
class spell_ety_racial_cultivate_herb : public SpellScript
{
    PrepareSpellScript(spell_ety_racial_cultivate_herb);

    SpellCastResult CheckCast()
    {
        return CanCultivate(GetExplTargetGObj()) ? SPELL_CAST_OK : SPELL_FAILED_BAD_TARGETS;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        GameObject* herb = GetHitGObj();
        if (!CanCultivate(herb))
            return;

        if (GetCaster()->SummonGameObject(herb->GetEntry() + CULTIVATED_HERB_OFFSET, *herb, herb->GetWorldRotation(), CULTIVATED_HERB_DURATION))
            RememberCultivated(herb);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_racial_cultivate_herb::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_racial_cultivate_herb::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 12299 - Toughness (warrior), 20143 - Toughness (paladin) and its ranks
// "Increases your Armor value from items by 10%." Forever's second effect does it for the bonus armor of items (what an item has above its
// type's usual armor), which this core adds after the percentage of the first one.
class spell_ety_warr_toughness : public AuraScript
{
    PrepareAuraScript(spell_ety_warr_toughness);

    void CalculateArmor(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        amount = 0;
        Player const* player = GetUnitOwner()->ToPlayer();
        AuraEffect const* toughness = GetEffect(EFFECT_0);
        if (!player || !toughness)
            return;

        float bonusArmor = 0.0f;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (Item const* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (!item->IsBroken() && item->GetTemplate()->ArmorDamageModifier > 0)
                    bonusArmor += item->GetTemplate()->ArmorDamageModifier;

        amount = int32(std::lround(CalculatePct(bonusArmor, toughness->GetAmount())));
    }

    // Nothing tells an aura that its owner put on another item.
    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        if (AuraEffect* armor = GetEffect(EFFECT_2))
            armor->RecalculateAmount();
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_warr_toughness::CalculateArmor, EFFECT_2, SPELL_AURA_MOD_RESISTANCE);
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_warr_toughness::HandlePeriodic, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
};

void AddSC_eternity_warrior_spell_scripts()
{
    RegisterSpellScript(spell_ety_warr_sweeping_strikes);
    RegisterSpellScript(spell_ety_warr_improved_shield_bash);
    RegisterSpellScript(spell_ety_warr_enrage);
    RegisterSpellScript(spell_ety_warr_flurry);
    RegisterSpellScript(spell_ety_warr_blood_craze);
    RegisterSpellScript(spell_ety_warr_improved_berserker_rage);
    RegisterSpellScript(spell_ety_warr_raging_blow);
    RegisterSpellScript(spell_ety_warr_raging_blow_cooldown);
    RegisterSpellScript(spell_ety_warr_victory_rush);
    RegisterSpellScript(spell_ety_warr_shockwave);
    RegisterSpellScript(spell_ety_warr_devastate);
    RegisterSpellScript(spell_ety_warr_sunder_armor_devastate);
    RegisterSpellScript(spell_ety_warr_bloodthrill);
    RegisterSpellScript(spell_ety_warr_weaponmaster);
    RegisterSpellScript(spell_ety_warr_whirlwind);
    RegisterSpellScript(spell_ety_warr_gore_drinker);
    RegisterSpellScript(spell_ety_warr_deep_wounds);
    RegisterSpellScript(spell_ety_warr_meathook);
    RegisterSpellScript(spell_ety_warr_bloodthirst);
    RegisterSpellScript(spell_ety_warr_shield_slam);
    RegisterSpellScript(spell_ety_warr_spearing_strike);
    RegisterSpellScript(spell_ety_warr_toughness);

    RegisterSpellScript(spell_ety_racial_blood_fury);
    RegisterSpellScript(spell_ety_racial_shadowmeld);
    RegisterSpellScript(spell_ety_racial_touch_of_the_grave);
    RegisterSpellScript(spell_ety_racial_plainsrunning);
    RegisterSpellScript(spell_ety_racial_cultivation);
    RegisterSpellScript(spell_ety_racial_cultivate_herb);
}
