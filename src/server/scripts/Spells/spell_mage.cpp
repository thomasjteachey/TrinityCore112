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
 * Scripts for spells with SPELLFAMILY_MAGE and SPELLFAMILY_GENERIC spells used by mage players.
 * Ordered alphabetically using scriptname.
 * Scriptnames of files in this file should be prefixed with "spell_mage_".
 */

#include "ScriptMgr.h"
#include "Config.h"
#include "Creature.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "CellImpl.h"
#include "Position.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "TemporarySummon.h"
#include "ScriptedCreature.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"

#include <unordered_map>

enum MageSpells
{
    SPELL_MAGE_BLAZING_SPEED                     = 31643,
    SPELL_MAGE_BURNOUT                           = 44450,
    SPELL_MAGE_COLD_SNAP                         = 12472,
    SPELL_MAGE_FOCUS_MAGIC_PROC                  = 54648,
    SPELL_MAGE_FROST_WARDING_R1                  = 11189,
    SPELL_MAGE_FIRE_WARDING_R1                   = 11094,
    SPELL_MAGE_FROST_WARDING_TRIGGERED           = 57776,
    SPELL_MAGE_INCANTERS_ABSORBTION_R1           = 44394,
    SPELL_MAGE_INCANTERS_ABSORBTION_TRIGGERED    = 44413,
    SPELL_MAGE_IGNITE                            = 12654,
    SPELL_MAGE_MASTER_OF_ELEMENTS_ENERGIZE       = 29077,
    SPELL_MAGE_SQUIRREL_FORM                     = 32813,
    SPELL_MAGE_GIRAFFE_FORM                      = 32816,
    SPELL_MAGE_SERPENT_FORM                      = 32817,
    SPELL_MAGE_DRAGONHAWK_FORM                   = 32818,
    SPELL_MAGE_WORGEN_FORM                       = 32819,
    SPELL_MAGE_SHEEP_FORM                        = 32820,
    SPELL_MAGE_GLYPH_OF_ETERNAL_WATER            = 70937,
    SPELL_MAGE_SHATTERED_BARRIER                 = 55080,
    SPELL_MAGE_SUMMON_WATER_ELEMENTAL_PERMANENT  = 70908,
    SPELL_MAGE_SUMMON_WATER_ELEMENTAL_TEMPORARY  = 70907,
    SPELL_MAGE_GLYPH_OF_BLAST_WAVE               = 62126,
    SPELL_MAGE_CHILLED                           = 12484,
    SPELL_MAGE_MANA_SURGE                        = 37445,
    SPELL_MAGE_MAGIC_ABSORPTION_MANA             = 29442,
    SPELL_MAGE_ARCANE_POTENCY_RANK_1             = 57529,
    SPELL_MAGE_ARCANE_POTENCY_RANK_2             = 57531,
    SPELL_MAGE_HOT_STREAK_PROC                   = 48108,
    SPELL_MAGE_ARCANE_SURGE                      = 37436,
    SPELL_MAGE_COMBUSTION                        = 11129,
    SPELL_MAGE_COMBUSTION_PROC                   = 28682,
    SPELL_MAGE_EMPOWERED_FIRE_PROC               = 67545,
    SPELL_MAGE_T10_2P_BONUS                      = 70752,
    SPELL_MAGE_T10_2P_BONUS_EFFECT               = 70753,
    SPELL_MAGE_T8_4P_BONUS                       = 64869,
    SPELL_MAGE_MISSILE_BARRAGE                   = 44401,
    SPELL_MAGE_FINGERS_OF_FROST_AURASTATE_AURA   = 44544,
    SPELL_MAGE_PERMAFROST_AURA                   = 68391,
    SPELL_MAGE_ARCANE_MISSILES_R1                = 5143,
    SPELL_MAGE_BROKEN_MANA_SHIELD                = 81331,
    SPELL_MAGE_IMPLOSION                         = 81332,
    SPELL_MAGE_RECALIBRATING                     = 81333,
    SPELL_MAGE_IGNITE_SPREAD_AURA                = 81411,
    SPELL_MAGE_BLINK                              = 1953,
    SPELL_MAGE_BLINK_NO_GLOBAL_COOLDOWN           = 89781,
    SPELL_MAGE_TIME_TRAVEL_PASSIVE                = 89776,
    SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY            = 89780,
    SPELL_MAGE_TIME_TRAVEL_ECHO_VISUAL            = 89782
};

enum MageSpellIcons
{
    SPELL_ICON_MAGE_SHATTERED_BARRIER = 2945,
    SPELL_ICON_MAGE_PRESENCE_OF_MIND  = 139,
    SPELL_ICON_MAGE_CLEARCASTING      = 212,
    SPELL_ICON_MAGE_LIVING_BOMB       = 3000
};


namespace
{
struct MageTimeTravelBlinkState
{
    WorldLocation ReturnLocation;
    ObjectGuid EchoGuid;
    bool Consumed = false;
};

std::unordered_map<ObjectGuid, MageTimeTravelBlinkState> MageTimeTravelBlinkStates;

void ClearMageBlinkCooldown(Unit* caster, bool update)
{
    SpellInfo const* blink = sSpellMgr->AssertSpellInfo(SPELL_MAGE_BLINK);
    if (uint32 categoryId = blink->GetCategory())
        caster->GetSpellHistory()->ResetCategoryCooldown(categoryId, update);

    caster->GetSpellHistory()->ResetCooldown(SPELL_MAGE_BLINK, update);
}

void StartMageBlinkCooldown(Unit* caster, Spell* spell, int32 cooldownModMs)
{
    SpellInfo const* blink = sSpellMgr->AssertSpellInfo(SPELL_MAGE_BLINK);
    SpellHistory* spellHistory = caster->GetSpellHistory();
    spellHistory->SendCooldownEvent(blink, 0, spell);

    if (cooldownModMs)
        spellHistory->ModifyCooldown(SPELL_MAGE_BLINK, cooldownModMs);

    if (Player* player = caster->GetCharmerOrOwnerPlayerOrPlayerItself())
    {
        if (uint32 remainingCooldown = spellHistory->GetRemainingCooldown(blink))
        {
            WorldPacket data;
            spellHistory->BuildCooldownPacket(data, SPELL_COOLDOWN_FLAG_NONE, SPELL_MAGE_BLINK, remainingCooldown);
            player->SendDirectMessage(&data);
        }
    }
}

void DespawnMageTimeTravelEcho(Unit* owner, MageTimeTravelBlinkState& state)
{
    if (!owner || state.EchoGuid.IsEmpty())
        return;

    if (Creature* echo = ObjectAccessor::GetCreature(*owner, state.EchoGuid))
        echo->DespawnOrUnsummon();

    state.EchoGuid.Clear();
}
}

// Incanter's Absorbtion
class spell_mage_incanters_absorbtion_base_AuraScript : public AuraScript
{
    public:
        bool Validate(SpellInfo const* /*spellInfo*/) override
        {
            return ValidateSpellInfo(
            {
                SPELL_MAGE_INCANTERS_ABSORBTION_TRIGGERED,
                SPELL_MAGE_INCANTERS_ABSORBTION_R1
            });
        }

        void Trigger(AuraEffect* aurEff, DamageInfo& /*dmgInfo*/, uint32& absorbAmount)
        {
            Unit* target = GetTarget();

            if (AuraEffect* talentAurEff = target->GetAuraEffectOfRankedSpell(SPELL_MAGE_INCANTERS_ABSORBTION_R1, EFFECT_0))
            {
                int32 bp = CalculatePct(absorbAmount, talentAurEff->GetAmount());
                CastSpellExtraArgs args(aurEff);
                args.AddSpellBP0(bp);
                target->CastSpell(target, SPELL_MAGE_INCANTERS_ABSORBTION_TRIGGERED, args);
            }
        }
};

// -5143 - Arcane Missiles
class spell_mage_arcane_missiles : public AuraScript
{
    PrepareAuraScript(spell_mage_arcane_missiles);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_T10_2P_BONUS, SPELL_MAGE_T10_2P_BONUS_EFFECT });
    }

    void OnRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        if (target->HasAura(SPELL_MAGE_T10_2P_BONUS) && _canProcT10)
            target->CastSpell(nullptr, SPELL_MAGE_T10_2P_BONUS_EFFECT, aurEff);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_arcane_missiles::OnRemove, EFFECT_1, SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }

private:
    bool _canProcT10 = false;

public:
    void AllowT10Proc()
    {
        _canProcT10 = true;
    }
};

// -31571 - Arcane Potency
class spell_mage_arcane_potency : public AuraScript
{
    PrepareAuraScript(spell_mage_arcane_potency);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_MAGE_ARCANE_POTENCY_RANK_1,
            SPELL_MAGE_ARCANE_POTENCY_RANK_2
        });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // due to family mask sharing with brain freeze/missile barrage proc, we need to filter out by icon id
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo || (spellInfo->SpellIconID != SPELL_ICON_MAGE_CLEARCASTING && spellInfo->SpellIconID != SPELL_ICON_MAGE_PRESENCE_OF_MIND))
            return false;

        return true;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        static uint32 const triggerSpell[2] = { SPELL_MAGE_ARCANE_POTENCY_RANK_1, SPELL_MAGE_ARCANE_POTENCY_RANK_2 };

        PreventDefaultAction();
        Unit* caster = eventInfo.GetActor();
        uint32 spellId = triggerSpell[GetSpellInfo()->GetRank() - 1];
        caster->CastSpell(caster, spellId, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_arcane_potency::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_arcane_potency::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -11113 - Blast Wave
class spell_mage_blast_wave : public SpellScript
{
    PrepareSpellScript(spell_mage_blast_wave);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_GLYPH_OF_BLAST_WAVE });
    }

    void HandleKnockBack(SpellEffIndex effIndex)
    {
        if (GetCaster()->HasAura(SPELL_MAGE_GLYPH_OF_BLAST_WAVE))
            PreventHitDefaultEffect(effIndex);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_mage_blast_wave::HandleKnockBack, EFFECT_2, SPELL_EFFECT_KNOCK_BACK);
    }
};

// -31641 - Blazing Speed
class spell_mage_blazing_speed : public AuraScript
{
    PrepareAuraScript(spell_mage_blazing_speed);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_BLAZING_SPEED });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        if (Unit* target = eventInfo.GetActionTarget())
            target->CastSpell(target, SPELL_MAGE_BLAZING_SPEED, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_blazing_speed::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// -54747 - Burning Determination
// 54748 - Burning Determination
class spell_mage_burning_determination : public AuraScript
{
    PrepareAuraScript(spell_mage_burning_determination);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (SpellInfo const* spellInfo = eventInfo.GetSpellInfo())
            if (spellInfo->GetAllEffectsMechanicMask() & ((1 << MECHANIC_INTERRUPT) | (1 << MECHANIC_SILENCE)))
                return true;

        return false;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_burning_determination::CheckProc);
    }
};

// -44449 - Burnout
class spell_mage_burnout : public AuraScript
{
    PrepareAuraScript(spell_mage_burnout);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_BURNOUT });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetSpellInfo())
            return false;

        return true;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        int32 mana = eventInfo.GetDamageInfo()->GetSpellInfo()->CalcPowerCost(GetTarget(), eventInfo.GetDamageInfo()->GetSchoolMask());
        mana = CalculatePct(mana, aurEff->GetAmount());

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(mana);
        GetTarget()->CastSpell(GetTarget(), SPELL_MAGE_BURNOUT, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_burnout::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_burnout::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 1953 - Blink
class spell_mage_blink : public SpellScript
{
    PrepareSpellScript(spell_mage_blink);

public:
    spell_mage_blink() : _recordOrigin(false), _returnBlink(false), _returned(false), _origin() { }

private:
    void HandleReturnBlinkDestination(SpellDestination& dest)
    {
        Unit* caster = GetCaster();
        if (!caster || !_returnBlink)
            return;

        // Return Blink should not project the regular forward Blink destination,
        // otherwise clients can render the teleport flash in front of the caster.
        dest.Relocate(Position(caster->GetPositionX(), caster->GetPositionY(), caster->GetPositionZ(), caster->GetOrientation()));
    }

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->HasAura(SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY))
            return SPELL_CAST_OK;

        if (!caster->HasAura(SPELL_MAGE_TIME_TRAVEL_PASSIVE))
            return SPELL_CAST_OK;

        if (caster->HasUnitState(UNIT_STATE_STUNNED) || caster->HasAuraType(SPELL_AURA_MOD_STUN))
            return SPELL_FAILED_STUNNED;

        // If the return aura survived without stored position state (for example after a reload),
        // remove it and let Blink behave as a fresh cast instead of teleporting to an invalid location.
        if (MageTimeTravelBlinkStates.find(caster->GetGUID()) == MageTimeTravelBlinkStates.end())
            caster->RemoveAurasDueToSpell(SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY);

        return SPELL_CAST_OK;
    }

    void HandleBeforeCast()
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->HasAura(SPELL_MAGE_TIME_TRAVEL_PASSIVE))
            return;

        ObjectGuid const casterGuid = caster->GetGUID();
        if (caster->HasAura(SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY))
        {
            _returnBlink = MageTimeTravelBlinkStates.find(casterGuid) != MageTimeTravelBlinkStates.end();
            return;
        }

        _origin = caster->GetWorldLocation();
        _recordOrigin = true;
    }

    bool ReturnToStoredLocation(Unit* caster)
    {
        auto itr = MageTimeTravelBlinkStates.find(caster->GetGUID());
        if (itr == MageTimeTravelBlinkStates.end())
            return false;

        itr->second.Consumed = true;

        WorldLocation const& loc = itr->second.ReturnLocation;
        float const orientation = caster->GetOrientation();
        if (caster->GetMapId() == loc.GetMapId())
            caster->NearTeleportTo(loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ(), orientation, true);
        else if (Player* player = caster->ToPlayer())
            player->TeleportTo(loc.GetMapId(), loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ(), orientation, TELE_TO_NOT_LEAVE_COMBAT);
        else
            return false;

        _returned = true;
        return true;
    }

    void HandleReturnBlinkEffect(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        if (!caster || !_returnBlink)
            return;

        switch (GetEffectInfo().Effect)
        {
            case SPELL_EFFECT_TELEPORT_UNITS:
                PreventHitDefaultEffect(effIndex);
                ReturnToStoredLocation(caster);
                break;
            case SPELL_EFFECT_APPLY_AURA:
                // The return Blink should only move the caster back and start the
                // penalty cooldown; it must not refresh/apply Blink's aura payload.
                PreventHitAura();
                PreventHitDefaultEffect(effIndex);
                break;
            default:
                break;
        }
    }

    void ApplyBlinkGlobalCooldown(Unit* caster)
    {
        if (!caster || caster->HasAura(SPELL_MAGE_BLINK_NO_GLOBAL_COOLDOWN))
            return;

        SpellHistory* spellHistory = caster->GetSpellHistory();
        spellHistory->AddGlobalCooldown(GetSpellInfo(), 1500);

        if (Player* player = caster->GetCharmerOrOwnerPlayerOrPlayerItself())
        {
            WorldPacket data;
            spellHistory->BuildCooldownPacket(data, SPELL_COOLDOWN_FLAG_INCLUDE_GCD, 6119, 0);
            player->SendDirectMessage(&data);
        }
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        ApplyBlinkGlobalCooldown(caster);

        if (!caster || !caster->HasAura(SPELL_MAGE_TIME_TRAVEL_PASSIVE))
            return;

        ObjectGuid const casterGuid = caster->GetGUID();
        if (_returnBlink)
        {
            if (!_returned)
                ReturnToStoredLocation(caster);

            caster->RemoveAurasDueToSpell(SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY);
            if (auto itr = MageTimeTravelBlinkStates.find(casterGuid); itr != MageTimeTravelBlinkStates.end())
            {
                DespawnMageTimeTravelEcho(caster, itr->second);
                MageTimeTravelBlinkStates.erase(itr);
            }
            ClearMageBlinkCooldown(caster, true);
            StartMageBlinkCooldown(caster, GetSpell(), 4 * IN_MILLISECONDS);
            return;
        }

        if (!_recordOrigin)
            return;

        ClearMageBlinkCooldown(caster, true);
        caster->GetSpellHistory()->AddCooldown(SPELL_MAGE_BLINK, 0, Milliseconds(500));
        MageTimeTravelBlinkStates[casterGuid] = { _origin, ObjectGuid::Empty, false };

        int32 echoDurationMs = sSpellMgr->AssertSpellInfo(SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY)->GetMaxDuration();
        if (echoDurationMs <= 0)
            echoDurationMs = 6000;

        if (TempSummon* echo = caster->SummonCreature(WORLD_TRIGGER, _origin.GetPositionX(), _origin.GetPositionY(), _origin.GetPositionZ(), _origin.GetOrientation(), TEMPSUMMON_TIMED_DESPAWN, Milliseconds(echoDurationMs)))
        {
            if (Player* playerCaster = caster->ToPlayer())
                echo->CopyAppearanceFromPlayer(playerCaster, false, true, false);
            else
            {
                echo->SetDisplayId(caster->GetDisplayId());
                echo->SetNativeDisplayId(caster->GetDisplayId());
            }

            echo->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
            echo->SetReactState(REACT_PASSIVE);
            echo->SetImmuneToAll(true);
            echo->CastSpell(echo, SPELL_MAGE_TIME_TRAVEL_ECHO_VISUAL, true);
            MageTimeTravelBlinkStates[casterGuid].EchoGuid = echo->GetGUID();
        }

        caster->CastSpell(caster, SPELL_MAGE_TIME_TRAVEL_OPPORTUNITY, true);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_mage_blink::CheckCast);
        BeforeCast += SpellCastFn(spell_mage_blink::HandleBeforeCast);
        OnDestinationTargetSelect += SpellDestinationTargetSelectFn(spell_mage_blink::HandleReturnBlinkDestination, EFFECT_0, TARGET_DEST_CASTER_FRONT_LEAP);
        OnEffectHitTarget += SpellEffectFn(spell_mage_blink::HandleReturnBlinkEffect, EFFECT_ALL, SPELL_EFFECT_ANY);
        AfterCast += SpellCastFn(spell_mage_blink::HandleAfterCast);
    }

    bool _recordOrigin;
    bool _returnBlink;
    bool _returned;
    WorldLocation _origin;
};

// 89780 - Time Travel Blink opportunity
class spell_mage_time_travel_blink : public AuraScript
{
    PrepareAuraScript(spell_mage_time_travel_blink);

    void OnRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        ObjectGuid const targetGuid = target->GetGUID();
        auto itr = MageTimeTravelBlinkStates.find(targetGuid);
        if (itr == MageTimeTravelBlinkStates.end())
            return;

        bool const consumed = itr->second.Consumed;
        DespawnMageTimeTravelEcho(target, itr->second);
        MageTimeTravelBlinkStates.erase(itr);

        if (consumed || !target->HasAura(SPELL_MAGE_TIME_TRAVEL_PASSIVE))
            return;

        int32 elapsedMs = aurEff->GetBase()->GetMaxDuration();
        if (elapsedMs < 0)
            elapsedMs = 0;

        StartMageBlinkCooldown(target, nullptr, -elapsedMs);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_time_travel_blink::OnRemove, EFFECT_FIRST_FOUND, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 12472 - Cold Snap
class spell_mage_cold_snap : public SpellScript
{
    PrepareSpellScript(spell_mage_cold_snap);

    bool Load() override
    {
        return GetCaster()->GetTypeId() == TYPEID_PLAYER;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        caster->GetSpellHistory()->ResetCooldowns([](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            SpellInfo const* spellInfo = sSpellMgr->AssertSpellInfo(itr->first);
            return spellInfo->SpellFamilyName == SPELLFAMILY_MAGE && (spellInfo->GetSchoolMask() & SPELL_SCHOOL_MASK_FROST) &&
                spellInfo->Id != SPELL_MAGE_COLD_SNAP && spellInfo->GetRecoveryTime() > 0;
        }, true);

        if (caster->HasAura(81405))
        {
            caster->AddAura(81397, GetCaster());
            static constexpr uint32 const spellsToReset[] = {
                1953,                                      // Blink
                12051,                                     // Evocation
                543, 8457, 8458, 10223, 10225, 27128, 43010, // Fire Ward (ranks 1-7)
                6143, 8461, 8462, 10177, 28609, 32796, 43012 // Frost Ward (ranks 1-7)
            };

            for (uint32 spellId : spellsToReset)
            {
                SpellInfo const* spellInfo = sSpellMgr->AssertSpellInfo(spellId);
                if (uint32 categoryId = spellInfo->GetCategory())
                    caster->GetSpellHistory()->ResetCategoryCooldown(categoryId, true);

                caster->GetSpellHistory()->ResetCooldown(spellId, true);
            }
        }
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_mage_cold_snap::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 11129 - Combustion
class spell_mage_combustion : public AuraScript
{
    PrepareAuraScript(spell_mage_combustion);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_COMBUSTION_PROC });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // Do not take charges, add a stack of crit buff
        if (!(eventInfo.GetHitMask() & PROC_HIT_CRITICAL))
        {
            eventInfo.GetActor()->CastSpell(nullptr, SPELL_MAGE_COMBUSTION_PROC, true);
            return false;
        }

        return true;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_combustion::CheckProc);
    }
};

// 28682 - Combustion proc
class spell_mage_combustion_proc : public AuraScript
{
    PrepareAuraScript(spell_mage_combustion_proc);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_COMBUSTION });
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_MAGE_COMBUSTION);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_combustion_proc::OnRemove, EFFECT_0, SPELL_AURA_ADD_FLAT_MODIFIER, AURA_EFFECT_HANDLE_REAL);
    }
};

// -31661 - Dragon's Breath
class spell_mage_dragon_breath : public AuraScript
{
    PrepareAuraScript(spell_mage_dragon_breath);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // Dont proc with Living Bomb explosion
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (spellInfo && spellInfo->SpellIconID == SPELL_ICON_MAGE_LIVING_BOMB && spellInfo->SpellFamilyName == SPELLFAMILY_MAGE)
            return false;
        return true;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_dragon_breath::CheckProc);
    }
};

// -11185 - Improved Blizzard
class spell_mage_imp_blizzard : public AuraScript
{
    PrepareAuraScript(spell_mage_imp_blizzard);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_CHILLED });
    }

    void HandleChill(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        uint32 triggerSpellId = sSpellMgr->GetSpellWithRank(SPELL_MAGE_CHILLED, GetSpellInfo()->GetRank());
        eventInfo.GetActor()->CastSpell(eventInfo.GetProcTarget(), triggerSpellId, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_imp_blizzard::HandleChill, EFFECT_0, SPELL_AURA_OVERRIDE_CLASS_SCRIPTS);
    }
};

// 37447 - Improved Mana Gems
// 61062 - Improved Mana Gems
class spell_mage_imp_mana_gems : public AuraScript
{
    PrepareAuraScript(spell_mage_imp_mana_gems);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_MANA_SURGE });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        eventInfo.GetActor()->CastSpell(nullptr, SPELL_MAGE_MANA_SURGE, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_imp_mana_gems::HandleProc, EFFECT_1, SPELL_AURA_OVERRIDE_CLASS_SCRIPTS);
    }
};

// -31656 - Empowered Fire
class spell_mage_empowered_fire : public AuraScript
{
    PrepareAuraScript(spell_mage_empowered_fire);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_EMPOWERED_FIRE_PROC });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (SpellInfo const* spellInfo = eventInfo.GetSpellInfo())
            if (spellInfo->Id == SPELL_MAGE_IGNITE)
                return true;

        return false;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        uint8 percent = sSpellMgr->AssertSpellInfo(SPELL_MAGE_EMPOWERED_FIRE_PROC)->GetEffect(EFFECT_0).CalcValue();
        args.AddSpellBP0(CalculatePct(target->GetCreateMana(), percent));
        target->CastSpell(target, SPELL_MAGE_EMPOWERED_FIRE_PROC, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_empowered_fire::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_empowered_fire::HandleProc, EFFECT_0, SPELL_AURA_ADD_FLAT_MODIFIER);
    }
};

// 74396 - Fingers of Frost
class spell_mage_fingers_of_frost : public AuraScript
{
    PrepareAuraScript(spell_mage_fingers_of_frost);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_FINGERS_OF_FROST_AURASTATE_AURA });
    }

    void HandleDummy(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        eventInfo.GetActor()->RemoveAuraFromStack(GetId());
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_MAGE_FINGERS_OF_FROST_AURASTATE_AURA);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_fingers_of_frost::HandleDummy, EFFECT_0, SPELL_AURA_DUMMY);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_fingers_of_frost::OnRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// -543  - Fire Ward
// -6143 - Frost Ward
class spell_mage_fire_frost_ward : public spell_mage_incanters_absorbtion_base_AuraScript
{
    PrepareAuraScript(spell_mage_fire_frost_ward);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_MAGE_FROST_WARDING_TRIGGERED,
            SPELL_MAGE_FROST_WARDING_R1
        });
    }

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (Unit* caster = GetCaster())
        {
            // Classic: +10% from sp bonus (WotLK used 80.68%)
            float bonus = 0.10f;

            bonus *= caster->SpellBaseHealingBonusDone(GetSpellInfo()->GetSchoolMask());
            bonus *= caster->CalculateSpellpowerCoefficientLevelPenalty(GetSpellInfo());

            amount += int32(bonus);
        }
    }

    void CalculateReflectChance(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (Unit* caster = GetCaster())
        {
            AuraApplication* frostWarding = caster->GetAuraApplicationOfRankedSpell(SPELL_MAGE_FROST_WARDING_R1);
            if (frostWarding)
            {
                //frost ward
                if (GetSpellInfo()->GetSchoolMask() & SPELL_SCHOOL_MASK_FROST)
                {
                    int32 chance = frostWarding->GetBase()->GetSpellInfo()->GetEffect(EFFECT_1).CalcValue();
                    amount += chance;
                }
            }
            AuraApplication* impFireWard = caster->GetAuraApplicationOfRankedSpell(SPELL_MAGE_FIRE_WARDING_R1);
            if (impFireWard)
            {
                //fire ward
                if (GetSpellInfo()->GetSchoolMask() & SPELL_SCHOOL_MASK_FIRE)
                {
                    int32 chance = impFireWard->GetBase()->GetSpellInfo()->GetEffect(EFFECT_0).CalcValue();
                    amount += chance;
                }
            }
        }
    }

    void Absorb(AuraEffect* aurEff, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        Unit* target = GetTarget();
        if (AuraEffect* talentAurEff = target->GetAuraEffectOfRankedSpell(SPELL_MAGE_FROST_WARDING_R1, EFFECT_0))
        {
            int32 chance = talentAurEff->GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(); // SPELL_EFFECT_DUMMY with NO_TARGET

            if (roll_chance_i(chance))
            {
                int32 bp = dmgInfo.GetDamage();
                dmgInfo.AbsorbDamage(bp);
                CastSpellExtraArgs args(aurEff);
                args.AddSpellBP0(bp);
                target->CastSpell(target, SPELL_MAGE_FROST_WARDING_TRIGGERED, args);
                absorbAmount = 0;
                PreventDefaultAction();
            }
        }
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_mage_fire_frost_ward::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_mage_fire_frost_ward::CalculateReflectChance, EFFECT_1, SPELL_AURA_REFLECT_SPELLS_SCHOOL);
        //OnEffectAbsorb += AuraEffectAbsorbFn(spell_mage_fire_frost_ward::Absorb, EFFECT_0);
        //AfterEffectAbsorb += AuraEffectAbsorbFn(spell_mage_fire_frost_ward::Trigger, EFFECT_0);
    }
};

// -44614 - Frostfire Bolt
class spell_mage_frostfire_bolt : public AuraScript
{
    PrepareAuraScript(spell_mage_frostfire_bolt);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_PERMAFROST_AURA });
    }

    void ApplyPermafrost(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (Unit* caster = GetCaster())
            caster->CastSpell(GetTarget(), SPELL_MAGE_PERMAFROST_AURA, aurEff);
    }

    void RemovePermafrost(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->RemoveAurasDueToSpell(SPELL_MAGE_PERMAFROST_AURA);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_mage_frostfire_bolt::ApplyPermafrost, EFFECT_0, SPELL_AURA_MOD_DECREASE_SPEED, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_frostfire_bolt::RemovePermafrost, EFFECT_0, SPELL_AURA_MOD_DECREASE_SPEED, AURA_EFFECT_HANDLE_REAL);
    }
};

// 54646 - Focus Magic
class spell_mage_focus_magic : public AuraScript
{
    PrepareAuraScript(spell_mage_focus_magic);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_FOCUS_MAGIC_PROC });
    }

    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        _procTarget = GetCaster();
        return _procTarget && _procTarget->IsAlive();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(_procTarget, SPELL_MAGE_FOCUS_MAGIC_PROC, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_focus_magic::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_focus_magic::HandleProc, EFFECT_0, SPELL_AURA_MOD_SPELL_CRIT_CHANCE);
    }

    Unit* _procTarget = nullptr;
};

// 48108 - Hot Streak
// 57761 - Fireball!
class spell_mage_gen_extra_effects : public AuraScript
{
    PrepareAuraScript(spell_mage_gen_extra_effects);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_MAGE_T10_2P_BONUS,
            SPELL_MAGE_T10_2P_BONUS_EFFECT,
            SPELL_MAGE_T8_4P_BONUS
        });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* caster = eventInfo.GetActor();
        // Prevent double proc for Arcane missiles
        if (caster == eventInfo.GetProcTarget())
            return false;

        // Proc chance is unknown, we'll just use dummy aura amount
        if (AuraEffect const* aurEff = caster->GetAuraEffect(SPELL_MAGE_T8_4P_BONUS, EFFECT_0))
            if (roll_chance_i(aurEff->GetAmount()))
                return false;

        return true;
    }

    void HandleProc(ProcEventInfo& eventInfo)
    {
        Unit* caster = eventInfo.GetActor();

        if (caster->HasAura(SPELL_MAGE_T10_2P_BONUS))
            caster->CastSpell(nullptr, SPELL_MAGE_T10_2P_BONUS_EFFECT, true);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_gen_extra_effects::CheckProc);
        OnProc += AuraProcFn(spell_mage_gen_extra_effects::HandleProc);
    }
};

// 56375 - Glyph of Polymorph
class spell_mage_glyph_of_polymorph : public AuraScript
{
    PrepareAuraScript(spell_mage_glyph_of_polymorph);

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* target = eventInfo.GetProcTarget();
        target->RemoveAurasByType(SPELL_AURA_PERIODIC_DAMAGE, ObjectGuid::Empty, target->GetAura(32409)); // SW:D shall not be removed.
        target->RemoveAurasByType(SPELL_AURA_PERIODIC_DAMAGE_PERCENT);
        target->RemoveAurasByType(SPELL_AURA_PERIODIC_LEECH);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_glyph_of_polymorph::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 56374 - Glyph of Icy Veins
class spell_mage_glyph_of_icy_veins : public AuraScript
{
    PrepareAuraScript(spell_mage_glyph_of_icy_veins);

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* caster = eventInfo.GetActor();
        caster->RemoveAurasByType(SPELL_AURA_HASTE_SPELLS, ObjectGuid::Empty, 0, true, false);
        caster->RemoveAurasByType(SPELL_AURA_MOD_DECREASE_SPEED);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_glyph_of_icy_veins::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 56372 - Glyph of Ice Block
class spell_mage_glyph_of_ice_block : public AuraScript
{
    PrepareAuraScript(spell_mage_glyph_of_ice_block);

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* caster = eventInfo.GetActor();
        caster->GetSpellHistory()->ResetCooldowns([](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            SpellInfo const* cdSpell = sSpellMgr->GetSpellInfo(itr->first);
            if (!cdSpell || cdSpell->SpellFamilyName != SPELLFAMILY_MAGE
                || !(cdSpell->SpellFamilyFlags[0] & 0x00000040))
                return false;
            return true;
        }, true);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_glyph_of_ice_block::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -44445 - Hot Streak
class spell_mage_hot_streak : public AuraScript
{
    PrepareAuraScript(spell_mage_hot_streak);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_HOT_STREAK_PROC });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        AuraEffect* counter = GetEffect(EFFECT_1);
        if (!counter)
            return;

        // Count spell criticals in a row in second aura
        if (eventInfo.GetHitMask() & PROC_HIT_CRITICAL)
        {
            counter->SetAmount(counter->GetAmount() * 2);
            if (counter->GetAmount() < 100) // not enough
                return;

            // roll chance
            if (!roll_chance_i(aurEff->GetAmount()))
                return;

            Unit* caster = eventInfo.GetActor();
            caster->CastSpell(caster, SPELL_MAGE_HOT_STREAK_PROC, aurEff);
        }

        // reset counter
        counter->SetAmount(25);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_hot_streak::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -11426 - Ice Barrier
class spell_mage_ice_barrier : public spell_mage_incanters_absorbtion_base_AuraScript
{
    PrepareAuraScript(spell_mage_ice_barrier);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_SHATTERED_BARRIER });
    }

    void CalculateAmount(AuraEffect const* aurEff, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (Unit* caster = GetCaster())
        {
            // Classic: +10% from sp bonus (WotLK used 80.68%)
            float bonus = 0.10f;

            bonus *= caster->SpellBaseHealingBonusDone(GetSpellInfo()->GetSchoolMask());

            // Glyph of Ice Barrier: its weird having a SPELLMOD_ALL_EFFECTS here but its blizzards doing :)
            // Glyph of Ice Barrier is only applied at the spell damage bonus because it was already applied to the base value in CalculateSpellDamage
            bonus = caster->ApplyEffectModifiers(GetSpellInfo(), aurEff->GetEffIndex(), bonus);

            bonus *= caster->CalculateSpellpowerCoefficientLevelPenalty(GetSpellInfo());

            amount += int32(bonus);
        }
    }

    void AfterRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        // Shattered Barrier
        // Procs only if removed by damage.
        if (aurEff->GetAmount() <= 0)
            if (Unit* caster = GetCaster())
                if (AuraEffect* dummy = caster->GetDummyAuraEffect(SPELLFAMILY_MAGE, SPELL_ICON_MAGE_SHATTERED_BARRIER, EFFECT_0))
                    if (roll_chance_i(dummy->GetSpellInfo()->ProcChance))
                        caster->CastSpell(GetTarget(), SPELL_MAGE_SHATTERED_BARRIER, aurEff);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_mage_ice_barrier::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
        AfterEffectAbsorb += AuraEffectAbsorbFn(spell_mage_ice_barrier::Trigger, EFFECT_0);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_ice_barrier::AfterRemove, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB, AURA_EFFECT_HANDLE_REAL);
    }
};

// 45438 - Ice Block
class spell_mage_ice_block : public SpellScript
{
    PrepareSpellScript(spell_mage_ice_block);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->ExcludeCasterAuraSpell });
    }

    void TriggerHypothermia()
    {
        GetCaster()->CastSpell(nullptr, GetSpellInfo()->ExcludeCasterAuraSpell, true);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_mage_ice_block::TriggerHypothermia);
    }
};

class spell_mage_ignite_tick : public AuraScript
{
    PrepareAuraScript(spell_mage_ignite_tick);
    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_IGNITE });
    }
    void HandlePeriodic(AuraEffect const* aurEff)
    {
        if (GetSpellInfo()->Id != SPELL_MAGE_IGNITE)
            return;

        int32 amount = aurEff->GetAmount();
        _lastTickDamage = amount > 0 ? uint32(amount) : 0;
    }

    void HandleRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (GetSpellInfo()->Id != SPELL_MAGE_IGNITE)
            return;

        AuraApplication const* targetApp = GetTargetApplication();
        if (!targetApp)
            return;

        AuraRemoveMode removeMode = targetApp->GetRemoveMode();
        if (removeMode != AURA_REMOVE_BY_EXPIRE && removeMode != AURA_REMOVE_BY_DEATH)
            return;

        if (_lastTickDamage < 50)
            return;

        Unit* caster = GetCaster();
        Unit* target = GetTarget();
        if (!caster || !target)
            return;

        if (!caster->HasAura(SPELL_MAGE_IGNITE_SPREAD_AURA))
            return;

        UnitList spreadTargets;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck uCheck(target, caster, 12.0f);
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(target, spreadTargets, uCheck);
        Cell::VisitAllObjects(target, searcher, 12.0f);

        for (Unit* spreadTarget : spreadTargets)
        {
            if (!spreadTarget || spreadTarget == target)
                continue;

            if (!spreadTarget->IsAlive())
                continue;

            if (!caster->IsValidAttackTarget(spreadTarget))
                continue;

            if (spreadTarget->GetCreatureType() != CREATURE_TYPE_HUMANOID)
                continue;

            if (spreadTarget->HasAura(SPELL_MAGE_IGNITE))
                continue;

            if (spreadTarget->HasBreakableByDamageCrowdControlAura())
                continue;

            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(int32(_lastTickDamage * 0.75f));
            caster->CastSpell(spreadTarget, SPELL_MAGE_IGNITE, args);
        }
    }
    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_mage_ignite_tick::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_ignite_tick::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE, AURA_EFFECT_HANDLE_REAL);
    }


private:
    uint32 _lastTickDamage = 0;
};

// -11119 - Ignite
class spell_mage_ignite : public AuraScript
{
    PrepareAuraScript(spell_mage_ignite);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_IGNITE, SPELL_MAGE_IGNITE_SPREAD_AURA });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (GetSpellInfo()->Id == SPELL_MAGE_IGNITE)
            return false;

        return eventInfo.GetDamageInfo() && eventInfo.GetProcTarget();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (GetSpellInfo()->Id == SPELL_MAGE_IGNITE)
            return;

        PreventDefaultAction();

        SpellInfo const* igniteDot = sSpellMgr->AssertSpellInfo(SPELL_MAGE_IGNITE);
        int32 pct = 8 * GetSpellInfo()->GetRank();

        ASSERT(igniteDot->GetMaxTicks() > 0);
        int32 amount = int32(CalculatePct(eventInfo.GetDamageInfo()->GetDamage(), pct) / igniteDot->GetMaxTicks());

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(amount);
        GetTarget()->CastSpell(eventInfo.GetProcTarget(), SPELL_MAGE_IGNITE, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_ignite::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_ignite::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

};

// -44457 - Living Bomb
class spell_mage_living_bomb : public AuraScript
{
    PrepareAuraScript(spell_mage_living_bomb);

    bool Validate(SpellInfo const* spell) override
    {
        return ValidateSpellInfo({ static_cast<uint32>(spell->GetEffect(EFFECT_1).CalcValue()) });
    }

    void AfterRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        AuraRemoveMode removeMode = GetTargetApplication()->GetRemoveMode();
        if (removeMode != AURA_REMOVE_BY_ENEMY_SPELL && removeMode != AURA_REMOVE_BY_EXPIRE)
            return;

        if (Unit* caster = GetCaster())
            caster->CastSpell(GetTarget(), uint32(aurEff->GetAmount()), aurEff);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_living_bomb::AfterRemove, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// -29441 - Magic Absorption
class spell_mage_magic_absorption : public AuraScript
{
    PrepareAuraScript(spell_mage_magic_absorption);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_MAGIC_ABSORPTION_MANA });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* caster = eventInfo.GetActionTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(CalculatePct(caster->GetMaxPower(POWER_MANA), aurEff->GetAmount()));
        caster->CastSpell(caster, SPELL_MAGE_MAGIC_ABSORPTION_MANA, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_mage_magic_absorption::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -1463 - Mana Shield
class spell_mage_mana_shield : public spell_mage_incanters_absorbtion_base_AuraScript
{
    PrepareAuraScript(spell_mage_mana_shield);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_ARCANE_SURGE }) &&
            spell_mage_incanters_absorbtion_base_AuraScript::Validate(spellInfo);
    }

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (Unit* caster = GetCaster())
        {
            // Classic: +10% from sp bonus (WotLK used 80.53%)
            float bonus = 0.10f;

            bonus *= caster->SpellBaseHealingBonusDone(GetSpellInfo()->GetSchoolMask());
            bonus *= caster->CalculateSpellpowerCoefficientLevelPenalty(GetSpellInfo());

            amount += int32(bonus);
        }
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes mode)
    {
        if (GetTargetApplication()->GetRemoveMode() == AURA_REMOVE_BY_ENEMY_SPELL
            && GetCaster()->HasAura(SPELL_MAGE_IMPLOSION)
            && !GetCaster()->HasAura(SPELL_MAGE_RECALIBRATING)
            )
        {
            GetCaster()->CastSpell(GetCaster(), SPELL_MAGE_BROKEN_MANA_SHIELD, true);
            GetCaster()->AddAura(SPELL_MAGE_RECALIBRATING, GetCaster());
        }
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        Unit* caster = eventInfo.GetActionTarget();
        caster->CastSpell(caster, SPELL_MAGE_ARCANE_SURGE, aurEff);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_mage_mana_shield::CalculateAmount, EFFECT_0, SPELL_AURA_MANA_SHIELD);
        AfterEffectManaShield += AuraEffectManaShieldFn(spell_mage_mana_shield::Trigger, EFFECT_0);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_mana_shield::OnRemove, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        OnEffectProc += AuraEffectProcFn(spell_mage_mana_shield::HandleProc, EFFECT_0, SPELL_AURA_MANA_SHIELD);
    }
};

// -29074 - Master of Elements
class spell_mage_master_of_elements : public AuraScript
{
    PrepareAuraScript(spell_mage_master_of_elements);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_MASTER_OF_ELEMENTS_ENERGIZE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetSpellInfo())
            return false;

        return true;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        int32 mana = eventInfo.GetDamageInfo()->GetSpellInfo()->CalcPowerCost(GetTarget(), eventInfo.GetDamageInfo()->GetSchoolMask());
        mana = CalculatePct(mana, aurEff->GetAmount());

        if (mana > 0)
        {
            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(mana);
            GetTarget()->CastSpell(GetTarget(), SPELL_MAGE_MASTER_OF_ELEMENTS_ENERGIZE, args);
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_master_of_elements::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_mage_master_of_elements::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 55342 - Mirror Image
class spell_mage_mirror_image : public AuraScript
{
    PrepareAuraScript(spell_mage_mirror_image);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_2).TriggerSpell });
    }

    void PeriodicTick(AuraEffect const* aurEff)
    {
        // Set name of summons to name of caster
        GetTarget()->CastSpell(nullptr, aurEff->GetSpellEffectInfo().TriggerSpell, true);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_mage_mirror_image::PeriodicTick, EFFECT_2, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// -44404 - Missile Barrage
class spell_mage_missile_barrage : public AuraScript
{
    PrepareAuraScript(spell_mage_missile_barrage);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo)
            return false;

        // Arcane Blast - full chance
        if (spellInfo->SpellFamilyFlags[0] & 0x20000000)
            return true;

        // Rest of spells have half chance
        return roll_chance_i(50);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_missile_barrage::CheckProc);
    }
};

// 44401 - Missile Barrage
class spell_mage_missile_barrage_proc : public AuraScript
{
    PrepareAuraScript(spell_mage_missile_barrage_proc);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_MAGE_T10_2P_BONUS, SPELL_MAGE_T8_4P_BONUS });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit* caster = eventInfo.GetActor();
        // Prevent double proc for Arcane missiles
        if (caster == eventInfo.GetProcTarget())
            return false;

        // Proc chance is unknown, we'll just use dummy aura amount
        if (AuraEffect const* aurEff = caster->GetAuraEffect(SPELL_MAGE_T8_4P_BONUS, EFFECT_0))
            if (roll_chance_i(aurEff->GetAmount()))
                return false;

        return true;
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetTarget();
        if (caster->HasAura(SPELL_MAGE_T10_2P_BONUS))
            if (Aura* aura = caster->GetAuraOfRankedSpell(SPELL_MAGE_ARCANE_MISSILES_R1))
                if (spell_mage_arcane_missiles* missiles = aura->GetScript<spell_mage_arcane_missiles>(ScriptName))
                    missiles->AllowT10Proc();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_mage_missile_barrage_proc::CheckProc);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_missile_barrage_proc::OnRemove, EFFECT_0, SPELL_AURA_ADD_FLAT_MODIFIER, AURA_EFFECT_HANDLE_REAL);
    }

public:
    static char constexpr const ScriptName[] = "spell_mage_arcane_missiles";
};

enum SilvermoonPolymorph
{
    NPC_AUROSALIA   = 18744,
};

/// @todo move out of here and rename - not a mage spell
// 32826 - Polymorph (Visual)
class spell_mage_polymorph_cast_visual : public SpellScriptLoader
{
    public:
        spell_mage_polymorph_cast_visual() : SpellScriptLoader("spell_mage_polymorph_visual") { }

        class spell_mage_polymorph_cast_visual_SpellScript : public SpellScript
        {
            PrepareSpellScript(spell_mage_polymorph_cast_visual_SpellScript);

            static const uint32 PolymorphForms[6];

            bool Validate(SpellInfo const* /*spellInfo*/) override
            {
                return ValidateSpellInfo(PolymorphForms);
            }

            void HandleDummy(SpellEffIndex /*effIndex*/)
            {
                if (Unit* target = GetCaster()->FindNearestCreature(NPC_AUROSALIA, 30.0f))
                    if (target->GetTypeId() == TYPEID_UNIT)
                        target->CastSpell(target, PolymorphForms[urand(0, 5)], true);
            }

            void Register() override
            {
                OnEffectHitTarget += SpellEffectFn(spell_mage_polymorph_cast_visual_SpellScript::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
            }
        };

        SpellScript* GetSpellScript() const override
        {
            return new spell_mage_polymorph_cast_visual_SpellScript();
        }
};

const uint32 spell_mage_polymorph_cast_visual::spell_mage_polymorph_cast_visual_SpellScript::PolymorphForms[6] =
{
    SPELL_MAGE_SQUIRREL_FORM,
    SPELL_MAGE_GIRAFFE_FORM,
    SPELL_MAGE_SERPENT_FORM,
    SPELL_MAGE_DRAGONHAWK_FORM,
    SPELL_MAGE_WORGEN_FORM,
    SPELL_MAGE_SHEEP_FORM
};

// 31687 - Summon Water Elemental
class spell_mage_summon_water_elemental : public SpellScript
{
    PrepareSpellScript(spell_mage_summon_water_elemental);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_MAGE_GLYPH_OF_ETERNAL_WATER,
            SPELL_MAGE_SUMMON_WATER_ELEMENTAL_TEMPORARY,
            SPELL_MAGE_SUMMON_WATER_ELEMENTAL_PERMANENT
        });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        // Glyph of Eternal Water
        if (caster->HasAura(SPELL_MAGE_GLYPH_OF_ETERNAL_WATER))
            caster->CastSpell(caster, SPELL_MAGE_SUMMON_WATER_ELEMENTAL_PERMANENT, true);
        else
            caster->CastSpell(caster, SPELL_MAGE_SUMMON_WATER_ELEMENTAL_TEMPORARY, true);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_mage_summon_water_elemental::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

//81452
class spell_mage_remove_recalibrating : public AuraScript
{
    PrepareAuraScript(spell_mage_remove_recalibrating);

    bool Validate(SpellInfo const* spell) override
    {
        return true;
    }

    void AfterApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (Unit* caster = GetCaster())
            caster->RemoveAura(81333);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_mage_remove_recalibrating::AfterApply, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

static constexpr uint32 AURA_TOGGLE_PENGUIN = 81405;


enum MagePolyIds
{
    POLY_R1 = 118,       // Polymorph (Rank 1)
    POLY_R2 = 12824,     // (Rank 2)
    POLY_R3 = 12825,     // (Rank 3)
    POLY_R4 = 12826,     // (Rank 4)
    POLY_PENGUIN_R1 = 81905,  // Polymorph: Penguin 1
    POLY_PENGUIN_R2 = 81906,  // Polymorph: Penguin 2
    POLY_PENGUIN_R3 = 81907,  // Polymorph: Penguin 3
    POLY_PENGUIN_R4 = 81908   // Polymorph: Penguin 4
};
static inline uint32 MapPolyToPenguin(uint32 baseId)
{
    switch (baseId)
    {
    case POLY_R1: return POLY_PENGUIN_R1;
    case POLY_R2: return POLY_PENGUIN_R2;
    case POLY_R3: return POLY_PENGUIN_R3;
    case POLY_R4: return POLY_PENGUIN_R4;
    default:      return 0;
    }
}

class spell_mage_polymorph_redirect_to_penguin : public SpellScript
{
    PrepareSpellScript(spell_mage_polymorph_redirect_to_penguin);

    void SwapToPenguin(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target)
            return;

        // Only redirect if your toggle aura is present
        if (!caster->HasAura(AURA_TOGGLE_PENGUIN))
            return;

        // Only redirect base Polymorph ranks (avoid any chance of recursion)
        uint32 baseId = GetSpellInfo()->Id;
        uint32 penguinId = MapPolyToPenguin(baseId);
        if (!penguinId || penguinId == baseId)
            return;

        // Block all default effects of the original Polymorph hit
        for (uint8 i = 0; i <= 2; ++i)
            PreventHitDefaultEffect(SpellEffIndex(i));

        // This hit has counted for diminishing returns; the penguin's own is the one that should
        target->UndoIncrDiminishing(GetSpellInfo(), false);

        // Fire the matching penguin-rank spell instead
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        // Preserve the original hit target; caster handles LoS/validity already
        caster->CastSpell(target, penguinId, args);
    }

    void Register() override
    {
        // Polymorph?s transform is EFFECT_0 APPLY_AURA; override on hit
        OnEffectHitTarget += SpellEffectFn(spell_mage_polymorph_redirect_to_penguin::SwapToPenguin,
            EFFECT_0, SPELL_EFFECT_APPLY_AURA);
    }
};

// Snowball (Frost alternate capstone, 2026-12-04). Spell 81600 summons this creature at the
// mage. It rolls 30 yd along the mage's facing (stopping at the first wall), grows with distance
// and with every enemy it picks up, and its pickup radius grows with it. Picked-up enemies are
// stunned (81602, no mechanic, so no diminishing returns) and carried along by an effect spline
// that lands them around the crash point when the ball arrives. While carried they are hidden
// from everyone (server-side visibility, like .gm visible off; spell_mage_snowball_carry). On
// arrival the ball vanishes, they reappear, and each takes 81601 from the mage: Frost damage +
// 4 sec stun. 81600 is cast at a ground reticle; spell_mage_snowball aims the ball at it.
enum MageSnowball
{
    SPELL_MAGE_SNOWBALL_CRASH         = 81601,
    SPELL_MAGE_SNOWBALL_CARRY         = 81602,
    SNOWBALL_CRASH_VISUAL_KIT         = 160,     // Frost Nova's burst
    SNOWBALL_ROLL_POINT               = 81600,
    SNOWBALL_CARRY_POINT              = 81602,
    NPC_SNOWBALL_BALL                 = 922200,  // spell_mage_snowball::NPC_MAGE_SNOWBALL
    SPELL_SHAMAN_TIDAL_WAVE           = 81803,
    SPELL_TIDAL_WAVE_HEAL             = 81805,
    SPELL_TIDAL_WAVE_PUSH             = 81808,
};

struct npc_mage_snowball : public ScriptedAI
{
    static constexpr float ROLL_DISTANCE = 30.0f;
    static constexpr float ROLL_SPEED = 12.0f;        // yd/s, 2.5 sec for a full roll
    static constexpr float SCALE_START = 0.5f;
    static constexpr float SCALE_PER_YARD = 0.015f;
    static constexpr float SCALE_PER_UNIT = 0.25f;
    static constexpr float SCALE_MAX = 2.5f;
    static constexpr float MODEL_RADIUS = 1.85f;      // display 22728 (Missile_Snowball x5) at object scale 1
    static constexpr uint32 MAX_ROLL_MS = 3500;       // under 81602's 4 sec cap, so the crash always comes first
    static constexpr uint32 NPC_TIDAL_WAVE = 922202;
    static constexpr float WAVE_DEFAULT_HALF_WIDTH = 8.0f;
    static constexpr float WAVE_DEFAULT_SPEED = 6.0f;
    static constexpr float WAVE_GROUND_CLEARANCE = 0.65f;
    static constexpr float WAVE_MODEL_WIDTH = 14.51f;

    npc_mage_snowball(Creature* creature) : ScriptedAI(creature) { }

    void IsSummonedBy(WorldObject* summoner) override
    {
        Unit* owner = summoner ? summoner->ToUnit() : nullptr;
        if (!owner)
        {
            me->DespawnOrUnsummon();
            return;
        }

        _ownerGuid = owner->GetGUID();
        me->SetReactState(REACT_PASSIVE);
        me->SetFaction(owner->GetFaction());
        me->SetLevel(owner->GetLevel());
        _tidalWave = me->GetEntry() == NPC_TIDAL_WAVE;
        if (_tidalWave)
        {
            float const width = sConfigMgr->GetFloatDefault("Centurion.TidalWave.Width", 2.0f * WAVE_DEFAULT_HALF_WIDTH, true);
            float const speed = sConfigMgr->GetFloatDefault("Centurion.TidalWave.Speed", WAVE_DEFAULT_SPEED, true);
            _waveHalfWidth = std::isfinite(width) ? std::clamp(width * 0.5f, 3.0f, 12.0f) : WAVE_DEFAULT_HALF_WIDTH;
            _waveSpeed = std::isfinite(speed) ? std::clamp(speed, 3.0f, 12.0f) : WAVE_DEFAULT_SPEED;
            me->SetObjectScale(2.0f * _waveHalfWidth / WAVE_MODEL_WIDTH);
        }
        else
            me->SetObjectScale(SCALE_START);
        _scale = SCALE_START;
        _start = me->GetPosition();
        _facing = owner->GetOrientation();
        _pending = true;   // launched on the first update, after spell_mage_snowball can aim it
    }

    // spell_mage_snowball: roll toward the reticle (the summon faces it) instead of the mage's facing
    void SetData(uint32 id, uint32 /*value*/) override
    {
        if (id == SNOWBALL_ROLL_POINT)
            _facing = me->GetOrientation();
    }

    void UpdateAI(uint32 diff) override
    {
        if (_pending)
        {
            _pending = false;
            me->SetOrientation(_facing);
            _dest = me->GetFirstCollisionPosition(ROLL_DISTANCE, 0.0f);
            _lastWavePosition = _start;
            _rolling = true;
            Launch();
            return;
        }

        if (!_rolling)
            return;

        _rollTime += diff;
        uint32 const timeout = _tidalWave ? uint32(ROLL_DISTANCE / _waveSpeed * 1000.0f) + 1000 : MAX_ROLL_MS;
        bool const finished = _rollTime >= timeout || me->GetExactDist2d(_dest) < 0.5f || (_rollTime > 300 && me->movespline->Finalized());
        if (_tidalWave)
        {
            UpdateWave(diff, finished);
            return;
        }
        if (finished)
        {
            Crash();
            return;
        }

        if (_tick > diff)
        {
            _tick -= diff;
            return;
        }
        _tick = 100;

        Unit* owner = ObjectAccessor::GetUnit(*me, _ownerGuid);
        if (!owner)
        {
            Crash();
            return;
        }

        bool grabbed = false;
        for (Unit* u : FindTargets(owner))
            grabbed |= Carry(owner, u);

        float scale = std::min(SCALE_MAX, SCALE_START + SCALE_PER_YARD * _start.GetExactDist2d(me) + SCALE_PER_UNIT * float(_carried.size()));
        if (std::fabs(scale - _scale) >= 0.03f)
        {
            _scale = scale;
            me->SetObjectScale(scale);
        }
        if (grabbed)
            Launch();   // re-lift the ball for its new size
    }

private:
    void UpdateWave(uint32 diff, bool finished)
    {
        if (!finished && _tick > diff)
        {
            _tick -= diff;
            return;
        }
        _tick = 100;

        Unit* owner = ObjectAccessor::GetUnit(*me, _ownerGuid);
        if (!owner || !owner->IsAlive() || !me->IsInMap(owner) || !me->InSamePhase(owner))
        {
            me->DespawnOrUnsummon();
            return;
        }

        // Sweep the whole segment travelled since the last scan, including
        // the last step before the spline ends.
        Position const current = me->GetPosition();
        float const dx = current.GetPositionX() - _lastWavePosition.GetPositionX();
        float const dy = current.GetPositionY() - _lastWavePosition.GetPositionY();
        float const lengthSquared = dx * dx + dy * dy;
        float const searchRadius = _waveHalfWidth + me->GetExactDist(_lastWavePosition) + 3.0f;
        float const forwardX = std::cos(_facing);
        float const forwardY = std::sin(_facing);
        float const segmentLength = dx * forwardX + dy * forwardY;
        SpellInfo const* push = sSpellMgr->GetSpellInfo(SPELL_TIDAL_WAVE_PUSH);
        std::list<Unit*> nearby;
        auto check = [this, searchRadius](Unit* unit)
        {
            return unit != me && unit->IsAlive() && me->GetExactDist(unit) <= searchRadius;
        };
        Trinity::UnitListSearcher<decltype(check)> searcher(me, nearby, check);
        Cell::VisitAllObjects(me, searcher, searchRadius);
        for (Unit* target : nearby)
        {
            if (_waveHits.count(target->GetGUID()))
                continue;
            float const x = target->GetPositionX() - _lastWavePosition.GetPositionX();
            float const y = target->GetPositionY() - _lastWavePosition.GetPositionY();
            float const forward = x * forwardX + y * forwardY;
            if (forward < -1.5f || forward > segmentLength + 1.5f || std::abs(x * forwardY - y * forwardX) > _waveHalfWidth)
            {
                ++_diagOutside;
                continue;
            }

            float const along = lengthSquared > 0.0f ? std::clamp((x * dx + y * dy) / lengthSquared, 0.0f, 1.0f) : 0.0f;
            Position const wavePoint(_lastWavePosition.GetPositionX() + dx * along,
                _lastWavePosition.GetPositionY() + dy * along,
                _lastWavePosition.GetPositionZ() + (current.GetPositionZ() - _lastWavePosition.GetPositionZ()) * along);
            // The wave rides WAVE_GROUND_CLEARANCE over the floor; feet are on it.
            float const height = target->GetPositionZ() - (wavePoint.GetPositionZ() - WAVE_GROUND_CLEARANCE);
            if (std::abs(height) > 3.0f)
            {
                ++_diagHeight;
                _diagWorstHeight = std::abs(height) > std::abs(_diagWorstHeight) ? height : _diagWorstHeight;
                continue;
            }
            if (!target->IsWithinLOS(wavePoint.GetPositionX(), wavePoint.GetPositionY(), wavePoint.GetPositionZ()))
            {
                ++_diagLos;
                continue;
            }

            if (owner->IsValidAssistTarget(target))
            {
                _waveHits.insert(target->GetGUID());
                owner->CastSpell(target, SPELL_TIDAL_WAVE_HEAL, true);
                ++_diagHealed;
            }
            else if (push && owner->IsValidAttackTarget(target, push) && !target->IsImmunedToSpell(push, owner) &&
                !target->IsImmunedToSpellEffect(push, push->GetEffect(EFFECT_0), owner))
            {
                if (target->GetTransport() || target->GetVehicle() || target->GetVehicleKit() ||
                    target->IsInFlight() || target->IsFlying() || target->IsFalling())
                {
                    ++_diagAirborne;
                    continue;
                }
                if (Creature* creature = target->ToCreature())
                    if (creature->isWorldBoss() || creature->IsDungeonBoss() || creature->IsTotem())
                        continue;

                _waveHits.insert(target->GetGUID());
                ++_diagPushed;
                Position const origin(target->GetPositionX() - forwardX, target->GetPositionY() - forwardY,
                    target->GetPositionZ());
                SpellCastTargets targets;
                targets.SetUnitTarget(target);
                targets.SetDst(origin);
                owner->CastSpell(std::move(targets), SPELL_TIDAL_WAVE_PUSH, true);
            }
            else
                ++_diagRefused;
        }

        _lastWavePosition = current;
        if (finished)
        {
            // Diagnostic (2026-12-18, "Tidal Wave does nothing in Violet Hold"):
            // one line per wave. Remove once the cause is known.
            TC_LOG_INFO("scripts", "Tidal Wave diag: owner {} map {} start ({:.1f} {:.1f} {:.1f}) end ({:.1f} {:.1f} {:.1f}) "
                "healed {} pushed {} outside {} height {} (worst {:.2f}) los {} airborne {} refused {}",
                owner->GetName(), me->GetMapId(), _start.GetPositionX(), _start.GetPositionY(), _start.GetPositionZ(),
                current.GetPositionX(), current.GetPositionY(), current.GetPositionZ(),
                _diagHealed, _diagPushed, _diagOutside, _diagHeight, _diagWorstHeight, _diagLos, _diagAirborne, _diagRefused);
            me->DespawnOrUnsummon();
        }
    }

    float Radius() const { return MODEL_RADIUS * _scale; }

    // straight ground-following line from here to `to`, sampled every 2 yd, raised by `lift`
    Movement::PointsArray GroundLine(WorldObject const* from, Position const& to, float lift) const
    {
        if (_tidalWave)
            return FloorLine(from, to, lift);

        Movement::PointsArray pts;
        pts.emplace_back(from->GetPositionX(), from->GetPositionY(), from->GetPositionZ());
        float dist = from->GetExactDist2d(to);
        uint32 steps = std::max<uint32>(1, uint32(dist / 2.0f));
        for (uint32 i = 1; i <= steps; ++i)
        {
            float t = float(i) / float(steps);
            float x = from->GetPositionX() + (to.GetPositionX() - from->GetPositionX()) * t;
            float y = from->GetPositionY() + (to.GetPositionY() - from->GetPositionY()) * t;
            float z = from->GetPositionZ() + (to.GetPositionZ() - from->GetPositionZ()) * t + 3.0f;
            from->UpdateGroundPositionZ(x, y, z);
            pts.emplace_back(x, y, z + lift);
        }
        return pts;
    }

    // Tidal Wave rides the floor (owner, 2026-12-18): every 2 yd sample takes
    // the floor nearest the previous one, so it climbs and drops with stairs
    // and ramps, and WMO floors (Violet Hold) count. GroundLine's search could
    // fail there and leave a point 3 yd up, floating the wave over everyone.
    // Where no floor answers close by, the sample keeps the previous height.
    Movement::PointsArray FloorLine(WorldObject const* from, Position const& to, float lift) const
    {
        static constexpr float STEP = 2.0f;
        static constexpr float SEARCH_ABOVE = 3.0f;   // steps up to this high are climbed
        static constexpr float MAX_DROP = 6.0f;       // and drops this deep followed

        Map const* map = from->GetMap();
        Movement::PointsArray pts;
        float floorZ = from->GetPositionZ();
        pts.emplace_back(from->GetPositionX(), from->GetPositionY(), floorZ + lift);
        float const dist = from->GetExactDist2d(to);
        uint32 const steps = std::max<uint32>(1, uint32(dist / STEP));
        for (uint32 i = 1; i <= steps; ++i)
        {
            float const t = float(i) / float(steps);
            float const x = from->GetPositionX() + (to.GetPositionX() - from->GetPositionX()) * t;
            float const y = from->GetPositionY() + (to.GetPositionY() - from->GetPositionY()) * t;
            float const found = map->GetHeight(from->GetPhaseMask(), x, y, floorZ + SEARCH_ABOVE, true, SEARCH_ABOVE + MAX_DROP);
            if (found > INVALID_HEIGHT && found <= floorZ + SEARCH_ABOVE && found >= floorZ - MAX_DROP)
                floorZ = found;
            pts.emplace_back(x, y, floorZ + lift);
        }
        return pts;
    }

    void Launch()
    {
        Movement::PointsArray pts = GroundLine(me, _dest, _tidalWave ? WAVE_GROUND_CLEARANCE : Radius() * 0.8f);
        float const speed = _tidalWave ? _waveSpeed : ROLL_SPEED;
        me->GetMotionMaster()->LaunchMoveSpline([pts, speed](Movement::MoveSplineInit& init)
        {
            init.MovebyPath(pts);
            init.SetFly();
            init.SetVelocity(speed);
        }, SNOWBALL_ROLL_POINT, MOTION_PRIORITY_HIGHEST, EFFECT_MOTION_TYPE);
    }

    static bool IsKnockbackImmune(Unit const* target)
    {
        auto const& immunities = target->m_spellImmune[IMMUNITY_EFFECT];
        return immunities.find(SPELL_EFFECT_KNOCK_BACK) != immunities.end()
            || immunities.find(SPELL_EFFECT_KNOCK_BACK_DEST) != immunities.end();
    }

    std::vector<Unit*> FindTargets(Unit* owner)
    {
        float range = Radius() + 1.0f;
        std::list<Unit*> nearby;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(me, owner, range);
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(me, nearby, check);
        Cell::VisitAllObjects(me, searcher, range);

        SpellInfo const* crash = sSpellMgr->GetSpellInfo(SPELL_MAGE_SNOWBALL_CRASH);
        std::vector<Unit*> out;
        for (Unit* u : nearby)
        {
            if (u == owner || u == me || !u->IsAlive() || _carried.count(u->GetGUID()))
                continue;
            if (!owner->IsValidAttackTarget(u))
                continue;
            if (u->GetVehicle() || u->GetVehicleKit() || u->IsInFlight())
                continue;
            if (IsKnockbackImmune(u))
                continue;
            if (Creature* c = u->ToCreature())
                if (c->IsTotem() || c->isWorldBoss() || c->IsDungeonBoss())
                    continue;
            if (crash && u->IsImmunedToSpellEffect(crash, crash->GetEffect(EFFECT_1), owner))
                continue;
            out.push_back(u);
        }
        return out;
    }

    bool Carry(Unit* owner, Unit* u)
    {
        owner->CastSpell(u, SPELL_MAGE_SNOWBALL_CARRY, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
        if (!u->HasAura(SPELL_MAGE_SNOWBALL_CARRY, _ownerGuid))
            return false;
        _carried.insert(u->GetGUID());

        // A carried player watches from the ball, like Eyes of the Beast: their own (hidden) body
        // slides on its own path to a spot near the crash, so a camera on it would not follow the
        // ball. spell_mage_snowball_carry hands the camera back when 81602 comes off. A player
        // already looking through something else (Far Sight) keeps that.
        if (Player* p = u->ToPlayer())
            if (!p->GetGuidValue(PLAYER_FARSIGHT))
                p->SetViewpoint(me, true);

        // land around the crash point, arriving together with the ball
        float remain = std::max(0.3f, me->GetExactDist2d(_dest) / ROLL_SPEED);
        float angle = frand(0.0f, float(2 * M_PI));
        float off = std::min(3.0f, Radius() * 0.6f);
        Position to(_dest.GetPositionX() + std::cos(angle) * off, _dest.GetPositionY() + std::sin(angle) * off, _dest.GetPositionZ());
        float vel = std::max(2.0f, u->GetExactDist2d(to) / remain);
        Movement::PointsArray pts = GroundLine(u, to, 0.0f);
        u->GetMotionMaster()->LaunchMoveSpline([pts, vel](Movement::MoveSplineInit& init)
        {
            init.MovebyPath(pts);
            init.SetVelocity(vel);
        }, SNOWBALL_CARRY_POINT, MOTION_PRIORITY_HIGHEST, EFFECT_MOTION_TYPE);
        return true;
    }

    void Crash()
    {
        _rolling = false;
        me->StopMoving();
        me->SendPlaySpellVisual(SNOWBALL_CRASH_VISUAL_KIT);

        Unit* owner = ObjectAccessor::GetUnit(*me, _ownerGuid);
        std::vector<Unit*> hit;
        if (owner)
            for (Unit* u : FindTargets(owner))   // whoever the ball lands on
                hit.push_back(u);
        for (ObjectGuid const& guid : _carried)
            if (Unit* u = ObjectAccessor::GetUnit(*me, guid))
            {
                u->RemoveAurasDueToSpell(SPELL_MAGE_SNOWBALL_CARRY, _ownerGuid);
                hit.push_back(u);
            }

        if (owner)
            for (Unit* u : hit)
                if (u->IsAlive() && u->IsInMap(owner) && !IsKnockbackImmune(u))
                    owner->CastSpell(u, SPELL_MAGE_SNOWBALL_CRASH, CastSpellExtraArgs(TRIGGERED_FULL_MASK));

        _carried.clear();
        me->DespawnOrUnsummon();
    }

    ObjectGuid _ownerGuid;
    Position _start;
    Position _dest;
    GuidSet _carried;
    Position _lastWavePosition;
    GuidSet _waveHits;
    float _waveHalfWidth = WAVE_DEFAULT_HALF_WIDTH;
    float _waveSpeed = WAVE_DEFAULT_SPEED;
    float _scale = SCALE_START;
    float _facing = 0.0f;
    uint32 _rollTime = 0;
    uint32 _tick = 0;
    bool _pending = false;
    bool _rolling = false;
    bool _tidalWave = false;
    // Tidal Wave diagnostic counters (see UpdateWave).
    uint32 _diagHealed = 0, _diagPushed = 0, _diagOutside = 0, _diagHeight = 0, _diagLos = 0, _diagAirborne = 0, _diagRefused = 0;
    float _diagWorstHeight = 0.0f;
};

// 81600 Snowball: cast at a ground reticle; the ball starts at the mage and rolls toward it
class spell_mage_snowball : public SpellScript
{
    PrepareSpellScript(spell_mage_snowball);

    static constexpr uint32 NPC_MAGE_SNOWBALL = 922200;

    void SummonBall()
    {
        Unit* caster = GetCaster();
        WorldLocation const* dest = GetExplTargetDest();
        if (!caster || !dest)
            return;

        Position pos = caster->GetPosition();
        if (caster->GetExactDist2d(dest) > 0.5f)
            pos.SetOrientation(caster->GetAbsoluteAngle(dest));
        uint32 const entry = GetSpellInfo()->Id == SPELL_SHAMAN_TIDAL_WAVE ? npc_mage_snowball::NPC_TIDAL_WAVE : NPC_MAGE_SNOWBALL;
        Milliseconds const lifetime = entry == NPC_MAGE_SNOWBALL ? 6s : 12s;
        if (TempSummon* ball = caster->SummonCreature(entry, pos, TEMPSUMMON_TIMED_DESPAWN, lifetime, 0, GetSpellInfo()->Id))
            if (ball->IsAIEnabled())
                ball->AI()->SetData(SNOWBALL_ROLL_POINT, 1);
    }

    // The 2 sec cast is locked to its direction, like Aimed Shot: CheckCast runs when the cast
    // starts (Spell::prepare) and again when it completes (Spell::cast), so the first call turns
    // the mage to the reticle and the second fails it if they turned away meanwhile. The ball
    // always rolls at the reticle anyway; this keeps the mage's throw honest to everyone watching.
    SpellCastResult CheckFacing()
    {
        Unit* caster = GetCaster();
        WorldLocation const* dest = GetExplTargetDest();
        if (!caster || !dest || caster->GetExactDist2d(dest) < 0.5f)
            return SPELL_CAST_OK;

        if (!_faced)
        {
            _faced = true;
            // A mage already on the move is left alone: Spell::prepare's moving check runs right
            // after this and refuses the cast as it should.
            if (caster->isMoving() || !caster->movespline->Finalized())
                return SPELL_CAST_OK;

            float const angle = caster->GetAbsoluteAngle(dest);
            caster->SetFacingTo(angle, true);
            // MoveSplineInit::Launch marks the unit MOVEMENTFLAG_FORWARD even for this
            // zero-distance turn, so that moving check failed every Snowball with "Can't do
            // that while moving". The mage is standing still; say so again.
            caster->RemoveUnitMovementFlag(MOVEMENTFLAG_FORWARD);
            caster->SetOrientation(angle);   // at once, so an instant (Presence of Mind) cast passes too
            return SPELL_CAST_OK;
        }

        if (!caster->HasInArc(FACING_ARC, dest))
            return SPELL_FAILED_UNIT_NOT_INFRONT;
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_mage_snowball::CheckFacing);
        AfterCast += SpellCastFn(spell_mage_snowball::SummonBall);
    }

    static constexpr float FACING_ARC = float(M_PI) / 2.0f;   // 45 degrees either side
    bool _faced = false;
};

// 81602 Snowballed: hidden from everyone while inside the ball. Removal always brings the unit
// back (crash, the 4 sec cap, death, dispel), so a lost ball can't leave anyone invisible.
class spell_mage_snowball_carry : public AuraScript
{
    PrepareAuraScript(spell_mage_snowball_carry);

    // SetVisible hides the unit from everyone else, but a player's own client always draws
    // them. So a snowballed player also wears the invisible model (InvisibleStalker, as
    // triggers and the BG replay spectator use) and sees only the ball rolling on.
    static constexpr uint32 HIDDEN_DISPLAY = 11686;

    void Hide(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        if (target->GetTypeId() == TYPEID_PLAYER && target->GetDisplayId() != HIDDEN_DISPLAY)
        {
            _morphed = true;
            target->SetDisplayId(HIDDEN_DISPLAY);
        }
        if (!target->IsVisible())   // already hidden (a GM with visibility off): leave it alone
            return;
        _hid = true;
        target->SetVisible(false);
    }

    void Show(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        // RestoreDisplayId picks whatever is right now: a transform aura, a form, or the native model
        if (_morphed && target->GetDisplayId() == HIDDEN_DISPLAY)
            target->RestoreDisplayId();
        // the camera npc_mage_snowball::Carry put on the ball comes back to the player
        if (Player* p = target->ToPlayer())
            if (WorldObject* view = p->GetViewpoint())
                if (view->GetEntry() == NPC_SNOWBALL_BALL && view->GetTypeId() == TYPEID_UNIT)
                    p->SetViewpoint(view, false);
        if (_hid)
            target->SetVisible(true);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_mage_snowball_carry::Hide, EFFECT_0, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_mage_snowball_carry::Show, EFFECT_0, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }

    bool _hid = false;
    bool _morphed = false;
};

void AddSC_mage_spell_scripts()
{
    RegisterCreatureAI(npc_mage_snowball);
    RegisterSpellScript(spell_mage_snowball);
    RegisterSpellScript(spell_mage_snowball_carry);
    RegisterSpellScript(spell_mage_arcane_potency);
    RegisterSpellScript(spell_mage_arcane_missiles);
    RegisterSpellScript(spell_mage_blast_wave);
    RegisterSpellScript(spell_mage_blink);
    RegisterSpellScript(spell_mage_blazing_speed);
    RegisterSpellScript(spell_mage_burning_determination);
    RegisterSpellScript(spell_mage_burnout);
    RegisterSpellScript(spell_mage_cold_snap);
    RegisterSpellScript(spell_mage_combustion);
    RegisterSpellScript(spell_mage_combustion_proc);
    RegisterSpellScript(spell_mage_dragon_breath);
    RegisterSpellScript(spell_mage_imp_blizzard);
    RegisterSpellScript(spell_mage_imp_mana_gems);
    RegisterSpellScript(spell_mage_empowered_fire);
    RegisterSpellScript(spell_mage_fingers_of_frost);
    RegisterSpellScript(spell_mage_fire_frost_ward);
    RegisterSpellScript(spell_mage_frostfire_bolt);
    RegisterSpellScript(spell_mage_focus_magic);
    RegisterSpellScript(spell_mage_gen_extra_effects);
    RegisterSpellScript(spell_mage_glyph_of_polymorph);
    RegisterSpellScript(spell_mage_glyph_of_icy_veins);
    RegisterSpellScript(spell_mage_glyph_of_ice_block);
    RegisterSpellScript(spell_mage_hot_streak);
    RegisterSpellScript(spell_mage_time_travel_blink);
    RegisterSpellScript(spell_mage_ice_barrier);
    RegisterSpellScript(spell_mage_ice_block);
    RegisterSpellScript(spell_mage_ignite);
    RegisterSpellScript(spell_mage_living_bomb);
    RegisterSpellScript(spell_mage_magic_absorption);
    RegisterSpellScript(spell_mage_mana_shield);
    RegisterSpellScript(spell_mage_master_of_elements);
    RegisterSpellScript(spell_mage_mirror_image);
    RegisterSpellScript(spell_mage_missile_barrage);
    RegisterSpellScript(spell_mage_missile_barrage_proc);
    new spell_mage_polymorph_cast_visual();
    RegisterSpellScript(spell_mage_summon_water_elemental);
    RegisterSpellScript(spell_mage_ignite_tick);
    RegisterSpellScript(spell_mage_remove_recalibrating);
    RegisterSpellScript(spell_mage_polymorph_redirect_to_penguin);
}
