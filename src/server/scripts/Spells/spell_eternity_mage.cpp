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
 * Scripts for the mage spells of the Eternity realm (WoW: Forever's class design).
 * Every script here is bound in eternityworld.spell_script_names only, so none of them runs on Centurion.
 * Scriptnames in this file are prefixed with "spell_ety_mage_".
 */

#include "ScriptMgr.h"
#include "Bag.h"
#include "CellImpl.h"
#include "DBCStructure.h"
#include "EternityClassRules.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "LootMgr.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "Timer.h"
#include "Unit.h"
#include "WorldSession.h"
#include <algorithm>
#include <deque>
#include <vector>

enum EternityMageSpells
{
    SPELL_ETY_MAGE_CONE_OF_COLD_R5              = 10161,
    SPELL_ETY_MAGE_FIRE_POWER_R1                = 11124,
    SPELL_ETY_MAGE_WINTERS_CHILL_TALENT_R1      = 11180,
    SPELL_ETY_MAGE_IMPROVED_BLIZZARD_R1         = 11185,
    SPELL_ETY_MAGE_COLD_SNAP                    = 12472,
    SPELL_ETY_MAGE_CHILLED                      = 12484,
    SPELL_ETY_MAGE_WINTERS_CHILL                = 12579,
    SPELL_ETY_MAGE_COUNTERSPELL_SILENCED        = 18469,
    SPELL_ETY_MAGE_ARCANE_BLAST_BUFF            = 400573,
    SPELL_ETY_MAGE_COMBUSTION_BUFF              = 28682,
    SPELL_ETY_MAGE_MISSILE_BARRAGE              = 400589,
    SPELL_ETY_MAGE_LIVING_BOMB_EXPLOSION        = 400614,
    SPELL_ETY_MAGE_HEATING_UP                   = 400625,
    SPELL_ETY_MAGE_FINGERS_OF_FROST_TALENT_R1   = 400647,
    SPELL_ETY_MAGE_FINGERS_OF_FROST             = 400669,
    SPELL_ETY_MAGE_TEMPORAL_BEACON              = 400735,
    SPELL_ETY_MAGE_FROZEN_ORB_PERIODIC          = 440804,
    SPELL_ETY_MAGE_FROZEN_ORB_DAMAGE            = 440809,
    SPELL_ETY_MAGE_FRIGID_POWER                 = 1326891,
    SPELL_ETY_MAGE_TEMPORAL_BEACON_HELPER       = 1410053, // effects 4 to 6 of Temporal Beacon
    SPELL_ETY_MAGE_ARCANE_SURGE_HELPER          = 1410083  // effect 4 of Arcane Surge
};

// SpellFamilyFlags of the realm's mage spells
enum EternityMageFamilyFlags
{
    // [0]
    ETY_MAGE_FLAG0_FIREBALL         = 0x00000001,
    ETY_MAGE_FLAG0_FIRE_BLAST       = 0x00000002,
    ETY_MAGE_FLAG0_SCORCH           = 0x00000010,
    ETY_MAGE_FLAG0_FROSTBOLT        = 0x00000020,
    ETY_MAGE_FLAG0_COUNTERSPELL     = 0x00004000,
    ETY_MAGE_FLAG0_CHILL            = 0x00100000,   // every spell that applies a Chill
    ETY_MAGE_FLAG0_IGNITE           = 0x08000000,
    ETY_MAGE_FLAG0_ARCANE_BLAST     = 0x20000000,
    ETY_MAGE_FLAG0_NUKE             = 0x40000000,   // Fireball, Frostbolt, Scorch, Arcane Blast, Arcane Wrath ...

    // [1]
    ETY_MAGE_FLAG1_FROSTFIRE_BOLT   = 0x00001000,
    ETY_MAGE_FLAG1_ARCANE_WRATH     = 0x00008000    // shared with Arcane Barrage; Arcane Wrath also has FLAG0_NUKE
};

enum EternityMageMisc
{
    // Cone of Cold's tooltip: "slowed by an additional 10% for an additional 3 sec" (the row carries only the target count)
    ETY_MAGE_CONE_OF_COLD_EXTRA_SLOW        = 10,
    ETY_MAGE_CONE_OF_COLD_EXTRA_DURATION    = 3 * IN_MILLISECONDS
};

namespace
{
    // What a direct damage effect gains from extra spell power, to be added to its base value during launch:
    // the same coefficient Unit::SpellDamageBonusDone uses for the spell's own spell power.
    int32 EtyMageBonusFromSpellPower(Unit* caster, SpellInfo const* spellInfo, SpellEffectInfo const& spellEffectInfo, int32 spellPower)
    {
        float coeff = spellEffectInfo.BonusMultiplier;
        if (SpellBonusEntry const* bonus = sSpellMgr->GetSpellBonusData(spellInfo->Id))
            coeff = bonus->direct_damage;
        else if (spellInfo->DmgClass == SPELL_DAMAGE_CLASS_NONE)
            return 0;

        if (coeff < 0.f)
            coeff = caster->CalculateDefaultCoefficient(spellInfo, SPELL_DIRECT_DAMAGE);

        float factorMod = caster->CalculateSpellpowerCoefficientLevelPenalty(spellInfo);
        if (Player* modOwner = caster->GetSpellModOwner())
        {
            coeff *= 100.0f;
            modOwner->ApplySpellMod(spellInfo->Id, SPELLMOD_BONUS_MULTIPLIER, coeff);
            coeff /= 100.0f;
        }

        return int32(spellPower * coeff * factorMod);
    }

    // Puts the caster's Temporal Beacon on the target for the given time. A beacon that already runs longer keeps its time.
    void EtyMageApplyTemporalBeacon(Unit* caster, Unit* target, int32 duration)
    {
        int32 previous = 0;
        if (Aura const* old = target->GetAura(SPELL_ETY_MAGE_TEMPORAL_BEACON, caster->GetGUID()))
            previous = old->GetDuration();

        caster->CastSpell(target, SPELL_ETY_MAGE_TEMPORAL_BEACON, true);

        if (Aura* beacon = target->GetAura(SPELL_ETY_MAGE_TEMPORAL_BEACON, caster->GetGUID()))
        {
            duration = std::max(duration, previous);
            if (duration > 0 && duration != beacon->GetDuration())
            {
                beacon->SetMaxDuration(duration);
                beacon->SetDuration(duration);
            }
        }
    }
}

// 12579 Winter's Chill is put on by Frostbolt (the talent's proc) and by a Fingers of Frost empowered Ice Lance
// (spell_ety_mage_ice_lance). Cone of Cold spends it.
// 120, 8492, 10159, 10160, 10161 - Cone of Cold
class spell_ety_mage_cone_of_cold : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_cone_of_cold);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_CONE_OF_COLD_R5, SPELL_ETY_MAGE_WINTERS_CHILL });
    }

    // "The first $s3 targets hit by this cone": the ones nearest to the mage. Only rank 5 carries the number;
    // the tooltips of the other ranks print rank 5's.
    void SelectDeepChilled(std::list<WorldObject*>& targets)
    {
        Unit* caster = GetCaster();
        SpellInfo const* source = GetSpellInfo();
        if (!source->GetEffect(EFFECT_2).IsEffect(SPELL_EFFECT_DUMMY))
            source = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_CONE_OF_COLD_R5);

        int32 count = source->GetEffect(EFFECT_2).CalcValue(caster);
        if (count <= 0)
            return;

        std::vector<WorldObject*> sorted(targets.begin(), targets.end());
        std::sort(sorted.begin(), sorted.end(), [caster](WorldObject const* left, WorldObject const* right)
        {
            return caster->GetExactDistSq(left) < caster->GetExactDistSq(right);
        });

        for (std::size_t i = 0; i < sorted.size() && i < std::size_t(count); ++i)
            _deepChilled.insert(sorted[i]->GetGUID());
    }

    // Winter's Chill: the cone "gains an additional $s3% of your spell damage" per stack against this target
    void HandleLaunch(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        AuraEffect const* winterChill = target->GetAuraEffect(SPELL_ETY_MAGE_WINTERS_CHILL, EFFECT_1, caster->GetGUID());
        if (!winterChill || winterChill->GetAmount() <= 0)
            return;

        int32 spellPower = caster->SpellBaseDamageBonusDone(GetSpellInfo()->GetSchoolMask());
        if (spellPower > 0)
            SetEffectValue(GetEffectValue() + CalculatePct(spellPower, winterChill->GetAmount()));
    }

    void HandleAfterHit()
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        if (_deepChilled.count(target->GetGUID()))
        {
            if (Aura* slow = GetHitAura())
            {
                if (AuraEffect* slowEffect = slow->GetEffect(EFFECT_0))
                    slowEffect->ChangeAmount(slowEffect->GetAmount() - ETY_MAGE_CONE_OF_COLD_EXTRA_SLOW);

                slow->SetMaxDuration(slow->GetMaxDuration() + ETY_MAGE_CONE_OF_COLD_EXTRA_DURATION);
                slow->SetDuration(slow->GetDuration() + ETY_MAGE_CONE_OF_COLD_EXTRA_DURATION);
            }
        }

        // "your next Cone of Cold": the damage is already worked out, the debuff is spent
        target->RemoveAurasDueToSpell(SPELL_ETY_MAGE_WINTERS_CHILL, GetCaster()->GetGUID());
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_mage_cone_of_cold::SelectDeepChilled, EFFECT_0, TARGET_UNIT_CONE_ENEMY_24);
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_mage_cone_of_cold::HandleLaunch, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
        AfterHit += SpellHitFn(spell_ety_mage_cone_of_cold::HandleAfterHit);
    }

    GuidSet _deepChilled;
};

// 11180, 28592, 28593, 1400105, 1400106 - Winter's Chill
class spell_ety_mage_winters_chill : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_winters_chill);

    // "Frostbolt's chance is reduced for ranks with shorter base cast times": in proportion to the highest rank's
    static float GetFrostboltChanceScale(SpellInfo const* frostbolt)
    {
        SpellInfo const* highest = sSpellMgr->GetSpellInfo(sSpellMgr->GetLastSpellInChain(frostbolt->Id));
        if (!highest || !highest->CastTimeEntry || !frostbolt->CastTimeEntry || highest->CastTimeEntry->Base <= 0)
            return 1.0f;

        return std::clamp(float(frostbolt->CastTimeEntry->Base) / float(highest->CastTimeEntry->Base), 0.0f, 1.0f);
    }

    // The talent's effect 0 triggers 12579 on its own; this is the chance (effect 1). Ice Lance is done in its own script
    // because it only counts when Fingers of Frost empowered it, which is known at its cast, not at its hit.
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_MAGE || !(spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_FROSTBOLT))
            return false;

        AuraEffect const* chance = GetEffect(EFFECT_1);
        if (!chance)
            return false;

        return roll_chance_f(float(chance->GetAmount()) * GetFrostboltChanceScale(spellInfo));
    }

    // The talent's row has one proc charge; a passive that spent it would remove itself.
    void KeepCharge(ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well: two stacks a hit.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_winters_chill::CheckProc);
        DoPrepareProc += AuraProcFn(spell_ety_mage_winters_chill::KeepCharge);
        OnEffectProc += AuraEffectProcFn(spell_ety_mage_winters_chill::Quiet, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 400669 - Fingers of Frost (the buff)
class spell_ety_mage_fingers_of_frost_buff : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_fingers_of_frost_buff);

public:
    static constexpr char const ScriptName[] = "spell_ety_mage_fingers_of_frost_buff";

    // The spell whose Chill granted the buff must not spend a charge of it: an instant spell hits, and so grants,
    // before its own cast event is handed to the proc system.
    void SetGrantedBy(Spell const* spell)
    {
        _grantedBy = spell;
        _grantedAt = GameTime::GetGameTimeMS();
    }

private:
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (_grantedBy && eventInfo.GetProcSpell() == _grantedBy && GameTime::GetGameTimeMS() == _grantedAt)
            return false;

        _grantedBy = nullptr;
        return true;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_fingers_of_frost_buff::CheckProc);
    }

    Spell const* _grantedBy = nullptr;  // compared only, never dereferenced
    uint32 _grantedAt = 0;
};

namespace
{
    // Gives the mage the Fingers of Frost buff with the number of charges the talent's effect 0 holds
    void EtyMageGrantFingersOfFrost(Unit* mage, AuraEffect const* talentCharges, Spell const* grantedBy)
    {
        mage->CastSpell(mage, SPELL_ETY_MAGE_FINGERS_OF_FROST, talentCharges);

        if (Aura* buff = mage->GetAura(SPELL_ETY_MAGE_FINGERS_OF_FROST))
        {
            buff->SetCharges(uint8(std::max(talentCharges->GetAmount(), 1)));
            if (spell_ety_mage_fingers_of_frost_buff* script = buff->GetScript<spell_ety_mage_fingers_of_frost_buff>(spell_ety_mage_fingers_of_frost_buff::ScriptName))
                script->SetGrantedBy(grantedBy);
        }
    }
}

// 400647, 1400107 - Fingers of Frost
class spell_ety_mage_fingers_of_frost : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_fingers_of_frost);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_FINGERS_OF_FROST });
    }

    // "Gives your Chill effects a $s2% chance"
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_MAGE || !(spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_CHILL))
            return false;

        AuraEffect const* chance = GetEffect(EFFECT_1);
        return chance && roll_chance_i(chance->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        EtyMageGrantFingersOfFrost(GetTarget(), aurEff, eventInfo.GetProcSpell());
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_fingers_of_frost::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_mage_fingers_of_frost::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1312002, 400640, 1240044, 1240045, 1240046, 1240047 - Ice Lance
class spell_ety_mage_ice_lance : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_ice_lance);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsEffect(SPELL_EFFECT_DUMMY)
            && ValidateSpellInfo({ SPELL_ETY_MAGE_FINGERS_OF_FROST, SPELL_ETY_MAGE_WINTERS_CHILL, SPELL_ETY_MAGE_WINTERS_CHILL_TALENT_R1 });
    }

    // Frozen is judged when the lance leaves: the Fingers of Frost charge is spent by this cast before the lance lands.
    // A target the core sees as Frozen (it is, or the Fingers of Frost buff makes it count as Frozen) is already tripled by
    // the core's own Ice Lance rule (Unit::SpellDamagePctDone, icon 186).
    void HandleLaunch(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        _empowered = caster->HasAura(SPELL_ETY_MAGE_FINGERS_OF_FROST);
        _tripled = target->HasAuraState(AURA_STATE_FROZEN, GetSpellInfo(), caster);
    }

    // "Deals $s2% increased damage to Frozen targets." $s2 is 300: four times the normal damage, of which the core has
    // already given three.
    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        if (!_tripled && !_empowered)
            return;

        float multiplier = 1.0f + GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(GetCaster()) / 100.0f;
        if (_tripled)
            multiplier /= 3.0f;

        SetHitDamage(int32(GetHitDamage() * multiplier + 0.5f));
    }

    // Winter's Chill: "Fingers of Frost empowered Ice Lance spells [have] a $m2% chance to apply Winter's Chill"
    void HandleAfterHit()
    {
        if (!_empowered)
            return;

        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        AuraEffect const* chance = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_MAGE_WINTERS_CHILL_TALENT_R1, EFFECT_1);
        if (chance && roll_chance_i(chance->GetAmount()))
            caster->CastSpell(target, SPELL_ETY_MAGE_WINTERS_CHILL, true);
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_mage_ice_lance::HandleLaunch, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        OnEffectHitTarget += SpellEffectFn(spell_ety_mage_ice_lance::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        AfterHit += SpellHitFn(spell_ety_mage_ice_lance::HandleAfterHit);
    }

    bool _tripled = false;
    bool _empowered = false;
};

// Arcane Blast: "Each time you cast Arcane Blast, you gain $400573s1% of your Intellect as Spell Damage and the mana cost of
// Arcane Blast is increased by $400573s2%. Effect stacks up to $400573u times and lasts $400573d."
// 400574, 1239696, 1239697, 1239699, 1239700 - Arcane Blast
class spell_ety_mage_arcane_blast : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_arcane_blast);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_ARCANE_BLAST_BUFF });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        caster->CastSpell(caster, SPELL_ETY_MAGE_ARCANE_BLAST_BUFF, true);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_mage_arcane_blast::HandleAfterCast);
    }
};

// Combustion: "causes each of your Fire damage spell hits to increase your critical strike chance with Fire damage spells by
// $28682s1%. This effect lasts until you have caused $n non-periodic critical strikes with Fire spells." The stock
// spell_mage_combustion adds nothing for a hit that was critical. (Fire damage only: its spell_proc row.)
// 11129 - Combustion
class spell_ety_mage_combustion : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_combustion);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_COMBUSTION_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // before the charge goes: when the last one ends Combustion, the buff goes with it (spell_linked_spell)
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_MAGE_COMBUSTION_BUFF, true);
        return (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_combustion::CheckProc);
    }
};

// Flamestrike: "Only one Flamestrike can be active per Mage." The new one puts out the one that still burns, whatever
// its rank.
// 2120, 2121, 8422, 8423, 10215, 10216 - Flamestrike
class spell_ety_mage_flamestrike : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_flamestrike);

    void HandleOnCast()
    {
        for (uint32 rank : { 2120, 2121, 8422, 8423, 10215, 10216 })
            GetCaster()->RemoveDynObject(rank);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_mage_flamestrike::HandleOnCast);
    }
};

// Frost Warding: "gives your Frost Ward a $s2% chance to negate the warded damage spell". The talent puts its chance on
// Frost Ward's own second effect. Forever's wards take nothing from spell power and negating gives no mana, so the stock
// spell_mage_fire_frost_ward, which does both, must not be bound. (Fire Ward needs no script: Improved Fire Ward's chance
// lands on the ward's reflect effect.)
// 6143, 8461, 8462, 10177, 28609 - Frost Ward
class spell_ety_mage_frost_ward : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_frost_ward);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY);
    }

    void HandleAbsorb(AuraEffect* /*aurEff*/, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        AuraEffect const* chance = GetEffect(EFFECT_1);
        if (!chance || !roll_chance_i(chance->GetAmount()))
            return;

        // the whole hit is gone and the ward keeps its strength
        dmgInfo.AbsorbDamage(dmgInfo.GetDamage());
        absorbAmount = 0;
        PreventDefaultAction();
    }

    void Register() override
    {
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_ety_mage_frost_ward::HandleAbsorb, EFFECT_0);
    }
};

// Improved Blizzard (11185, 12487, 12488): "Adds a Chill effect to your Blizzard spell. This effect lowers the target's
// movement speed by $m1% for $12484d."
// 42208, 42209, 42210, 42211, 42212, 42213 - Blizzard (the damage of each wave)
class spell_ety_mage_blizzard_chill : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_blizzard_chill);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_IMPROVED_BLIZZARD_R1, SPELL_ETY_MAGE_CHILLED });
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        AuraEffect const* talent = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_MAGE_IMPROVED_BLIZZARD_R1, EFFECT_0);
        if (!talent)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(talent->GetAmount());
        caster->CastSpell(target, SPELL_ETY_MAGE_CHILLED, args);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_mage_blizzard_chill::HandleAfterHit);
    }
};

// 11255, 12598 - Improved Counterspell
class spell_ety_mage_improved_counterspell : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_improved_counterspell);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_COUNTERSPELL_SILENCED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_MAGE && (spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_COUNTERSPELL)
            && eventInfo.GetProcTarget();
    }

    // "Your Counterspell also Silences the target for ${$m1/1000} sec."
    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* caster = GetTarget();
        Unit* target = eventInfo.GetProcTarget();

        caster->CastSpell(target, SPELL_ETY_MAGE_COUNTERSPELL_SILENCED, aurEff);

        // the silence spell has one length; the rank's is the talent's value. Only ever shortened, so that
        // diminishing returns stay in force.
        if (Aura* silence = target->GetAura(SPELL_ETY_MAGE_COUNTERSPELL_SILENCED, caster->GetGUID()))
        {
            if (aurEff->GetAmount() > 0 && silence->GetDuration() > aurEff->GetAmount())
            {
                silence->SetMaxDuration(aurEff->GetAmount());
                silence->SetDuration(aurEff->GetAmount());
            }
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_improved_counterspell::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_mage_improved_counterspell::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 12472 - Cold Snap
class spell_ety_mage_cold_snap : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_cold_snap);

    // "Finishes the remaining cooldown on all your other Frost spells."
    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        uint32 const ownId = GetSpellInfo()->Id;
        GetCaster()->GetSpellHistory()->ResetCooldowns([ownId](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(itr->first);
            return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_MAGE && (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_FROST) &&
                spellInfo->Id != ownId && spellInfo->GetRecoveryTime() > 0;
        }, true);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_ety_mage_cold_snap::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 400588, 1400115 - Missile Barrage
class spell_ety_mage_missile_barrage : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_missile_barrage);

    // "Gives your Arcane Blast spell a $m1% chance, and your Arcane Wrath, Fireball, Frostbolt, and Frostfire Bolt
    // spells a ${$m1/2}% chance". Effect 0 triggers 400589 on its own.
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        AuraEffect const* chance = GetEffect(EFFECT_0);
        if (!spellInfo || !chance || spellInfo->SpellFamilyName != SPELLFAMILY_MAGE)
            return false;

        if (spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_ARCANE_BLAST)
            return roll_chance_i(chance->GetAmount());

        bool const arcaneWrath = (spellInfo->SpellFamilyFlags[1] & ETY_MAGE_FLAG1_ARCANE_WRATH) && (spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_NUKE);
        if (arcaneWrath || (spellInfo->SpellFamilyFlags[0] & (ETY_MAGE_FLAG0_FIREBALL | ETY_MAGE_FLAG0_FROSTBOLT)) ||
            (spellInfo->SpellFamilyFlags[1] & ETY_MAGE_FLAG1_FROSTFIRE_BOLT))
            return roll_chance_f(float(chance->GetAmount()) / 2.0f);

        return false;
    }

    // The row names its trigger spell on this dummy effect too, and the core would cast it from there as well.
    void Quiet(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_missile_barrage::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_mage_missile_barrage::Quiet, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// Missile Barrage (400589): its spell modifiers halve the channel and remove the cost; "missiles fire every 0.5 sec"
// is its effect 1 (the change of the wave time, in ms), and nothing in its row ends it after the "next Arcane Missiles".
// 5143, 5144, 5145, 8416, 8417, 10211, 10212, 25345 - Arcane Missiles
class spell_ety_mage_arcane_missiles : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_arcane_missiles);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_MISSILE_BARRAGE });
    }

    void CalcPeriodic(AuraEffect const* /*aurEff*/, bool& /*isPeriodic*/, int32& amplitude)
    {
        if (!_checked)
        {
            _checked = true;
            if (Unit* caster = GetCaster())
                if (AuraEffect const* waveTime = caster->GetAuraEffect(SPELL_ETY_MAGE_MISSILE_BARRAGE, EFFECT_1))
                {
                    _barrage = true;
                    _waveTimeChange = waveTime->GetAmount();
                }
        }

        if (_barrage)
            amplitude = std::max(amplitude + _waveTimeChange, 1);
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (!_barrage)
            return;

        if (Unit* caster = GetCaster())
            // after this cast's own cast-phase procs, which still have to see the buff (EternityRules::ModProcChance)
            caster->m_Events.AddEventAtOffset([caster]() { caster->RemoveAurasDueToSpell(SPELL_ETY_MAGE_MISSILE_BARRAGE); }, 1ms);
    }

    void Register() override
    {
        DoEffectCalcPeriodic += AuraEffectCalcPeriodicFn(spell_ety_mage_arcane_missiles::CalcPeriodic, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        AfterEffectApply += AuraEffectApplyFn(spell_ety_mage_arcane_missiles::HandleApply, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }

    bool _checked = false;
    bool _barrage = false;
    int32 _waveTimeChange = 0;
};

// 400613 - Living Bomb
class spell_ety_mage_living_bomb : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_living_bomb);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_LIVING_BOMB_EXPLOSION });
    }

    // "After $d or when the spell is dispelled, the target explodes"
    void HandleRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        AuraRemoveMode removeMode = GetTargetApplication()->GetRemoveMode();
        if (removeMode != AURA_REMOVE_BY_ENEMY_SPELL && removeMode != AURA_REMOVE_BY_EXPIRE)
            return;

        if (Unit* caster = GetCaster())
            caster->CastSpell(GetTarget(), SPELL_ETY_MAGE_LIVING_BOMB_EXPLOSION, aurEff);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_mage_living_bomb::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE, AURA_EFFECT_HANDLE_REAL);
    }
};

// 400624 - Heating Up
class spell_ety_mage_heating_up : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_heating_up);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_HEATING_UP });
    }

    static bool IsFireBlast(SpellInfo const* spellInfo)
    {
        return (spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_FIRE_BLAST) != 0;
    }

    // "Non-periodic critical strikes with Fireball, Frostfire Bolt, Fire Blast, and Scorch ... Fire Blast grants an
    // additional stack every time it deals damage."
    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_MAGE)
            return false;

        if (!(spellInfo->SpellFamilyFlags[0] & (ETY_MAGE_FLAG0_FIREBALL | ETY_MAGE_FLAG0_FIRE_BLAST | ETY_MAGE_FLAG0_SCORCH)) &&
            !(spellInfo->SpellFamilyFlags[1] & ETY_MAGE_FLAG1_FROSTFIRE_BOLT))
            return false;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        return (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) || IsFireBlast(spellInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        int32 stacks = 0;
        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
            ++stacks;
        if (IsFireBlast(eventInfo.GetSpellInfo()))
            ++stacks;

        Unit* caster = GetTarget();
        for (int32 i = 0; i < stacks; ++i)
            caster->CastSpell(caster, SPELL_ETY_MAGE_HEATING_UP, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_heating_up::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_mage_heating_up::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 400735 - Temporal Beacon
// Keeps what its target lost lately, for Rewind Time. The spell_proc row of 400735 makes it see the damage taken.
class spell_ety_mage_temporal_beacon : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_temporal_beacon);

public:
    static constexpr char const ScriptName[] = "spell_ety_mage_temporal_beacon";

    uint32 GetAge() const
    {
        return getMSTimeDiff(_appliedAt, GameTime::GetGameTimeMS());
    }

    uint32 GetDamageTakenWithin(uint32 window) const
    {
        uint32 const now = GameTime::GetGameTimeMS();
        uint32 total = 0;
        for (std::pair<uint32, uint32> const& entry : _damageTaken)
            if (getMSTimeDiff(entry.first, now) <= window)
                total += entry.second;

        return total;
    }

private:
    bool Load() override
    {
        _appliedAt = GameTime::GetGameTimeMS();
        return true;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage() > 0;
    }

    void HandleProc(ProcEventInfo& eventInfo)
    {
        // effect 1 is the number of seconds the beacon looks back (Rewind Time's own value is the same)
        uint32 keep = 0;
        if (AuraEffect const* seconds = GetEffect(EFFECT_1))
            keep = uint32(std::max(seconds->GetAmount(), 0)) * IN_MILLISECONDS;

        uint32 const now = GameTime::GetGameTimeMS();
        while (!_damageTaken.empty() && getMSTimeDiff(_damageTaken.front().first, now) > keep)
            _damageTaken.pop_front();

        _damageTaken.emplace_back(now, eventInfo.GetDamageInfo()->GetDamage());
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_mage_temporal_beacon::CheckProc);
        OnProc += AuraProcFn(spell_ety_mage_temporal_beacon::HandleProc);
    }

    std::deque<std::pair<uint32, uint32>> _damageTaken;    // time, damage
    uint32 _appliedAt = 0;
};

// Temporal Beacon: "80% of all Arcane damage done by the caster will be converted to chronomantic healing on each of
// the caster's current Temporal Beacon targets. This healing is reduced by 50% on self, and also reduced by 80% when
// damage is done by Arcane spells that damage multiple targets." The three numbers are the helper spell's effects.
// Bound to the mage's Arcane damage spells: the beacon sits on its target, so nothing on the mage can proc for it.
class spell_ety_mage_chronomantic_healing : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_chronomantic_healing);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_TEMPORAL_BEACON, SPELL_ETY_MAGE_TEMPORAL_BEACON_HELPER });
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        if (!(GetSpellInfo()->GetSchoolMask() & SPELL_SCHOOL_MASK_ARCANE))
            return;

        int32 const damage = GetHitDamage();
        if (damage <= 0)
            return;

        std::list<Unit*> friends;
        Trinity::AnyFriendlyUnitInObjectRangeCheck check(caster, caster, 100.0f);
        Trinity::UnitListSearcher<Trinity::AnyFriendlyUnitInObjectRangeCheck> searcher(caster, friends, check);
        Cell::VisitAllObjects(caster, searcher, 100.0f);
        if (std::find(friends.begin(), friends.end(), caster) == friends.end())
            friends.push_back(caster);

        SpellInfo const* beaconInfo = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_TEMPORAL_BEACON);
        SpellInfo const* numbers = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_TEMPORAL_BEACON_HELPER);

        int32 heal = CalculatePct(damage, numbers->GetEffect(EFFECT_0).CalcValue(caster));
        if (GetSpellInfo()->IsTargetingArea())
            heal = CalculatePct(heal, 100 - numbers->GetEffect(EFFECT_2).CalcValue(caster));

        for (Unit* target : friends)
        {
            if (!target->HasAura(SPELL_ETY_MAGE_TEMPORAL_BEACON, caster->GetGUID()))
                continue;

            int32 amount = heal;
            if (target == caster)
                amount = CalculatePct(amount, 100 - numbers->GetEffect(EFFECT_1).CalcValue(caster));

            if (amount <= 0)
                continue;

            HealInfo healInfo(caster, target, uint32(amount), beaconInfo, beaconInfo->GetSchoolMask());
            caster->HealBySpell(healInfo);
        }
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_mage_chronomantic_healing::HandleAfterHit);
    }
};

// 401417 - Regeneration
class spell_ety_mage_regeneration : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_regeneration);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_TEMPORAL_BEACON });
    }

    // "applies Temporal Beacon for $400735s3 sec"
    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        int32 seconds = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_TEMPORAL_BEACON)->GetEffect(EFFECT_2).CalcValue(caster);
        EtyMageApplyTemporalBeacon(caster, GetTarget(), seconds * IN_MILLISECONDS);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_mage_regeneration::HandleApply, EFFECT_2, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
    }
};

// 412510 - Mass Regeneration
class spell_ety_mage_mass_regeneration : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_mass_regeneration);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_TEMPORAL_BEACON });
    }

    // "applies Temporal Beacon to each target for ${$400735m3/2} sec"
    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        int32 seconds = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_TEMPORAL_BEACON)->GetEffect(EFFECT_2).CalcValue(caster);
        EtyMageApplyTemporalBeacon(caster, GetTarget(), seconds * IN_MILLISECONDS / 2);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_mage_mass_regeneration::HandleApply, EFFECT_0, SPELL_AURA_PERIODIC_HEAL, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
    }
};

// 401462 - Rewind Time
class spell_ety_mage_rewind_time : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_rewind_time);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_TEMPORAL_BEACON });
    }

    // "Your current target with your Temporal Beacon instantly heals all damage taken over the last $s1 seconds.
    // Ineffective on targets that did not have a Temporal Beacon $s1 seconds ago."
    void HandleScript(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || GetEffectValue() <= 0)
            return;

        Aura const* beacon = target->GetAura(SPELL_ETY_MAGE_TEMPORAL_BEACON, caster->GetGUID());
        if (!beacon)
            return;

        spell_ety_mage_temporal_beacon const* record = beacon->GetScript<spell_ety_mage_temporal_beacon>(spell_ety_mage_temporal_beacon::ScriptName);
        if (!record)
            return;

        uint32 const window = uint32(GetEffectValue()) * IN_MILLISECONDS;
        if (record->GetAge() < window)
            return;

        uint32 const heal = record->GetDamageTakenWithin(window);
        if (!heal)
            return;

        HealInfo healInfo(caster, target, heal, GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        caster->HealBySpell(healInfo);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_mage_rewind_time::HandleScript, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// 425124 - Arcane Surge
class spell_ety_mage_arcane_surge : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_arcane_surge);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_ARCANE_SURGE_HELPER });
    }

    void RecordMana()
    {
        _manaPct = GetCaster()->GetPowerPct(POWER_MANA);
    }

    // "increased by up to 300% based on your mana remaining": the helper's value at full mana, in proportion below
    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        int32 const maxBonus = sSpellMgr->AssertSpellInfo(SPELL_ETY_MAGE_ARCANE_SURGE_HELPER)->GetEffect(EFFECT_0).CalcValue(GetCaster());
        int32 damage = GetHitDamage();
        AddPct(damage, float(maxBonus) * _manaPct / 100.0f);
        SetHitDamage(damage);
    }

    // "Unleash all of your remaining mana"
    void DrainMana()
    {
        GetCaster()->SetPower(POWER_MANA, 0);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_mage_arcane_surge::RecordMana);
        OnEffectHitTarget += SpellEffectFn(spell_ety_mage_arcane_surge::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        AfterCast += SpellCastFn(spell_ety_mage_arcane_surge::DrainMana);
    }

    float _manaPct = 0.0f;
};

// 440804 - Frozen Orb (the orb's own aura)
class spell_ety_mage_frozen_orb : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_frozen_orb);

public:
    static constexpr char const ScriptName[] = "spell_ety_mage_frozen_orb";

    // true once, for the first enemy the orb damages
    bool TakeFirstHit()
    {
        if (_hasHit)
            return false;

        _hasHit = true;
        return true;
    }

private:
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_FROZEN_ORB_DAMAGE });
    }

    // "every $440804t sec the orb deals ... Frost Damage and applies a Chill ... to all enemies it passes through"
    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Unit* orb = GetTarget();
        CastSpellExtraArgs args(aurEff);
        if (Unit* owner = orb->GetOwner())
            args.SetOriginalCaster(owner->GetGUID());

        orb->CastSpell(orb->GetPosition(), SPELL_ETY_MAGE_FROZEN_ORB_DAMAGE, args);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_mage_frozen_orb::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }

    bool _hasHit = false;
};

// 440809 - Frozen Orb (the damage of each pulse)
class spell_ety_mage_frozen_orb_damage : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_frozen_orb_damage);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_FROZEN_ORB_PERIODIC, SPELL_ETY_MAGE_FINGERS_OF_FROST, SPELL_ETY_MAGE_FINGERS_OF_FROST_TALENT_R1 });
    }

    // "The first time it damages an enemy ... it will have a 100% chance to trigger the Fingers of Frost rune."
    // (Slowing the orb at that moment belongs to whatever moves it.)
    void HandleScript(SpellEffIndex /*effIndex*/)
    {
        Unit* orb = GetCaster();
        Aura* orbAura = orb->GetAura(SPELL_ETY_MAGE_FROZEN_ORB_PERIODIC);
        if (!orbAura)
            return;

        spell_ety_mage_frozen_orb* state = orbAura->GetScript<spell_ety_mage_frozen_orb>(spell_ety_mage_frozen_orb::ScriptName);
        if (!state || !state->TakeFirstHit())
            return;

        Unit* mage = orb->GetOwner();
        if (!mage)
            return;

        if (AuraEffect const* talent = mage->GetAuraEffectOfRankedSpell(SPELL_ETY_MAGE_FINGERS_OF_FROST_TALENT_R1, EFFECT_0))
            EtyMageGrantFingersOfFrost(mage, talent, nullptr);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_mage_frozen_orb_damage::HandleScript, EFFECT_2, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// 1326079, 1326080, 1326081, 1326082 - Arcane Wrath
class spell_ety_mage_arcane_wrath : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_arcane_wrath);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsEffect(SPELL_EFFECT_DUMMY);
    }

    // "This spell gains additional Spell Damage equal to $s2% of your maximum Mana."
    void HandleLaunch(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        int32 const pct = GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(caster);
        int32 const spellPower = int32(CalculatePct(caster->GetMaxPower(POWER_MANA), pct));

        SetEffectValue(GetEffectValue() + EtyMageBonusFromSpellPower(caster, GetSpellInfo(), GetSpellInfo()->GetEffect(effIndex), spellPower));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_mage_arcane_wrath::HandleLaunch, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// Arcane Concentration: "Gives you a $m1% chance of entering a Clearcasting state after any damage spell hits a target."
// The row triggers Clearcasting with a proc chance of 100 and holds the talent's chance as the effect's value, so the
// chance is rolled from that value. (after ForeverCore's classic_spell_mage_arcane_concentration)
// 11213, 12574, 12575, 12576, 12577 - Arcane Concentration
class spell_ety_mage_arcane_concentration : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_arcane_concentration);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        return eventInfo.GetDamageInfo() && roll_chance_i(aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_mage_arcane_concentration::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// Frostbite: "Gives your Chill effects a $s1% chance to Freeze the target for $12494d." The row triggers the freeze with a
// proc chance of 100, no class mask and the talent's chance as the effect's value: its spell_proc row keeps it to the
// Chill effects and the chance is rolled from that value. (after ForeverCore's classic_spell_mage_frostbite)
// 11071, 12496, 12497 - Frostbite (needs its spell_proc row)
class spell_ety_mage_frostbite : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_frostbite);

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || spellInfo->SpellFamilyName != SPELLFAMILY_MAGE || !(spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_CHILL))
            return false;

        return roll_chance_i(aurEff->GetAmount());
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_mage_frostbite::CheckProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// Ice Barrier: "Shield yourself, absorbing ... damage and increasing your Frost damage by $1326891s1% for $d." The shield's
// own effects are the absorb and the further increase "while shielded"; Frigid Power 1326891 is the part that lasts the
// full time, and nothing in the data casts it. (after ForeverCore's classic_spell_mage_frost_ward_absorb)
// 11426, 13031, 13032, 13033 - Ice Barrier
class spell_ety_mage_ice_barrier : public AuraScript
{
    PrepareAuraScript(spell_ety_mage_ice_barrier);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_MAGE_FRIGID_POWER });
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->CastSpell(target, SPELL_ETY_MAGE_FRIGID_POWER, aurEff);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_mage_ice_barrier::HandleApply, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
    }
};

/*
 * Comprehension (skill line 3012): mages decipher the untranslated scrolls creatures drop
 * Forever's button opens a list to pick a scroll from. 3.3.5 has no such window, so the button takes the first scroll in the
 * bags that the mage's skill allows and starts the five second cast of that scroll's own Comprehend Scroll spell.
 */
namespace
{
    constexpr uint32 ETY_SKILL_COMPREHENSION = 3012;

    // skill a scroll asks for (item_template.RequiredSkillRank) and the hidden spell that deciphers it. Each spell raises the
    // skill up to its own limit (SkillLineAbility.dbc: 30, 75, 200, 300).
    struct EtyScrollStep
    {
        uint32 Rank;
        uint32 SpellId;
    };

    constexpr EtyScrollStep EtyScrollSteps[] =
    {
        {   1, 1309973 },
        {  15, 1309965 },
        {  50, 1310029 },
        { 175, 1310030 }
    };

    // 0 when the item is no untranslated scroll
    uint32 EtyDecipherSpell(Item const* item)
    {
        ItemTemplate const* proto = item->GetTemplate();
        if (proto->RequiredSkill != ETY_SKILL_COMPREHENSION || !LootTemplates_Item.HaveLootFor(proto->ItemId))
            return 0;

        for (EtyScrollStep const& step : EtyScrollSteps)
            if (step.Rank == proto->RequiredSkillRank)
                return step.SpellId;
        return 0;
    }

    // the first scroll the mage can decipher; tooHard says that there are only scrolls beyond the mage's skill
    Item* EtyFindScroll(Player const* player, bool& tooHard)
    {
        tooHard = false;
        auto fits = [player, &tooHard](Item* item)
        {
            if (!item || !EtyDecipherSpell(item))
                return false;
            if (player->CanUseItem(item) == EQUIP_ERR_OK)
                return true;
            tooHard = true;
            return false;
        };

        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot); fits(item))
                return item;

        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = player->GetBagByPos(bagSlot))
                for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                    if (Item* item = bag->GetItemByPos(uint8(slot)); fits(item))
                        return item;
        return nullptr;
    }
}

// 1296017 - Comprehend Scroll (the button)
class spell_ety_mage_comprehend_scroll : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_comprehend_scroll);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (EtyScrollStep const& step : EtyScrollSteps)
            if (!ValidateSpellInfo({ step.SpellId }))
                return false;
        return true;
    }

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return SPELL_FAILED_BAD_TARGETS;

        bool tooHard = false;
        if (EtyFindScroll(player, tooHard))
            return SPELL_CAST_OK;
        if (tooHard)
            return SPELL_FAILED_LOW_CASTLEVEL;

        player->GetSession()->SendNotification("You have no untranslated scroll.");
        return SPELL_FAILED_DONT_REPORT;
    }

    void HandleAfterCast()
    {
        // once this spell is out of the way, or it would count as the cast in progress
        Player* player = GetCaster()->ToPlayer();
        player->m_Events.AddEventAtOffset([player]()
        {
            bool tooHard = false;
            if (player->IsInWorld())
                if (Item* scroll = EtyFindScroll(player, tooHard))
                    player->CastSpell(scroll, EtyDecipherSpell(scroll), false);
        }, 1ms);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_mage_comprehend_scroll::CheckCast);
        AfterCast += SpellCastFn(spell_ety_mage_comprehend_scroll::HandleAfterCast);
    }
};

// 1309973, 1309965, 1310029, 1310030 - Comprehend Scroll (the cast on a scroll)
class spell_ety_mage_decipher_scroll : public SpellScript
{
    PrepareSpellScript(spell_ety_mage_decipher_scroll);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster()->ToPlayer();
        Item* scroll = GetExplTargetItem();
        if (!player || !scroll || scroll->GetOwnerGUID() != player->GetGUID() || EtyDecipherSpell(scroll) != GetSpellInfo()->Id)
            return SPELL_FAILED_BAD_TARGETS;
        return player->CanUseItem(scroll) == EQUIP_ERR_OK ? SPELL_CAST_OK : SPELL_FAILED_LOW_CASTLEVEL;
    }

    void HandleAfterCast()
    {
        Player* player = GetCaster()->ToPlayer();
        Item* scroll = GetExplTargetItem();
        if (!player || !scroll)
            return;

        // the scroll goes first: its place in the bags is the room for what it says
        uint32 const entry = scroll->GetEntry();
        uint32 count = 1;
        player->DestroyItemCount(scroll, count, true);
        player->AutoStoreLoot(entry, LootTemplates_Item, true);
        player->UpdateCraftSkill(GetSpellInfo()->Id);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_mage_decipher_scroll::CheckCast);
        AfterCast += SpellCastFn(spell_ety_mage_decipher_scroll::HandleAfterCast);
    }
};

// Rules that reach every hit a mage deals, which no spell script can: they act on the Forever realm only.
//  - Fire Power (11124 and its ranks): "Increases the damage done by your Fire spells by $s1% per your Fire effects on the
//    target, up to a maximum increase of ${$m1*4}%. Effects which mix multiple schools of magic do not qualify."
//    Fire effects: the mage's own auras on the target whose school is Fire alone. Ignite's ticks are a share of a hit
//    that already had the bonus and gain nothing more. (after ForeverCore's classic_spell_mage_fire_power)
class unit_ety_mage : public UnitScript
{
public:
    unit_ety_mage() : UnitScript("unit_ety_mage") { }

    static constexpr uint32 FIRE_POWER_MAX_EFFECTS = 4;

    static int32 FirePowerPct(Unit const* attacker, Unit const* target, SpellInfo const* spellInfo)
    {
        if (!attacker || !target || !spellInfo || attacker->GetTypeId() != TYPEID_PLAYER || attacker->GetClass() != CLASS_MAGE)
            return 0;

        if (spellInfo->GetSchoolMask() != SPELL_SCHOOL_MASK_FIRE)
            return 0;

        AuraEffect const* talent = attacker->GetAuraEffectOfRankedSpell(SPELL_ETY_MAGE_FIRE_POWER_R1, EFFECT_0);
        if (!talent || talent->GetAmount() <= 0)
            return 0;

        ObjectGuid guid = attacker->GetGUID();
        uint32 effects = 0;
        for (auto const& applied : target->GetAppliedAuras())
        {
            Aura const* aura = applied.second->GetBase();
            if (aura->GetCasterGUID() == guid && aura->GetSpellInfo()->GetSchoolMask() == SPELL_SCHOOL_MASK_FIRE)
                if (++effects >= FIRE_POWER_MAX_EFFECTS)
                    break;
        }

        return talent->GetAmount() * int32(effects);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (!EternityRules::ForeverClasses() || damage <= 0)
            return;

        if (int32 pct = FirePowerPct(attacker, target, spellInfo))
            AddPct(damage, pct);
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (!EternityRules::ForeverClasses() || !damage || !spellInfo)
            return;

        if (spellInfo->SpellFamilyName == SPELLFAMILY_MAGE && (spellInfo->SpellFamilyFlags[0] & ETY_MAGE_FLAG0_IGNITE))
            return;

        if (int32 pct = FirePowerPct(attacker, target, spellInfo))
            AddPct(damage, pct);
    }
};

void AddSC_eternity_mage_spell_scripts()
{
    RegisterSpellScript(spell_ety_mage_cone_of_cold);
    RegisterSpellScript(spell_ety_mage_winters_chill);
    RegisterSpellScript(spell_ety_mage_fingers_of_frost_buff);
    RegisterSpellScript(spell_ety_mage_fingers_of_frost);
    RegisterSpellScript(spell_ety_mage_ice_lance);
    RegisterSpellScript(spell_ety_mage_arcane_blast);
    RegisterSpellScript(spell_ety_mage_combustion);
    RegisterSpellScript(spell_ety_mage_flamestrike);
    RegisterSpellScript(spell_ety_mage_frost_ward);
    RegisterSpellScript(spell_ety_mage_blizzard_chill);
    RegisterSpellScript(spell_ety_mage_improved_counterspell);
    RegisterSpellScript(spell_ety_mage_cold_snap);
    RegisterSpellScript(spell_ety_mage_missile_barrage);
    RegisterSpellScript(spell_ety_mage_arcane_missiles);
    RegisterSpellScript(spell_ety_mage_living_bomb);
    RegisterSpellScript(spell_ety_mage_heating_up);
    RegisterSpellScript(spell_ety_mage_temporal_beacon);
    RegisterSpellScript(spell_ety_mage_chronomantic_healing);
    RegisterSpellScript(spell_ety_mage_regeneration);
    RegisterSpellScript(spell_ety_mage_mass_regeneration);
    RegisterSpellScript(spell_ety_mage_rewind_time);
    RegisterSpellScript(spell_ety_mage_arcane_surge);
    RegisterSpellScript(spell_ety_mage_frozen_orb);
    RegisterSpellScript(spell_ety_mage_frozen_orb_damage);
    RegisterSpellScript(spell_ety_mage_arcane_wrath);
    RegisterSpellScript(spell_ety_mage_arcane_concentration);
    RegisterSpellScript(spell_ety_mage_frostbite);
    RegisterSpellScript(spell_ety_mage_ice_barrier);
    RegisterSpellScript(spell_ety_mage_comprehend_scroll);
    RegisterSpellScript(spell_ety_mage_decipher_scroll);

    new unit_ety_mage();
}
