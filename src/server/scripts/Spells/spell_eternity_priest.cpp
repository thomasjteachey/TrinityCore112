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
 * Eternity (the realm that runs WoW: Forever's classes): priest spell scripts.
 * Scriptnames in this file are bound in eternityworld only
 * (centurion/eternity/server/eternity_spell_scripts_priest.tsv).
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "Containers.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Spell.h"
#include "Unit.h"
#include "World.h"
#include <cstring>
#include <initializer_list>
#include <list>

enum EternityPriestSpells
{
    SPELL_ETY_PRI_WEAKENED_SOUL                 = 6788,
    SPELL_ETY_PRI_INSPIRATION_ARMOR             = 14893,
    SPELL_ETY_PRI_SPIRIT_TAP_BUFF               = 15271,
    SPELL_ETY_PRI_VAMPIRIC_EMBRACE              = 15286,
    SPELL_ETY_PRI_VAMPIRIC_EMBRACE_HEAL         = 15290,
    SPELL_ETY_PRI_BLESSED_RECOVERY_HEAL         = 27813,
    SPELL_ETY_PRI_SHADOW_WORD_DEATH_BACKLASH    = 32409,
    SPELL_ETY_PRI_VAMPIRIC_TOUCH_MANA           = 34919,
    SPELL_ETY_PRI_PRAYER_OF_MENDING_HEAL        = 401863,
    SPELL_ETY_PRI_PRAYER_OF_MENDING_AURA        = 401877,
    SPELL_ETY_PRI_PRAYER_OF_MENDING_JUMP        = 401880,
    SPELL_ETY_PRI_DIVINE_AEGIS_ABSORB           = 431624,
    SPELL_ETY_PRI_MIND_SPIKE                    = 431655,
    SPELL_ETY_PRI_SILENCE_INTERRUPT             = 1241057,
    SPELL_ETY_PRI_DARK_INSPIRATION_BUFF         = 1326168
};

enum EternityPriestFamilyFlags
{
    // SpellFamilyFlags[0]
    ETY_PRI_FLAG0_FLASH_HEAL            = 0x00000800,
    ETY_PRI_FLAG0_SHADOW_WORD_PAIN      = 0x00008000,
    ETY_PRI_FLAG0_HOLY_FIRE             = 0x00100000
};

namespace
{
    // Talent ranks. The realm's rank chains are not relied on.
    std::initializer_list<uint32> const SpiritTapRanks         = { 15270, 15335, 15336, 15337, 15338 };
    std::initializer_list<uint32> const RenewedHopeRanks       = { 425280, 1400127, 1400128, 1400129, 1400130 };
    std::initializer_list<uint32> const ImprovedMindFlayRanks  = { 1225139, 1400122 };
    std::initializer_list<uint32> const DevouringContagionRanks = { 1309950, 1400117 };
    std::initializer_list<uint32> const PowerInLightRanks      = { 1309969, 1400193, 1400194, 1400195, 1400196 };
    std::initializer_list<uint32> const EarlyDemiseRanks       = { 1310076, 1400197 };
    std::initializer_list<uint32> const DarkInspirationRanks   = { 1326159, 1400118, 1400119, 1400120, 1400121 };

    AuraEffect const* GetTalentEffect(Unit const* unit, std::initializer_list<uint32> const& ranks, SpellEffIndex effIndex)
    {
        for (uint32 spellId : ranks)
            if (AuraEffect const* aurEff = unit->GetAuraEffect(spellId, effIndex))
                return aurEff;

        return nullptr;
    }

    // Several talents carry their tooltip chance in an effect value while the
    // row's own proc chance is 100. The proc system has already rolled the
    // row's chance when a script is asked; this rolls what is left of it.
    bool RollTooltipChance(AuraEffect const* aurEff, float chance)
    {
        float rowChance = 100.0f;
        if (SpellProcEntry const* procEntry = sSpellMgr->GetSpellProcEntry(aurEff->GetId()))
            if (procEntry->Chance > 0.0f && procEntry->Chance < 100.0f)
                rowChance = procEntry->Chance;

        if (rowChance <= chance)
            return true;

        return roll_chance_f(chance * 100.0f / rowChance);
    }

    // Raises a cast's critical strike chance against its target. The core has
    // no per-target crit hook for spell scripts; the cast's own crit chance
    // value is what the launch reads in place of the caster's.
    void AddCritChance(Spell* spell, Unit* caster, float bonus)
    {
        SpellInfo const* spellInfo = spell->GetSpellInfo();
        float const chance = caster->SpellCritChanceDone(spellInfo, spellInfo->GetSchoolMask(), BASE_ATTACK) + bonus;
        if (chance > 0.0f)
            spell->SetSpellValue(SPELLVALUE_CRIT_CHANCE, int32(chance * 100.0f));
    }

    void CastDarkInspiration(Unit* caster)
    {
        if (AuraEffect const* talent = GetTalentEffect(caster, DarkInspirationRanks, EFFECT_0))
        {
            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.AddSpellBP0(talent->GetAmount());
            caster->CastSpell(caster, SPELL_ETY_PRI_DARK_INSPIRATION_BUFF, args);
        }
    }
}

// 14892, 15362, 15363 - Inspiration
// "Your non-periodic critical heals increase your target's Armor by $m1% for
// $14893d."
class spell_ety_pri_inspiration : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_inspiration);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_INSPIRATION_ARMOR });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        return healInfo && healInfo->GetHeal() && eventInfo.GetActionTarget() && (eventInfo.GetHitMask() & PROC_HIT_CRITICAL);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_PRI_INSPIRATION_ARMOR, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_inspiration::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_inspiration::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 15270, 15335, 15336, 15337, 15338 - Spirit Tap
// "Gives you a $m1% chance to increase your Spirit ... after killing a
// non-trivial target or when an enemy afflicted by your Vampiric Embrace dies."
// The second half is in spell_ety_pri_vampiric_embrace: a kill of a target that
// carries the priest's Vampiric Embrace is left to it, so one death is one roll.
class spell_ety_pri_spirit_tap : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_spirit_tap);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (Unit const* victim = eventInfo.GetActionTarget())
            if (victim->HasAura(SPELL_ETY_PRI_VAMPIRIC_EMBRACE, GetTarget()->GetGUID()))
                return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_pri_spirit_tap::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 15286 - Vampiric Embrace
// "Afflicts your target with Shadow energy that causes all party members to be
// healed for $s1% of any Shadow spell damage you deal for $d. You receive $s2%
// increased healing on yourself from this effect."
// 15290 heals the party (the priest with it) by its first effect and the priest
// alone by its second. Takes the place of the stock spell_pri_vampiric_embrace,
// which heals for anyone's damage of any school and gives mana.
class spell_ety_pri_vampiric_embrace : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_vampiric_embrace);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY)
            && ValidateSpellInfo({ SPELL_ETY_PRI_VAMPIRIC_EMBRACE_HEAL, SPELL_ETY_PRI_SPIRIT_TAP_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage() || !damageInfo->GetSpellInfo())
            return false;

        if (!(damageInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_SHADOW))
            return false;

        return eventInfo.GetActor() && eventInfo.GetActor()->GetGUID() == GetCasterGUID();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = eventInfo.GetActor();
        AuraEffect const* selfBonus = GetEffect(EFFECT_1);
        int32 const partyHeal = CalculatePct(int32(eventInfo.GetDamageInfo()->GetDamage()), aurEff->GetAmount());
        int32 const selfHeal = selfBonus ? CalculatePct(partyHeal, selfBonus->GetAmount()) : 0;
        if (partyHeal <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(partyHeal);
        args.AddSpellMod(SPELLVALUE_BASE_POINT1, selfHeal);
        caster->CastSpell(caster, SPELL_ETY_PRI_VAMPIRIC_EMBRACE_HEAL, args);
    }

    // Spirit Tap: "...or when an enemy afflicted by your Vampiric Embrace dies."
    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_DEATH)
            return;

        Player* priest = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!priest || !priest->IsAlive() || !priest->isHonorOrXPTarget(GetTarget()))
            return;

        AuraEffect const* talent = GetTalentEffect(priest, SpiritTapRanks, EFFECT_0);
        if (talent && roll_chance_i(talent->GetAmount()))
            priest->CastSpell(priest, SPELL_ETY_PRI_SPIRIT_TAP_BUFF, true);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_vampiric_embrace::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_vampiric_embrace::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_pri_vampiric_embrace::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 15487 - Silence
// "Silences the target, preventing them from casting spells for $d and
// interrupting their spellcasts for $1241057d." The interrupt goes first: the
// silence itself would stop the cast and leave nothing to lock out.
class spell_ety_pri_silence : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_silence);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_SILENCE_INTERRUPT });
    }

    void HandleBeforeHit(SpellMissInfo missInfo)
    {
        if (missInfo != SPELL_MISS_NONE)
            return;

        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, SPELL_ETY_PRI_SILENCE_INTERRUPT, true);
    }

    void Register() override
    {
        BeforeHit += BeforeSpellHitFn(spell_ety_pri_silence::HandleBeforeHit);
    }
};

// 27811, 27815, 27816 - Blessed Recovery
// "After being struck by a melee or ranged critical hit, or suffering more
// than $m2% of your maximum Health from a single attack, heal $s1% of the
// damage taken over $27813d. Refreshing this effect carries over any
// remaining healing."
class spell_ety_pri_blessed_recovery : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_blessed_recovery);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_BLESSED_RECOVERY_HEAL });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
            return true;

        AuraEffect const* threshold = GetEffect(EFFECT_1);
        return threshold && damageInfo->GetDamage() > GetTarget()->CountPctFromMaxHealth(threshold->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        SpellInfo const* healInfo = sSpellMgr->AssertSpellInfo(SPELL_ETY_PRI_BLESSED_RECOVERY_HEAL);
        int32 const ticks = int32(healInfo->GetMaxTicks());
        if (ticks <= 0)
            return;

        int32 total = CalculatePct(int32(eventInfo.GetDamageInfo()->GetDamage()), aurEff->GetAmount());
        if (AuraEffect const* running = target->GetAuraEffect(SPELL_ETY_PRI_BLESSED_RECOVERY_HEAL, EFFECT_0))
            total += running->GetAmount() * int32(running->GetRemainingTicks());

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(std::max(total / ticks, 1));
        target->CastSpell(target, SPELL_ETY_PRI_BLESSED_RECOVERY_HEAL, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_blessed_recovery::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_blessed_recovery::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 27813 - Blessed Recovery (the heal over time)
// The row is a periodic dummy; its amount is the heal of one tick.
class spell_ety_pri_blessed_recovery_heal : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_blessed_recovery_heal);

    void HandleTick(AuraEffect const* aurEff)
    {
        Unit* target = GetTarget();
        if (!target->IsAlive() || aurEff->GetAmount() <= 0)
            return;

        HealInfo healInfo(target, target, uint32(aurEff->GetAmount()), GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        target->HealBySpell(healInfo);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_pri_blessed_recovery_heal::HandleTick, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// 28376 - Shadowguard (what the buff's proc casts)
// Deals the damage of the Shadowguard rank that cast it.
class spell_ety_pri_shadowguard_proc : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_shadowguard_proc);

    static uint32 GetDamageSpell(uint32 buffId)
    {
        switch (buffId)
        {
            case 18137: return 28377;
            case 19308: return 28378;
            case 19309: return 28379;
            case 19310: return 28380;
            case 19311: return 28381;
            case 19312: return 28382;
            default:    return 0;
        }
    }

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ 28377, 28378, 28379, 28380, 28381, 28382 });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        SpellInfo const* buff = GetTriggeringSpell();
        Unit* target = GetHitUnit();
        if (!buff || !target)
            return;

        if (uint32 const damageSpell = GetDamageSpell(buff->Id))
            GetCaster()->CastSpell(target, damageSpell, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pri_shadowguard_proc::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 28598 - Touch of Weakness (what the buff's proc casts)
// Casts the debuff of the Touch of Weakness rank that cast it.
class spell_ety_pri_touch_of_weakness_proc : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_touch_of_weakness_proc);

    static uint32 GetDebuffSpell(uint32 buffId)
    {
        switch (buffId)
        {
            case 2652:  return 2943;
            case 19261: return 19249;
            case 19262: return 19251;
            case 19264: return 19252;
            case 19265: return 19253;
            case 19266: return 19254;
            default:    return 0;
        }
    }

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ 2943, 19249, 19251, 19252, 19253, 19254 });
    }

    void HandleDummy(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);

        SpellInfo const* buff = GetTriggeringSpell();
        Unit* target = GetHitUnit();
        if (!buff || !target)
            return;

        if (uint32 const debuffSpell = GetDebuffSpell(buff->Id))
            GetCaster()->CastSpell(target, debuffSpell, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pri_touch_of_weakness_proc::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 401859, 1240826, 1240827 - Prayer of Mending
// "Places a spell on the target that heals them for $m1 (+ spell power) the
// next time they take damage or receive non-periodic healing. When the heal
// occurs, Prayer of Mending jumps to a party or raid member within $401880a1
// yds. Jumps up to $s2 times and lasts $401877d after each jump."
// The placed spell is 401877: its amount is the heal, its stacks the jumps.
class spell_ety_pri_prayer_of_mending : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_prayer_of_mending);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_PRAYER_OF_MENDING_AURA });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        int32 const jumps = GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(caster);

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(GetEffectValue());
        if (jumps > 1)
            args.AddSpellMod(SPELLVALUE_AURA_STACK, jumps);
        caster->CastSpell(target, SPELL_ETY_PRI_PRAYER_OF_MENDING_AURA, args);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_pri_prayer_of_mending::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 401877 - Prayer of Mending (the placed spell)
class spell_ety_pri_prayer_of_mending_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_prayer_of_mending_aura);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_PRAYER_OF_MENDING_HEAL, SPELL_ETY_PRI_PRAYER_OF_MENDING_JUMP });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (DamageInfo const* damageInfo = eventInfo.GetDamageInfo())
            if (damageInfo->GetDamage())
                return true;

        // non-periodic healing, other than its own heal
        if (HealInfo const* healInfo = eventInfo.GetHealInfo())
        {
            if (!healInfo->GetHeal() || (eventInfo.GetTypeMask() & PROC_FLAG_TAKEN_PERIODIC))
                return false;

            SpellInfo const* spellInfo = healInfo->GetSpellInfo();
            return spellInfo && spellInfo->Id != SPELL_ETY_PRI_PRAYER_OF_MENDING_HEAL;
        }

        return false;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        ObjectGuid const casterGuid = GetCasterGUID();
        int32 const stacks = std::max<int32>(GetStackAmount(), 1);
        int32 const heal = aurEff->GetAmount() / stacks;   // an aura's amount is its value times its stacks

        if (stacks > 1)
        {
            float const radius = sSpellMgr->AssertSpellInfo(SPELL_ETY_PRI_PRAYER_OF_MENDING_JUMP)->GetEffect(EFFECT_0).CalcRadius();
            if (Unit* next = target->GetNextRandomRaidMemberOrPet(radius))
            {
                CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                args.SetOriginalCaster(casterGuid);
                args.AddSpellBP0(heal);
                if (stacks > 2)
                    args.AddSpellMod(SPELLVALUE_AURA_STACK, stacks - 1);
                target->CastSpell(next, GetId(), args);
            }
        }

        CastSpellExtraArgs healArgs(TRIGGERED_FULL_MASK);
        healArgs.SetOriginalCaster(casterGuid);
        healArgs.AddSpellBP0(heal);
        target->CastSpell(target, SPELL_ETY_PRI_PRAYER_OF_MENDING_HEAL, healArgs);

        Remove();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_prayer_of_mending_aura::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_prayer_of_mending_aura::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 401955, 1309595, 1309633, 1309635, 1309636 - Shadow Word: Death
// 401955: "If the target is not killed by Shadow Word: Death, the caster
// takes damage equal to $m2% of the damage attempted against the target."
// Ranks: "...you take backlash damage equal to $s3% of your maximum health."
// Early Demise: "Increases Shadow Word: Death's critical strike chance on
// targets at or below $s2% health by $s1%."
class spell_ety_pri_shadow_word_death : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_shadow_word_death);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_SHADOW_WORD_DEATH_BACKLASH });
    }

    void HandleOnCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target)
            return;

        AuraEffect const* critBonus = GetTalentEffect(caster, EarlyDemiseRanks, EFFECT_0);
        AuraEffect const* threshold = GetTalentEffect(caster, EarlyDemiseRanks, EFFECT_1);
        if (critBonus && threshold && target->GetHealthPct() <= float(threshold->GetAmount()))
            AddCritChance(GetSpell(), caster, float(critBonus->GetAmount()));
    }

    void HandleOnHit()
    {
        _damage = GetHitDamage();
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || !target->IsAlive() || !caster->IsAlive())
            return;

        SpellInfo const* spellInfo = GetSpellInfo();
        int32 backlash = 0;
        if (spellInfo->GetEffect(EFFECT_2).IsEffect(SPELL_EFFECT_DUMMY))
            backlash = int32(caster->CountPctFromMaxHealth(spellInfo->GetEffect(EFFECT_2).CalcValue(caster)));
        else if (spellInfo->GetEffect(EFFECT_1).IsEffect(SPELL_EFFECT_DUMMY))
            backlash = CalculatePct(_damage, spellInfo->GetEffect(EFFECT_1).CalcValue(caster));

        if (backlash <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(backlash);
        caster->CastSpell(caster, SPELL_ETY_PRI_SHADOW_WORD_DEATH_BACKLASH, args);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_pri_shadow_word_death::HandleOnCast);
        OnHit += SpellHitFn(spell_ety_pri_shadow_word_death::HandleOnHit);
        AfterHit += SpellHitFn(spell_ety_pri_shadow_word_death::HandleAfterHit);
    }

    int32 _damage = 0;
};

// 402668 - Vampiric Touch
// "Applies your Vampiric Embrace talent to your target ... and causes all
// party members to gain mana equal to $s1% of any Shadow spell damage you
// deal to the target."
class spell_ety_pri_vampiric_touch : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_vampiric_touch);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_VAMPIRIC_EMBRACE, SPELL_ETY_PRI_VAMPIRIC_TOUCH_MANA });
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        Player const* player = caster->ToPlayer();
        if (player && player->HasSpell(SPELL_ETY_PRI_VAMPIRIC_EMBRACE))
            caster->CastSpell(GetTarget(), SPELL_ETY_PRI_VAMPIRIC_EMBRACE, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage() || !damageInfo->GetSpellInfo())
            return false;

        if (!(damageInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_SHADOW))
            return false;

        return eventInfo.GetActor() && eventInfo.GetActor()->GetGUID() == GetCasterGUID();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = eventInfo.GetActor();
        int32 const mana = CalculatePct(int32(eventInfo.GetDamageInfo()->GetDamage()), aurEff->GetAmount());
        if (mana <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(mana);
        caster->CastSpell(caster, SPELL_ETY_PRI_VAMPIRIC_TOUCH_MANA, args);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_pri_vampiric_touch::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_vampiric_touch::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_vampiric_touch::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Flash Heal, Lesser Heal, Heal, Greater Heal and Penance's heal - Renewed Hope
// "Your heals from Flash Heal, Lesser Heal, Heal, Greater Heal, and Penance
// gain $m1% increased critical strike chance when cast on targets with
// Weakened Soul, and reduce the remaining duration of Weakened Soul on their
// target by ${$m2/-1000} sec."
class spell_ety_pri_heal : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_heal);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_WEAKENED_SOUL });
    }

    // Penance's heal is aimed at whoever the priest is channelling on.
    Unit* GetHealTarget() const
    {
        Unit* caster = GetCaster();
        if (GetSpellInfo()->GetEffect(EFFECT_0).TargetA.GetTarget() == TARGET_UNIT_CHANNEL_TARGET)
            return ObjectAccessor::GetUnit(*caster, caster->GetChannelObjectGuid());

        return GetExplTargetUnit();
    }

    void HandleOnCast()
    {
        Unit* caster = GetCaster();
        AuraEffect const* critBonus = GetTalentEffect(caster, RenewedHopeRanks, EFFECT_0);
        if (!critBonus)
            return;

        Unit* target = GetHealTarget();
        if (target && target->HasAura(SPELL_ETY_PRI_WEAKENED_SOUL))
            AddCritChance(GetSpell(), caster, float(critBonus->GetAmount()));
    }

    void HandleAfterHit()
    {
        Unit* target = GetHitUnit();
        AuraEffect const* reduction = GetTalentEffect(GetCaster(), RenewedHopeRanks, EFFECT_1);
        if (!target || !reduction)
            return;

        if (Aura* weakenedSoul = target->GetAura(SPELL_ETY_PRI_WEAKENED_SOUL))
        {
            // the talent's value is negative milliseconds
            int32 const duration = weakenedSoul->GetDuration() + reduction->GetAmount();
            if (duration > 0)
                weakenedSoul->SetDuration(duration);
            else
                weakenedSoul->Remove();
        }
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_pri_heal::HandleOnCast);
        AfterHit += SpellHitFn(spell_ety_pri_heal::HandleAfterHit);
    }
};

// 1328569 - Holy Binding
// "Each time you heal a target other than yourself with Flash Heal, you are
// healed for $s1% as much. This healing generates no threat."
class spell_ety_pri_holy_binding : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_holy_binding);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        if (!healInfo || !healInfo->GetHeal() || eventInfo.GetActionTarget() == GetTarget())
            return false;

        SpellInfo const* spellInfo = healInfo->GetSpellInfo();
        return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_PRIEST && (spellInfo->SpellFamilyFlags[0] & ETY_PRI_FLAG0_FLASH_HEAL);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        uint32 const heal = CalculatePct(eventInfo.GetHealInfo()->GetHeal(), aurEff->GetAmount());
        if (!heal || !target->IsAlive())
            return;

        HealInfo healInfo(target, target, heal, GetSpellInfo(), eventInfo.GetHealInfo()->GetSchoolMask());
        target->HealBySpell(healInfo);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_holy_binding::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_holy_binding::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 431622, 1400131, 1400132 - Divine Aegis
// "Your non-periodic critical heals create a protective shield on the target,
// absorbing $s1% of the amount healed. Shields up to ${$m2*$pl} damage and
// lasts $431624d."
class spell_ety_pri_divine_aegis : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_divine_aegis);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_DIVINE_AEGIS_ABSORB });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        return healInfo && healInfo->GetHeal() && eventInfo.GetActionTarget() && (eventInfo.GetHitMask() & PROC_HIT_CRITICAL);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = GetTarget();
        Unit* target = eventInfo.GetActionTarget();
        int32 absorb = CalculatePct(int32(eventInfo.GetHealInfo()->GetHeal()), aurEff->GetAmount());

        // A new shield adds to the one that is up.
        if (AuraEffect const* aegis = target->GetAuraEffect(SPELL_ETY_PRI_DIVINE_AEGIS_ABSORB, EFFECT_0, caster->GetGUID()))
            absorb += aegis->GetAmount();

        if (AuraEffect const* cap = GetEffect(EFFECT_1))
            absorb = std::min(absorb, cap->GetAmount() * int32(caster->GetLevel()));

        if (absorb <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(absorb);
        caster->CastSpell(target, SPELL_ETY_PRI_DIVINE_AEGIS_ABSORB, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_divine_aegis::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_divine_aegis::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Mind Blast (all ranks)
// Mind Spike: "increases the critical strike chance of your next Mind Blast
// on the target by $s2%, stacking up to $u times."
// Dark Inspiration: "Your Mind Blast and fully channeled Mind Flay causes
// Dark Inspiration, increasing yours and your party's Spirit by $m1%."
class spell_ety_pri_mind_blast : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_mind_blast);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_MIND_SPIKE, SPELL_ETY_PRI_DARK_INSPIRATION_BUFF });
    }

    void HandleOnCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target)
            return;

        // the aura's amount already counts its stacks
        if (AuraEffect const* mindSpike = target->GetAuraEffect(SPELL_ETY_PRI_MIND_SPIKE, EFFECT_1, caster->GetGUID()))
        {
            AddCritChance(GetSpell(), caster, float(mindSpike->GetAmount()));
            _mindSpikeTarget = target->GetGUID();
        }
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!_mindSpikeTarget.IsEmpty())
            if (Unit* target = ObjectAccessor::GetUnit(*caster, _mindSpikeTarget))
                target->RemoveAurasDueToSpell(SPELL_ETY_PRI_MIND_SPIKE, caster->GetGUID());

        CastDarkInspiration(caster);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_pri_mind_blast::HandleOnCast);
        AfterCast += SpellCastFn(spell_ety_pri_mind_blast::HandleAfterCast);
    }

    ObjectGuid _mindSpikeTarget;
};

// Mind Flay (all ranks)
// Improved Mind Flay: "Each instance of damage of Mind Flay deals $s1% more
// damage than its previous instance of damage."
// Dark Inspiration: "...fully channeled Mind Flay causes Dark Inspiration."
class spell_ety_pri_mind_flay : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_mind_flay);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_DARK_INSPIRATION_BUFF });
    }

    // The amount already holds the caster's bonuses (AuraEffect::CalculateAmount),
    // so the whole tick grows with it.
    void HandleUpdatePeriodic(AuraEffect* aurEff)
    {
        if (aurEff->GetTickNumber() <= 1)
            return;

        Unit* caster = GetCaster();
        if (!caster)
            return;

        AuraEffect const* talent = GetTalentEffect(caster, ImprovedMindFlayRanks, EFFECT_0);
        int32 const amount = aurEff->GetAmount();
        if (!talent || amount <= 0)
            return;

        aurEff->SetAmount(int32(float(amount) * (100.0f + float(talent->GetAmount())) / 100.0f + 0.5f));
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        if (Unit* caster = GetCaster())
            CastDarkInspiration(caster);
    }

    void Register() override
    {
        OnEffectUpdatePeriodic += AuraEffectUpdatePeriodicFn(spell_ety_pri_mind_flay::HandleUpdatePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_pri_mind_flay::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE, AURA_EFFECT_HANDLE_REAL);
    }
};

// Devouring Plague (all ranks) - Devouring Contagion
// "Targets that die while Devouring Plague is active spreads it, jumping to
// $s3 nearby enemies within $s2 yds for the remaining duration."
class spell_ety_pri_devouring_plague : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_devouring_plague);

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_DEATH)
            return;

        Unit* caster = GetCaster();
        Unit* target = GetTarget();
        if (!caster || !caster->IsAlive() || GetDuration() <= 0)
            return;

        AuraEffect const* range = GetTalentEffect(caster, DevouringContagionRanks, EFFECT_1);
        AuraEffect const* count = GetTalentEffect(caster, DevouringContagionRanks, EFFECT_2);
        if (!range || !count || range->GetAmount() <= 0 || count->GetAmount() <= 0)
            return;

        std::list<Unit*> targets;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(target, caster, float(range->GetAmount()));
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(target, targets, check);
        Cell::VisitAllObjects(target, searcher, float(range->GetAmount()));

        uint32 const spellId = GetId();
        ObjectGuid const casterGuid = caster->GetGUID();
        targets.remove_if([=](Unit* unit)
        {
            return unit == target || !unit->IsAlive() || !caster->IsValidAttackTarget(unit) || unit->HasAura(spellId, casterGuid);
        });
        Trinity::Containers::RandomResize(targets, uint32(count->GetAmount()));

        for (Unit* unit : targets)
        {
            if (Aura* spread = caster->AddAura(spellId, unit))
            {
                spread->SetMaxDuration(GetMaxDuration());
                spread->SetDuration(GetDuration());
            }
        }
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_pri_devouring_plague::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_LEECH, AURA_EFFECT_HANDLE_REAL);
    }
};

// Smite (all ranks) and Penance's damage - Power in Light
// "Your Smite and Penance spells deal $m1% increased damage to targets
// afflicted with your Holy Fire or Shadow Word: Pain."
class spell_ety_pri_power_in_light : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_power_in_light);

    void HandleOnHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || GetHitDamage() <= 0)
            return;

        AuraEffect const* talent = GetTalentEffect(caster, PowerInLightRanks, EFFECT_0);
        if (!talent)
            return;

        if (!target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_PRIEST, ETY_PRI_FLAG0_HOLY_FIRE | ETY_PRI_FLAG0_SHADOW_WORD_PAIN, 0, 0, caster->GetGUID()))
            return;

        SetHitDamage(GetHitDamage() + CalculatePct(GetHitDamage(), talent->GetAmount()));
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_pri_power_in_light::HandleOnHit);
    }
};

// 1277324, 1277325, 1277326, 1277327, 1277328 - Dark Sacrifice
// "Cannibalize $o1 of your own Health over $d to gain ${1600+$SPI} Mana."
// The rows' mana is the same number as the health; Spirit is spread over the
// ticks on top of it. The health cost does not kill.
class spell_ety_pri_dark_sacrifice : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_dark_sacrifice);

    void HandleTick(AuraEffect const* aurEff)
    {
        Unit* target = GetTarget();
        if (!target->IsAlive() || aurEff->GetAmount() <= 0 || target->GetHealth() <= 1)
            return;

        uint32 const damage = std::min<uint32>(uint32(aurEff->GetAmount()), target->GetHealth() - 1);
        Unit::DealDamage(target, target, damage, nullptr, SELF_DAMAGE, GetSpellInfo()->GetSchoolMask(), GetSpellInfo(), false);
    }

    void CalculateMana(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        Unit* caster = GetCaster();
        uint32 const ticks = GetSpellInfo()->GetMaxTicks();
        if (!caster || !ticks)
            return;

        amount += int32(caster->GetStat(STAT_SPIRIT) / float(ticks));
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_pri_dark_sacrifice::HandleTick, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_pri_dark_sacrifice::CalculateMana, EFFECT_1, SPELL_AURA_PERIODIC_ENERGIZE);
    }
};

// 1277370, 1277371, 1277372, 1277374, 1277376, 1277377, 1277378 - Divine Grace
// "Instantly heals a friendly target below $s2% Health for $s1 and removes
// Weakened Soul from that target. Cannot be cast on self."
class spell_ety_pri_divine_grace : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_divine_grace);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_WEAKENED_SOUL });
    }

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target || target == caster)
            return SPELL_FAILED_BAD_TARGETS;

        if (target->GetHealthPct() >= float(GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(caster)))
            return SPELL_FAILED_TARGET_AURASTATE;

        return SPELL_CAST_OK;
    }

    void HandleScript(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            target->RemoveAurasDueToSpell(SPELL_ETY_PRI_WEAKENED_SOUL);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_pri_divine_grace::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_pri_divine_grace::HandleScript, EFFECT_1, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// 1277462, 1277634, 1277638, 1277639, 1277640 - Contingency Plan
// "The next time this ally takes damage dropping their Health below $s1%,
// they will gain a shield absorbing $1277466s2 damage and begin healing for
// $1277460o2 Health over $1277460d."
class spell_ety_pri_contingency_plan : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_contingency_plan);

    struct RankSpells
    {
        uint32 Ward;
        uint32 Shield;
        uint32 Heal;
    };

    static RankSpells const* GetRankSpells(uint32 wardId)
    {
        static RankSpells const ranks[] =
        {
            { 1277462, 1277463, 1277456 },
            { 1277634, 1277464, 1277457 },
            { 1277638, 1277465, 1277458 },
            { 1277639, 1277467, 1277459 },
            { 1277640, 1277466, 1277460 }
        };

        for (RankSpells const& rank : ranks)
            if (rank.Ward == wardId)
                return &rank;

        return nullptr;
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        RankSpells const* rank = GetRankSpells(spellInfo->Id);
        return rank && ValidateSpellInfo({ rank->Shield, rank->Heal });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        AuraEffect const* threshold = GetEffect(EFFECT_0);
        Unit const* target = GetTarget();
        return threshold && target->IsAlive() && target->HealthBelowPct(threshold->GetAmount());
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        RankSpells const* rank = GetRankSpells(GetId());
        if (!rank)
            return;

        Unit* target = GetTarget();
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.SetOriginalCaster(GetCasterGUID());
        target->CastSpell(target, rank->Shield, args);
        target->CastSpell(target, rank->Heal, args);

        Remove();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_contingency_plan::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_contingency_plan::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1317006, 1400137 - Litany of Light
// "When you cast a healing spell, gain Mana equal to $m1% of the base cost of
// the spell if your previous heal was a different spell."
// Read at the cast (eternity_spell_proc_priest.tsv), like ForeverCore's
// classic_spell_pri_litany_of_light: its own casts only, Prayer of Mending and
// a Penance cast on an ally count, ranks of one spell are one spell.
class spell_ety_pri_litany_of_light : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_litany_of_light);

    static bool IsHealingSpell(Spell const* spell)
    {
        SpellInfo const* spellInfo = spell->GetSpellInfo();
        if (spellInfo->HasEffect(SPELL_EFFECT_HEAL) || spellInfo->HasEffect(SPELL_EFFECT_HEAL_MAX_HEALTH)
            || spellInfo->HasEffect(SPELL_EFFECT_HEAL_PCT) || spellInfo->HasAura(SPELL_AURA_PERIODIC_HEAL))
            return true;

        switch (spellInfo->Id)
        {
            case 401859:    // Prayer of Mending
            case 1240826:
            case 1240827:
                return true;
            case 402174:    // Penance, a heal on an ally
            case 1240720:
            case 1240721:
            case 1316995:
            {
                Unit const* target = spell->m_targets.GetUnitTarget();
                return target && spell->GetCaster()->IsFriendlyTo(target);
            }
            default:
                return false;
        }
    }

    static bool IsSameSpell(SpellInfo const* left, SpellInfo const* right)
    {
        if (left == right || left->IsRankOf(right))
            return true;

        // ranks whose chain is not in the realm's data still share their name
        LocaleConstant const locale = sWorld->GetDefaultDbcLocale();
        char const* leftName = left->SpellName[locale];
        char const* rightName = right->SpellName[locale];
        return leftName && rightName && *leftName && !std::strcmp(leftName, rightName);
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Spell const* spell = eventInfo.GetProcSpell();
        return spell && !spell->IsTriggered() && IsHealingSpell(spell);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        SpellInfo const* previous = _previousHeal ? sSpellMgr->GetSpellInfo(_previousHeal) : nullptr;
        _previousHeal = spellInfo->Id;
        if (!previous || IsSameSpell(previous, spellInfo))
            return;

        Unit* target = GetTarget();
        int32 const baseCost = int32(spellInfo->ManaCost) + int32(CalculatePct(target->GetCreateMana(), spellInfo->ManaCostPercentage));
        int32 const mana = CalculatePct(baseCost, aurEff->GetAmount());
        if (mana > 0)
            target->EnergizeBySpell(target, GetSpellInfo(), mana, POWER_MANA);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_pri_litany_of_light::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_pri_litany_of_light::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }

    uint32 _previousHeal = 0;
};

// 17, 592, 600, 3747, 6065, 6066, 10898, 10899, 10900, 10901 - Power Word: Shield
// "Once shielded, the target cannot be shielded again for $6788d."
// Forever's row does not name Weakened Soul, so the core's script, which reads
// it from the row, does not attach.
class spell_ety_pri_power_word_shield : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_power_word_shield);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_PRI_WEAKENED_SOUL });
    }

    SpellCastResult CheckCast()
    {
        Unit* target = GetExplTargetUnit();
        if (!target)
            target = GetCaster();

        return target->HasAura(SPELL_ETY_PRI_WEAKENED_SOUL) ? SPELL_FAILED_TARGET_AURASTATE : SPELL_CAST_OK;
    }

    void WeakenSoul()
    {
        if (Unit* target = GetHitUnit())
            GetCaster()->CastSpell(target, SPELL_ETY_PRI_WEAKENED_SOUL, true);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_pri_power_word_shield::CheckCast);
        AfterHit += SpellHitFn(spell_ety_pri_power_word_shield::WeakenSoul);
    }
};

class spell_ety_pri_power_word_shield_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_pri_power_word_shield_aura);

    // The core gives absorbs no healing power by itself; the share is the row's.
    void CalculateAmount(AuraEffect const* aurEff, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        Unit* caster = GetCaster();
        if (!caster)
            return;

        float bonus = GetSpellInfo()->GetEffect(EFFECT_0).BonusMultiplier * caster->SpellBaseHealingBonusDone(GetSpellInfo()->GetSchoolMask());
        bonus = caster->ApplyEffectModifiers(GetSpellInfo(), aurEff->GetEffIndex(), bonus);
        bonus *= caster->CalculateSpellpowerCoefficientLevelPenalty(GetSpellInfo());
        amount += int32(bonus);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_pri_power_word_shield_aura::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
    }
};

// 402174, 1240720, 1240721, 1316995 - Penance
// "Launches a volley of holy light at the target, causing $402284s1 Holy damage
// to an enemy, or $402289s1 healing to an ally, instantly and every $402261t2
// sec for $402261d."
class spell_ety_pri_penance : public SpellScript
{
    PrepareSpellScript(spell_ety_pri_penance);

    struct Volley
    {
        uint32 Penance;
        uint32 Damage;
        uint32 Heal;
    };

    static Volley const* GetVolley(uint32 spellId)
    {
        static constexpr Volley Volleys[] =
        {
            {  402174,  402261,  402277 },
            { 1240720, 1240734, 1240732 },
            { 1240721, 1240736, 1240733 },
            { 1316995, 1316994, 1316992 }
        };

        for (Volley const& volley : Volleys)
            if (volley.Penance == spellId)
                return &volley;

        return nullptr;
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        Volley const* volley = GetVolley(spellInfo->Id);
        return volley && ValidateSpellInfo({ volley->Damage, volley->Heal });
    }

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (Unit* target = GetExplTargetUnit())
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
        Volley const* volley = GetVolley(GetSpellInfo()->Id);
        if (!target || !volley || !target->IsAlive())
            return;

        caster->CastSpell(target, caster->IsFriendlyTo(target) ? volley->Heal : volley->Damage, TRIGGERED_DISALLOW_PROC_EVENTS);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_pri_penance::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_pri_penance::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_eternity_priest_spell_scripts()
{
    RegisterSpellScript(spell_ety_pri_inspiration);
    RegisterSpellScript(spell_ety_pri_spirit_tap);
    RegisterSpellScript(spell_ety_pri_vampiric_embrace);
    RegisterSpellScript(spell_ety_pri_silence);
    RegisterSpellScript(spell_ety_pri_blessed_recovery);
    RegisterSpellScript(spell_ety_pri_blessed_recovery_heal);
    RegisterSpellScript(spell_ety_pri_shadowguard_proc);
    RegisterSpellScript(spell_ety_pri_touch_of_weakness_proc);
    RegisterSpellScript(spell_ety_pri_prayer_of_mending);
    RegisterSpellScript(spell_ety_pri_prayer_of_mending_aura);
    RegisterSpellScript(spell_ety_pri_shadow_word_death);
    RegisterSpellScript(spell_ety_pri_vampiric_touch);
    RegisterSpellScript(spell_ety_pri_heal);
    RegisterSpellScript(spell_ety_pri_holy_binding);
    RegisterSpellScript(spell_ety_pri_divine_aegis);
    RegisterSpellScript(spell_ety_pri_mind_blast);
    RegisterSpellScript(spell_ety_pri_mind_flay);
    RegisterSpellScript(spell_ety_pri_devouring_plague);
    RegisterSpellScript(spell_ety_pri_power_in_light);
    RegisterSpellScript(spell_ety_pri_dark_sacrifice);
    RegisterSpellScript(spell_ety_pri_divine_grace);
    RegisterSpellScript(spell_ety_pri_contingency_plan);
    RegisterSpellScript(spell_ety_pri_litany_of_light);
    RegisterSpellAndAuraScriptPair(spell_ety_pri_power_word_shield, spell_ety_pri_power_word_shield_aura);
    RegisterSpellScript(spell_ety_pri_penance);
}
