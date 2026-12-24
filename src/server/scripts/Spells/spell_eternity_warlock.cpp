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
 * Scripts for the warlock spells of the Eternity realm (WoW: Forever's class design).
 * Every script here is bound in eternityworld.spell_script_names only, so none of them runs on Centurion.
 * Scriptnames in this file are prefixed with "spell_ety_warl_".
 */

#include "ScriptMgr.h"
#include "EternityClassRules.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "Unit.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

enum EternityWarlockSpells
{
    SPELL_ETY_WARL_SOUL_SIPHON_R1               = 17804,
    SPELL_ETY_WARL_SHADOW_VULNERABILITY         = 17794,
    SPELL_ETY_WARL_SHADOW_TRANCE                = 17941,
    SPELL_ETY_WARL_PYROCLASM_STUN               = 18093,
    SPELL_ETY_WARL_IMPROVED_LIFE_TAP_R1         = 18182,
    SPELL_ETY_WARL_BURNING_SHADOW               = 18789,    // Demonic Sacrifice: Imp
    SPELL_ETY_WARL_FEL_STAMINA                  = 18790,    // Demonic Sacrifice: Voidwalker
    SPELL_ETY_WARL_TOUCH_OF_FIRE                = 18791,    // Demonic Sacrifice: Succubus / Incubus
    SPELL_ETY_WARL_FEL_ENERGY                   = 18792,    // Demonic Sacrifice: Felhunter
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_IMP      = 23759,    // cast by the demon: the demon and its warlock
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_VOID     = 23760,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_SUCCUBUS = 23761,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_FELHUNTER = 23762,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_R1       = 23785,
    SPELL_ETY_WARL_LIFE_TAP_ENERGIZE            = 31818,
    SPELL_ETY_WARL_LIFE_TAP_ENERGIZE_PET        = 32553,
    SPELL_ETY_WARL_CREATE_SOULSHARD             = 43836,
    SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_R1         = 412732,
    SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_PET        = 412735,   // Forever's buff on the demon: not in the realm's data yet
    SPELL_ETY_WARL_DANCE_OF_THE_WICKED          = 412800,
    SPELL_ETY_WARL_DEMONIC_PACT                 = 425464,
    SPELL_ETY_WARL_GRIMOIRE_OF_SYNERGY          = 426303,
    SPELL_ETY_WARL_FLAME                        = 426311,
    SPELL_ETY_WARL_SHADOW_AND_FLAME_R1          = 426316,
    SPELL_ETY_WARL_DECIMATION_R1                = 440870,
    SPELL_ETY_WARL_DECIMATION                   = 440873,
    SPELL_ETY_WARL_DEMONIC_ENERGIES_R1          = 1225214,
    SPELL_ETY_WARL_BANE_OF_HAVOC                = 1225228,
    SPELL_ETY_WARL_SOUL_HARVEST                 = 1242853,
    SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_OWNER      = 1243120,  // Forever's buff on the warlock, cast by the demon: not in the realm's data yet
    SPELL_ETY_WARL_SHADOW                       = 1293816,
    SPELL_ETY_WARL_METAMORPHOSIS_PASSIVE_HELPER = 1410056,  // helper of 403816: effect 2 holds the Life Tap bonus
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R1 = 1410044, // helpers of 23785, 23822, 23823, 23824, 23825: effect 0 holds the Felhunter's value
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R2 = 1410045,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R3 = 1410046,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R4 = 1410047,
    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R5 = 1410048,
    SPELL_ETY_WARL_DECIMATION_HELPER_R1         = 1410090,  // helpers of 440870 / 1400160: effect 0 holds the health threshold
    SPELL_ETY_WARL_DECIMATION_HELPER_R2         = 1410091
};

// the demons the talents tell apart (creature entries)
enum EternityWarlockDemons
{
    NPC_ETY_WARL_IMP        = 416,
    NPC_ETY_WARL_FELHUNTER  = 417,
    NPC_ETY_WARL_VOIDWALKER = 1860,
    NPC_ETY_WARL_SUCCUBUS   = 1863,
    NPC_ETY_WARL_INCUBUS    = 185317    // Forever's entry; the realm has no such creature yet
};

// SpellFamilyFlags of the realm's warlock spells
enum EternityWarlockFamilyFlags
{
    // [0]
    ETY_WARL_FLAG0_SHADOW_BOLT      = 0x00000001,
    ETY_WARL_FLAG0_CORRUPTION       = 0x00000002,
    ETY_WARL_FLAG0_IMMOLATE         = 0x00000004,
    ETY_WARL_FLAG0_DRAIN_LIFE       = 0x00000008,
    ETY_WARL_FLAG0_RAIN_OF_FIRE     = 0x00000020,
    ETY_WARL_FLAG0_SOUL_FIRE        = 0x00000040,   // shared with Hellfire; told apart by [1]
    ETY_WARL_FLAG0_SHADOWBURN       = 0x00000080,
    ETY_WARL_FLAG0_SEARING_PAIN     = 0x00000100,
    ETY_WARL_FLAG0_BANE_OF_AGONY    = 0x00000400,
    ETY_WARL_FLAG0_DRAIN_SOUL       = 0x00004000,

    // [1]
    ETY_WARL_FLAG1_SIPHON_LIFE      = 0x00000001,
    ETY_WARL_FLAG1_SOUL_FIRE        = 0x00000080,
    ETY_WARL_FLAG1_HELLFIRE_EFFECT  = 0x00000100,
    ETY_WARL_FLAG1_SHADOWFLAME      = 0x00010000,
    ETY_WARL_FLAG1_WRACK            = 0x00040000,
    ETY_WARL_FLAG1_CONFLAGRATE      = 0x00800000
};

namespace
{
    bool EtyWarlIsWarlockSpell(SpellInfo const* spellInfo)
    {
        return spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_WARLOCK;
    }

    // The caster's own Immolate on the target.
    AuraEffect* EtyWarlImmolateOf(Unit const* caster, Unit const* target)
    {
        return target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, ETY_WARL_FLAG0_IMMOLATE, 0, 0, caster->GetGUID());
    }

    // The caster's own Shadowflame on the target. Shadowflame: "triggers and benefits from all effects that modify or
    // interact with Immolate".
    AuraEffect* EtyWarlShadowflameOf(Unit const* caster, Unit const* target)
    {
        return target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, 0, ETY_WARL_FLAG1_SHADOWFLAME, 0, caster->GetGUID());
    }

    // How many times the aura that casts this spell fires it over its full duration (1 for a spell cast on its own).
    uint32 EtyWarlTicksOfSource(Spell const* spell)
    {
        if (!spell)
            return 1;

        SpellInfo const* source = spell->GetTriggeredByAuraSpell();
        if (!source || source->GetMaxDuration() <= 0)
            return 1;

        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& effect = source->GetEffect(SpellEffIndex(i));
            if (effect.TriggerSpell == spell->GetSpellInfo()->Id && effect.Amplitude > 0)
                return std::max<uint32>(uint32(source->GetMaxDuration()) / uint32(effect.Amplitude), 1);
        }

        return 1;
    }

    // The Decimation health threshold of this warlock (effect 0 of the rank's helper spell), 0 without the talent.
    int32 EtyWarlDecimationThreshold(Unit const* caster)
    {
        AuraEffect const* threshold = caster->GetAuraEffect(SPELL_ETY_WARL_DECIMATION_HELPER_R2, EFFECT_0);
        if (!threshold)
            threshold = caster->GetAuraEffect(SPELL_ETY_WARL_DECIMATION_HELPER_R1, EFFECT_0);

        return threshold ? threshold->GetAmount() : 0;
    }

    // Demonic Sacrifice's effect for a demon (creature entry), 0 for a demon that has none.
    uint32 EtyWarlSacrificeBuffOf(uint32 demonEntry)
    {
        switch (demonEntry)
        {
            case NPC_ETY_WARL_IMP:        return SPELL_ETY_WARL_BURNING_SHADOW;
            case NPC_ETY_WARL_VOIDWALKER: return SPELL_ETY_WARL_FEL_STAMINA;
            case NPC_ETY_WARL_SUCCUBUS:
            case NPC_ETY_WARL_INCUBUS:    return SPELL_ETY_WARL_TOUCH_OF_FIRE;
            case NPC_ETY_WARL_FELHUNTER:  return SPELL_ETY_WARL_FEL_ENERGY;
            default:                      return 0;
        }
    }

    // Master Demonologist: "Grants both the Warlock and the summoned demon an effect as long as that demon is active.
    // Imp - Increases Fire damage done by $m1%. Voidwalker - Reduces Physical damage taken by $m2%. Succubus/Incubus -
    // Increases Shadow damage done by $m3%. Felhunter - Reduces Magic damage taken by [effect 0 of the rank's helper]%."
    // The effect is one of 23759..23762, cast by the demon on itself: its pet area effect reaches the warlock.
    // (after ForeverCore's SyncMasterDemonologist)
    void EtyWarlSyncMasterDemonologist(Player const* warlock, Pet* demon)
    {
        uint32 wanted = 0;
        int32 amount = 0;
        switch (demon->GetEntry())
        {
            case NPC_ETY_WARL_IMP:
                if (AuraEffect const* talent = warlock->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_MASTER_DEMONOLOGIST_R1, EFFECT_0))
                {
                    wanted = SPELL_ETY_WARL_MASTER_DEMONOLOGIST_IMP;
                    amount = std::abs(talent->GetAmount());
                }
                break;
            case NPC_ETY_WARL_VOIDWALKER:
                if (AuraEffect const* talent = warlock->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_MASTER_DEMONOLOGIST_R1, EFFECT_1))
                {
                    wanted = SPELL_ETY_WARL_MASTER_DEMONOLOGIST_VOID;
                    amount = -std::abs(talent->GetAmount());
                }
                break;
            case NPC_ETY_WARL_SUCCUBUS:
            case NPC_ETY_WARL_INCUBUS:
                if (AuraEffect const* talent = warlock->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_MASTER_DEMONOLOGIST_R1, EFFECT_2))
                {
                    wanted = SPELL_ETY_WARL_MASTER_DEMONOLOGIST_SUCCUBUS;
                    amount = std::abs(talent->GetAmount());
                }
                break;
            case NPC_ETY_WARL_FELHUNTER:
                for (uint32 helper : { SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R5, SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R4,
                    SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R3, SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R2, SPELL_ETY_WARL_MASTER_DEMONOLOGIST_HELPER_R1 })
                {
                    if (AuraEffect const* talent = warlock->GetAuraEffect(helper, EFFECT_0))
                    {
                        wanted = SPELL_ETY_WARL_MASTER_DEMONOLOGIST_FELHUNTER;
                        amount = -std::abs(talent->GetAmount());
                        break;
                    }
                }
                break;
            default:
                break;
        }

        if (!amount)
            wanted = 0;

        for (uint32 effect : { SPELL_ETY_WARL_MASTER_DEMONOLOGIST_IMP, SPELL_ETY_WARL_MASTER_DEMONOLOGIST_VOID,
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_SUCCUBUS, SPELL_ETY_WARL_MASTER_DEMONOLOGIST_FELHUNTER })
            if (effect != wanted)
                demon->RemoveAurasDueToSpell(effect, demon->GetGUID());

        if (!wanted)
            return;

        if (AuraEffect* current = demon->GetAuraEffect(wanted, EFFECT_0, demon->GetGUID()))
        {
            if (current->GetAmount() != amount)
                current->ChangeAmount(amount);
            return;
        }

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(amount);
        demon->CastSpell(demon, wanted, args);
    }

    // Demonic Knowledge: "Increases your spell damage and your Demon pet's spell damage by up to $s1% of your level while
    // you have a summoned Demon pet active." Forever carries it on two spells cast by the demon: 1243120 for the warlock
    // and 412735 for the demon. The realm's data has neither yet, and until it does this does nothing.
    // (after ForeverCore's SyncDemonicKnowledge)
    void EtyWarlSyncDemonicKnowledge(Player const* warlock, Pet* demon)
    {
        int32 bonus = 0;
        if (AuraEffect const* talent = warlock->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_R1, EFFECT_0))
            bonus = int32(warlock->GetLevel()) * talent->GetAmount() / 100;

        for (uint32 spellId : { uint32(SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_OWNER), uint32(SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_PET) })
        {
            if (!sSpellMgr->GetSpellInfo(spellId))
                continue;

            if (bonus <= 0)
            {
                demon->RemoveAurasDueToSpell(spellId, demon->GetGUID());
                continue;
            }

            Aura* aura = demon->GetAura(spellId, demon->GetGUID());
            if (!aura)
            {
                demon->CastSpell(demon, spellId, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
                aura = demon->GetAura(spellId, demon->GetGUID());
                if (!aura)
                    continue;

                // the talent lasts as long as the demon does
                aura->SetMaxDuration(-1);
                aura->SetDuration(-1);
            }

            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            {
                AuraEffect* effect = aura->GetEffect(i);
                if (!effect)
                    continue;

                if (effect->GetAuraType() != SPELL_AURA_MOD_DAMAGE_DONE && effect->GetAuraType() != SPELL_AURA_MOD_HEALING_DONE)
                    continue;

                if (effect->GetAmount() != bonus)
                    effect->ChangeAmount(bonus);
            }
        }
    }

    // Brings the demon's talent effects in line with the warlock's talents. Aura hooks run while the unit changes its
    // auras and a summon is still under way when its spell finishes, so the work is done a moment later.
    void EtyWarlScheduleDemonSync(Unit* unit, Milliseconds delay)
    {
        Player* warlock = unit ? unit->ToPlayer() : nullptr;
        if (!warlock)
            return;

        warlock->m_Events.AddEventAtOffset([warlock]()
        {
            if (!warlock->IsInWorld())
                return;

            Pet* demon = warlock->GetPet();
            if (!demon || !demon->IsInWorld() || !demon->IsAlive() || demon->getPetType() != SUMMON_PET)
                return;

            EtyWarlSyncMasterDemonologist(warlock, demon);
            EtyWarlSyncDemonicKnowledge(warlock, demon);
        }, delay);
    }

    // Bane of Havoc: the cursed target of each warlock. Map threads share it.
    std::mutex EtyWarlHavocLock;
    std::unordered_map<ObjectGuid, ObjectGuid> EtyWarlHavocTargets;

    ObjectGuid EtyWarlHavocTargetOf(ObjectGuid warlock)
    {
        std::lock_guard<std::mutex> guard(EtyWarlHavocLock);
        auto itr = EtyWarlHavocTargets.find(warlock);
        return itr != EtyWarlHavocTargets.end() ? itr->second : ObjectGuid::Empty;
    }
}

// Improved Shadow Bolt: "Your Shadow Bolt critical strikes increase Shadow damage taken by the target from your attacks by
// $m1% for $17794d." Shadowflame: "Shadowflame can trigger your Improved Shadow Bolt talent".
// 17793, 17796, 17801, 17802, 17803 - Improved Shadow Bolt
class spell_ety_warl_improved_shadow_bolt : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_improved_shadow_bolt);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_SHADOW_VULNERABILITY });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!EtyWarlIsWarlockSpell(spellInfo) || !eventInfo.GetActionTarget())
            return false;

        if (!(eventInfo.GetHitMask() & PROC_HIT_CRITICAL))
            return false;

        return (spellInfo->SpellFamilyFlags[0] & ETY_WARL_FLAG0_SHADOW_BOLT) || (spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_SHADOWFLAME);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_WARL_SHADOW_VULNERABILITY, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_improved_shadow_bolt::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_improved_shadow_bolt::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Pyroclasm: "Gives your Soul Fire spell a $s1% chance to Stun the target for $18093d, and your Rain of Fire and Hellfire
// spells a $s1% chance over their duration to Stun targets they damage for $18093d."
// "Over their duration": each wave of the channel rolls $s1% divided by the number of waves.
// 18073, 1400145 - Pyroclasm
class spell_ety_warl_pyroclasm : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_pyroclasm);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_0).IsAura(SPELL_AURA_DUMMY) && ValidateSpellInfo({ SPELL_ETY_WARL_PYROCLASM_STUN });
    }

    static bool IsSoulFire(SpellInfo const* spellInfo)
    {
        return (spellInfo->SpellFamilyFlags[0] & ETY_WARL_FLAG0_SOUL_FIRE) && (spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_SOUL_FIRE);
    }

    static bool IsAreaFire(SpellInfo const* spellInfo)
    {
        return (spellInfo->SpellFamilyFlags[0] & ETY_WARL_FLAG0_RAIN_OF_FIRE) || (spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_HELLFIRE_EFFECT);
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!EtyWarlIsWarlockSpell(spellInfo) || !eventInfo.GetActionTarget())
            return false;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        // Hellfire also burns the warlock
        if (eventInfo.GetActionTarget() == GetTarget())
            return false;

        return IsSoulFire(spellInfo) || IsAreaFire(spellInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        AuraEffect const* chanceEffect = GetEffect(EFFECT_0);
        if (!chanceEffect)
            return;

        float chance = float(chanceEffect->GetAmount());
        if (IsAreaFire(eventInfo.GetSpellInfo()))
            chance /= float(EtyWarlTicksOfSource(eventInfo.GetProcSpell()));

        if (roll_chance_f(chance))
            GetTarget()->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_WARL_PYROCLASM_STUN, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_pyroclasm::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_pyroclasm::HandleProc, EFFECT_1, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// Dance of the Wicked: "You and your demon pet gain dodge chance equal to $s1% of your spell critical strike chance each
// time you deal a critical strike to an enemy, and also both regain $412800s2% of maximum mana."
// 412798 - Dance of the Wicked
class spell_ety_warl_dance_of_the_wicked : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_dance_of_the_wicked);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_DANCE_OF_THE_WICKED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Player* caster = GetTarget()->ToPlayer();
        if (!caster)
            return;

        // the warlock's Shadow spell critical strike chance, as the character sheet shows it
        float crit = caster->GetFloatValue(PLAYER_SPELL_CRIT_PERCENTAGE1 + AsUnderlyingType(SPELL_SCHOOL_SHADOW));
        int32 dodge = int32(CalculatePct(crit, aurEff->GetAmount()));

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(dodge);
        caster->CastSpell(caster, SPELL_ETY_WARL_DANCE_OF_THE_WICKED, args);

        Guardian* pet = caster->GetGuardianPet();
        if (pet && pet->IsAlive())
        {
            CastSpellExtraArgs petArgs(TRIGGERED_FULL_MASK);
            petArgs.AddSpellBP0(dodge);
            pet->CastSpell(pet, SPELL_ETY_WARL_DANCE_OF_THE_WICKED, petArgs);
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_dance_of_the_wicked::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_dance_of_the_wicked::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Grimoire of Synergy: "Damage done by you or your summoned demon has a $h% chance to increase the damage done by the other
// by $426303s1% for $426303d." The aura sits on the demon and, through its owner area effect, on the warlock.
// 426301 - Grimoire of Synergy
class spell_ety_warl_grimoire_of_synergy : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_grimoire_of_synergy);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_GRIMOIRE_OF_SYNERGY });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* actor = GetTarget();
        Unit* other = actor->GetOwner();        // the demon dealt the damage: its warlock
        if (!other)
            other = actor->GetGuardianPet();    // the warlock dealt the damage: the demon

        if (!other || !other->IsAlive())
            return;

        actor->CastSpell(other, SPELL_ETY_WARL_GRIMOIRE_OF_SYNERGY, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_grimoire_of_synergy::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_grimoire_of_synergy::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Shadow and Flame: "Hitting an enemy with Conflagrate increases all Shadow damage you deal by $m3% for $1293816d, and
// hitting an enemy with Shadowburn increases all Fire damage you deal by [effect 0's value]% for $426311d. In addition,
// Conflagrate has a $m2% chance not to consume Immolate, and Shadowburn has a $m2% chance to instantly refund a Soul
// Shard." (The Conflagrate half of the last sentence is in spell_ety_warl_conflagrate.)
// 426316, 1400139, 1400140, 1400141, 1400142 - Shadow and Flame
class spell_ety_warl_shadow_and_flame : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_shadow_and_flame);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY) && spellInfo->GetEffect(EFFECT_2).IsAura(SPELL_AURA_DUMMY)
            && ValidateSpellInfo({ SPELL_ETY_WARL_SHADOW, SPELL_ETY_WARL_FLAME, SPELL_ETY_WARL_CREATE_SOULSHARD });
    }

    static bool IsConflagrate(SpellInfo const* spellInfo)
    {
        return (spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_CONFLAGRATE) != 0;
    }

    static bool IsShadowburn(SpellInfo const* spellInfo)
    {
        return (spellInfo->SpellFamilyFlags[0] & ETY_WARL_FLAG0_SHADOWBURN) != 0;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!EtyWarlIsWarlockSpell(spellInfo))
            return false;

        return IsConflagrate(spellInfo) || IsShadowburn(spellInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = GetTarget();
        AuraEffect const* chance = GetEffect(EFFECT_1);
        AuraEffect const* shadowBonus = GetEffect(EFFECT_2);
        if (!chance || !shadowBonus)
            return;

        if (IsConflagrate(eventInfo.GetSpellInfo()))
        {
            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(shadowBonus->GetAmount());
            caster->CastSpell(caster, SPELL_ETY_WARL_SHADOW, args);
            return;
        }

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        caster->CastSpell(caster, SPELL_ETY_WARL_FLAME, args);

        if (roll_chance_i(chance->GetAmount()))
            caster->CastSpell(caster, SPELL_ETY_WARL_CREATE_SOULSHARD, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_shadow_and_flame::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_shadow_and_flame::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Conflagrate: "Ignites a target that is already afflicted by your Immolate spell, dealing $s1 Fire damage and consuming
// your Immolate effect." Shadow and Flame: "Conflagrate has a $m2% chance not to consume Immolate". Shadowflame stands in
// for Immolate.
// 1293817, 1293818, 17962, 18930, 18931, 18932 - Conflagrate
class spell_ety_warl_conflagrate : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_conflagrate);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_SHADOW_AND_FLAME_R1 });
    }

    static AuraEffect* FindBurn(Unit const* caster, Unit const* target)
    {
        if (AuraEffect* immolate = EtyWarlImmolateOf(caster, target))
            return immolate;

        return EtyWarlShadowflameOf(caster, target);
    }

    SpellCastResult CheckCast()
    {
        Unit* target = GetExplTargetUnit();
        if (!target)
            return SPELL_FAILED_BAD_TARGETS;

        if (!FindBurn(GetCaster(), target))
            return SPELL_FAILED_TARGET_AURASTATE;

        return SPELL_CAST_OK;
    }

    void HandleConsume(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        if (AuraEffect const* keep = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_SHADOW_AND_FLAME_R1, EFFECT_1))
            if (roll_chance_i(keep->GetAmount()))
                return;

        if (AuraEffect* burn = FindBurn(caster, target))
            burn->GetBase()->Remove();
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_warl_conflagrate::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_conflagrate::HandleConsume, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// Shadowflame: "only one of Immolate or Shadowflame per Warlock can be active on any target."
// 426320 - Shadowflame
class spell_ety_warl_shadowflame : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_shadowflame);

    void HandleScript(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        if (AuraEffect* immolate = EtyWarlImmolateOf(GetCaster(), target))
            immolate->GetBase()->Remove();
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_shadowflame::HandleScript, EFFECT_2, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// The other half of Shadowflame's rule: Immolate replaces the warlock's own Shadowflame on the target.
// 348, 707, 1094, 2941, 11665, 11667, 11668, 25309 - Immolate
class spell_ety_warl_immolate : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_immolate);

    void HandleScript(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        if (AuraEffect* shadowflame = EtyWarlShadowflameOf(GetCaster(), target))
            shadowflame->GetBase()->Remove();
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_immolate::HandleScript, EFFECT_2, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// Incinerate: "an additional $m2% damage if the target is afflicted by Immolate."
// With Immolate on the target the core's own Incinerate rule (Spell::EffectSchoolDMG, icon 2128) already adds the bonus.
// The script covers the one case the core misses: the warlock's Shadowflame in Immolate's place.
// 412758, 1293812, 1293813 - Incinerate
class spell_ety_warl_incinerate : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_incinerate);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsEffect(SPELL_EFFECT_DUMMY);
    }

    // judged where the core judges its own bonus: when the spell leaves
    void HandleLaunch(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        if (!target)
            return;

        bool coreBonus = target->HasAuraState(AURA_STATE_CONFLAGRATE)
            && target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, ETY_WARL_FLAG0_IMMOLATE, 0, 0);

        _bonus = !coreBonus && EtyWarlShadowflameOf(GetCaster(), target);
    }

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        if (!_bonus)
            return;

        int32 damage = GetHitDamage();
        AddPct(damage, GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(GetCaster()));
        SetHitDamage(damage);
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_warl_incinerate::HandleLaunch, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_incinerate::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }

    bool _bonus = false;
};

// Soul Harvest: "Killing a non-trivial target afflicted by your Drain Soul increases your Mana regeneration by $m1% for
// $1242853d and allows $m2% of normal Mana regeneration to continue while casting."
// 437032, 1400170 - Soul Harvest (needs its spell_proc row: the talent has no proc flags)
class spell_ety_warl_soul_harvest : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_soul_harvest);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY) && ValidateSpellInfo({ SPELL_ETY_WARL_SOUL_HARVEST });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* victim = eventInfo.GetActionTarget();
        if (!victim)
            return false;

        return victim->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, ETY_WARL_FLAG0_DRAIN_SOUL, 0, 0, GetTarget()->GetGUID()) != nullptr;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        AuraEffect const* whileCasting = GetEffect(EFFECT_1);
        if (!whileCasting)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellMod(SPELLVALUE_BASE_POINT0, aurEff->GetAmount());
        args.AddSpellMod(SPELLVALUE_BASE_POINT1, whileCasting->GetAmount());
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_WARL_SOUL_HARVEST, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_soul_harvest::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_soul_harvest::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Decimation: "When you cast Shadow Bolt or Searing Pain on an enemy below 35% health, they deal $m3% increased damage, and
// for the next $440873d your Soul Fire spell has its cast time reduced by $m1% and costs no Soul Shards." The 35 is effect
// 0 of the rank's helper spell. Effect 2 is a damage modifier on both spells that the data applies at any health: the
// talent keeps it at 0 and spell_ety_warl_decimation_bonus gives the bonus per target.
// (the damage half after ForeverCore's classic_talent_warl_decimation / classic_spell_warl_decimation)
// 440870, 1400160 - Decimation
class spell_ety_warl_decimation : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_decimation);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_2).IsAura(SPELL_AURA_ADD_PCT_MODIFIER)
            && ValidateSpellInfo({ SPELL_ETY_WARL_DECIMATION, SPELL_ETY_WARL_DECIMATION_HELPER_R1, SPELL_ETY_WARL_DECIMATION_HELPER_R2 });
    }

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        amount = 0;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        Unit* victim = eventInfo.GetActionTarget();
        if (!EtyWarlIsWarlockSpell(spellInfo) || !victim)
            return false;

        if (!(spellInfo->SpellFamilyFlags[0] & (ETY_WARL_FLAG0_SHADOW_BOLT | ETY_WARL_FLAG0_SEARING_PAIN)))
            return false;

        int32 threshold = EtyWarlDecimationThreshold(GetTarget());
        return threshold > 0 && victim->HealthBelowPct(threshold);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_WARL_DECIMATION, args);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_warl_decimation::CalculateAmount, EFFECT_2, SPELL_AURA_ADD_PCT_MODIFIER);
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_decimation::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_decimation::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Decimation: "When you cast Shadow Bolt or Searing Pain on an enemy below 35% health, they deal $m3% increased damage".
// 686, 695, 705, 1088, 1106, 7641, 11659, 11660, 11661, 25307 - Shadow Bolt
// 5676, 17919, 17920, 17921, 17922, 17923 - Searing Pain
class spell_ety_warl_decimation_bonus : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_decimation_bonus);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_DECIMATION_R1, SPELL_ETY_WARL_DECIMATION_HELPER_R1, SPELL_ETY_WARL_DECIMATION_HELPER_R2 });
    }

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        int32 threshold = EtyWarlDecimationThreshold(caster);
        if (threshold <= 0 || !target->HealthBelowPct(threshold))
            return;

        // the talent's own effect is kept at 0: its value is read from the rank's row
        AuraEffect const* talent = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_DECIMATION_R1, EFFECT_2);
        if (!talent)
            return;

        int32 damage = GetHitDamage();
        AddPct(damage, talent->GetSpellInfo()->GetEffect(EFFECT_2).CalcValue(caster));
        SetHitDamage(damage);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_decimation_bonus::HandleDamage, EFFECT_FIRST_FOUND, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// Demonic Energies: "You heal your pet for $s1% of all spell damage you deal." (The Life Tap half is in
// spell_ety_warl_life_tap.)
// 1225214, 1400161 - Demonic Energies
class spell_ety_warl_demonic_energies : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_demonic_energies);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetSpellInfo() && damageInfo->GetDamage();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = GetTarget();
        Guardian* pet = caster->GetGuardianPet();
        if (!pet || !pet->IsAlive())
            return;

        uint32 heal = CalculatePct(eventInfo.GetDamageInfo()->GetDamage(), aurEff->GetAmount());
        if (!heal)
            return;

        HealInfo healInfo(caster, pet, heal, GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        caster->HealBySpell(healInfo);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_demonic_energies::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_demonic_energies::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Life Tap: "Converts ${$m1+$SPI*1} Health into ${($m1+$SPI*1)*(1+$18182m1/100)} Mana for you. Spirit increases the amount
// converted." The health given is effect 0's value plus the warlock's Spirit, and Improved Life Tap raises the mana.
// Metamorphosis: "increasing mana gained from Life Tap by 100%" (the 100 is effect 2 of the passive's helper spell).
// Demonic Energies: "When you gain Mana from Life Tap, your summoned demon gains $m2% of the Mana you gain."
// This takes the place of the stock spell_warl_life_tap (its health and mana come from the spell's level and spell power):
// the two must not both be bound. (the shape after ForeverCore's classic_talent_warl_life_tap)
// 1454, 1455, 1456, 11687, 11688, 11689 - Life Tap
class spell_ety_warl_life_tap : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_life_tap);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_ETY_WARL_LIFE_TAP_ENERGIZE,
            SPELL_ETY_WARL_LIFE_TAP_ENERGIZE_PET,
            SPELL_ETY_WARL_IMPROVED_LIFE_TAP_R1,
            SPELL_ETY_WARL_METAMORPHOSIS_PASSIVE_HELPER,
            SPELL_ETY_WARL_DEMONIC_ENERGIES_R1
        });
    }

    int32 HealthCost() const
    {
        Unit* caster = GetCaster();
        return GetSpellInfo()->GetEffect(EFFECT_0).CalcValue(caster) + int32(caster->GetStat(STAT_SPIRIT));
    }

    SpellCastResult CheckCast()
    {
        if (int32(GetCaster()->GetHealth()) > HealthCost())
            return SPELL_CAST_OK;

        return SPELL_FAILED_FIZZLE;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        int32 health = HealthCost();
        if (health <= 0)
            return;

        // as in the stock script: the health leaves without a combat log line
        caster->ModifyHealth(-health);

        int32 mana = health;
        if (AuraEffect const* improved = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_IMPROVED_LIFE_TAP_R1, EFFECT_0))
            AddPct(mana, improved->GetAmount());

        if (AuraEffect const* metamorphosis = caster->GetAuraEffect(SPELL_ETY_WARL_METAMORPHOSIS_PASSIVE_HELPER, EFFECT_2))
            AddPct(mana, metamorphosis->GetAmount());

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(mana);
        caster->CastSpell(caster, SPELL_ETY_WARL_LIFE_TAP_ENERGIZE, args);

        AuraEffect const* share = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_DEMONIC_ENERGIES_R1, EFFECT_1);
        Guardian* pet = caster->GetGuardianPet();
        if (!share || !pet || !pet->IsAlive())
            return;

        int32 petMana = CalculatePct(mana, share->GetAmount());
        if (petMana <= 0)
            return;

        CastSpellExtraArgs petArgs(TRIGGERED_FULL_MASK);
        petArgs.AddSpellBP0(petMana);
        caster->CastSpell(caster, SPELL_ETY_WARL_LIFE_TAP_ENERGIZE_PET, petArgs);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_warl_life_tap::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_life_tap::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Wrack: "While channeling, your Siphon Life, Corruption, and Bane of Agony effects on the target deal their periodic
// damage $s2% faster." Each second of the channel moves those effects $s2% of a second further along: their next tick
// comes sooner and they end sooner, with the same number of ticks.
// 1316697 - Wrack
class spell_ety_warl_wrack : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_wrack);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_1).IsAura(SPELL_AURA_DUMMY);
    }

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        AuraEffect const* speed = GetEffect(EFFECT_1);
        if (!speed)
            return;

        int32 advance = CalculatePct(aurEff->GetAmplitude(), speed->GetAmount());
        if (advance <= 0)
            return;

        Unit* target = GetTarget();
        ObjectGuid casterGuid = GetCasterGUID();
        for (AuraType type : { SPELL_AURA_PERIODIC_DAMAGE, SPELL_AURA_PERIODIC_LEECH })
        {
            for (AuraEffect* dot : target->GetAuraEffectsByType(type))
            {
                if (dot->GetCasterGUID() != casterGuid)
                    continue;

                SpellInfo const* spellInfo = dot->GetSpellInfo();
                if (spellInfo->SpellFamilyName != SPELLFAMILY_WARLOCK)
                    continue;

                if (!(spellInfo->SpellFamilyFlags[0] & (ETY_WARL_FLAG0_CORRUPTION | ETY_WARL_FLAG0_BANE_OF_AGONY))
                    && !(spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_SIPHON_LIFE))
                    continue;

                dot->SetPeriodicTimer(dot->GetPeriodicTimer() + advance);

                Aura* base = dot->GetBase();
                if (base->GetDuration() > 0)
                    base->SetDuration(std::max(base->GetDuration() - advance, 0));
            }
        }
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_warl_wrack::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// Soul Siphon: "Increases the damage done or health drained by your Drain Life, Drain Soul, and Wrack spells by $s1% per
// each of your Corruption, Siphon Life, and Bane of Agony effects active on the target, up to a maximum increase of
// ${$m1*3}%." Judged at every tick: the tick's amount is its own value raised by the bonus that holds then. Drain Life
// heals for the damage it deals, so the health drained follows.
// (after ForeverCore's classic_talent_warl_soul_siphon, which counts every other Affliction effect: the realm's tooltip
// names the three)
struct EtyWarlSoulSiphon
{
    static uint32 CountEffects(Unit const* caster, Unit const* target)
    {
        ObjectGuid guid = caster->GetGUID();
        uint32 count = 0;
        if (target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, ETY_WARL_FLAG0_CORRUPTION, 0, 0, guid))
            ++count;
        if (target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, ETY_WARL_FLAG0_BANE_OF_AGONY, 0, 0, guid))
            ++count;
        if (target->GetAuraEffect(SPELL_AURA_PERIODIC_LEECH, SPELLFAMILY_WARLOCK, 0, ETY_WARL_FLAG1_SIPHON_LIFE, 0, guid)
            || target->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_WARLOCK, 0, ETY_WARL_FLAG1_SIPHON_LIFE, 0, guid))
            ++count;

        return count;
    }

    // base: the amount the spell itself gave the effect
    static void Update(AuraEffect* aurEff, Unit* caster, Unit* target, int32 base)
    {
        if (!caster || !target)
            return;

        int32 amount = base;
        if (AuraEffect const* talent = caster->GetAuraEffectOfRankedSpell(SPELL_ETY_WARL_SOUL_SIPHON_R1, EFFECT_0))
        {
            int32 perEffect = talent->GetAmount();
            AddPct(amount, std::min<int32>(int32(CountEffects(caster, target)) * perEffect, perEffect * 3));
        }

        if (aurEff->GetAmount() != amount)
            aurEff->SetAmount(amount);
    }
};

// 1120, 8288, 8289, 11675 - Drain Soul
// 1316697 - Wrack
class spell_ety_warl_soul_siphon : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_soul_siphon);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_SOUL_SIPHON_R1 });
    }

    void HandleUpdatePeriodic(AuraEffect* aurEff)
    {
        if (!_baseKnown)
        {
            _base = aurEff->GetAmount();
            _baseKnown = true;
        }

        EtyWarlSoulSiphon::Update(aurEff, GetCaster(), GetUnitOwner(), _base);
    }

    void Register() override
    {
        OnEffectUpdatePeriodic += AuraEffectUpdatePeriodicFn(spell_ety_warl_soul_siphon::HandleUpdatePeriodic, EFFECT_FIRST_FOUND, SPELL_AURA_PERIODIC_DAMAGE);
    }

    int32 _base = 0;
    bool _baseKnown = false;
};

// 689, 699, 709, 7651, 11699, 11700 - Drain Life
class spell_ety_warl_soul_siphon_leech : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_soul_siphon_leech);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_SOUL_SIPHON_R1 });
    }

    void HandleUpdatePeriodic(AuraEffect* aurEff)
    {
        if (!_baseKnown)
        {
            _base = aurEff->GetAmount();
            _baseKnown = true;
        }

        EtyWarlSoulSiphon::Update(aurEff, GetCaster(), GetUnitOwner(), _base);
    }

    void Register() override
    {
        OnEffectUpdatePeriodic += AuraEffectUpdatePeriodicFn(spell_ety_warl_soul_siphon_leech::HandleUpdatePeriodic, EFFECT_FIRST_FOUND, SPELL_AURA_PERIODIC_LEECH);
    }

    int32 _base = 0;
    bool _baseKnown = false;
};

// Nightfall: "Gives your Corruption, Drain Soul, Drain Life, and Wrack spells a $m1% chance to cause you to enter a Shadow
// Trance after damaging the opponent." Each tick of the four is one roll.
// This takes the place of the stock spell_warl_glyph_of_corruption_nightfall, which casts the trance without a roll.
// (after ForeverCore's classic_talent_warl_nightfall, which knows Corruption and Drain Life only)
// 18094, 18095 - Nightfall (needs its spell_proc row: the realm's row names Corruption and Drain Life only)
class spell_ety_warl_nightfall : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_nightfall);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_SHADOW_TRANCE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!EtyWarlIsWarlockSpell(spellInfo))
            return false;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        return (spellInfo->SpellFamilyFlags[0] & (ETY_WARL_FLAG0_CORRUPTION | ETY_WARL_FLAG0_DRAIN_LIFE | ETY_WARL_FLAG0_DRAIN_SOUL))
            || (spellInfo->SpellFamilyFlags[1] & ETY_WARL_FLAG1_WRACK);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        if (roll_chance_i(aurEff->GetAmount()))
            GetTarget()->CastSpell(GetTarget(), SPELL_ETY_WARL_SHADOW_TRANCE, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_warl_nightfall::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_warl_nightfall::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Master Demonologist and Demonic Knowledge: learning or losing the talent brings the demon's effects in line.
// (after ForeverCore's classic_talent_warl_demon_talent_sync)
// 23785, 23822, 23823, 23824, 23825 - Master Demonologist
// 412732, 1400154, 1400155 - Demonic Knowledge
class spell_ety_warl_demon_talent_sync : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_demon_talent_sync);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_R1,
            SPELL_ETY_WARL_DEMONIC_KNOWLEDGE_R1,
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_IMP,
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_VOID,
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_SUCCUBUS,
            SPELL_ETY_WARL_MASTER_DEMONOLOGIST_FELHUNTER
        });
    }

    void HandleChange(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        EtyWarlScheduleDemonSync(GetTarget(), 0ms);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_warl_demon_talent_sync::HandleChange, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_warl_demon_talent_sync::HandleChange, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// Summoning a demon:
//  - Demonic Sacrifice: "The effect is canceled if any Demon is summoned." Demonic Pact: "Your Demonic Sacrifice effect
//    is no longer cancelled by summoning a different Demon pet. Resummoning the sacrificed pet will still cancel the
//    effect."
//  - the new demon gets its Master Demonologist and Demonic Knowledge effects.
// (after ForeverCore's classic_talent_warl_summon_demon)
// 688 - Summon Imp, 691 - Summon Felhunter, 697 - Summon Voidwalker, 712 - Summon Succubus, 713 - Summon Incubus
class spell_ety_warl_summon_demon : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_summon_demon);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return spellInfo->GetEffect(EFFECT_0).IsEffect(SPELL_EFFECT_SUMMON_PET) && ValidateSpellInfo(
        {
            SPELL_ETY_WARL_BURNING_SHADOW,
            SPELL_ETY_WARL_FEL_STAMINA,
            SPELL_ETY_WARL_TOUCH_OF_FIRE,
            SPELL_ETY_WARL_FEL_ENERGY,
            SPELL_ETY_WARL_DEMONIC_PACT
        });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        uint32 summonedBuff = EtyWarlSacrificeBuffOf(uint32(GetSpellInfo()->GetEffect(EFFECT_0).MiscValue));
        bool demonicPact = caster->HasAura(SPELL_ETY_WARL_DEMONIC_PACT);
        for (uint32 buff : { SPELL_ETY_WARL_BURNING_SHADOW, SPELL_ETY_WARL_FEL_STAMINA, SPELL_ETY_WARL_TOUCH_OF_FIRE, SPELL_ETY_WARL_FEL_ENERGY })
        {
            if (demonicPact && buff != summonedBuff)
                continue;

            caster->RemoveAurasDueToSpell(buff);
        }

        EtyWarlScheduleDemonSync(caster, 500ms);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_warl_summon_demon::HandleAfterCast);
    }
};

// Demonic Sacrifice: "Succubus/Incubus: ..." The core's own list of sacrificed demons (Spell::EffectInstaKill) has the
// Imp, the Voidwalker, the Succubus and the Felhunter; the script adds the Incubus, which gives the Succubus's effect.
// 18788 - Demonic Sacrifice
class spell_ety_warl_demonic_sacrifice : public SpellScript
{
    PrepareSpellScript(spell_ety_warl_demonic_sacrifice);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_WARL_TOUCH_OF_FIRE });
    }

    void HandleKill(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* demon = GetHitUnit();
        if (!demon || demon->GetOwnerGUID() != caster->GetGUID() || demon->GetEntry() != NPC_ETY_WARL_INCUBUS)
            return;

        caster->CastSpell(caster, SPELL_ETY_WARL_TOUCH_OF_FIRE, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_warl_demonic_sacrifice::HandleKill, EFFECT_0, SPELL_EFFECT_INSTAKILL);
    }
};

// Bane of Havoc: "Afflicts the target for $d, causing $s1% of all damage done by the Warlock to other targets to also be
// dealt to the cursed target. Bane of Havoc is limited to 1 target". The curse names its target for unit_ety_warlock,
// which deals the share, and ends the warlock's earlier Bane of Havoc.
// (after ForeverCore's classic_talent_warl_bane_of_havoc; its tracker and damage spells 1243338 / 1243339 are not in the
// realm's data, so the share is dealt in the curse's own name)
// 1225228 - Bane of Havoc
class spell_ety_warl_bane_of_havoc : public AuraScript
{
    PrepareAuraScript(spell_ety_warl_bane_of_havoc);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        Unit* target = GetTarget();
        ObjectGuid previous;
        {
            std::lock_guard<std::mutex> guard(EtyWarlHavocLock);
            ObjectGuid& current = EtyWarlHavocTargets[caster->GetGUID()];
            previous = current;
            current = target->GetGUID();
        }

        if (!previous.IsEmpty() && previous != target->GetGUID())
            if (Unit* oldTarget = ObjectAccessor::GetUnit(*caster, previous))
                oldTarget->RemoveAurasDueToSpell(GetId(), caster->GetGUID());
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        std::lock_guard<std::mutex> guard(EtyWarlHavocLock);
        auto itr = EtyWarlHavocTargets.find(GetCasterGUID());
        if (itr != EtyWarlHavocTargets.end() && itr->second == GetTarget()->GetGUID())
            EtyWarlHavocTargets.erase(itr);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_warl_bane_of_havoc::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_warl_bane_of_havoc::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// Rules that reach every hit a warlock deals, which no spell script can: they act on the Forever realm only.
//  - Bane of Havoc (1225228): "causing $s1% of all damage done by the Warlock to other targets to also be dealt to the
//    cursed target."
class unit_ety_warlock : public UnitScript
{
public:
    unit_ety_warlock() : UnitScript("unit_ety_warlock") { }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage, DamageEffectType damagetype, CleanDamage const* /*cleanDamage*/) override
    {
        if (!EternityRules::ForeverClasses() || !damage || !attacker || !victim || attacker == victim)
            return;

        if (damagetype == NODAMAGE || damagetype == SELF_DAMAGE)
            return;

        if (attacker->GetTypeId() != TYPEID_PLAYER || attacker->GetClass() != CLASS_WARLOCK)
            return;

        ObjectGuid havocGuid = EtyWarlHavocTargetOf(attacker->GetGUID());
        if (havocGuid.IsEmpty() || havocGuid == victim->GetGUID())
            return;

        // dealt once this hit is over
        attacker->m_Events.AddEventAtOffset([attacker, havocGuid, dealt = damage]()
        {
            if (!attacker->IsInWorld())
                return;

            Unit* havoc = ObjectAccessor::GetUnit(*attacker, havocGuid);
            if (!havoc || !havoc->IsAlive())
                return;

            AuraEffect const* bane = havoc->GetAuraEffect(SPELL_ETY_WARL_BANE_OF_HAVOC, EFFECT_0, attacker->GetGUID());
            if (!bane || bane->GetAmount() <= 0)
                return;

            uint32 share = CalculatePct(dealt, bane->GetAmount());
            if (!share)
                return;

            SpellInfo const* spellInfo = bane->GetSpellInfo();
            SpellNonMeleeDamage damageInfo(attacker, havoc, spellInfo->Id, spellInfo->GetSchoolMask());
            damageInfo.damage = share;
            Unit::DealDamageMods(havoc, damageInfo.damage, &damageInfo.absorb);
            attacker->SendSpellNonMeleeDamageLog(&damageInfo);
            attacker->DealSpellDamage(&damageInfo, false);
        }, 0ms);
    }
};

void AddSC_eternity_warlock_spell_scripts()
{
    RegisterSpellScript(spell_ety_warl_improved_shadow_bolt);
    RegisterSpellScript(spell_ety_warl_pyroclasm);
    RegisterSpellScript(spell_ety_warl_dance_of_the_wicked);
    RegisterSpellScript(spell_ety_warl_grimoire_of_synergy);
    RegisterSpellScript(spell_ety_warl_shadow_and_flame);
    RegisterSpellScript(spell_ety_warl_conflagrate);
    RegisterSpellScript(spell_ety_warl_shadowflame);
    RegisterSpellScript(spell_ety_warl_immolate);
    RegisterSpellScript(spell_ety_warl_incinerate);
    RegisterSpellScript(spell_ety_warl_soul_harvest);
    RegisterSpellScript(spell_ety_warl_decimation);
    RegisterSpellScript(spell_ety_warl_demonic_energies);
    RegisterSpellScript(spell_ety_warl_decimation_bonus);
    RegisterSpellScript(spell_ety_warl_life_tap);
    RegisterSpellScript(spell_ety_warl_wrack);
    RegisterSpellScript(spell_ety_warl_soul_siphon);
    RegisterSpellScript(spell_ety_warl_soul_siphon_leech);
    RegisterSpellScript(spell_ety_warl_nightfall);
    RegisterSpellScript(spell_ety_warl_demon_talent_sync);
    RegisterSpellScript(spell_ety_warl_summon_demon);
    RegisterSpellScript(spell_ety_warl_demonic_sacrifice);
    RegisterSpellScript(spell_ety_warl_bane_of_havoc);

    new unit_ety_warlock();
}
