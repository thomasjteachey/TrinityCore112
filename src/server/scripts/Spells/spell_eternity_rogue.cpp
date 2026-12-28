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
 * Eternity (the realm that runs WoW: Forever's classes): rogue spell scripts.
 * Scriptnames in this file are bound in eternityworld only
 * (centurion/eternity/server/eternity_spell_scripts_rogue.tsv).
 */

#include "ScriptMgr.h"
#include "DBCStores.h"
#include "EternityClassRules.h"
#include "EternityItemRules.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Spell.h"
#include "Unit.h"

enum EternityRogueSpells
{
    SPELL_ETY_ROG_HACK_AND_SLASH_DAGGER_FIST    = 13706,
    SPELL_ETY_ROG_HACK_AND_SLASH_MACE           = 13709,
    SPELL_ETY_ROG_HACK_AND_SLASH_AXE_SWORD      = 1290312,
    SPELL_ETY_ROG_REDIRECT                      = 438040,
    SPELL_ETY_ROG_REMORSELESS                   = 14143,
    SPELL_ETY_ROG_SEAL_FATE_COMBO_POINT         = 14189,
    SPELL_ETY_ROG_SHIV                          = 424799,
    SPELL_ETY_ROG_POISONED_KNIFE_DAMAGE         = 425013,
    SPELL_ETY_ROG_DIRTY_DEEDS_R1                = 14082,
    SPELL_ETY_ROG_IMPROVED_POISONS_R1           = 14113,
    SPELL_ETY_ROG_COUP_DE_GRACE_R1              = 14162,
    SPELL_ETY_ROG_IMPROVED_KIDNEY_SHOT_R1       = 14174,
    SPELL_ETY_ROG_GHOSTLY_STRIKE                = 14278,
    SPELL_ETY_ROG_QUICK_GETAWAY_R1              = 1310728,
    SPELL_ETY_ROG_SHANK_R1                      = 1329283,
    SPELL_ETY_ROG_SHANK_R2                      = 1329549
};

enum EternityRogueFamilyFlags
{
    // SpellFamilyFlags[0]
    ETY_ROG_FLAG0_KICK              = 0x00000010,
    ETY_ROG_FLAG0_GARROTE           = 0x00000100,
    ETY_ROG_FLAG0_AMBUSH            = 0x00000200,
    ETY_ROG_FLAG0_CHEAP_SHOT        = 0x00000400,
    ETY_ROG_FLAG0_DEADLY_POISON     = 0x00010000,
    ETY_ROG_FLAG0_RUPTURE           = 0x00100000,
    ETY_ROG_FLAG0_KIDNEY_SHOT       = 0x00200000,

    // SpellFamilyFlags[2]
    ETY_ROG_FLAG2_DEATH_MARK        = 0x00000004
};

namespace
{
    // Several talents carry their tooltip chance in an effect value while the
    // row's own proc chance is 100. The proc system has already rolled the
    // row's chance when a script is asked; this rolls what is left of it, so
    // the total is the tooltip's chance whichever of the two the row holds.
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

    // A finishing move carries a dummy effect on the rogue besides the one on
    // the victim, so it hits, and procs, twice. Only the victim's hit counts.
    bool IsFinisherOnVictim(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return spellInfo && spellInfo->NeedsComboPoints() && eventInfo.GetActionTarget() && eventInfo.GetActionTarget() != eventInfo.GetActor();
    }

    // A finishing move clears the combo points when it finishes, after its
    // hit-phase procs. A combo point awarded for the finisher is cast once
    // the finisher is done, or it would be cleared with the rest.
    void CastAfterFinisher(Unit* caster, Unit* target, uint32 spellId, Optional<int32> bp0 = { })
    {
        caster->m_Events.AddEventAtOffset([caster, targetGuid = target->GetGUID(), spellId, bp0]()
        {
            Unit* victim = ObjectAccessor::GetUnit(*caster, targetGuid);
            if (!victim || !victim->IsAlive())
                return;

            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            if (bp0)
                args.AddSpellBP0(*bp0);
            caster->CastSpell(victim, spellId, args);
        }, Milliseconds(1));
    }

    // Casts the combat spells of the poison on the off-hand weapon (a rogue's
    // poison is the weapon's temporary enchantment), as a weapon hit would.
    // After ForeverCore's ApplyOffhandPoison.
    void CastOffHandPoisons(Unit* caster, Unit* target)
    {
        Player* player = caster->ToPlayer();
        if (!player || !target || !target->IsAlive())
            return;

        Item* weapon = player->GetWeaponForAttack(OFF_ATTACK, true);
        if (!weapon)
            return;

        SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT));
        if (!enchant)
            return;

        for (uint8 s = 0; s < MAX_ITEM_ENCHANTMENT_EFFECTS; ++s)
        {
            if (enchant->Effect[s] != ITEM_ENCHANTMENT_TYPE_COMBAT_SPELL)
                continue;

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(enchant->EffectArg[s]);
            if (!spellInfo)
                continue;

            if (spellInfo->IsPositive())
                player->CastSpell(player, spellInfo->Id, weapon);
            else if (target->IsAlive())
                player->CastSpell(target, spellInfo->Id, weapon);

            // as from a weapon hit: a charge each time the poison takes hold, and the poison is gone with the last
            if (EternityRules::UseTemporaryEnchantCharge(player, weapon, TEMP_ENCHANTMENT_SLOT))
                break;
        }
    }

    // What a finishing move or builder did not land with.
    constexpr uint32 MissedHitMask = PROC_HIT_MISS | PROC_HIT_FULL_RESIST | PROC_HIT_DODGE | PROC_HIT_PARRY
        | PROC_HIT_EVADE | PROC_HIT_IMMUNE | PROC_HIT_DEFLECT | PROC_HIT_REFLECT;

    // Hack and Slash: the talent's three values, by effect index, are the
    // values of three hidden passives that each ask for their own weapons.
    constexpr uint32 HackAndSlashRanks[] = { 13960, 13961, 13962, 13963, 13964 };
    constexpr uint32 HackAndSlashPassives[MAX_SPELL_EFFECTS] =
    {
        SPELL_ETY_ROG_HACK_AND_SLASH_DAGGER_FIST,   // $s1: critical strike chance
        SPELL_ETY_ROG_HACK_AND_SLASH_MACE,          // $s2: armor ignored
        SPELL_ETY_ROG_HACK_AND_SLASH_AXE_SWORD      // $s3: extra attack chance
    };

    // Makes the passives match the talent rank and the weapons in hand.
    // Returns true if one of them did not; changes nothing unless apply.
    bool SyncHackAndSlashPassives(Player* player, bool apply)
    {
        bool stale = false;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellInfo const* passive = sSpellMgr->GetSpellInfo(HackAndSlashPassives[i]);
            if (!passive)
                continue;

            int32 wanted = 0;
            for (uint32 rank : HackAndSlashRanks)
            {
                if (AuraEffect const* talent = player->GetAuraEffect(rank, i))
                {
                    wanted = talent->GetAmount();
                    break;
                }
            }

            if (wanted > 0 && !player->HasItemFitToSpellRequirements(passive))
                wanted = 0;

            AuraEffect const* current = player->GetAuraEffect(passive->Id, EFFECT_0);
            if (current ? current->GetAmount() == wanted : wanted <= 0)
                continue;

            stale = true;
            if (!apply)
                continue;

            if (current)
                player->RemoveAurasDueToSpell(passive->Id);

            if (wanted > 0)
            {
                CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                args.AddSpellBP0(wanted);
                player->CastSpell(player, passive->Id, args);
            }
        }

        return stale;
    }

    bool IsShank(SpellInfo const* spellInfo)
    {
        return spellInfo->Id == SPELL_ETY_ROG_SHANK_R1 || spellInfo->Id == SPELL_ETY_ROG_SHANK_R2
            || spellInfo->GetFirstRankSpell()->Id == SPELL_ETY_ROG_SHANK_R1;
    }
}

// 13960, 13961, 13962, 13963, 13964 - Hack and Slash
// "Axe/Sword: Your successful melee attacks have a $s3% chance to trigger an
// extra attack on the target. Dagger/Fist: Increases your critical strike
// chance by $s1%. Mace: Your attacks ignore $s2% of your target's armor."
// After ForeverCore's classic_spell_weapon_type_talent: the talent keeps the
// hidden passives 13706, 13709 and 1290312 on the rogue, each with the rank's
// value, while a weapon of its kind is held.
class spell_ety_rog_hack_and_slash : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_hack_and_slash);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_ETY_ROG_HACK_AND_SLASH_DAGGER_FIST,
            SPELL_ETY_ROG_HACK_AND_SLASH_MACE,
            SPELL_ETY_ROG_HACK_AND_SLASH_AXE_SWORD
        });
    }

    // Not done in place: the talent rank is still changing hands, or the
    // rogue's auras are being walked for a proc.
    void ScheduleSync()
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;

        player->m_Events.AddEventAtOffset([player]()
        {
            SyncHackAndSlashPassives(player, true);
        }, Milliseconds(1));
    }

    void HandleEffect(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        ScheduleSync();
    }

    // The talent itself procs nothing. Putting a weapon on has no script
    // hook, so the passives are looked over on the rogue's melee attacks.
    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        Player* player = GetTarget()->ToPlayer();
        if (player && SyncHackAndSlashPassives(player, false))
            ScheduleSync();

        return false;
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_rog_hack_and_slash::HandleEffect, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_rog_hack_and_slash::HandleEffect, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        DoCheckProc += AuraCheckProcFn(spell_ety_rog_hack_and_slash::CheckProc);
    }
};

// 1290312 - Hack and Slash (axe and sword passive)
// "Gives you a $m1% chance to get an extra attack on the same target after
// dealing damage with your Sword or Axe."
// After ForeverCore's classic_spell_weapon_extra_attack_chance: the chance is
// the passive's value, which the talent sets per rank; the row's own chance
// is the same for every rank.
class spell_ety_rog_hack_and_slash_extra_attack : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_hack_and_slash_extra_attack);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (!eventInfo.GetDamageInfo() || !eventInfo.GetDamageInfo()->GetDamage())
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_hack_and_slash_extra_attack::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 13754, 13867 - Improved Kick
// "Gives your Kick ability a $m1% chance to Silence the target for $18425d."
// After ForeverCore's classic_spell_effect_value_proc_chance: the chance is
// the effect's value, the row's own chance is 100.
class spell_ety_rog_improved_kick : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_improved_kick);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_ROGUE || !(spellInfo->SpellFamilyFlags[0] & ETY_ROG_FLAG0_KICK))
            return false;

        if (eventInfo.GetHitMask() & MissedHitMask)
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_improved_kick::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 13976, 13979, 13980 - Initiative
// "Gives you a $s1% chance to add an additional combo point to your target
// when using your Ambush, Garrote, or Cheap Shot ability."
class spell_ety_rog_initiative : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_initiative);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_ROGUE)
            return false;

        if (!(spellInfo->SpellFamilyFlags[0] & (ETY_ROG_FLAG0_AMBUSH | ETY_ROG_FLAG0_GARROTE | ETY_ROG_FLAG0_CHEAP_SHOT)))
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_initiative::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 14156, 14160, 14161 - Ruthlessness
// "Gives your finishing moves a $m1% chance to add a Combo Point to your
// target."
class spell_ety_rog_ruthlessness : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_ruthlessness);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!IsFinisherOnVictim(eventInfo))
            return false;

        // A finishing move that did not land adds nothing (as in ForeverCore's
        // classic_spell_rog_ruthlessness).
        if (eventInfo.GetHitMask() & MissedHitMask)
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        CastAfterFinisher(GetTarget(), eventInfo.GetActionTarget(), aurEff->GetSpellEffectInfo().TriggerSpell);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_ruthlessness::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_ruthlessness::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 13983, 14070, 14071 - Setup
// "Gives you a $m1% chance to add a Combo Point to your target after Dodging
// their attack or fully resisting one of their spells."
class spell_ety_rog_setup : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_setup);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        Player const* player = GetTarget()->ToPlayer();
        Unit const* attacker = eventInfo.GetActor();
        if (!player || !attacker || attacker != player->GetSelectedUnit())
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(eventInfo.GetActor(), aurEff->GetSpellEffectInfo().TriggerSpell, aurEff);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_setup::CheckProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_setup::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 14144, 14148 - Remorseless Attacks
// "After killing a non-trivial enemy, gives you a $m1% increased critical
// strike chance on your next Sinister Strike, Backstab, Ambush, Mutilate, or
// Ghostly Strike."
class spell_ety_rog_remorseless_attacks : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_remorseless_attacks);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ROG_REMORSELESS });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_ROG_REMORSELESS, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_remorseless_attacks::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 14168, 14169 - Improved Expose Armor
// "...refunds $m2 Combo Points when cast with $m3 Combo Points."
class spell_ety_rog_improved_expose_armor : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_improved_expose_armor);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_1).TriggerSpell });
    }

    bool CheckProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        AuraEffect const* required = GetEffect(EFFECT_2);
        if (!required || !eventInfo.GetActionTarget() || eventInfo.GetActionTarget() == eventInfo.GetActor())
            return false;

        return int32(GetTarget()->GetComboPoints()) >= required->GetAmount();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        CastAfterFinisher(GetTarget(), eventInfo.GetActionTarget(), aurEff->GetSpellEffectInfo().TriggerSpell, aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_improved_expose_armor::CheckProc, EFFECT_1, SPELL_AURA_PROC_TRIGGER_SPELL_WITH_VALUE);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_improved_expose_armor::HandleProc, EFFECT_1, SPELL_AURA_PROC_TRIGGER_SPELL_WITH_VALUE);
    }
};

// 14179, 58422, 58423, 58424, 58425 - Relentless Strikes
// "Your finishing moves have a $m1% chance per Combo Point to restore
// $14181s1 Energy."
class spell_ety_rog_relentless_strikes : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_relentless_strikes);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (!IsFinisherOnVictim(eventInfo))
            return false;

        // The row scales its value per combo point, so the aura's own amount
        // holds whatever the rogue had when the talent was applied; the rank's
        // plain value is read instead.
        int32 const chancePerPoint = aurEff->GetSpellEffectInfo().CalcValue();
        return roll_chance_i(chancePerPoint * int32(GetTarget()->GetComboPoints()));
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), aurEff->GetSpellEffectInfo().TriggerSpell, aurEff);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_relentless_strikes::CheckProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_relentless_strikes::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 14181 - Relentless Strikes Effect
// "$s1 Energy restored."
class spell_ety_rog_relentless_strikes_energize : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_relentless_strikes_energize);

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        GetCaster()->EnergizeBySpell(GetHitUnit(), GetSpellInfo(), GetEffectValue(), POWER_ENERGY);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_relentless_strikes_energize::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 14186, 14190, 14193 - Seal Fate
// "Your critical strikes from abilities that add Combo Points have a $m1%
// chance to add an additional Combo Point."
class spell_ety_rog_seal_fate : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_seal_fate);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ROG_SEAL_FATE_COMBO_POINT });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        Unit const* target = eventInfo.GetActionTarget();
        if (!spellInfo || !target || !target->IsAlive() || !(eventInfo.GetHitMask() & PROC_HIT_CRITICAL))
            return false;

        // Shiv awards its combo point from a script (spell_ety_rog_shiv).
        if (!spellInfo->HasEffect(SPELL_EFFECT_ADD_COMBO_POINTS) && spellInfo->Id != SPELL_ETY_ROG_SHIV)
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_ROG_SEAL_FATE_COMBO_POINT, aurEff);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_seal_fate::CheckProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_seal_fate::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1410052 - Blade Dance (helper of 400012)
// "...grants 4 Attack Power for each point of your defense skill beyond
// ${$PL*5}." The 4 is the helper's effect value.
class spell_ety_rog_blade_dance_ap : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_blade_dance_ap);

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        int32 const extraDefense = int32(target->GetDefenseSkillValue()) - int32(target->GetLevel()) * 5;
        if (extraDefense <= 0)
            return;

        _attackPower = aurEff->GetAmount() * extraDefense;
        target->HandleStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, float(_attackPower), true);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (!_attackPower)
            return;

        GetTarget()->HandleStatFlatModifier(UNIT_MOD_ATTACK_POWER, TOTAL_VALUE, float(_attackPower), false);
        _attackPower = 0;
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_rog_blade_dance_ap::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_rog_blade_dance_ap::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    int32 _attackPower = 0;
};

// 424799 - Shiv
// "Instantly attack with your off-hand weapon to deal normal off-hand weapon
// damage with a 100% chance to apply the poison from your off-hand weapon to
// the target. Awards $s2 combo points."
// Forever's own strike spell (424800, which ForeverCore casts) is not in the
// realm's Spell.dbc, so the strike is made here: normalized off-hand weapon
// damage, as Poisoned Knife's 425013 deals under the same words.
class spell_ety_rog_shiv : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_shiv);

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    // Same steps as the core's weapon damage effects, which also run at launch.
    void HandleWeaponDamage(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        int32 weaponDamage = int32(caster->CalculateDamage(OFF_ATTACK, true, true));
        if (Player* modOwner = caster->GetSpellModOwner())
            modOwner->ApplySpellMod(GetSpellInfo()->Id, SPELLMOD_DAMAGE, weaponDamage);

        uint32 damage = uint32(std::max(weaponDamage, 0));
        damage = caster->MeleeDamageBonusDone(target, damage, OFF_ATTACK, GetSpellInfo());
        damage = target->MeleeDamageBonusTaken(caster, damage, OFF_ATTACK, GetSpellInfo());
        SetHitDamage(int32(damage));
    }

    void HandlePoison(SpellEffIndex /*effIndex*/)
    {
        CastOffHandPoisons(GetCaster(), GetHitUnit());
    }

    void HandleComboPoints(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
            GetSpell()->AddComboPointGain(target, int8(GetEffectValue()));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_rog_shiv::HandleWeaponDamage, EFFECT_0, SPELL_EFFECT_DUMMY);
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_shiv::HandlePoison, EFFECT_0, SPELL_EFFECT_DUMMY);
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_shiv::HandleComboPoints, EFFECT_1, SPELL_EFFECT_DUMMY);
    }
};

// 425012 - Poisoned Knife
// "Instantly throw your off-hand weapon to deal normal off-hand weapon damage
// ... Refunds $s3 Energy per application of Deadly Poison on the target."
// The throw itself is 425013, which also awards the combo point.
class spell_ety_rog_poisoned_knife : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_poisoned_knife);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ROG_POISONED_KNIFE_DAMAGE });
    }

    // The applications are counted before the throw, which may add one
    // (as ForeverCore's classic_spell_rog_poisoned_knife does).
    void HandleThrow(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        if (AuraEffect const* deadlyPoison = target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_ROGUE, ETY_ROG_FLAG0_DEADLY_POISON, 0, 0, caster->GetGUID()))
            _deadlyPoisonStacks = deadlyPoison->GetBase()->GetStackAmount();

        caster->CastSpell(target, SPELL_ETY_ROG_POISONED_KNIFE_DAMAGE, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void HandleRefund(SpellEffIndex /*effIndex*/)
    {
        if (!_deadlyPoisonStacks || !GetHitUnit())
            return;

        Unit* caster = GetCaster();
        caster->EnergizeBySpell(caster, GetSpellInfo(), GetEffectValue() * int32(_deadlyPoisonStacks), POWER_ENERGY);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_poisoned_knife::HandleThrow, EFFECT_0, SPELL_EFFECT_DUMMY);
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_poisoned_knife::HandleRefund, EFFECT_2, SPELL_EFFECT_DUMMY);
    }

    uint8 _deadlyPoisonStacks = 0;
};

// 425013 - Poisoned Knife (the throw)
// "...with a 100% chance to apply the poison from your off-hand weapon to the
// target."
class spell_ety_rog_poisoned_knife_damage : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_poisoned_knife_damage);

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    void HandlePoison(SpellEffIndex /*effIndex*/)
    {
        CastOffHandPoisons(GetCaster(), GetHitUnit());
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_rog_poisoned_knife_damage::HandlePoison, EFFECT_0, SPELL_EFFECT_NORMALIZED_WEAPON_DMG);
    }
};

// 438040 - Redirect
// "Removes all your existing combo points from your target and stores them for
// up to $d. These stored combo points will be transferred to the next
// non-player enemy you hit with a melee or ranged ability."
// The core takes the combo points (the row is a finishing move); the number
// is kept as the amount of the aura's dummy effect.
class spell_ety_rog_redirect : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_redirect);

    void HandleOnCast()
    {
        _comboPoints = GetCaster()->GetComboPoints();
    }

    void HandleAfterCast()
    {
        if (!_comboPoints)
            return;

        if (AuraEffect* stored = GetCaster()->GetAuraEffect(GetSpellInfo()->Id, EFFECT_1, GetCaster()->GetGUID()))
            stored->SetAmount(_comboPoints);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_rog_redirect::HandleOnCast);
        AfterCast += SpellCastFn(spell_ety_rog_redirect::HandleAfterCast);
    }

    uint8 _comboPoints = 0;
};

class spell_ety_rog_redirect_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_redirect_aura);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        Unit const* target = eventInfo.GetActionTarget();
        if (!target || target == GetTarget() || !target->IsAlive() || aurEff->GetAmount() <= 0)
            return false;

        if (eventInfo.GetSpellInfo() && eventInfo.GetSpellInfo()->Id == SPELL_ETY_ROG_REDIRECT)
            return false;

        if (eventInfo.GetHitMask() & MissedHitMask)
            return false;

        // "the next non-player enemy": not a player, nor a player's pet.
        return !target->IsCharmedOwnedByPlayerOrPlayer() && GetTarget()->IsValidAttackTarget(target);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->AddComboPoints(eventInfo.GetActionTarget(), int8(aurEff->GetAmount()));
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_redirect_aura::CheckProc, EFFECT_1, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_redirect_aura::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 1329286, 1400096, 1400097, 1400098, 1400099 - Boot Knife
// "Grants your Shank ability a $s1% chance to add $s2 Combo Points to the
// target and cause your next Finishing Move to cost $s3 less Energy."
// Both results are effects of the triggered 1329285.
class spell_ety_rog_boot_knife : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_boot_knife);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || !IsShank(spellInfo))
            return false;

        return RollTooltipChance(aurEff, float(aurEff->GetAmount()));
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well: any attack, without the chance.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_boot_knife::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_boot_knife::Quiet, EFFECT_1, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_boot_knife::Quiet, EFFECT_2, SPELL_AURA_DUMMY);
    }
};

// 1329328 - Venom
// "Causes your Shank ability to increase your Poison damage by $1310703s1%
// and your chance to apply Poisons by $1310703s3% for $1310703d."
// The row has no proc flags: eternity_spell_proc_rogue.tsv gives it Shank.
class spell_ety_rog_venom : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_venom);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    bool CheckProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return spellInfo && IsShank(spellInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), aurEff->GetSpellEffectInfo().TriggerSpell, aurEff);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_rog_venom::CheckProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_venom::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 16511 - Hemorrhage
// "An instant strike that deals 145% weapon damage (210% if a Dagger is equipped)"
// 14278 - Ghostly Strike
// "A strike that deals 125% (180% if a Dagger is equipped in your Main Hand) weapon damage"
// The rows are one plain normalized weapon hit; the percentages are only in Forever's words.
class spell_ety_rog_dagger_strike : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_dagger_strike);

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    void HandleHit()
    {
        Item const* weapon = GetCaster()->ToPlayer()->GetWeaponForAttack(BASE_ATTACK, true);
        bool const dagger = weapon && weapon->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER;
        bool const ghostly = GetSpellInfo()->Id == SPELL_ETY_ROG_GHOSTLY_STRIKE;
        int32 const pct = ghostly ? (dagger ? 180 : 125) : (dagger ? 210 : 145);
        SetHitDamage(CalculatePct(GetHitDamage(), pct));
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_rog_dagger_strike::HandleHit);
    }
};

// 399960, 399961, 1241585, 1241586, 1241588, 1241590 - Mutilate (one hand each)
// "Damage is increased by 50% against Poisoned targets." The core gives these family flags 20%.
class spell_ety_rog_mutilate_strike : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_mutilate_strike);

    void HandleHit()
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        // the core's own test (Spell::EffectWeaponDmg)
        bool poisoned = target->HasAuraState(AURA_STATE_DEADLY_POISON, GetSpellInfo(), GetCaster());
        if (!poisoned)
        {
            for (auto const& applied : target->GetAppliedAuras())
            {
                if (applied.second->GetBase()->GetSpellInfo()->Dispel == DISPEL_POISON)
                {
                    poisoned = true;
                    break;
                }
            }
        }

        if (poisoned)
            SetHitDamage(GetHitDamage() * 5 / 4);       // 1.2 * 1.25 = 1.5
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_rog_mutilate_strike::HandleHit);
    }
};

// 703, 8631, 8632, 8633, 11289, 11290 - Garrote
// "Must be stealthed and behind the target." Dirty Deeds (14082, 14083) lets it be used from the front. The realm's
// spell_custom_attr does not carry the core's behind-the-target bit for Garrote: the question is asked here.
class spell_ety_rog_garrote : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_garrote);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        Unit* target = GetExplTargetUnit();
        if (!target || caster->GetAuraEffectOfRankedSpell(SPELL_ETY_ROG_DIRTY_DEEDS_R1, EFFECT_0))
            return SPELL_CAST_OK;

        return target->HasInArc(static_cast<float>(M_PI), caster) ? SPELL_FAILED_NOT_BEHIND : SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_rog_garrote::CheckCast);
    }
};

// 703, 8631, 8632, 8633, 11289, 11290 - Garrote
// 1943, 8639, 8640, 11273, 11274, 11275 - Rupture
// ForeverCore classic_spell_rog_bleed_attack_power includes the December 7 increase.
// Capture AP and spent points here. The tick applies current damage modifiers once.
class spell_ety_rog_bleed_attack_power : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_bleed_attack_power);

    void CalculateAmount(AuraEffect const* aurEff, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;

        Unit* caster = GetCaster();
        if (!caster)
            return;

        bool const rupture = (GetSpellInfo()->SpellFamilyFlags[0] & ETY_ROG_FLAG0_RUPTURE) != 0;
        float const power = caster->GetTotalAttackPowerValue(BASE_ATTACK);
        if (EternityRules::ForeverClasses())
        {
            float const factor = rupture ? 0.0118f * std::min<int32>(caster->GetComboPoints(), 3) : 0.0354f;
            aurEff->AddPeriodicAmount(amount, power * factor);
        }
        else
        {
            float const pct = rupture ? 1.175f * std::min<int32>(caster->GetComboPoints(), 3) : 3.45f;
            int32 const share = int32(CalculatePct(power, pct));
            if (share > 0)
                amount += int32(caster->SpellDamageBonusDone(GetUnitOwner(), GetSpellInfo(), uint32(share), DOT, aurEff->GetSpellEffectInfo(), GetAura()->GetDonePct()));
        }
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_rog_bleed_attack_power::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// 1316709, 1325756, 1325757, 1325758 - Death Mark
// "Finishing move that marks the target, storing a portion of the damage dealt by your attacks per Combo Point.
// Garrote and Rupture damage is stored at twice the rate. After $d, the stored damage is dealt, up to a maximum
// increased by Attack Power and Critical Strike chance". The row's periodic damage ticks once, as the mark ends, and
// has no value of its own. 12% per combo point, the cap's numbers and Coup de Grace's share in both are the tooltip's.
class spell_ety_rog_death_mark : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_death_mark);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        amount = 0;
        canBeRecalculated = false;
        _stored = 0.0f;
        _pct = 0.0f;
        _cap = 0.0f;

        Unit* caster = GetCaster();
        if (!caster)
            return;

        float base = 0.0f;
        float perPoint = 0.0f;
        switch (GetId())
        {
            case 1316709: base = 63.0f;  perPoint = 102.0f; break;  // Rank 1
            case 1325756: base = 98.0f;  perPoint = 158.0f; break;  // Rank 2
            case 1325757: base = 138.0f; perPoint = 217.0f; break;  // Rank 3
            case 1325758: base = 156.0f; perPoint = 245.0f; break;  // Rank 4
            default: break;
        }

        float coup = 1.0f;
        if (AuraEffect const* talent = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_ROG_COUP_DE_GRACE_R1, EFFECT_1))
            AddPct(coup, talent->GetAmount());

        float const points = float(caster->GetComboPoints());
        float const attackPower = caster->GetTotalAttackPowerValue(BASE_ATTACK);
        _pct = 12.0f * points * coup;
        _cap = (base + points * perPoint + points * 0.04f * attackPower)
            * (caster->GetUnitCriticalChanceDone(BASE_ATTACK) / 100.0f + 1.0f) * 1.5f * coup;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage() || !eventInfo.GetActor() || eventInfo.GetActor()->GetGUID() != GetCasterGUID())
            return false;

        SpellInfo const* spellInfo = damageInfo->GetSpellInfo();
        return !spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_ROGUE || !(spellInfo->SpellFamilyFlags[2] & ETY_ROG_FLAG2_DEATH_MARK);
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        AuraEffect* damage = GetEffect(EFFECT_0);
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damage || !damageInfo)
            return;

        float pct = _pct;
        if (SpellInfo const* spellInfo = damageInfo->GetSpellInfo())
            if (spellInfo->SpellFamilyName == SPELLFAMILY_ROGUE && (spellInfo->SpellFamilyFlags[0] & (ETY_ROG_FLAG0_GARROTE | ETY_ROG_FLAG0_RUPTURE)))
                pct *= 2.0f;

        _stored += CalculatePct(float(damageInfo->GetDamage()), pct);
        damage->SetAmount(int32(std::min(_stored, _cap)));
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_rog_death_mark::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
        DoCheckProc += AuraCheckProcFn(spell_ety_rog_death_mark::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_rog_death_mark::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }

    float _stored = 0.0f;
    float _pct = 0.0f;
    float _cap = 0.0f;
};

// 6770, 2070, 11297 - Sap
// "Only $?s1310728[${2}][${1}] $ltarget:targets; may be sapped at a time." The core's own single-target rule knows no
// limit but one, so the count is kept here, on the list the core keeps such auras in (it takes them off by itself when
// they end or the rogue leaves the map).
class spell_ety_rog_sap : public AuraScript
{
    PrepareAuraScript(spell_ety_rog_sap);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        Aura* aura = GetAura();
        if (!caster || aura->IsSingleTarget())
            return;

        uint32 limit = 1;
        if (AuraEffect const* quickGetaway = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_ROG_QUICK_GETAWAY_R1, EFFECT_0))
            limit += uint32(std::max(quickGetaway->GetAmount(), 0));

        Unit::AuraList& singleAuras = caster->GetSingleCastAuras();
        aura->SetIsSingleTarget(true);
        singleAuras.push_back(aura);

        std::vector<Aura*> others;                      // oldest first
        for (Aura* other : singleAuras)
            if (other != aura && other->GetSpellInfo()->IsRankOf(aura->GetSpellInfo()))
                others.push_back(other);

        for (size_t i = 0; i + limit <= others.size(); ++i)
            others[i]->Remove();
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_rog_sap::HandleApply, EFFECT_0, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }
};

// Poisons, as the weapon casts them
// Improved Poisons (14113 to 14117): "gives Poison applications a $m2% chance to not consume a charge." The charge is
// taken right after this cast (EternityRules::UseTemporaryEnchantCharge); one is put back here for it to take.
class spell_ety_rog_improved_poisons : public SpellScript
{
    PrepareSpellScript(spell_ety_rog_improved_poisons);

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    void HandleOnCast()
    {
        Item* weapon = GetCastItem();
        if (!weapon)
            return;

        uint32 const charges = weapon->GetEnchantmentCharges(TEMP_ENCHANTMENT_SLOT);
        if (!charges)
            return;

        AuraEffect const* talent = GetCaster()->GetAuraEffectOfRankedSpell(SPELL_ETY_ROG_IMPROVED_POISONS_R1, EFFECT_1);
        if (talent && roll_chance_i(talent->GetAmount()))
            weapon->SetEnchantmentCharges(TEMP_ENCHANTMENT_SLOT, charges + 1);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_rog_improved_poisons::HandleOnCast);
    }
};

// Improved Kidney Shot (14174, 14175)
// "Enemies Stunned by your Kidney Shot ability take $s1% increased damage from your poisons and attacks." On Forever
// the talent raises an effect of Kidney Shot ("damage taken from the caster") that 3.3.5 has no aura for.
class unit_ety_rogue : public UnitScript
{
public:
    unit_ety_rogue() : UnitScript("unit_ety_rogue") { }

    static int32 KidneyShotPct(Unit const* target, Unit const* attacker)
    {
        if (!target || !attacker || attacker == target || attacker->GetTypeId() != TYPEID_PLAYER || attacker->GetClass() != CLASS_ROGUE)
            return 0;

        AuraEffect const* talent = attacker->GetAuraEffectOfRankedSpell(SPELL_ETY_ROG_IMPROVED_KIDNEY_SHOT_R1, EFFECT_0);
        if (!talent || !target->GetAuraEffect(SPELL_AURA_MOD_STUN, SPELLFAMILY_ROGUE, ETY_ROG_FLAG0_KIDNEY_SHOT, 0, 0, attacker->GetGUID()))
            return 0;

        return talent->GetAmount();
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        if (!EternityRules::ForeverClasses() || !damage)
            return;

        if (int32 pct = KidneyShotPct(target, attacker))
            AddPct(damage, pct);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* /*spellInfo*/) override
    {
        if (!EternityRules::ForeverClasses() || damage <= 0)
            return;

        if (int32 pct = KidneyShotPct(target, attacker))
            AddPct(damage, pct);
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (!EternityRules::ForeverClasses() || !damage || !spellInfo)
            return;

        if (int32 pct = KidneyShotPct(target, attacker))
            AddPct(damage, pct);
    }
};

void AddSC_eternity_rogue_spell_scripts()
{
    RegisterSpellScript(spell_ety_rog_hack_and_slash);
    RegisterSpellScript(spell_ety_rog_hack_and_slash_extra_attack);
    RegisterSpellScript(spell_ety_rog_improved_kick);
    RegisterSpellScript(spell_ety_rog_initiative);
    RegisterSpellScript(spell_ety_rog_ruthlessness);
    RegisterSpellScript(spell_ety_rog_setup);
    RegisterSpellScript(spell_ety_rog_remorseless_attacks);
    RegisterSpellScript(spell_ety_rog_improved_expose_armor);
    RegisterSpellScript(spell_ety_rog_relentless_strikes);
    RegisterSpellScript(spell_ety_rog_relentless_strikes_energize);
    RegisterSpellScript(spell_ety_rog_seal_fate);
    RegisterSpellScript(spell_ety_rog_blade_dance_ap);
    RegisterSpellScript(spell_ety_rog_shiv);
    RegisterSpellScript(spell_ety_rog_poisoned_knife);
    RegisterSpellScript(spell_ety_rog_poisoned_knife_damage);
    RegisterSpellAndAuraScriptPair(spell_ety_rog_redirect, spell_ety_rog_redirect_aura);
    RegisterSpellScript(spell_ety_rog_boot_knife);
    RegisterSpellScript(spell_ety_rog_venom);
    RegisterSpellScript(spell_ety_rog_dagger_strike);
    RegisterSpellScript(spell_ety_rog_mutilate_strike);
    RegisterSpellScript(spell_ety_rog_garrote);
    RegisterSpellScript(spell_ety_rog_bleed_attack_power);
    RegisterSpellScript(spell_ety_rog_death_mark);
    RegisterSpellScript(spell_ety_rog_sap);
    RegisterSpellScript(spell_ety_rog_improved_poisons);

    new unit_ety_rogue();
}
