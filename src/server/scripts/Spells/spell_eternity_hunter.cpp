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
 * Scripts for the hunter spells of the Eternity realm (WoW: Forever class design).
 * Every script here is inert until `spell_script_names` binds it, and only Eternity's world database does.
 * Scriptnames in this file are prefixed with "spell_ety_hun_".
 */

#include "ScriptMgr.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Unit.h"

namespace
{
enum EternityHunterSpells
{
    SPELL_ETY_HUN_TAME_BEAST_EFFECT         = 13481,    // Tame Beast (the taming itself)
    SPELL_ETY_HUN_ENTRAPMENT_R1             = 19184,    // Entrapment (Rank 1, the talent)
    SPELL_ETY_HUN_ENTRAPMENT_R2             = 19387,
    SPELL_ETY_HUN_ENTRAPMENT_R3             = 19388,
    SPELL_ETY_HUN_ENTRAPMENT_R4             = 1400051,
    SPELL_ETY_HUN_ENTRAPMENT_R5             = 1400052,
    SPELL_ETY_HUN_ENTRAPMENT_ROOT           = 19185,    // Entrapment
    SPELL_ETY_HUN_KILL_COMMAND_BONUS        = 409396,   // Kill Command (Claw and Bite damage, on the hunter, stacks)
    SPELL_ETY_HUN_KILL_COMMAND_PET          = 409418,   // Kill Command (the same stacks shown on the pet)
    SPELL_ETY_HUN_HEART_OF_THE_LION_ALLIES  = 409583,   // Heart of the Lion (nearby allies)
    SPELL_ETY_HUN_RAPID_KILLING_R1          = 415405,   // Rapid Killing (Rank 1, the talent)
    SPELL_ETY_HUN_RAPID_KILLING_R2          = 1400062,
    SPELL_ETY_HUN_RAPID_KILLING_BUFF        = 415407,   // Rapid Killing
    SPELL_ETY_HUN_RAPID_RECUPERATION_R1     = 1223987,  // Rapid Recuperation (Rank 1, the talent)
    SPELL_ETY_HUN_RAPID_RECUPERATION_R2     = 1400061,
    SPELL_ETY_HUN_RAPID_RECUPERATION_BUFF   = 1242512,  // Rapid Recuperation
    SPELL_ETY_HUN_LACERATING_STRIKES_BLEED  = 1310536,  // Lacerating Strikes
    SPELL_ETY_HUN_EXPOSE_PREY_STATE         = 1310726   // Expose Prey ("Mongoose Bite activated.")
};

// SpellFamilyFlags of SPELLFAMILY_HUNTER spells, as the realm's Spell.dbc carries them
enum EternityHunterFamilyFlags : uint32
{
    ETY_HUN_FLAG0_MONGOOSE_BITE     = 0x00000002,
    ETY_HUN_FLAG0_HUNTERS_MARK      = 0x00000400,
    ETY_HUN_FLAG0_SERPENT_STING     = 0x00004000
};

// Summon Hawk: "dealing ${$m1+($RAP*(4/100))} Physical damage". The 4 is written in the tooltip itself; Forever's row
// keeps it in a fourth effect, which a 3.3.5 row has no place for.
constexpr float SummonHawkRangedAttackPowerPct = 4.0f;

bool IsHunterSpell(SpellInfo const* spellInfo, uint32 familyFlag0)
{
    return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_HUNTER && (spellInfo->SpellFamilyFlags[0] & familyFlag0) != 0;
}

bool HasActivePet(Unit const* hunter)
{
    Player const* player = hunter->ToPlayer();
    if (!player)
        return false;

    Pet const* pet = player->GetPet();
    return pet && pet->IsAlive();
}

// The Entrapment rank the hunter has; its value is the root's duration in milliseconds
AuraEffect const* GetEntrapment(Unit const* hunter)
{
    for (uint32 rank : { SPELL_ETY_HUN_ENTRAPMENT_R1, SPELL_ETY_HUN_ENTRAPMENT_R2, SPELL_ETY_HUN_ENTRAPMENT_R3, SPELL_ETY_HUN_ENTRAPMENT_R4, SPELL_ETY_HUN_ENTRAPMENT_R5 })
        if (AuraEffect const* talent = hunter->GetAuraEffect(rank, EFFECT_0))
            return talent;

    return nullptr;
}

// "all affected targets are Entrapped, preventing them from moving for ${$m1/1000} sec."
void Entrap(Unit* hunter, Unit* victim, AuraEffect const* talent)
{
    if (talent->GetAmount() <= 0)
        return;

    hunter->CastSpell(victim, SPELL_ETY_HUN_ENTRAPMENT_ROOT, talent);

    // the root's own duration is that of one rank; the talent's value is the duration in milliseconds.
    // Whatever shortened the root on this target (diminishing returns) shortens the new duration alike.
    Aura* root = victim->GetAura(SPELL_ETY_HUN_ENTRAPMENT_ROOT, hunter->GetGUID());
    int32 const baseDuration = sSpellMgr->AssertSpellInfo(SPELL_ETY_HUN_ENTRAPMENT_ROOT)->GetMaxDuration();
    if (!root || baseDuration <= 0)
        return;

    int32 duration = int32(int64(talent->GetAmount()) * root->GetMaxDuration() / baseDuration);
    root->SetMaxDuration(duration);
    root->SetDuration(duration);
}
}

// 13535 - Tame Beast
// The channel (1515) triggers this spell when it completes. Its one effect is a dummy: the taming itself is 13481.
class spell_ety_hun_tame_beast : public SpellScript
{
    PrepareSpellScript(spell_ety_hun_tame_beast);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_TAME_BEAST_EFFECT });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        // a periodic trigger that targets its caster is cast by the unit carrying the aura (the beast), with the
        // hunter as the original caster; both shapes are read here
        Unit* caster = GetCaster();
        Unit* hunter = GetOriginalCaster() ? GetOriginalCaster() : caster;
        if (hunter->GetTypeId() != TYPEID_PLAYER)
            return;

        Unit* beast = nullptr;
        if (caster != hunter)
            beast = caster;
        else if (GetHitUnit() && GetHitUnit() != hunter)
            beast = GetHitUnit();
        else
            beast = ObjectAccessor::GetUnit(*hunter, hunter->GetChannelObjectGuid());

        if (!beast || !beast->IsAlive())
            return;

        hunter->CastSpell(beast, SPELL_ETY_HUN_TAME_BEAST_EFFECT, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_hun_tame_beast::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 19184, 19387, 19388, 1400051, 1400052 - Entrapment
// "When your traps are triggered, all affected targets are Entrapped, preventing them from moving for ${$m1/1000} sec."
// The traps whose spell hits units (Freezing, Immolation, Explosive) come here as a trap activation, once for each
// unit hit. Frost Trap's spell hits no unit, it leaves an area: spell_ety_hun_entrapment_frost_trap.
class spell_ety_hun_entrapment : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_entrapment);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_ENTRAPMENT_ROOT });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return (eventInfo.GetTypeMask() & PROC_FLAG_DONE_TRAP_ACTIVATION) != 0 && eventInfo.GetProcTarget();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Entrap(GetTarget(), eventInfo.GetProcTarget(), aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_entrapment::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_hun_entrapment::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 13810 - Frost Trap
// Entrapment: the trap leaves an area that slows; each target is Entrapped when the slow lands on it.
// After ForeverCore's classic_spell_hun_entrapment_frost_trap.
class spell_ety_hun_entrapment_frost_trap : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_entrapment_frost_trap);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_ENTRAPMENT_ROOT });
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* hunter = GetCaster();
        Unit* victim = GetTarget();
        if (!hunter || hunter == victim || !victim->IsAlive() || !hunter->IsValidAttackTarget(victim))
            return;

        if (AuraEffect const* talent = GetEntrapment(hunter))
            Entrap(hunter, victim, talent);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_hun_entrapment_frost_trap::HandleApply, EFFECT_0, SPELL_AURA_MOD_DECREASE_SPEED, AURA_EFFECT_HANDLE_REAL);
    }
};

// 409379 - Kill Command
// "increasing your pet's damage done from Claw and Bite by ${$409396M1*3}% for $409396d. Each Claw or Bite done by the
// pet reduces the damage bonus by $409396s1%."
// 409396 is the bonus, one stack per $409396s1% (it sits on the hunter: a pet's spells take their owner's spell
// modifiers) and each cast of it puts a stack of 409418 on the pet.
class spell_ety_hun_kill_command : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_kill_command);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_KILL_COMMAND_BONUS, SPELL_ETY_HUN_KILL_COMMAND_PET });
    }

    void RemoveBonus()
    {
        Unit* hunter = GetTarget();
        hunter->RemoveAurasDueToSpell(SPELL_ETY_HUN_KILL_COMMAND_BONUS);
        if (Player* player = hunter->ToPlayer())
            if (Pet* pet = player->GetPet())
                pet->RemoveAurasDueToSpell(SPELL_ETY_HUN_KILL_COMMAND_PET);
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        RemoveBonus();

        // the bonus starts at its full stack
        Unit* hunter = GetTarget();
        uint32 const stacks = sSpellMgr->AssertSpellInfo(SPELL_ETY_HUN_KILL_COMMAND_BONUS)->StackAmount;
        for (uint32 i = 0; i < stacks; ++i)
            hunter->CastSpell(hunter, SPELL_ETY_HUN_KILL_COMMAND_BONUS, aurEff);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        RemoveBonus();
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_hun_kill_command::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_hun_kill_command::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 409379 - Kill Command
// The command is given to the pet: without a living pet there is nothing to cast it on.
// After ForeverCore's classic_spell_hun_kill_command.
class spell_ety_hun_kill_command_cast : public SpellScript
{
    PrepareSpellScript(spell_ety_hun_kill_command_cast);

    SpellCastResult CheckCast()
    {
        if (!HasActivePet(GetCaster()))
            return SPELL_FAILED_NO_PET;

        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_hun_kill_command_cast::CheckCast);
    }
};

// 409418 - Kill Command (on the pet)
// "Each Claw or Bite done by the pet reduces the damage bonus by $409396s1%."
class spell_ety_hun_kill_command_pet : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_kill_command_pet);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_KILL_COMMAND_BONUS });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // Claw and Bite are the spells the bonus is written for
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        SpellInfo const* bonus = sSpellMgr->AssertSpellInfo(SPELL_ETY_HUN_KILL_COMMAND_BONUS);
        return spellInfo && eventInfo.GetActor() == GetTarget()
            && spellInfo->IsAffected(bonus->SpellFamilyName, bonus->GetEffect(EFFECT_0).SpellClassMask);
    }

    void HandlePrepare(ProcEventInfo& /*eventInfo*/)
    {
        // the row's single charge would end every stack at once: the stacks are counted down below instead
        PreventDefaultAction();
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        if (Unit* hunter = GetCaster())
            if (Aura* bonus = hunter->GetAura(SPELL_ETY_HUN_KILL_COMMAND_BONUS, hunter->GetGUID()))
                bonus->ModStackAmount(-1);

        ModStackAmount(-1);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_kill_command_pet::CheckProc);
        DoPrepareProc += AuraProcFn(spell_ety_hun_kill_command_pet::HandlePrepare);
        OnEffectProc += AuraEffectProcFn(spell_ety_hun_kill_command_pet::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 409580 - Heart of the Lion
// "increasing total stats by $409583s1% and Attack Power by $409583s2 for all nearby allies": 409583 lasts a little
// longer than this aura's period, which keeps it up.
class spell_ety_hun_heart_of_the_lion : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_heart_of_the_lion);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_HEART_OF_THE_LION_ALLIES });
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_HUN_HEART_OF_THE_LION_ALLIES, aurEff);
    }

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_HUN_HEART_OF_THE_LION_ALLIES, aurEff);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_hun_heart_of_the_lion::HandleApply, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_hun_heart_of_the_lion::HandlePeriodic, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// 415370 - Lone Wolf
// "You deal $s2% increased damage with all attacks while you do not have an active pet."
// The damage is the row's own effect; it is held at zero while a pet is active. No script hook fires when a pet comes
// or goes, so the amount is brought up to date on the hunter's attacks (spell_proc row).
class spell_ety_hun_lone_wolf : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_lone_wolf);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        if (Unit* hunter = GetUnitOwner())
            if (HasActivePet(hunter))
                amount = 0;
    }

    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        if (AuraEffect* damage = GetEffect(EFFECT_0))
        {
            int32 amount = damage->CalculateAmount(GetCaster());
            if (amount != damage->GetAmount())
                damage->ChangeAmount(amount);
        }

        // nothing procs: the check is the whole work
        return false;
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_hun_lone_wolf::CalculateAmount, EFFECT_0, SPELL_AURA_MOD_DAMAGE_PERCENT_DONE);
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_lone_wolf::CheckProc);
    }
};

// 415405, 1400062 - Rapid Killing
// "when you kill a non-trivial enemy ... you gain Rapid Killing, increasing the damage of your next Shot ability
// within $415407d by $m2%"
class spell_ety_hun_rapid_killing : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_rapid_killing);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_RAPID_KILLING_BUFF });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* hunter = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        hunter->CastSpell(hunter, SPELL_ETY_HUN_RAPID_KILLING_BUFF, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_hun_rapid_killing::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 1978, 13549, 13550, 13551, 13552, 13553, 13554, 13555, 25295 - Serpent Sting
// Rapid Killing: "when you kill a non-trivial enemy or it dies while afflicted by your Serpent Sting, you gain Rapid
// Killing"
class spell_ety_hun_serpent_sting_rapid_killing : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_serpent_sting_rapid_killing);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_RAPID_KILLING_R1, SPELL_ETY_HUN_RAPID_KILLING_BUFF });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_DEATH)
            return;

        Unit* caster = GetCaster();
        Player* hunter = caster ? caster->ToPlayer() : nullptr;
        if (!hunter || !hunter->IsAlive() || !hunter->isHonorOrXPTarget(GetTarget()))
            return;

        AuraEffect const* talent = hunter->GetAuraEffect(SPELL_ETY_HUN_RAPID_KILLING_R1, EFFECT_1);
        if (!talent)
            talent = hunter->GetAuraEffect(SPELL_ETY_HUN_RAPID_KILLING_R2, EFFECT_1);
        if (!talent)
            return;

        CastSpellExtraArgs args(talent);
        args.AddSpellBP0(talent->GetAmount());
        hunter->CastSpell(hunter, SPELL_ETY_HUN_RAPID_KILLING_BUFF, args);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_hun_serpent_sting_rapid_killing::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1223987, 1400061 - Rapid Recuperation
// "Afflicting a target with Serpent Sting allows $s1% of your Mana Regeneration to continue while casting for
// $1242512d"
class spell_ety_hun_rapid_recuperation : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_rapid_recuperation);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_RAPID_RECUPERATION_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return IsHunterSpell(spellInfo, ETY_HUN_FLAG0_SERPENT_STING) && spellInfo->HasAura(SPELL_AURA_PERIODIC_DAMAGE);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* hunter = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        hunter->CastSpell(hunter, SPELL_ETY_HUN_RAPID_RECUPERATION_BUFF, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_rapid_recuperation::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_hun_rapid_recuperation::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 415407 - Rapid Killing (the buff)
// Rapid Recuperation: "increased to $s2% when Rapid Killing is consumed". The Shot that uses the buff's one charge
// gives Rapid Recuperation at the talent's second value, whether or not Serpent Sting had given it already
// (the reading of ForeverCore's classic_spell_hun_rapid_killing_consumed).
class spell_ety_hun_rapid_killing_consumed : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_rapid_killing_consumed);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_RAPID_RECUPERATION_R1, SPELL_ETY_HUN_RAPID_RECUPERATION_BUFF });
    }

    void HandleAfterProc(ProcEventInfo& /*eventInfo*/)
    {
        Unit* hunter = GetTarget();
        AuraEffect const* talent = hunter->GetAuraEffect(SPELL_ETY_HUN_RAPID_RECUPERATION_R1, EFFECT_1);
        if (!talent)
            talent = hunter->GetAuraEffect(SPELL_ETY_HUN_RAPID_RECUPERATION_R2, EFFECT_1);
        if (!talent || talent->GetAmount() <= 0)
            return;

        CastSpellExtraArgs args(talent);
        args.AddSpellBP0(talent->GetAmount());
        hunter->CastSpell(hunter, SPELL_ETY_HUN_RAPID_RECUPERATION_BUFF, args);
    }

    void Register() override
    {
        AfterProc += AuraProcFn(spell_ety_hun_rapid_killing_consumed::HandleAfterProc);
    }
};

// 425711 - Carve
// "Your primary target takes $s3% increased damage."
class spell_ety_hun_carve : public SpellScript
{
    PrepareSpellScript(spell_ety_hun_carve);

    void HandleHit()
    {
        Unit* target = GetHitUnit();
        if (!target || target != GetExplTargetUnit())
            return;

        int32 damage = GetHitDamage();
        AddPct(damage, GetEffectInfo(EFFECT_2).CalcValue(GetCaster()));
        SetHitDamage(damage);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_hun_carve::HandleHit);
    }
};

// 1310533 - Lacerating Strikes
// "Your Mongoose Bite also causes the target to Bleed for damage equal to $s1% of the damage done by Mongoose Bite over
// $1310536d"
class spell_ety_hun_lacerating_strikes : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_lacerating_strikes);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_HUN_LACERATING_STRIKES_BLEED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0 && eventInfo.GetProcTarget()
            && IsHunterSpell(damageInfo->GetSpellInfo(), ETY_HUN_FLAG0_MONGOOSE_BITE);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        SpellInfo const* bleed = sSpellMgr->AssertSpellInfo(SPELL_ETY_HUN_LACERATING_STRIKES_BLEED);
        uint32 const ticks = bleed->GetMaxTicks();
        if (!ticks)
            return;

        int32 perTick = int32(CalculatePct(eventInfo.GetDamageInfo()->GetDamage(), aurEff->GetAmount()) / ticks);
        if (perTick <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(perTick);
        GetTarget()->CastSpell(eventInfo.GetProcTarget(), SPELL_ETY_HUN_LACERATING_STRIKES_BLEED, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_lacerating_strikes::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_hun_lacerating_strikes::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1310532, 1400047 - Expose Prey
// "Grants your melee and ranged attacks against enemies afflicted by Hunter's Mark a $s1% chance to allow an activation
// of Mongoose Bite." The row triggers 1310726 on every attack: the mark and the chance are checked here.
// After ForeverCore's classic_spell_hun_expose_prey.
class spell_ety_hun_expose_prey : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_expose_prey);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        Unit* victim = eventInfo.GetProcTarget();
        if (!victim || victim == GetTarget())
            return false;

        if (!victim->GetAuraEffect(SPELL_AURA_RANGED_ATTACK_POWER_ATTACKER_BONUS, SPELLFAMILY_HUNTER, ETY_HUN_FLAG0_HUNTERS_MARK, 0, 0))
            return false;

        return roll_chance_i(aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_hun_expose_prey::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 1310726 - Expose Prey
// "Mongoose Bite activated.": Mongoose Bite asks for the state a dodge gives, and this aura gives it while it lasts.
// ForeverCore names the aura as a source of that state in its core (SpellInfo::_LoadAuraState); a script can only set
// the state when the aura comes and clear it when the aura goes.
class spell_ety_hun_expose_prey_state : public AuraScript
{
    PrepareAuraScript(spell_ety_hun_expose_prey_state);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->ModifyAuraState(AURA_STATE_DEFENSE, true);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->ModifyAuraState(AURA_STATE_DEFENSE, false);
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // the row's one charge is spent by melee abilities: only Mongoose Bite may spend it
        return IsHunterSpell(eventInfo.GetSpellInfo(), ETY_HUN_FLAG0_MONGOOSE_BITE);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_hun_expose_prey_state::CheckProc);
        AfterEffectApply += AuraEffectApplyFn(spell_ety_hun_expose_prey_state::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_hun_expose_prey_state::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1495, 14269, 14270, 14271 - Mongoose Bite
// Expose Prey allows "an activation of Mongoose Bite": the bite uses it up.
// After ForeverCore's classic_spell_hun_mongoose_bite.
class spell_ety_hun_mongoose_bite : public SpellScript
{
    PrepareSpellScript(spell_ety_hun_mongoose_bite);

    void HandleCast()
    {
        GetCaster()->RemoveAurasDueToSpell(SPELL_ETY_HUN_EXPOSE_PREY_STATE);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_hun_mongoose_bite::HandleCast);
    }
};

// 1293241, 1293525, 1293526, 1293527 - Summon Hawk
// "dealing ${$m1+($RAP*(4/100))} Physical damage": the row's damage effect is $m1 alone.
// After ForeverCore's classic_spell_hun_summon_hawk.
class spell_ety_hun_summon_hawk : public SpellScript
{
    PrepareSpellScript(spell_ety_hun_summon_hawk);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        Unit* hunter = GetCaster();
        SetEffectValue(GetEffectValue() + int32(hunter->GetTotalAttackPowerValue(RANGED_ATTACK) * SummonHawkRangedAttackPowerPct / 100.0f));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_hun_summon_hawk::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

void AddSC_eternity_hunter_spell_scripts()
{
    RegisterSpellScript(spell_ety_hun_tame_beast);
    RegisterSpellScript(spell_ety_hun_entrapment);
    RegisterSpellScript(spell_ety_hun_entrapment_frost_trap);
    RegisterSpellScript(spell_ety_hun_kill_command);
    RegisterSpellScript(spell_ety_hun_kill_command_cast);
    RegisterSpellScript(spell_ety_hun_kill_command_pet);
    RegisterSpellScript(spell_ety_hun_heart_of_the_lion);
    RegisterSpellScript(spell_ety_hun_lone_wolf);
    RegisterSpellScript(spell_ety_hun_rapid_killing);
    RegisterSpellScript(spell_ety_hun_serpent_sting_rapid_killing);
    RegisterSpellScript(spell_ety_hun_rapid_recuperation);
    RegisterSpellScript(spell_ety_hun_rapid_killing_consumed);
    RegisterSpellScript(spell_ety_hun_carve);
    RegisterSpellScript(spell_ety_hun_lacerating_strikes);
    RegisterSpellScript(spell_ety_hun_expose_prey);
    RegisterSpellScript(spell_ety_hun_expose_prey_state);
    RegisterSpellScript(spell_ety_hun_mongoose_bite);
    RegisterSpellScript(spell_ety_hun_summon_hawk);
}
