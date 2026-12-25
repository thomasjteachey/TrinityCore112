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
 * Scripts for the paladin spells of the Eternity realm (WoW: Forever class design).
 * Every script here is inert until `spell_script_names` binds it, and only Eternity's world database does.
 * Scriptnames in this file are prefixed with "spell_ety_pal_".
 */

#include "ScriptMgr.h"
#include "GameTime.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Unit.h"

namespace
{
enum EternityPaladinSpells
{
    SPELL_ETY_PAL_JUDGEMENT_OF_FURY_TAUNT       = 20232,    // Judgement of Fury (taunt)
    SPELL_ETY_PAL_SANCTIFIED_JUDGEMENT_R1       = 1311074,  // Sanctified Judgement (Rank 1)
    SPELL_ETY_PAL_VINDICATION_DEBUFF            = 440667,   // Vindication
    SPELL_ETY_PAL_REDOUBT_BUFF                  = 20128,    // Redoubt
    SPELL_ETY_PAL_FORBEARANCE                   = 25771,    // Forbearance
    SPELL_ETY_PAL_RECKONING_BUFF                = 1326084,  // Reckoning (stored extra attacks)
    SPELL_ETY_PAL_ILLUMINATION_ENERGIZE         = 20272,    // Illumination
    SPELL_ETY_PAL_RIGHTEOUS_FURY_HELPER_2       = 1410058,  // Righteous Fury (helper: mana from heals, damage reduction)
    SPELL_ETY_PAL_SEAL_OF_MARTYRDOM             = 407798,   // Seal of Martyrdom
    SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_DAMAGE      = 407799,   // Seal of Martyrdom (weapon damage)
    SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_MANA        = 407802,   // Seal of Martyrdom (mana for the party and raid)
    SPELL_ETY_PAL_JUDGEMENT_OF_MARTYRDOM        = 407803,   // Judgement of Martyrdom
    SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_HELPER      = 1410059,  // Seal of Martyrdom (helper: health cost percentage)
    SPELL_ETY_PAL_SACRIFICE_REDEEMED            = 407805,   // Sacrifice Redeemed
    SPELL_ETY_PAL_SACRED_SHIELD_ABSORB          = 412018,   // Sacred Shield (absorb)
    SPELL_ETY_PAL_SACRED_SHIELD_HEAL            = 412020,   // Flash of Light (heal over time on a Sacred Shield target)
    SPELL_ETY_PAL_BLESSING_OF_MIGHT_R7          = 25291,    // Blessing of Might (Rank 7), read by Horn of Lordaeron
    SPELL_ETY_PAL_INFUSION_OF_LIGHT_BUFF        = 437063,   // Infusion of Light
    SPELL_ETY_PAL_DIVINE_LIGHT_ABSORB           = 458857    // Divine Light (absorb)
};

// SpellFamilyFlags of SPELLFAMILY_PALADIN spells, as the realm's Spell.dbc carries them
enum EternityPaladinFamilyFlags : uint32
{
    ETY_PAL_FLAG0_HOLY_SHOCK        = 0x00200000,
    ETY_PAL_FLAG0_FLASH_OF_LIGHT    = 0x40000000
};

bool IsPaladinSpell(SpellInfo const* spellInfo, uint32 familyFlag0)
{
    return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_PALADIN && (spellInfo->SpellFamilyFlags[0] & familyFlag0) != 0;
}

// Holy Shock: the spell the paladin casts, and the free heal or damage spell it casts in turn
bool IsHolyShock(SpellInfo const* spellInfo)
{
    if (!spellInfo)
        return false;

    switch (spellInfo->Id)
    {
        case 1311606: case 1311604: case 1311605:   // Rank 1 (the talent), its damage, its heal
        case 20473:   case 25912:   case 25914:     // Rank 2
        case 20929:   case 25911:   case 25913:     // Rank 3
        case 20930:   case 25902:   case 25903:     // Rank 4
            return true;
        default:
            return IsPaladinSpell(spellInfo, ETY_PAL_FLAG0_HOLY_SHOCK);
    }
}

// The spell whose mana cost a free triggered heal stands for: the Holy Shock or Light's Vigil that cast it
uint32 GetCostSpellOfHeal(uint32 healId)
{
    switch (healId)
    {
        case 1311605: return 1311606;   // Holy Shock (Rank 1, the talent)
        case 25914:   return 20473;     // Holy Shock (Rank 2)
        case 25913:   return 20929;     // Holy Shock (Rank 3)
        case 25903:   return 20930;     // Holy Shock (Rank 4)
        case 1310912: return 1310911;   // Light's Vigil (Rank 1)
        case 1311591: return 1311590;   // Light's Vigil (Rank 2)
        case 1311596: return 1311595;   // Light's Vigil (Rank 3)
        default:      return 0;
    }
}

// Light's Vigil: the aura each rank leaves on its target
constexpr uint32 LightsVigilAuras[] = { 1310909, 1311593, 1311597 };

void RemoveLightsVigil(Unit* unit, ObjectGuid paladinGuid)
{
    for (uint32 auraId : LightsVigilAuras)
        unit->RemoveAurasDueToSpell(auraId, paladinGuid);
}

bool IsMeleeAttackDone(ProcEventInfo const& eventInfo)
{
    return (eventInfo.GetTypeMask() & (PROC_FLAG_DONE_MELEE_AUTO_ATTACK | PROC_FLAG_DONE_SPELL_MELEE_DMG_CLASS)) != 0;
}

bool IsMeleeAttackTaken(ProcEventInfo const& eventInfo)
{
    return (eventInfo.GetTypeMask() & (PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK | PROC_FLAG_TAKEN_SPELL_MELEE_DMG_CLASS)) != 0;
}
}

// 20271 - Judgement
// 1310994 - Swift Judgement
// "Unleash the energy of a Seal spell upon an enemy. Does not consume the Seal." Every seal keeps the spell its
// judgement casts as the value of its dummy aura in effect index 2.
// Sanctified Judgement: "Gives your Judgement ability a $m1% chance to return $m2% of the Mana cost of the judged seal."
class spell_ety_pal_judgement : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_judgement);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_SANCTIFIED_JUDGEMENT_R1 });
    }

    void HandleScriptEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        SpellInfo const* seal = nullptr;
        uint32 judgementSpell = 0;
        for (AuraEffect const* aurEff : caster->GetAuraEffectsByType(SPELL_AURA_DUMMY))
        {
            if (aurEff->GetEffIndex() != EFFECT_2 || aurEff->GetCasterGUID() != caster->GetGUID())
                continue;

            if (aurEff->GetSpellInfo()->GetSpellSpecific() != SPELL_SPECIFIC_SEAL || aurEff->GetAmount() <= 0)
                continue;

            if (!sSpellMgr->GetSpellInfo(uint32(aurEff->GetAmount())))
                continue;

            seal = aurEff->GetSpellInfo();
            judgementSpell = uint32(aurEff->GetAmount());
            break;
        }

        if (!seal)
            return;

        caster->CastSpell(target, judgementSpell, true);

        AuraEffect const* sanctified = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_PAL_SANCTIFIED_JUDGEMENT_R1, EFFECT_0);
        if (!sanctified || !roll_chance_i(sanctified->GetAmount()))
            return;

        if (AuraEffect const* returned = sanctified->GetBase()->GetEffect(EFFECT_1))
        {
            int32 mana = CalculatePct(seal->CalcPowerCost(caster, seal->GetSchoolMask()), returned->GetAmount());
            if (mana > 0)
                caster->EnergizeBySpell(caster, sanctified->GetId(), mana, POWER_MANA);
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pal_judgement::HandleScriptEffect, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// 20163, 20419, 20421, 20422, 20423, 1311649, 1311656 - Seal of Fury
// "causing melee attacks to inflict an additional $<trigger>s1 Holy damage"
class spell_ety_pal_seal_of_fury : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_seal_of_fury);

    // The damage spell is the trigger of effect index 0. Two ranks carry it on effect index 2 instead (see the report).
    static uint32 GetDamageSpell(SpellInfo const* spellInfo)
    {
        if (uint32 triggerSpell = spellInfo->GetEffect(EFFECT_0).TriggerSpell)
            return triggerSpell;

        SpellEffectInfo const& judgement = spellInfo->GetEffect(EFFECT_2);
        if (judgement.TriggerSpell && int32(judgement.TriggerSpell) != judgement.CalcValue())
            return judgement.TriggerSpell;

        return 0;
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ GetDamageSpell(spellInfo) });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0 && (eventInfo.GetTypeMask() & PROC_FLAG_DONE_MELEE_AUTO_ATTACK) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        if (Unit* victim = eventInfo.GetProcTarget())
            GetTarget()->CastSpell(victim, GetDamageSpell(GetSpellInfo()), aurEff);
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well: the judgement, or the damage twice.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_seal_of_fury::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_seal_of_fury::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_seal_of_fury::Quiet, EFFECT_2, SPELL_AURA_DUMMY);
    }
};

// 20183, 20411, 20412, 20413, 20414, 1311650, 1311655 - Judgement of Fury
// "inflicts $s1 Holy damage to an enemy and taunts the target to attack you for $20232d"
class spell_ety_pal_judgement_of_fury : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_judgement_of_fury);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_JUDGEMENT_OF_FURY_TAUNT });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, SPELL_ETY_PAL_JUDGEMENT_OF_FURY_TAUNT, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pal_judgement_of_fury::HandleDummy, EFFECT_1, SPELL_EFFECT_DUMMY);
    }
};

// 20185, 20344, 20345, 20346 - Judgement of Light
// 20186, 20354, 20355 - Judgement of Wisdom
// The debuff's data triggers an "Intermediate" dummy spell (5373 / 1826) from the judged enemy; what it stands for is
// the attacker healing or energizing itself with the spell the rank's tooltip names. "Your melee strikes will refresh
// the spell's duration."
class spell_ety_pal_judgement_restore : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_judgement_restore);

    static uint32 GetRestoreSpell(uint32 judgementId)
    {
        switch (judgementId)
        {
            case 20185: return 20267;   // Judgement of Light (Rank 1): $20267s1 health
            case 20344: return 20341;   // Judgement of Light (Rank 2)
            case 20345: return 20342;   // Judgement of Light (Rank 3)
            case 20346: return 20343;   // Judgement of Light (Rank 4)
            case 20186: return 20268;   // Judgement of Wisdom (Rank 1): $20268s1 mana
            case 20354: return 20352;   // Judgement of Wisdom (Rank 2)
            case 20355: return 20353;   // Judgement of Wisdom (Rank 3)
            default:    return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ GetRestoreSpell(spellInfo->Id) });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* attacker = eventInfo.GetActor();
        return attacker && attacker != GetTarget() && attacker->IsAlive();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* attacker = eventInfo.GetActor();
        if (attacker->GetGUID() == GetCasterGUID() && IsMeleeAttackTaken(eventInfo))
            GetAura()->RefreshDuration();

        uint32 restoreSpell = GetRestoreSpell(GetId());
        if (sSpellMgr->AssertSpellInfo(restoreSpell)->HasEffect(SPELL_EFFECT_ENERGIZE) && attacker->GetPowerType() != POWER_MANA)
            return;

        attacker->CastSpell(attacker, restoreSpell, CastSpellExtraArgs(aurEff).SetOriginalCaster(GetCasterGUID()));
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_judgement_restore::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_judgement_restore::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 21183, 20188, 20300, 20301, 20302, 20303 - Judgement of the Crusader
// 20184 - Judgement of Justice
// "Your melee strikes will refresh the spell's duration."
class spell_ety_pal_judgement_refresh : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_judgement_refresh);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* attacker = eventInfo.GetActor();
        return attacker && attacker->GetGUID() == GetCasterGUID() && IsMeleeAttackTaken(eventInfo);
    }

    void HandleProc(ProcEventInfo& /*eventInfo*/)
    {
        GetAura()->RefreshDuration();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_judgement_refresh::CheckProc);
        OnProc += AuraProcFn(spell_ety_pal_judgement_refresh::HandleProc);
    }
};

// 9452, 26016, 1400083 - Vindication
// "Gives your damaging melee attacks a chance to reduce the target's Attack Power by ${$m1/-3*$440667m1}"
class spell_ety_pal_vindication : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_vindication);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_VINDICATION_DEBUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0 && IsMeleeAttackDone(eventInfo) && eventInfo.GetProcTarget();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = GetTarget();
        SpellInfo const* debuff = sSpellMgr->AssertSpellInfo(SPELL_ETY_PAL_VINDICATION_DEBUFF);

        // a third of the debuff's value per rank, always as a reduction whatever sign the row stores it with
        int32 reduction = -(std::abs(debuff->GetEffect(EFFECT_0).CalcValue(caster)) * aurEff->GetAmount() / 3);
        if (!reduction)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(reduction);
        args.AddSpellBP1(reduction);
        caster->CastSpell(eventInfo.GetProcTarget(), SPELL_ETY_PAL_VINDICATION_DEBUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_vindication::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_vindication::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 20127, 20130, 20135, 1400074, 1400075 - Redoubt
// "Damaging melee attacks against you have a $h% chance to increase your chance to block by $m1%."
class spell_ety_pal_redoubt : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_redoubt);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_REDOUBT_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        target->CastSpell(target, SPELL_ETY_PAL_REDOUBT_BUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_redoubt::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_redoubt::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 20177, 20179, 20181, 20180, 20182 - Reckoning
// "Gives you a $m1% chance after Blocking and a ${$m1*2.5}% chance after receiving a non-periodic critical strike to
// gain an extra attack. Stores up to $1326084u extra attacks. Cannot occur from Blocks more than once every 1.5 sec."
class spell_ety_pal_reckoning : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_reckoning);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_RECKONING_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
            return true;

        return (eventInfo.GetHitMask() & PROC_HIT_BLOCK) != 0 && GameTime::Now() >= _nextBlockProc;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        bool const critical = (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
        float chance = float(aurEff->GetAmount());
        if (critical)
            chance *= 2.5f;

        if (!roll_chance_f(chance))
            return;

        if (!critical)
            _nextBlockProc = GameTime::Now() + 1500ms;

        Unit* target = GetTarget();
        target->CastSpell(target, SPELL_ETY_PAL_RECKONING_BUFF, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_reckoning::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_reckoning::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

    TimePoint _nextBlockProc = TimePoint::min();
};

// 1326084 - Reckoning
// "$s1 additional attacks on next swing."
class spell_ety_pal_reckoning_attacks : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_reckoning_attacks);

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        // the effect's amount already counts the stacks; the single charge then removes the whole aura
        if (aurEff->GetAmount() > 0)
            GetTarget()->AddExtraAttacks(uint32(aurEff->GetAmount()));
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_reckoning_attacks::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 20210, 20212, 20213, 20214, 20215 - Illumination
// "After getting a critical effect from your Flash of Light, Holy Light, Light's Vigil, or Holy Shock heal spell you
// have a $m1% chance to gain Mana equal to $m3% of the base cost of the spell."
class spell_ety_pal_illumination : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_illumination);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_ILLUMINATION_ENERGIZE, 1311606, 20473, 20929, 20930, 1310911, 1311590, 1311595 });
    }

    bool CheckEffectProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        if (!healInfo || !healInfo->GetSpellInfo() || healInfo->GetSpellInfo()->SpellFamilyName != SPELLFAMILY_PALADIN)
            return false;

        return roll_chance_i(aurEff->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        HealInfo const* healInfo = eventInfo.GetHealInfo();
        AuraEffect const* returned = GetEffect(EFFECT_2);
        if (!healInfo || !healInfo->GetSpellInfo() || !returned)
            return;

        // a free triggered heal stands for the spell that cast it; any other free heal returns nothing
        SpellInfo const* costSpell = healInfo->GetSpellInfo();
        if (uint32 castSpell = GetCostSpellOfHeal(costSpell->Id))
            costSpell = sSpellMgr->AssertSpellInfo(castSpell);

        Unit* target = GetTarget();
        int32 baseCost = int32(costSpell->ManaCost) + int32(CalculatePct(target->GetCreateMana(), costSpell->ManaCostPercentage));
        int32 mana = CalculatePct(baseCost, returned->GetAmount());
        if (mana <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(mana);
        target->CastSpell(target, SPELL_ETY_PAL_ILLUMINATION_ENERGIZE, args);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_pal_illumination::CheckEffectProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_illumination::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 1410057 - Righteous Fury (helper of 407627)
// "damage which takes you below 35% health is reduced by 20%": the helper's absorb effect holds the health
// percentage, the second helper's effect index 1 the reduction.
class spell_ety_pal_righteous_fury_absorb : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_righteous_fury_absorb);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_RIGHTEOUS_FURY_HELPER_2 });
    }

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        // not a shield with a size: every hit is looked at
        amount = -1;
    }

    void Absorb(AuraEffect* /*aurEff*/, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        absorbAmount = 0;

        Unit* victim = GetTarget();
        AuraEffect const* reduction = victim->GetAuraEffect(SPELL_ETY_PAL_RIGHTEOUS_FURY_HELPER_2, EFFECT_1);
        if (!reduction || reduction->GetAmount() <= 0)
            return;

        int64 const threshold = victim->CountPctFromMaxHealth(GetEffectInfo(EFFECT_0).CalcValue());
        int64 const health = victim->GetHealth();
        int64 const remaining = health - int64(dmgInfo.GetDamage());
        if (remaining >= threshold)
            return;

        // only the part of the hit that falls below the threshold is reduced
        int64 const below = health <= threshold ? int64(dmgInfo.GetDamage()) : threshold - remaining;
        absorbAmount = CalculatePct(uint32(below), reduction->GetAmount());
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_pal_righteous_fury_absorb::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_ety_pal_righteous_fury_absorb::Absorb, EFFECT_0);
    }
};

// 1410058 - Righteous Fury (helper of 407627)
// "gives you mana when healed by other friendly targets' spells equal to 25% of the amount healed"
class spell_ety_pal_righteous_fury_mana : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_righteous_fury_mana);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        Unit* target = GetTarget();
        return healInfo && healInfo->GetEffectiveHeal() > 0 && healInfo->GetHealer() && healInfo->GetHealer() != target
            && target->GetPowerType() == POWER_MANA;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        int32 mana = CalculatePct(int32(eventInfo.GetHealInfo()->GetEffectiveHeal()), aurEff->GetAmount());
        if (mana > 0)
            target->EnergizeBySpell(target, GetId(), mana, POWER_MANA);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_righteous_fury_mana::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_righteous_fury_mana::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 407798 - Seal of Martyrdom
// The row's proc flags also name every kind of hit taken; the seal strikes on the paladin's own melee attacks only.
class spell_ety_pal_seal_of_martyrdom : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_seal_of_martyrdom);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage() || eventInfo.GetActor() != GetTarget() || !IsMeleeAttackDone(eventInfo))
            return false;

        if (SpellInfo const* spellInfo = damageInfo->GetSpellInfo())
            if (spellInfo->Id == SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_DAMAGE || spellInfo->Id == SPELL_ETY_PAL_JUDGEMENT_OF_MARTYRDOM)
                return false;

        return true;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_seal_of_martyrdom::CheckProc);
    }
};

// 407799 - Seal of Martyrdom (weapon damage)
// 407803 - Judgement of Martyrdom
// "you lose health equal to 10% of the damage inflicted ... your party and raid members within $407802a1 yards each
// gain mana equal to $s2% of damage you take from this seal"
class spell_ety_pal_martyrdom_damage : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_martyrdom_damage);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_SEAL_OF_MARTYRDOM, SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_HELPER, SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_MANA });
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        int32 damage = GetHitDamage();
        if (damage <= 0 || !caster->IsAlive())
            return;

        // the cost percentage is the seal's helper aura; its row value when the judgement outlives the seal
        int32 costPct = 0;
        if (AuraEffect const* cost = caster->GetAuraEffect(SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_HELPER, EFFECT_0))
            costPct = cost->GetAmount();
        else
            costPct = sSpellMgr->AssertSpellInfo(SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_HELPER)->GetEffect(EFFECT_0).CalcValue(caster);

        uint32 selfDamage = CalculatePct(uint32(damage), costPct);
        if (!selfDamage)
            return;

        Unit::DealDamage(caster, caster, selfDamage, nullptr, SELF_DAMAGE, SPELL_SCHOOL_MASK_HOLY, GetSpellInfo(), false);

        // mana for the party and raid, only while the seal is active
        if (AuraEffect const* share = caster->GetAuraEffect(SPELL_ETY_PAL_SEAL_OF_MARTYRDOM, EFFECT_1, caster->GetGUID()))
        {
            int32 mana = CalculatePct(int32(selfDamage), share->GetAmount());
            if (mana > 0)
            {
                CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                args.AddSpellBP0(mana);
                caster->CastSpell(caster, SPELL_ETY_PAL_SEAL_OF_MARTYRDOM_MANA, args);
            }
        }
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_pal_martyrdom_damage::HandleAfterHit);
    }
};

// 407804 - Divine Sacrifice
// "cannot be used while you are under the effects of Blessing of Protection, Divine Shield, or Divine Protection"
class spell_ety_pal_divine_sacrifice : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_divine_sacrifice);

    SpellCastResult CheckCast()
    {
        // all three are school immunities
        if (GetCaster()->HasAuraType(SPELL_AURA_SCHOOL_IMMUNITY))
            return SPELL_FAILED_CASTER_AURASTATE;

        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_pal_divine_sacrifice::CheckCast);
    }
};

// 407804 - Divine Sacrifice
// "Damage which reduces the Paladin below $s2% health will break the effect and grant the paladin $407805s1%
// increased damage and healing done for $407805d."
class spell_ety_pal_divine_sacrifice_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_divine_sacrifice_aura);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_SACRIFICE_REDEEMED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // the paladin's own hits and those of the party members who carry the aura (their share reaches the paladin)
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleAfterProc(ProcEventInfo& /*eventInfo*/)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->IsAlive())
            return;

        if (!caster->HealthBelowPct(GetEffectInfo(EFFECT_1).CalcValue(caster)))
            return;

        caster->CastSpell(caster, SPELL_ETY_PAL_SACRIFICE_REDEEMED, true);
        Remove();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_divine_sacrifice_aura::CheckProc);
        AfterProc += AuraProcFn(spell_ety_pal_divine_sacrifice_aura::HandleAfterProc);
    }
};

// 412019 - Sacred Shield
// "Each time the target takes damage they gain a Sacred Shield ... They cannot gain this effect more than once every
// $s2 sec. In addition, causes your Flash of Light to heal targets with Sacred Shield for an additional $s3% over
// $412020d."
class spell_ety_pal_sacred_shield : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_sacred_shield);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_SACRED_SHIELD_ABSORB, SPELL_ETY_PAL_SACRED_SHIELD_HEAL });
    }

    bool IsCasterFlashOfLight(ProcEventInfo const& eventInfo) const
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        return healInfo && healInfo->GetHealer() && healInfo->GetHealer()->GetGUID() == GetCasterGUID()
            && IsPaladinSpell(healInfo->GetSpellInfo(), ETY_PAL_FLAG0_FLASH_OF_LIGHT);
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (IsCasterFlashOfLight(eventInfo))
            return true;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0 && GameTime::Now() >= _nextShield;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = GetCaster();
        if (!caster)
            return;

        Unit* target = GetTarget();
        if (IsCasterFlashOfLight(eventInfo))
        {
            SpellInfo const* healOverTime = sSpellMgr->AssertSpellInfo(SPELL_ETY_PAL_SACRED_SHIELD_HEAL);
            uint32 ticks = healOverTime->GetMaxTicks();
            int32 pct = GetEffectInfo(EFFECT_2).CalcValue(caster);
            int32 perTick = ticks ? int32(CalculatePct(eventInfo.GetHealInfo()->GetHeal(), pct) / ticks) : 0;
            if (perTick <= 0)
                return;

            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(perTick);
            caster->CastSpell(target, SPELL_ETY_PAL_SACRED_SHIELD_HEAL, args);
            return;
        }

        // "They cannot gain this effect more than once every $s2 sec."
        AuraEffect const* limit = GetEffect(EFFECT_1);
        _nextShield = GameTime::Now() + Seconds(std::max(limit ? limit->GetAmount() : aurEff->GetAmount(), 1));

        // "absorbing ${$412018m1*$<healpower>/100} damage". $<healpower> is the spell's description variable,
        // ${38.258376+0.904195*$PL+0.161311*$PL*$PL}: it lives in SpellDescriptionVariables.dbc, which the server does
        // not read, so its three numbers are written here (as in ForeverCore's classic_spell_pal_sacred_shield).
        SpellInfo const* shield = sSpellMgr->AssertSpellInfo(SPELL_ETY_PAL_SACRED_SHIELD_ABSORB);
        float const level = float(caster->GetLevel());
        float const healPower = 38.258376f + 0.904195f * level + 0.161311f * level * level;
        int32 absorb = int32(shield->GetEffect(EFFECT_0).CalcValue(caster) * healPower / 100.0f);
        if (absorb <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(absorb);
        caster->CastSpell(target, SPELL_ETY_PAL_SACRED_SHIELD_ABSORB, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_sacred_shield::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_sacred_shield::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

    TimePoint _nextShield = TimePoint::min();
};

// 425600 - Horn of Lordaeron
// The Strength and Agility are in the tooltip alone: 89 with Blessing of Might (Rank 7) known, else by level.
class spell_ety_pal_horn_of_lordaeron : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_horn_of_lordaeron);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        if (caster->HasSpell(SPELL_ETY_PAL_BLESSING_OF_MIGHT_R7))
        {
            amount = 89;
            return;
        }

        uint8 level = caster->GetLevel();
        if (level >= 56)
            amount = 74;
        else if (level >= 52)
            amount = 60;
        else if (level >= 42)
            amount = 45;
        else if (level >= 32)
            amount = 26;
        else if (level >= 22)
            amount = 17;
        else if (level >= 12)
            amount = 11;
        else
            amount = 6;
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_pal_horn_of_lordaeron::CalculateAmount, EFFECT_0, SPELL_AURA_MOD_STAT);
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_pal_horn_of_lordaeron::CalculateAmount, EFFECT_1, SPELL_AURA_MOD_STAT);
    }
};

// 426065, 1400214 - Infusion of Light
// "Your Holy Shock and Flash of Light critical hits reduce the cast time of your Holy Light by ${$m1/-1000}.1 sec"
class spell_ety_pal_infusion_of_light : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_infusion_of_light);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_INFUSION_OF_LIGHT_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (!(eventInfo.GetHitMask() & PROC_HIT_CRITICAL))
            return false;

        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return IsHolyShock(spellInfo) || IsPaladinSpell(spellInfo, ETY_PAL_FLAG0_FLASH_OF_LIGHT);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        target->CastSpell(target, SPELL_ETY_PAL_INFUSION_OF_LIGHT_BUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_infusion_of_light::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_infusion_of_light::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 458856 - Divine Light
// "$s2% of any excess healing on the target is converted into an absorption shield that lasts $458857d. Multiple
// casts of Divine Light do not accumulate this shield."
class spell_ety_pal_divine_light : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_divine_light);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_DIVINE_LIGHT_ABSORB });
    }

    void HandleHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        // the heal has not been applied yet: what it is about to waste becomes the shield
        // (a critical heal is rolled after this hook and is not seen here)
        int64 const missing = int64(target->GetMaxHealth()) - int64(target->GetHealth());
        int64 const excess = int64(GetHitHeal()) - missing;
        if (excess <= 0)
            return;

        int32 absorb = CalculatePct(int32(excess), GetEffectInfo(EFFECT_1).CalcValue(caster));
        if (absorb <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(absorb);
        caster->CastSpell(target, SPELL_ETY_PAL_DIVINE_LIGHT_ABSORB, args);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_pal_divine_light::HandleHit);
    }
};

// 1310911, 1311590, 1311595 - Light's Vigil
// "Applies Light's Vigil to a friendly target for $<aura>d."
class spell_ety_pal_lights_vigil : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_lights_vigil);

    static uint32 GetVigilAura(uint32 spellId)
    {
        switch (spellId)
        {
            case 1310911: return 1310909;   // Rank 1
            case 1311590: return 1311593;   // Rank 2
            case 1311595: return 1311597;   // Rank 3
            default:      return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ GetVigilAura(spellInfo->Id) });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        // "Only one Vigil per Paladin may be active in each party.": this paladin's Vigil leaves the target's party
        // (the members of its group of five, and their pets) before the new one is given
        RemoveLightsVigil(target, caster->GetGUID());
        if (Player* owner = target->GetCharmerOrOwnerPlayerOrPlayerItself())
        {
            if (Group* group = owner->GetGroup())
            {
                for (GroupReference* itr = group->GetFirstMember(); itr != nullptr; itr = itr->next())
                {
                    Player* member = itr->GetSource();
                    if (!member || member->GetSubGroup() != owner->GetSubGroup() || !member->IsInMap(caster))
                        continue;

                    RemoveLightsVigil(member, caster->GetGUID());
                    if (Unit* pet = ObjectAccessor::GetUnit(*member, member->GetPetGUID()))
                        RemoveLightsVigil(pet, caster->GetGUID());
                }
            }
            else
            {
                RemoveLightsVigil(owner, caster->GetGUID());
                if (Unit* pet = ObjectAccessor::GetUnit(*owner, owner->GetPetGUID()))
                    RemoveLightsVigil(pet, caster->GetGUID());
            }
        }

        caster->CastSpell(target, GetVigilAura(GetSpellInfo()->Id), true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pal_lights_vigil::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1310909, 1311593, 1311597 - Light's Vigil
// "The caster's next Holy Shock on the target incurs no cooldown and heals the target and their party for $<heal>s1."
class spell_ety_pal_lights_vigil_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_pal_lights_vigil_aura);

    static uint32 GetVigilHeal(uint32 auraId)
    {
        switch (auraId)
        {
            case 1310909: return 1310912;   // Rank 1
            case 1311593: return 1311591;   // Rank 2
            case 1311597: return 1311596;   // Rank 3
            default:      return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ GetVigilHeal(spellInfo->Id) });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        return healInfo && healInfo->GetHealer() && healInfo->GetHealer()->GetGUID() == GetCasterGUID()
            && IsHolyShock(healInfo->GetSpellInfo());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* caster = GetCaster();
        if (!caster)
            return;

        caster->CastSpell(GetTarget(), GetVigilHeal(GetId()), aurEff);

        // "incurs no cooldown"
        caster->GetSpellHistory()->ResetCooldowns([](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            return IsHolyShock(sSpellMgr->GetSpellInfo(itr->first));
        }, true);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pal_lights_vigil_aura::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pal_lights_vigil_aura::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1310912, 1311591, 1311596 - Light's Vigil (the heal)
// "Heals the target and their party for $s1. Party members must be within $a1 yds of the target." The row heals every
// ally in that radius: those who are not the target or in its party are taken out.
// After ForeverCore's classic_spell_pal_lights_vigil_party_heal.
class spell_ety_pal_lights_vigil_heal : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_lights_vigil_heal);

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        Unit* target = GetExplTargetUnit();
        targets.remove_if([target](WorldObject* object)
        {
            Unit* unit = object->ToUnit();
            return !unit || !target || (unit != target && !unit->IsInPartyWith(target));
        });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_pal_lights_vigil_heal::FilterTargets, EFFECT_0, TARGET_UNIT_DEST_AREA_ALLY);
    }
};

// 1311606, 20473, 20929, 20930 - Holy Shock
// "Blasts the target with Holy energy, causing $<damage>s1 Holy damage to an enemy, or $<heal>s1 healing to an ally."
// The cast is a dummy; each rank's tooltip names its own damage and heal spell. The core's spell_pal_holy_shock finds
// them by rank number in chains this realm's spell_ranks does not have (it gives rank 1 the spells of rank 2 and
// refuses ranks 2 to 4), so the pairs are written out here.
// After ForeverCore's classic_spell_pal_holy_shock and classic_spell_pal_holy_shock_forever.
class spell_ety_pal_holy_shock : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_holy_shock);

    struct RankSpells
    {
        uint32 Damage;
        uint32 Heal;
    };

    static RankSpells GetRankSpells(uint32 spellId)
    {
        switch (spellId)
        {
            case 1311606: return { 1311604, 1311605 };  // Rank 1 (the talent)
            case 20473:   return { 25912, 25914 };      // Rank 2
            case 20929:   return { 25911, 25913 };      // Rank 3
            case 20930:   return { 25902, 25903 };      // Rank 4
            default:      return { 0, 0 };
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        RankSpells const spells = GetRankSpells(spellInfo->Id);
        return ValidateSpellInfo({ spells.Damage, spells.Heal });
    }

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target)
            return SPELL_FAILED_BAD_TARGETS;

        if (!caster->IsFriendlyTo(target))
        {
            if (!caster->IsValidAttackTarget(target))
                return SPELL_FAILED_BAD_TARGETS;

            if (!caster->isInFront(target))
                return SPELL_FAILED_UNIT_NOT_INFRONT;
        }

        return SPELL_CAST_OK;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        RankSpells const spells = GetRankSpells(GetSpellInfo()->Id);
        caster->CastSpell(target, caster->IsFriendlyTo(target) ? spells.Heal : spells.Damage, true);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_pal_holy_shock::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_pal_holy_shock::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1022, 5599, 10278 - Blessing of Protection
// 5573 - Divine Protection (Rank 2), 1020 - Divine Shield (Rank 2)
// "Applies Forbearance for $25771d. Cannot be cast while Forbearance is active." The second half is the rows' own
// (each excludes a caster or target that has 25771); the first half is done here. Rank 1 of Divine Protection (498)
// and of Divine Shield (642) keep the core's spell_pal_immunities, which the realm binds to those two ids alone.
// After ForeverCore's classic_spell_pal_forbearance.
class spell_ety_pal_forbearance : public SpellScript
{
    PrepareSpellScript(spell_ety_pal_forbearance);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PAL_FORBEARANCE });
    }

    void HandleAfterHit()
    {
        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, SPELL_ETY_PAL_FORBEARANCE, true);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_pal_forbearance::HandleAfterHit);
    }
};

void AddSC_eternity_paladin_spell_scripts()
{
    RegisterSpellScript(spell_ety_pal_judgement);
    RegisterSpellScript(spell_ety_pal_seal_of_fury);
    RegisterSpellScript(spell_ety_pal_judgement_of_fury);
    RegisterSpellScript(spell_ety_pal_judgement_restore);
    RegisterSpellScript(spell_ety_pal_judgement_refresh);
    RegisterSpellScript(spell_ety_pal_vindication);
    RegisterSpellScript(spell_ety_pal_redoubt);
    RegisterSpellScript(spell_ety_pal_reckoning);
    RegisterSpellScript(spell_ety_pal_reckoning_attacks);
    RegisterSpellScript(spell_ety_pal_illumination);
    RegisterSpellScript(spell_ety_pal_righteous_fury_absorb);
    RegisterSpellScript(spell_ety_pal_righteous_fury_mana);
    RegisterSpellScript(spell_ety_pal_seal_of_martyrdom);
    RegisterSpellScript(spell_ety_pal_martyrdom_damage);
    RegisterSpellScript(spell_ety_pal_divine_sacrifice);
    RegisterSpellScript(spell_ety_pal_divine_sacrifice_aura);
    RegisterSpellScript(spell_ety_pal_sacred_shield);
    RegisterSpellScript(spell_ety_pal_horn_of_lordaeron);
    RegisterSpellScript(spell_ety_pal_infusion_of_light);
    RegisterSpellScript(spell_ety_pal_divine_light);
    RegisterSpellScript(spell_ety_pal_lights_vigil);
    RegisterSpellScript(spell_ety_pal_lights_vigil_aura);
    RegisterSpellScript(spell_ety_pal_lights_vigil_heal);
    RegisterSpellScript(spell_ety_pal_holy_shock);
    RegisterSpellScript(spell_ety_pal_forbearance);
}
