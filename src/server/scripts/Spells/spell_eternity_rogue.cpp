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
    ETY_ROG_FLAG0_DEADLY_POISON     = 0x00010000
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
}
