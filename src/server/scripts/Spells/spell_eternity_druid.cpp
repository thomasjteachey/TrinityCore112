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
 * Scripts for the druid spells of the Eternity realm (WoW: Forever's class design).
 * The spell scripts here are bound in eternityworld.spell_script_names only, so none of them runs on Centurion; the one
 * unit script (unit_ety_druid) returns at once on a realm that does not run Forever's classes.
 * Scriptnames in this file are prefixed with "spell_ety_dru_".
 * Several scripts follow the open-source ForeverCore (classic_talents_warlock_druid.cpp); each says so.
 */

#include "ScriptMgr.h"
#include "EternityClassRules.h"
#include "GameTime.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "Unit.h"
#include <algorithm>
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>

enum EternityDruidSpells
{
    SPELL_ETY_DRU_TIGERS_FURY                   = 5217,
    SPELL_ETY_DRU_BLOOD_FRENZY_RAGE             = 16959,
    SPELL_ETY_DRU_THICK_HIDE_R1                 = 16929,    // effect 0: armor per defense point x100, effect 1: armor by level
    SPELL_ETY_DRU_FERAL_SWIFTNESS_R1            = 17002,    // effect 1: Cat Form movement speed
    SPELL_ETY_DRU_HEART_OF_THE_WILD_R1          = 17003,
    SPELL_ETY_DRU_LEADER_OF_THE_PACK_TALENT     = 17007,
    SPELL_ETY_DRU_FUROR_R1                      = 17056,    // effect 1: Cat Form energy, percent
    SPELL_ETY_DRU_OVERGROWTH_R1                 = 17245,
    SPELL_ETY_DRU_FRENZIED_REGENERATION_HEAL    = 22845,
    SPELL_ETY_DRU_HEART_OF_THE_WILD_BEAR        = 24899,    // Stamina percent, in Bear Form and Dire Bear Form
    SPELL_ETY_DRU_HEART_OF_THE_WILD_CAT         = 24900,    // Strength percent, in Cat Form
    SPELL_ETY_DRU_LEADER_OF_THE_PACK            = 24932,
    SPELL_ETY_DRU_INNERVATE                     = 29166,
    SPELL_ETY_DRU_ECLIPSE                       = 408255,
    SPELL_ETY_DRU_DREAMSTATE_R1                 = 408258,
    SPELL_ETY_DRU_LACERATE_WEAPON_DAMAGE        = 414647,   // percent of weapon damage, always hits
    SPELL_ETY_DRU_KING_OF_THE_JUNGLE_ENERGIZE   = 417045,
    SPELL_ETY_DRU_KING_OF_THE_JUNGLE            = 417046,
    SPELL_ETY_DRU_NATURAL_REACTION_RAGE         = 417053,
    SPELL_ETY_DRU_REND_AND_TEAR_R1              = 1223246,
    SPELL_ETY_DRU_PREDATORY_DISCIPLINE          = 1328613,
    SPELL_ETY_DRU_BLOOM                         = 1328621,
    SPELL_ETY_DRU_POISED_COST                   = 1328827,  // the next ability costs less
    SPELL_ETY_DRU_POISED                        = 1328829,
    SPELL_ETY_DRU_ECLIPSE_HELPER_R1             = 1410060,  // helpers of 408248 / 1400026 / 1400027: effect 0 holds the charges per Wrath
    SPELL_ETY_DRU_ECLIPSE_HELPER_R2             = 1410061,
    SPELL_ETY_DRU_ECLIPSE_HELPER_R3             = 1410062,
    // rows of this realm (tools/fixes/hunter_shaman_druid.py): hidden auras kept while in a form
    SPELL_ETY_DRU_THICK_HIDE_ARMOR              = 1411002,
    SPELL_ETY_DRU_FERAL_SWIFTNESS_SPEED         = 1411003,
    SPELL_ETY_DRU_FORM_WATCH                    = 1411004
};

// SpellFamilyFlags of the realm's druid spells
enum EternityDruidFamilyFlags
{
    // [0]
    ETY_DRU_FLAG0_WRATH             = 0x00000001,
    ETY_DRU_FLAG0_STARFIRE          = 0x00000004,
    ETY_DRU_FLAG0_REJUVENATION      = 0x00000010,
    ETY_DRU_FLAG0_REGROWTH          = 0x00000040,

    // [1]
    ETY_DRU_FLAG1_LACERATE          = 0x00000100
};

namespace
{
    // Heart of the Wild: "while in Bear Form or Dire Bear Form your Stamina is increased by $s2% and while in Cat Form your
    // Strength is increased by $s3%." The talent's two form values are dummy effects; the form auras 24899 and 24900 are in
    // the data with no value of their own. After ForeverCore's UpdateHeartOfTheWild: the form's aura is cast with the
    // talent's value for that form and taken off when the form ends.
    void EtyDruUpdateHeartOfTheWild(Unit* druid)
    {
        uint32 wanted = 0;
        SpellEffIndex amountIndex = EFFECT_1;
        switch (druid->GetShapeshiftForm())
        {
            case FORM_BEAR:
            case FORM_DIREBEAR:
                wanted = SPELL_ETY_DRU_HEART_OF_THE_WILD_BEAR;
                break;
            case FORM_CAT:
                wanted = SPELL_ETY_DRU_HEART_OF_THE_WILD_CAT;
                amountIndex = EFFECT_2;
                break;
            default:
                break;
        }

        for (uint32 formAura : { uint32(SPELL_ETY_DRU_HEART_OF_THE_WILD_BEAR), uint32(SPELL_ETY_DRU_HEART_OF_THE_WILD_CAT) })
            if (formAura != wanted)
                druid->RemoveAurasDueToSpell(formAura);

        if (!wanted)
            return;

        AuraEffect const* talent = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_HEART_OF_THE_WILD_R1, amountIndex);
        int32 amount = talent ? talent->GetAmount() : 0;
        if (Aura* current = druid->GetAura(wanted))
        {
            AuraEffect const* currentEffect = current->GetEffect(EFFECT_0);
            if (amount > 0 && currentEffect && currentEffect->GetAmount() == amount)
                return;

            druid->RemoveAurasDueToSpell(wanted);
        }

        if (amount > 0)
        {
            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.AddSpellBP0(amount);
            druid->CastSpell(druid, wanted, args);
        }
    }
}

namespace
{
    // An aura the druid holds with the given amount, or not at all when the amount is 0.
    void EtyDruKeepAura(Unit* druid, uint32 spellId, int32 amount)
    {
        if (amount > 0)
            if (AuraEffect const* current = druid->GetAuraEffect(spellId, EFFECT_0))
                if (current->GetAmount() == amount)
                    return;

        druid->RemoveAurasDueToSpell(spellId);
        if (amount <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(amount);
        druid->CastSpell(druid, spellId, args);
    }

    // Thick Hide: "While in Bear Form, Cat Form, Dire Bear Form, or Moonkin Form, you gain $s2 additional base Armor per level and
    // another ${$m1/100}.2 base Armor for each point of defense skill beyond five times your level. This amount can be further
    // increased by multipliers from those forms." The aura is a base armor aura: the forms multiply it as they do an item's armor.
    // (Forever's $s2 is 1, 2 or 3 with 3 more a level, 180 at level 60 with all ranks; this realm's rows leave the level out of
    // the value, so that the tooltip says what a level gives, and it is counted here.)
    int32 EtyDruThickHideArmor(Unit* druid)
    {
        switch (druid->GetShapeshiftForm())
        {
            case FORM_BEAR:
            case FORM_DIREBEAR:
            case FORM_CAT:
            case FORM_MOONKIN:
                break;
            default:
                return 0;
        }

        AuraEffect const* byLevel = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_THICK_HIDE_R1, EFFECT_1);
        if (!byLevel)
            return 0;

        int32 armor = std::max(byLevel->GetAmount(), 0) * int32(druid->GetLevel());
        AuraEffect const* byDefense = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_THICK_HIDE_R1, EFFECT_0);
        int32 const defense = int32(druid->GetDefenseSkillValue()) - 5 * int32(druid->GetLevel());
        if (byDefense && defense > 0)
            armor += defense * byDefense->GetAmount() / 100;
        return armor;
    }

    // Feral Swiftness: "Increases your movement speed while in Cat Form by $m2%"
    int32 EtyDruFeralSwiftnessSpeed(Unit* druid)
    {
        if (druid->GetShapeshiftForm() != FORM_CAT)
            return 0;

        AuraEffect const* talent = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_FERAL_SWIFTNESS_R1, EFFECT_1);
        return talent ? std::max(talent->GetAmount(), 0) : 0;
    }

    // Poised: "While at maximum Energy, and out of combat, reduce the Energy cost of your next ability by $1328827s1."
    bool EtyDruIsPoised(Unit* druid)
    {
        return druid->GetShapeshiftForm() == FORM_CAT && druid->HasAura(SPELL_ETY_DRU_POISED) && !druid->IsInCombat()
            && druid->GetPower(POWER_ENERGY) >= druid->GetMaxPower(POWER_ENERGY);
    }

    // What Thick Hide, Feral Swiftness and Poised give in the druid's present form
    void EtyDruUpdateFormTalents(Unit* druid)
    {
        int32 const armor = EtyDruThickHideArmor(druid);
        EtyDruKeepAura(druid, SPELL_ETY_DRU_THICK_HIDE_ARMOR, armor);
        EtyDruKeepAura(druid, SPELL_ETY_DRU_FERAL_SWIFTNESS_SPEED, EtyDruFeralSwiftnessSpeed(druid));

        if (!EtyDruIsPoised(druid))
            druid->RemoveAurasDueToSpell(SPELL_ETY_DRU_POISED_COST);
        else if (!druid->HasAura(SPELL_ETY_DRU_POISED_COST))
            druid->CastSpell(druid, SPELL_ETY_DRU_POISED_COST, true);
    }

    // Defense skill changes with the gear, energy and combat with the fight: a hidden aura looks once a second while the druid
    // is in a form and has something to look at.
    void EtyDruStartFormTalents(Unit* druid)
    {
        EtyDruUpdateFormTalents(druid);

        bool const watch = druid->HasAura(SPELL_ETY_DRU_THICK_HIDE_ARMOR) || (druid->GetShapeshiftForm() == FORM_CAT && druid->HasAura(SPELL_ETY_DRU_POISED));
        if (!watch)
            druid->RemoveAurasDueToSpell(SPELL_ETY_DRU_FORM_WATCH);
        else if (!druid->HasAura(SPELL_ETY_DRU_FORM_WATCH))
            druid->CastSpell(druid, SPELL_ETY_DRU_FORM_WATCH, true);
    }

    // Furor: "Shapeshifting into Cat Form restores ${100*($m2/100)}% of the Energy you had when last in Cat Form, plus
    // ${10*($m2/100)} Energy per second spent outside Bear Form or Dire Bear Form, up to ${100*($m2/100)} Energy."
    struct EtyDruFurorState
    {
        int32 Energy = 0;                   // what the druid had when Cat Form ended
        Milliseconds Outside = 0ms;         // time since then outside the bear forms, up to Since
        TimePoint Since;                    // the clock runs from here (while Running)
        bool Running = false;
    };

    std::mutex EtyDruFurorLock;
    std::unordered_map<ObjectGuid, EtyDruFurorState> EtyDruFurorStates;

    void EtyDruFurorLeaveCat(Unit* druid)
    {
        std::lock_guard<std::mutex> guard(EtyDruFurorLock);
        EtyDruFurorState& state = EtyDruFurorStates[druid->GetGUID()];
        state.Energy = druid->GetPower(POWER_ENERGY);
        state.Outside = 0ms;
        state.Since = GameTime::Now();
        state.Running = true;
    }

    void EtyDruFurorBear(Unit* druid, bool entered)
    {
        std::lock_guard<std::mutex> guard(EtyDruFurorLock);
        auto itr = EtyDruFurorStates.find(druid->GetGUID());
        if (itr == EtyDruFurorStates.end() || itr->second.Running != entered)
            return;

        EtyDruFurorState& state = itr->second;
        if (entered)
            state.Outside += std::chrono::duration_cast<Milliseconds>(GameTime::Now() - state.Since);
        else
            state.Since = GameTime::Now();
        state.Running = !entered;
    }

    void EtyDruFurorEnterCat(Unit* druid)
    {
        AuraEffect const* furor = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_FUROR_R1, EFFECT_1);
        int32 const pct = furor ? furor->GetAmount() : 0;
        if (pct <= 0)
            return;

        // no Cat Form since the server started: long enough ago for all of it
        float energy = float(pct);
        {
            std::lock_guard<std::mutex> guard(EtyDruFurorLock);
            auto itr = EtyDruFurorStates.find(druid->GetGUID());
            if (itr != EtyDruFurorStates.end())
            {
                EtyDruFurorState const& state = itr->second;
                Milliseconds outside = state.Outside;
                if (state.Running)
                    outside += std::chrono::duration_cast<Milliseconds>(GameTime::Now() - state.Since);
                energy = std::min(energy, (float(state.Energy) + 10.0f * float(outside.count()) / 1000.0f) * float(pct) / 100.0f);
            }
        }
        druid->SetPower(POWER_ENERGY, int32(energy));
    }
}

// 768 - Cat Form, 5487 - Bear Form, 9634 - Dire Bear Form: Heart of the Wild's form bonus (after ForeverCore's
// classic_talent_dru_form_talents), Furor's energy
// 24858 - Moonkin Form too: Thick Hide
class spell_ety_dru_form_talents : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_form_talents);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_HEART_OF_THE_WILD_R1, SPELL_ETY_DRU_HEART_OF_THE_WILD_BEAR, SPELL_ETY_DRU_HEART_OF_THE_WILD_CAT });
    }

    // before the core empties the energy bar
    void HandleBeforeRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (aurEff->GetMiscValue() == FORM_CAT)
            EtyDruFurorLeaveCat(GetTarget());
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes mode)
    {
        if (aurEff->GetMiscValue() == FORM_CAT)
            EtyDruFurorEnterCat(GetTarget());
        else if (aurEff->GetMiscValue() == FORM_BEAR || aurEff->GetMiscValue() == FORM_DIREBEAR)
            EtyDruFurorBear(GetTarget(), true);

        HandleApplyOrRemove(aurEff, mode);
    }

    void HandleRemove(AuraEffect const* aurEff, AuraEffectHandleModes mode)
    {
        if (aurEff->GetMiscValue() == FORM_BEAR || aurEff->GetMiscValue() == FORM_DIREBEAR)
            EtyDruFurorBear(GetTarget(), false);

        HandleApplyOrRemove(aurEff, mode);
    }

    // on removal the unit already stands in its next form (or none)
    void HandleApplyOrRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        EtyDruUpdateHeartOfTheWild(GetTarget());
        EtyDruStartFormTalents(GetTarget());
    }

    void Register() override
    {
        OnEffectRemove += AuraEffectRemoveFn(spell_ety_dru_form_talents::HandleBeforeRemove, EFFECT_0, SPELL_AURA_MOD_SHAPESHIFT, AURA_EFFECT_HANDLE_REAL);
        AfterEffectApply += AuraEffectApplyFn(spell_ety_dru_form_talents::HandleApply, EFFECT_0, SPELL_AURA_MOD_SHAPESHIFT, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_form_talents::HandleRemove, EFFECT_0, SPELL_AURA_MOD_SHAPESHIFT, AURA_EFFECT_HANDLE_REAL);
    }
};

// 17003, 17004, 17005, 17006, 24894 - Heart of the Wild: the talent learned, ranked up or lost while in a form (after
// ForeverCore's classic_talent_dru_heart_of_the_wild)
class spell_ety_dru_heart_of_the_wild : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_heart_of_the_wild);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_HEART_OF_THE_WILD_R1, SPELL_ETY_DRU_HEART_OF_THE_WILD_BEAR, SPELL_ETY_DRU_HEART_OF_THE_WILD_CAT });
    }

    void HandleApplyOrRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        EtyDruUpdateHeartOfTheWild(GetTarget());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_dru_heart_of_the_wild::HandleApplyOrRemove, EFFECT_2, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_heart_of_the_wild::HandleApplyOrRemove, EFFECT_2, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 16929, 16930, 16931 - Thick Hide, 17002, 24866 - Feral Swiftness, 1328829 - Poised: learned, ranked up or lost while in a form
class spell_ety_dru_form_talent_changed : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_form_talent_changed);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_THICK_HIDE_ARMOR, SPELL_ETY_DRU_FERAL_SWIFTNESS_SPEED, SPELL_ETY_DRU_FORM_WATCH, SPELL_ETY_DRU_POISED_COST });
    }

    void HandleChange(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        EtyDruStartFormTalents(GetTarget());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_dru_form_talent_changed::HandleChange, EFFECT_ALL, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_form_talent_changed::HandleChange, EFFECT_ALL, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1411004 - Form Talents (a row of this realm)
class spell_ety_dru_form_watch : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_form_watch);

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        EtyDruUpdateFormTalents(GetTarget());
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_dru_form_watch::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// Improved Starfire: "Your Starfire spell has a $s2% chance to stun its target for $16922d."
// The stun is the talent's own proc effect, but its proc chance is 100 and it names no spell: the chance sits in the
// effect's value. Starfire and the chance are checked here (as ForeverCore's classic_spell_dru_improved_starfire does).
// 16850, 16923 - Improved Starfire
class spell_ety_dru_improved_starfire : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_improved_starfire);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        AuraEffect const* chance = GetEffect(EFFECT_1);
        Unit* target = eventInfo.GetActionTarget();
        if (!spellInfo || !chance || !target || target == GetTarget() || !target->IsAlive())
            return false;

        if (spellInfo->SpellFamilyName != SPELLFAMILY_DRUID || !(spellInfo->SpellFamilyFlags[0] & ETY_DRU_FLAG0_STARFIRE))
            return false;

        return roll_chance_i(chance->GetAmount());
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_dru_improved_starfire::CheckProc);
    }
};

// Blood Frenzy: "Gives you a $m1% chance to gain an additional $/10;16959s1 Rage any time you get a critical strike while in
// Bear Form or Dire Bear Form. In addition, your non-periodic critical strikes from Cat Form abilities that generate Combo
// Points have a $m2% chance to add an additional Combo Point." (shape after ForeverCore's classic_talent_dru_blood_frenzy)
// 16958, 16961 - Blood Frenzy
class spell_ety_dru_blood_frenzy : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_blood_frenzy);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY) && ValidateSpellInfo({ SPELL_ETY_DRU_BLOOD_FRENZY_RAGE });
    }

    static bool GeneratesComboPoints(SpellInfo const* spellInfo)
    {
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            if (spellInfo->GetEffect(SpellEffIndex(i)).IsEffect(SPELL_EFFECT_ADD_COMBO_POINTS))
                return true;

        return false;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (!(eventInfo.GetHitMask() & PROC_HIT_CRITICAL) || !eventInfo.GetActionTarget())
            return false;

        switch (GetTarget()->GetShapeshiftForm())
        {
            case FORM_BEAR:
            case FORM_DIREBEAR:
                return true;
            case FORM_CAT:
            {
                SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
                return GetTarget()->GetTypeId() == TYPEID_PLAYER && spellInfo && !(eventInfo.GetTypeMask() & PROC_FLAG_DONE_PERIODIC)
                    && GeneratesComboPoints(spellInfo);
            }
            default:
                return false;
        }
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* druid = GetTarget();
        if (druid->GetShapeshiftForm() == FORM_CAT)
        {
            AuraEffect const* comboChance = GetEffect(EFFECT_1);
            if (comboChance && roll_chance_i(comboChance->GetAmount()))
                druid->AddComboPoints(eventInfo.GetActionTarget(), 1);

            return;
        }

        if (roll_chance_i(aurEff->GetAmount()))
            druid->CastSpell(druid, SPELL_ETY_DRU_BLOOD_FRENZY_RAGE, aurEff);
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well: rage twice.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_dru_blood_frenzy::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_dru_blood_frenzy::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_dru_blood_frenzy::Quiet, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// Natural Reaction: "gives you a $m2% chance to gain ${$417053m1/10} Rage each time you dodge." (after ForeverCore's
// classic_talent_dru_natural_reaction)
// 417051, 1400039, 1400040, 1400041, 1400042 - Natural Reaction
class spell_ety_dru_natural_reaction : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_natural_reaction);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_NATURAL_REACTION_RAGE });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        return (eventInfo.GetHitMask() & PROC_HIT_DODGE) && roll_chance_i(aurEff->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_DRU_NATURAL_REACTION_RAGE, aurEff);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_dru_natural_reaction::CheckProc, EFFECT_1, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_dru_natural_reaction::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// Eclipse: "your Wrath spell reduces the cast time of your next 2 Starfire spells by ${$m2/-1000}.2 sec. Stores up to
// $408255u charges. Lasts $408255d." The 2 is effect 0 of the rank's helper spell. Each Wrath that hits adds that many
// stacks of 408255 (its text: "Your next $m2 Starfire casts have ${$m1/$m2/1000}.1 sec reduced cast time": both values
// grow with the stacks). Shape after ForeverCore's classic_talent_dru_eclipse.
// 408248, 1400026, 1400027 - Eclipse
class spell_ety_dru_eclipse : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_eclipse);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY) && ValidateSpellInfo({ SPELL_ETY_DRU_ECLIPSE,
            SPELL_ETY_DRU_ECLIPSE_HELPER_R1, SPELL_ETY_DRU_ECLIPSE_HELPER_R2, SPELL_ETY_DRU_ECLIPSE_HELPER_R3 });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_DRUID && (spellInfo->SpellFamilyFlags[0] & ETY_DRU_FLAG0_WRATH);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* druid = GetTarget();
        AuraEffect const* reduction = GetEffect(EFFECT_1);
        int32 charges = 0;
        for (uint32 helper : { uint32(SPELL_ETY_DRU_ECLIPSE_HELPER_R3), uint32(SPELL_ETY_DRU_ECLIPSE_HELPER_R2), uint32(SPELL_ETY_DRU_ECLIPSE_HELPER_R1) })
        {
            if (AuraEffect const* perWrath = druid->GetAuraEffect(helper, EFFECT_0))
            {
                charges = perWrath->GetAmount();
                break;
            }
        }

        if (!reduction || charges <= 0)
            return;

        SpellInfo const* buffInfo = sSpellMgr->AssertSpellInfo(SPELL_ETY_DRU_ECLIPSE);
        Aura* buff = druid->GetAura(SPELL_ETY_DRU_ECLIPSE, druid->GetGUID());
        uint32 stacks = buff ? buff->GetStackAmount() : 0;
        uint32 newStacks = stacks + uint32(charges);
        if (buffInfo->StackAmount)
            newStacks = std::min<uint32>(newStacks, buffInfo->StackAmount);

        if (!buff)
        {
            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(reduction->GetAmount());
            druid->CastSpell(druid, SPELL_ETY_DRU_ECLIPSE, args);
            buff = druid->GetAura(SPELL_ETY_DRU_ECLIPSE, druid->GetGUID());
            if (!buff)
                return;
        }

        if (buff->GetStackAmount() != newStacks)
            buff->SetStackAmount(uint8(newStacks));

        buff->RefreshDuration();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_dru_eclipse::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_dru_eclipse::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 408255 - Eclipse (the buff). Its effects are plain dummies, so nothing shortened Starfire. While it is up the druid gets
// a flat cast time modifier for Starfire of one charge's worth (the effect's value is per charge times the stacks); the
// client is told too, so the cast bar and tooltip agree. The data also gives the buff a proc charge on any harmful spell,
// which would end it on the next Wrath: it never procs, the Starfire script takes the stacks. (After ForeverCore's
// classic_talent_dru_eclipse_buff.)
class spell_ety_dru_eclipse_buff : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_eclipse_buff);

    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        return false;
    }

    void CalculateSpellMod(AuraEffect const* aurEff, SpellModifier*& spellMod)
    {
        if (!spellMod)
        {
            spellMod = new SpellModifier(GetAura());
            spellMod->op = SPELLMOD_CASTING_TIME;
            spellMod->type = SPELLMOD_FLAT;
            spellMod->spellId = GetId();
            spellMod->mask = flag96(ETY_DRU_FLAG0_STARFIRE, 0, 0);
        }

        spellMod->value = aurEff->GetAmount() / std::max<int32>(GetStackAmount(), 1);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_dru_eclipse_buff::CheckProc);
        DoEffectCalcSpellMod += AuraEffectCalcSpellModFn(spell_ety_dru_eclipse_buff::CalculateSpellMod, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 2912, 8949, 8950, 8951, 9875, 9876, 25298 - Starfire: a Starfire begun under Eclipse uses up one of its stacks
// (after ForeverCore's classic_talent_dru_eclipse_starfire)
class spell_ety_dru_starfire_eclipse : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_starfire_eclipse);

    // the first check is the one made when the cast begins
    SpellCastResult CheckCast()
    {
        if (!_checked)
        {
            _checked = true;
            _usesCharge = GetCaster()->HasAura(SPELL_ETY_DRU_ECLIPSE, GetCaster()->GetGUID());
        }

        return SPELL_CAST_OK;
    }

    void HandleAfterCast()
    {
        if (!_usesCharge)
            return;

        Unit* caster = GetCaster();
        if (Aura* buff = caster->GetAura(SPELL_ETY_DRU_ECLIPSE, caster->GetGUID()))
            buff->ModStackAmount(-1);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_dru_starfire_eclipse::CheckCast);
        AfterCast += SpellCastFn(spell_ety_dru_starfire_eclipse::HandleAfterCast);
    }

    bool _checked = false;
    bool _usesCharge = false;
};

// Dreamstate: "When you cast Innervate on a target other than yourself, you gain $s1% of the effect as well."
// The druid gets an Innervate of their own with both of its values scaled to $s1%.
// 29166 - Innervate
class spell_ety_dru_innervate : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_innervate);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_DREAMSTATE_R1 });
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || target == caster)
            return;

        AuraEffect const* share = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_DREAMSTATE_R1, EFFECT_0);
        if (!share || share->GetAmount() <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellMod(SPELLVALUE_BASE_POINT0, CalculatePct(GetSpellInfo()->GetEffect(EFFECT_0).CalcValue(caster), share->GetAmount()));
        args.AddSpellMod(SPELLVALUE_BASE_POINT1, CalculatePct(GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(caster), share->GetAmount()));
        caster->CastSpell(caster, GetSpellInfo()->Id, args);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_dru_innervate::HandleAfterHit);
    }
};

// King of the Jungle: "Tiger's Fury now instantly grants you $s1 Energy." (after ForeverCore's
// classic_talent_dru_king_of_the_jungle)
// 5217 - Tiger's Fury
class spell_ety_dru_king_of_the_jungle : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_king_of_the_jungle);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_KING_OF_THE_JUNGLE, SPELL_ETY_DRU_KING_OF_THE_JUNGLE_ENERGIZE });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        AuraEffect const* talent = caster->GetAuraEffect(SPELL_ETY_DRU_KING_OF_THE_JUNGLE, EFFECT_0);
        if (!talent || talent->GetAmount() <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(talent->GetAmount());
        caster->CastSpell(caster, SPELL_ETY_DRU_KING_OF_THE_JUNGLE_ENERGIZE, args);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_dru_king_of_the_jungle::HandleAfterCast);
    }
};

// Ferocious Bite: "converts each extra point of energy into ${$m2/100}.1 additional damage." Predatory Discipline: "Your
// Ferocious Bite ability no longer converts extra Energy into damage, but still deals extra damage based on your excess
// Energy."
// The core's own Ferocious Bite rule (Spell::EffectSchoolDMG) runs right after this hook: it would turn up to 30 of the
// energy into damage by its own factor and adds the attack power part. The script converts the energy first, by the
// row's factor, and leaves the bar empty, so the core's rule finds nothing to convert. With Predatory Discipline the
// energy is given back once the cast is done.
// 1328618, 22568, 22827, 22828, 22829, 31018 - Ferocious Bite
class spell_ety_dru_ferocious_bite : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_ferocious_bite);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsEffect(SPELL_EFFECT_DUMMY) && ValidateSpellInfo({ SPELL_ETY_DRU_PREDATORY_DISCIPLINE });
    }

    void HandleLaunch(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        int32 energy = caster->GetPower(POWER_ENERGY);
        if (energy <= 0)
            return;

        SetEffectValue(GetEffectValue() + CalculatePct(energy, GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(caster)));
        caster->SetPower(POWER_ENERGY, 0);

        if (caster->HasAura(SPELL_ETY_DRU_PREDATORY_DISCIPLINE))
            _keptEnergy += energy;
    }

    void HandleAfterCast()
    {
        if (_keptEnergy > 0)
            GetCaster()->ModifyPower(POWER_ENERGY, _keptEnergy);
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_dru_ferocious_bite::HandleLaunch, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        AfterCast += SpellCastFn(spell_ety_dru_ferocious_bite::HandleAfterCast);
    }

    int32 _keptEnergy = 0;
};

// Lacerate: "plus $s2% weapon damage per existing application of Lacerate on the target."
// The applications are counted before this cast adds its own; the weapon damage is Forever's own spell for it (414647).
// 1328617, 1328616, 414644, 1235826, 1235827 - Lacerate
class spell_ety_dru_lacerate : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_lacerate);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_LACERATE_WEAPON_DAMAGE });
    }

    void CountApplications(SpellMissInfo missInfo)
    {
        _applications = 0;
        Unit* target = GetHitUnit();
        if (missInfo != SPELL_MISS_NONE || !target)
            return;

        if (AuraEffect const* bleed = target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_DRUID, 0, ETY_DRU_FLAG1_LACERATE, 0, GetCaster()->GetGUID()))
            _applications = bleed->GetBase()->GetStackAmount();
    }

    void HandleWeaponDamage(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        if (!_applications || !target)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(GetEffectValue() * int32(_applications));
        GetCaster()->CastSpell(target, SPELL_ETY_DRU_LACERATE_WEAPON_DAMAGE, args);
    }

    void Register() override
    {
        BeforeHit += BeforeSpellHitFn(spell_ety_dru_lacerate::CountApplications);
        OnEffectHitTarget += SpellEffectFn(spell_ety_dru_lacerate::HandleWeaponDamage, EFFECT_1, SPELL_EFFECT_DUMMY);
    }

    uint32 _applications = 0;
};

// Entangling Roots: "You may [have up to ${$17245m1+1} targets][only have 1 target] Rooted at a time." (Overgrowth:
// "Increases the maximum number of targets you may have affected by Entangling Roots by $s1.")
// After ForeverCore's classic_spell_dru_entangling_roots_limit: each druid's rooted targets are kept in the order they
// were rooted; a new one beyond the limit takes the Roots off the oldest.
// 339, 1062, 5195, 5196, 9852, 9853 - Entangling Roots
class spell_ety_dru_entangling_roots : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_entangling_roots);

    struct RootedTarget
    {
        ObjectGuid Target;
        uint32 SpellId;
    };

    static std::mutex _lock;
    static std::unordered_map<ObjectGuid, std::vector<RootedTarget>> _rootedByCaster;

    void AfterApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* druid = GetCaster();
        if (!druid)
            return;

        uint32 limit = 1;
        if (AuraEffect const* overgrowth = druid->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_OVERGROWTH_R1, EFFECT_0))
            limit += uint32(std::max(overgrowth->GetAmount(), 0));

        ObjectGuid targetGuid = GetTarget()->GetGUID();
        std::vector<RootedTarget> released;
        {
            std::lock_guard<std::mutex> guard(_lock);
            std::vector<RootedTarget>& rooted = _rootedByCaster[druid->GetGUID()];
            std::erase_if(rooted, [&](RootedTarget const& entry) { return entry.Target == targetGuid; });
            rooted.push_back({ targetGuid, GetId() });
            while (rooted.size() > limit)
            {
                released.push_back(rooted.front());
                rooted.erase(rooted.begin());
            }
        }

        // removing them runs their AfterRemove, which takes the lock: so outside of it
        for (RootedTarget const& entry : released)
            if (Unit* oldTarget = ObjectAccessor::GetUnit(*druid, entry.Target))
                oldTarget->RemoveAurasDueToSpell(entry.SpellId, druid->GetGUID());
    }

    void AfterRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        ObjectGuid targetGuid = GetTarget()->GetGUID();
        uint32 spellId = GetId();

        std::lock_guard<std::mutex> guard(_lock);
        auto itr = _rootedByCaster.find(GetCasterGUID());
        if (itr == _rootedByCaster.end())
            return;

        std::erase_if(itr->second, [&](RootedTarget const& entry) { return entry.Target == targetGuid && entry.SpellId == spellId; });
        if (itr->second.empty())
            _rootedByCaster.erase(itr);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_dru_entangling_roots::AfterApply, EFFECT_0, SPELL_AURA_MOD_ROOT, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_entangling_roots::AfterRemove, EFFECT_0, SPELL_AURA_MOD_ROOT, AURA_EFFECT_HANDLE_REAL);
    }
};

std::mutex spell_ety_dru_entangling_roots::_lock;
std::unordered_map<ObjectGuid, std::vector<spell_ety_dru_entangling_roots::RootedTarget>> spell_ety_dru_entangling_roots::_rootedByCaster;

// Frenzied Regeneration: "Converts up to 10 Rage per second into health for $d. Each point of Rage is converted into $s1%
// health." The aura is a periodic trigger effect without a trigger spell; the heal spell 22845 is in the data with no value.
// After ForeverCore's classic_spell_dru_frenzied_regeneration, with the realm's number: $s1% of maximum health per point.
// 22842 - Frenzied Regeneration
class spell_ety_dru_frenzied_regeneration : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_frenzied_regeneration);

    static constexpr int32 RAGE_PER_TICK = 100;     // "up to 10 Rage per second"; power values are in tenths

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_FRENZIED_REGENERATION_HEAL });
    }

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        PreventDefaultAction();

        Unit* druid = GetTarget();
        int32 rage = std::min<int32>(RAGE_PER_TICK, druid->GetPower(POWER_RAGE));
        if (rage < 10)
            return;

        rage -= rage % 10;
        druid->ModifyPower(POWER_RAGE, -rage);

        int32 heal = int32(druid->CountPctFromMaxHealth(aurEff->GetAmount() * (rage / 10)));
        if (heal <= 0)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(heal);
        druid->CastSpell(druid, SPELL_ETY_DRU_FRENZIED_REGENERATION_HEAL, args);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_dru_frenzied_regeneration::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

// Bloom: "When your Rejuvenation or Regrowth spell expires due to its duration, the target is instantly healed for an
// amount equal to $s1% of your Spirit. If either spell expires due to being dispelled, the target is healed for $s2% of
// your Spirit instead." (shape after ForeverCore's classic_spell_dru_bloom; the realm has no heal spell for it, so the heal
// is logged as Bloom's own)
// Rejuvenation and Regrowth, every rank, and their Enhanced Restoration versions
class spell_ety_dru_bloom : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_bloom);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        SpellInfo const* bloom = sSpellMgr->GetSpellInfo(SPELL_ETY_DRU_BLOOM);
        return bloom && bloom->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        SpellEffIndex talentEffect;
        switch (GetTargetApplication()->GetRemoveMode())
        {
            case AURA_REMOVE_BY_EXPIRE:
                talentEffect = EFFECT_0;
                break;
            case AURA_REMOVE_BY_ENEMY_SPELL:
                talentEffect = EFFECT_1;
                break;
            default:
                return;
        }

        Unit* druid = GetCaster();
        Unit* target = GetTarget();
        if (!druid || !target->IsAlive())
            return;

        AuraEffect const* talent = druid->GetAuraEffect(SPELL_ETY_DRU_BLOOM, talentEffect);
        if (!talent)
            return;

        int32 amount = int32(CalculatePct(druid->GetStat(STAT_SPIRIT), talent->GetAmount()));
        if (amount <= 0)
            return;

        SpellInfo const* bloom = talent->GetSpellInfo();
        HealInfo healInfo(druid, target, uint32(amount), bloom, bloom->GetSchoolMask());
        druid->HealBySpell(healInfo);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_bloom::HandleRemove, EFFECT_FIRST_FOUND, SPELL_AURA_PERIODIC_HEAL, AURA_EFFECT_HANDLE_REAL);
    }
};

// Damage rules that no aura effect of the realm's data can carry. They act only on a realm that runs Forever's classes.
//  - Rend and Tear (1223246 and its ranks): "Increases damage done by your melee abilities on Bleeding targets by $m1%."
//    (after ForeverCore's classic_unit_talent_warlock_druid)
//  - Tiger's Fury (5217): "Increases Physical damage done by $s1% for $d." Its one effect is a dummy aura.
class unit_ety_druid : public UnitScript
{
public:
    unit_ety_druid() : UnitScript("unit_ety_druid") { }

    static bool IsDruid(Unit const* attacker)
    {
        return attacker && attacker->GetTypeId() == TYPEID_PLAYER && attacker->GetClass() == CLASS_DRUID;
    }

    static int32 TigersFuryPct(Unit const* attacker)
    {
        AuraEffect const* fury = attacker->GetAuraEffect(SPELL_ETY_DRU_TIGERS_FURY, EFFECT_0);
        return fury && fury->GetAuraType() == SPELL_AURA_DUMMY ? fury->GetAmount() : 0;
    }

    void ModifyMeleeDamage(Unit* /*target*/, Unit* attacker, uint32& damage) override
    {
        if (!EternityRules::ForeverClasses() || !damage || !IsDruid(attacker))
            return;

        if (int32 pct = TigersFuryPct(attacker))
            AddPct(damage, pct);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (!EternityRules::ForeverClasses() || !target || !spellInfo || damage <= 0 || !IsDruid(attacker))
            return;

        if (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_NORMAL)
            if (int32 pct = TigersFuryPct(attacker))
                AddPct(damage, pct);

        if (spellInfo->DmgClass != SPELL_DAMAGE_CLASS_MELEE)
            return;

        AuraEffect const* rendAndTear = attacker->GetAuraEffectOfRankedSpell(SPELL_ETY_DRU_REND_AND_TEAR_R1, EFFECT_0);
        if (rendAndTear && rendAndTear->GetAmount() > 0 && target->HasAuraWithMechanic(1 << MECHANIC_BLEED))
            AddPct(damage, rendAndTear->GetAmount());
    }

    void ModifyPeriodicDamageAurasTick(Unit* /*target*/, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (!EternityRules::ForeverClasses() || !spellInfo || !damage || !IsDruid(attacker))
            return;

        if (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_NORMAL)
            if (int32 pct = TigersFuryPct(attacker))
                AddPct(damage, pct);
    }
};

// Swiftmend: "Instantly heals a target with your active Rejuvenation or Regrowth effect for an amount equal to the full
// duration of the periodic effect." The core's own Swiftmend rule (Spell::EffectHeal) heals for 4 ticks of Rejuvenation or
// 6 of Regrowth, takes any druid's effect and removes it; the realm's tooltip asks for every tick of the druid's own
// effect and speaks of no removal. The script does the heal in the core rule's place.
// (the shape after ForeverCore's classic_spell_dru_swiftmend, whose client text is the older "consumes ... 12 sec of
// Rejuvenation or 18 sec of Regrowth")
// 18562 - Swiftmend
class spell_ety_dru_swiftmend : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_swiftmend);

    // the druid's own Rejuvenation or Regrowth with the least time left, as the core picks
    static AuraEffect const* FindHot(Unit const* druid, Unit const* target)
    {
        AuraEffect const* best = nullptr;
        for (AuraEffect const* effect : target->GetAuraEffectsByType(SPELL_AURA_PERIODIC_HEAL))
        {
            SpellInfo const* spellInfo = effect->GetSpellInfo();
            if (effect->GetCasterGUID() != druid->GetGUID() || spellInfo->SpellFamilyName != SPELLFAMILY_DRUID)
                continue;

            if (!(spellInfo->SpellFamilyFlags[0] & (ETY_DRU_FLAG0_REJUVENATION | ETY_DRU_FLAG0_REGROWTH)))
                continue;

            if (!best || effect->GetBase()->GetDuration() < best->GetBase()->GetDuration())
                best = effect;
        }

        return best;
    }

    SpellCastResult CheckCast()
    {
        Unit* target = GetExplTargetUnit();
        if (!target || !FindHot(GetCaster(), target))
            return SPELL_FAILED_TARGET_AURASTATE;

        return SPELL_CAST_OK;
    }

    void HandleLaunch(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        AuraEffect const* hot = target ? FindHot(caster, target) : nullptr;
        if (!hot)
            return;

        PreventHitDefaultEffect(effIndex);

        int32 heal = GetEffectValue() + hot->GetAmount() * int32(hot->GetTotalTicks());
        heal = int32(target->SpellHealingBonusTaken(caster, GetSpellInfo(), uint32(std::max(heal, 0)), HEAL));
        SetHitHeal(GetHitHeal() + heal);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_dru_swiftmend::CheckCast);
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_dru_swiftmend::HandleLaunch, EFFECT_0, SPELL_EFFECT_HEAL);
    }
};

// Leader of the Pack: "While in Cat Form, Bear Form, or Dire Bear Form, the Leader of the Pack increases the Critical
// Strike chance of all party or raid members". The core casts 24932 when the druid takes a form; the script covers the
// talent learned or lost while already in one. (after ForeverCore's classic_talent_dru_leader_of_the_pack)
// 17007 - Leader of the Pack
class spell_ety_dru_leader_of_the_pack : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_leader_of_the_pack);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_DRU_LEADER_OF_THE_PACK });
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* druid = GetTarget();
        ShapeshiftForm form = druid->GetShapeshiftForm();
        if (form == FORM_NONE || druid->HasAura(SPELL_ETY_DRU_LEADER_OF_THE_PACK))
            return;

        SpellInfo const* aura = sSpellMgr->AssertSpellInfo(SPELL_ETY_DRU_LEADER_OF_THE_PACK);
        if (aura->Stances & (UI64LIT(1) << (form - 1)))
            druid->CastSpell(druid, SPELL_ETY_DRU_LEADER_OF_THE_PACK, aurEff);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_ETY_DRU_LEADER_OF_THE_PACK, GetTarget()->GetGUID());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_dru_leader_of_the_pack::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_dru_leader_of_the_pack::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 408120, 1238214, 1238215 - Wild Growth
// "Heals the target and their party for $o1 over $d. Party members must be
// within $a1 yards of target. The amount healed is applied quickly at first,
// and slows down as Wild Growth reaches its full duration."
class spell_ety_dru_wild_growth : public SpellScript
{
    PrepareSpellScript(spell_ety_dru_wild_growth);

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        // with an enemy selected the client sends that enemy: the heal is for the druid's own party then
        Unit* center = GetExplTargetUnit();
        if (!center || !GetCaster()->IsFriendlyTo(center))
            center = GetCaster();

        targets.remove_if([center](WorldObject* object)
        {
            Unit* unit = object->ToUnit();
            return !unit || (unit != center && !unit->IsInPartyWith(center));
        });

        // effect 1 holds the number of targets
        std::size_t const maxTargets = std::size_t(std::max(1, GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(GetCaster())));
        if (targets.size() > maxTargets)
        {
            targets.sort(Trinity::HealthPctOrderPred());
            targets.resize(maxTargets);
        }

        _targets = targets;
    }

    void SetTargets(std::list<WorldObject*>& targets)
    {
        targets = _targets;
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_dru_wild_growth::FilterTargets, EFFECT_0, TARGET_UNIT_DEST_AREA_ALLY);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_dru_wild_growth::SetTargets, EFFECT_1, TARGET_UNIT_DEST_AREA_ALLY);
    }

    std::list<WorldObject*> _targets;
};

class spell_ety_dru_wild_growth_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_wild_growth_aura);

    void SetTickHeal(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        // includes the caster's bonuses already
        _baseTick = float(amount);
    }

    void HandleTickUpdate(AuraEffect* aurEff)
    {
        // the first tick is 6% above the average, each next one 2% less
        float const bonus = 6.0f - 2.0f * (float(aurEff->GetTickNumber()) - 1.0f);
        aurEff->SetAmount(int32(_baseTick + CalculatePct(_baseTick, bonus)));
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_dru_wild_growth_aura::SetTickHeal, EFFECT_0, SPELL_AURA_PERIODIC_HEAL);
        OnEffectUpdatePeriodic += AuraEffectUpdatePeriodicFn(spell_ety_dru_wild_growth_aura::HandleTickUpdate, EFFECT_0, SPELL_AURA_PERIODIC_HEAL);
    }

    float _baseTick = 0.0f;
};

// 1079, 9492, 9493, 9752, 9894, 9896 - Rip
// "Damage increases per combo point and by your Attack Power". The row has the
// combo point part only. Attack power: 1.14% a tick for each combo point, up to
// four, measured from Forever's combat logs on every rank
// (github.com/wowsims/forever, EV-0031 to EV-0036 and EV-0210).
// After ForeverCore's classic_spell_dru_rip.
class spell_ety_dru_rip : public AuraScript
{
    PrepareAuraScript(spell_ety_dru_rip);

    static constexpr uint8 MaxComboPoints = 4;

    void CalculateAmount(AuraEffect const* aurEff, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;

        Player* druid = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!druid)
            return;

        float const attackPower = druid->GetTotalAttackPowerValue(BASE_ATTACK);
        float const bonus = attackPower * float(std::min(druid->GetComboPoints(), MaxComboPoints)) * 0.0114f;
        if (EternityRules::ForeverClasses())
            aurEff->AddPeriodicAmount(amount, bonus);
        else
            amount += int32(bonus);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_dru_rip::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

void AddSC_eternity_druid_spell_scripts()
{
    RegisterSpellScript(spell_ety_dru_form_talents);
    RegisterSpellScript(spell_ety_dru_heart_of_the_wild);
    RegisterSpellScript(spell_ety_dru_form_talent_changed);
    RegisterSpellScript(spell_ety_dru_form_watch);
    RegisterSpellScript(spell_ety_dru_improved_starfire);
    RegisterSpellScript(spell_ety_dru_blood_frenzy);
    RegisterSpellScript(spell_ety_dru_natural_reaction);
    RegisterSpellScript(spell_ety_dru_eclipse);
    RegisterSpellScript(spell_ety_dru_eclipse_buff);
    RegisterSpellScript(spell_ety_dru_starfire_eclipse);
    RegisterSpellScript(spell_ety_dru_innervate);
    RegisterSpellScript(spell_ety_dru_king_of_the_jungle);
    RegisterSpellScript(spell_ety_dru_ferocious_bite);
    RegisterSpellScript(spell_ety_dru_lacerate);
    RegisterSpellScript(spell_ety_dru_entangling_roots);
    RegisterSpellScript(spell_ety_dru_frenzied_regeneration);
    RegisterSpellScript(spell_ety_dru_bloom);
    RegisterSpellScript(spell_ety_dru_swiftmend);
    RegisterSpellScript(spell_ety_dru_rip);
    RegisterSpellScript(spell_ety_dru_leader_of_the_pack);
    RegisterSpellAndAuraScriptPair(spell_ety_dru_wild_growth, spell_ety_dru_wild_growth_aura);
    new unit_ety_druid();
}
