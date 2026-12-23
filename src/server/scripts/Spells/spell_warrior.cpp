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
 * Scripts for spells with SPELLFAMILY_WARRIOR and SPELLFAMILY_GENERIC spells used by warrior players.
 * Ordered alphabetically using scriptname.
 * Scriptnames of files in this file should be prefixed with "spell_warr_".
 */

#include "ScriptMgr.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "PathGenerator.h"
#include "Player.h"
#include "Random.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "CellImpl.h"
#include "Creature.h"
#include "CreatureData.h"
#include "GridNotifiersImpl.h"
#include "MotionMaster.h"
#include "MovementTypedefs.h"
#include "Vehicle.h"

enum WarriorSpells
{
    SPELL_WARRIOR_BLADESTORM_PERIODIC_WHIRLWIND     = 50622,
    SPELL_WARRIOR_BLOODTHIRST                       = 23888,
    SPELL_WARRIOR_BLOODTHIRST_DAMAGE                = 23881,
    SPELL_WARRIOR_BLOODSURGE_R1                     = 46913,
    SPELL_WARRIOR_CHARGE                            = 34846,
    SPELL_WARRIOR_DAMAGE_SHIELD_DAMAGE              = 59653,
    SPELL_WARRIOR_DEEP_WOUNDS_RANK_1                = 12162,
    SPELL_WARRIOR_DEEP_WOUNDS_RANK_2                = 12850,
    SPELL_WARRIOR_DEEP_WOUNDS_RANK_3                = 12868,
    SPELL_WARRIOR_DEEP_WOUNDS_PERIODIC              = 12721,
    SPELL_WARRIOR_DEATH_WISH                        = 12328,
    SPELL_WARRIOR_DEATH_WISH_UNSTOPPABLE            = 81272,
    SPELL_WARRIOR_EXECUTE                           = 20647,
    SPELL_WARRIOR_EXECUTE_GCD_REDUCED               = 71069,
    SPELL_WARRIOR_EXTRA_CHARGE                      = 70849,
    SPELL_WARRIOR_GLYPH_OF_EXECUTION                = 58367,
    SPELL_WARRIOR_GLYPH_OF_VIGILANCE                = 63326,
    SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_BUFF        = 65156,
    SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_TALENT      = 64976,
    SPELL_WARRIOR_LAST_STAND_TRIGGERED              = 12976,
    SPELL_WARRIOR_RETALIATION_DAMAGE                = 20240,
    SPELL_WARRIOR_SLAM                              = 50783,
    SPELL_WARRIOR_SLAM_GCD_REDUCED                  = 71072,
    SPELL_WARRIOR_SUDDEN_DEATH_R1                   = 29723,
    SPELL_WARRIOR_SUNDER_ARMOR                      = 58567,
    SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_1   = 12723,
    SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_2   = 26654,
    SPELL_WARRIOR_TAUNT                             = 355,
    SPELL_WARRIOR_UNRELENTING_ASSAULT_RANK_1        = 46859,
    SPELL_WARRIOR_UNRELENTING_ASSAULT_RANK_2        = 46860,
    SPELL_WARRIOR_UNRELENTING_ASSAULT_TRIGGER_1     = 64849,
    SPELL_WARRIOR_UNRELENTING_ASSAULT_TRIGGER_2     = 64850,
    SPELL_WARRIOR_VIGILANCE_PROC                    = 50725,
    SPELL_WARRIOR_VIGILANCE_REDIRECT_THREAT         = 59665,
    SPELL_WARRIOR_IMPROVED_SPELL_REFLECTION_TRIGGER = 59725,
    SPELL_WARRIOR_IMPROVED_DEATH_WISH               = 89764,
    SPELL_WARRIOR_SECOND_WIND_TRIGGER_1             = 29841,
    SPELL_WARRIOR_SECOND_WIND_TRIGGER_2             = 29842,
    SPELL_WARRIOR_GLYPH_OF_BLOCKING                 = 58374,
    SPELL_WARRIOR_STOICISM                          = 70845,
    SPELL_WARRIOR_T10_MELEE_4P_BONUS                = 70847,
    SPELL_WARRIOR_INTERVENE_THREAT                  = 59667,
    SPELL_WARRIOR_AURA_89751                        = 89751,
    SPELL_WARRIOR_PROC_89753                        = 89753
};

enum WarriorSpellIcons
{
    WARRIOR_ICON_ID_SUDDEN_DEATH                    = 1989
};

enum MiscSpells
{
    SPELL_PALADIN_BLESSING_OF_SANCTUARY             = 20911,
    SPELL_PALADIN_GREATER_BLESSING_OF_SANCTUARY     = 25899,
    SPELL_PRIEST_RENEWED_HOPE                       = 63944,
    SPELL_GEN_DAMAGE_REDUCTION_AURA                 = 68066,
    SPELL_CATEGORY_SHIELD_SLAM                      = 1209
};

namespace PolearmStaffInnerAuras
{
namespace
{
struct AuraMapping
{
    uint32 OuterSpellId;
    uint32 InnerSpellId;
};

constexpr AuraMapping AuraMappings[] =
{
    { 12165, 89769 },
    { 12830, 89770 },
    { 12831, 89771 },
    { 12832, 89772 },
    { 12833, 89773 }
};

bool IsPolearmOrStaffEquipped(Player const* player)
{
    if (!player)
        return false;

    Item const* weapon = player->GetUseableItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (!weapon)
        return false;

    ItemTemplate const* weaponTemplate = weapon->GetTemplate();
    if (!weaponTemplate || weaponTemplate->Class != ITEM_CLASS_WEAPON)
        return false;

    return weaponTemplate->SubClass == ITEM_SUBCLASS_WEAPON_POLEARM || weaponTemplate->SubClass == ITEM_SUBCLASS_WEAPON_STAFF;
}

uint32 GetInnerSpellForOuter(uint32 outerSpellId)
{
    for (AuraMapping const& mapping : AuraMappings)
        if (mapping.OuterSpellId == outerSpellId)
            return mapping.InnerSpellId;

    return 0;
}

bool IsMappedOuterSpell(uint32 spellId)
{
    for (AuraMapping const& mapping : AuraMappings)
        if (mapping.OuterSpellId == spellId)
            return true;

    return false;
}

bool ShouldHaveInnerAura(Player const* player, AuraMapping const& mapping)
{
    return player->HasSpell(mapping.OuterSpellId) && IsPolearmOrStaffEquipped(player);
}
}

void Sync(Player* player)
{
    if (!player)
        return;

    if (!player->IsInWorld())
    {
        TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::Sync skipped for player {} ({}) because player is not in world yet", player->GetName(), player->GetGUID().ToString());
        return;
    }

    TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::Sync start for player {} ({})", player->GetName(), player->GetGUID().ToString());

    for (AuraMapping const& mapping : AuraMappings)
    {
        bool const shouldHaveInnerAura = ShouldHaveInnerAura(player, mapping);
        bool const hasInnerAura = player->HasAura(mapping.InnerSpellId);

        TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::Sync player {} outer {} inner {} shouldHave={} hasInner={}",
            player->GetGUID().ToString(), mapping.OuterSpellId, mapping.InnerSpellId, shouldHaveInnerAura, hasInnerAura);

        if (shouldHaveInnerAura)
        {
            if (!hasInnerAura)
            {
                player->CastSpell(player, mapping.InnerSpellId, true);
                TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::Sync applied inner aura {} for player {}", mapping.InnerSpellId, player->GetGUID().ToString());
            }
        }
        else if (hasInnerAura)
        {
            player->RemoveAurasDueToSpell(mapping.InnerSpellId);
            TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::Sync removed inner aura {} for player {}", mapping.InnerSpellId, player->GetGUID().ToString());
        }
    }
}

void OnEquipmentChanged(Player* player)
{
    Sync(player);
}

void OnKnownSpellChanged(Player* player, uint32 spellId)
{
    if (IsMappedOuterSpell(spellId))
        Sync(player);
}

void ScheduleSync(Player* player, Milliseconds delay)
{
    if (!player)
        return;

    ObjectGuid const playerGuid = player->GetGUID();
    player->m_Events.AddEventAtOffset([playerGuid]()
    {
        if (Player* loadedPlayer = ObjectAccessor::FindConnectedPlayer(playerGuid))
        {
            TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::ScheduleSync delayed sync for player {} ({})", loadedPlayer->GetName(), loadedPlayer->GetGUID().ToString());
            Sync(loadedPlayer);
        }
        else
            TC_LOG_DEBUG("scripts.spells", "PolearmStaffInnerAuras::ScheduleSync delayed sync skipped because player {} is no longer connected", playerGuid.ToString());
    }, delay);
}
}

class spell_polearm_staff_outer_aura : public AuraScript
{
    PrepareAuraScript(spell_polearm_staff_outer_aura);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetTarget() ? GetTarget()->ToPlayer() : nullptr)
            PolearmStaffInnerAuras::Sync(player);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetTarget() ? GetTarget()->ToPlayer() : nullptr)
            if (uint32 innerSpellId = PolearmStaffInnerAuras::GetInnerSpellForOuter(GetSpellInfo()->Id))
                player->RemoveAurasDueToSpell(innerSpellId);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_polearm_staff_outer_aura::HandleApply, EFFECT_FIRST_FOUND, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        AfterEffectRemove += AuraEffectRemoveFn(spell_polearm_staff_outer_aura::HandleRemove, EFFECT_FIRST_FOUND, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

class spell_polearm_staff_outer_aura_loader : public SpellScriptLoader
{
public:
    spell_polearm_staff_outer_aura_loader() : SpellScriptLoader("spell_polearm_staff_outer_aura") { }

    AuraScript* GetAuraScript() const override
    {
        return new spell_polearm_staff_outer_aura();
    }
};

class spell_warr_polearm_staff_inner_aura_player : public PlayerScript
{
public:
    spell_warr_polearm_staff_inner_aura_player() : PlayerScript("spell_warr_polearm_staff_inner_aura_player") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        PolearmStaffInnerAuras::ScheduleSync(player, 1s);
        PolearmStaffInnerAuras::ScheduleSync(player, 3s);
    }

    void OnMapChanged(Player* player) override
    {
        PolearmStaffInnerAuras::Sync(player);
        PolearmStaffInnerAuras::ScheduleSync(player, 1s);
    }

    void OnUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override
    {
        PolearmStaffInnerAuras::Sync(player);
    }

    void OnPlayerRepop(Player* player) override
    {
        PolearmStaffInnerAuras::Sync(player);
    }

    void OnPlayerResurrect(Player* player) override
    {
        PolearmStaffInnerAuras::Sync(player);
    }
};

// 71, 2457, 2458 - Warrior Stances
class spell_warr_stance_switch_trigger : public SpellScript
{
    PrepareSpellScript(spell_warr_stance_switch_trigger);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_AURA_89751, SPELL_WARRIOR_PROC_89753 });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->HasAura(SPELL_WARRIOR_AURA_89751))
            return;

        caster->CastSpell(caster, SPELL_WARRIOR_PROC_89753, true);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_warr_stance_switch_trigger::HandleAfterCast);
    }
};

// 81271 - Leap
class spell_warr_leap : public SpellScript
{
    PrepareSpellScript(spell_warr_leap);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (caster->GetTypeId() == TYPEID_PLAYER && !caster->IsInCombat())
            return SPELL_FAILED_CANT_DO_THAT_RIGHT_NOW;
        // The client shows an area as unreachable once the target destination is 4 yards above your position
        WorldLocation const* destination = GetExplTargetDest();

        if (destination && destination->GetPositionZ() - caster->GetPositionZ() > 20.0f)
            return SPELL_FAILED_NOPATH;

        PathGenerator path(caster);
        if (!path.CalculatePath(destination->GetPositionX(), destination->GetPositionY(), destination->GetPositionZ()))
            return SPELL_FAILED_NOPATH;

        PathType const pathType = path.GetPathType();
        if ((pathType & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)) ||
            (path.HasNavigationData() && (pathType & (PATHFIND_NOT_USING_PATH | PATHFIND_SHORTCUT))))
            return SPELL_FAILED_NOPATH;

        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_warr_leap::CheckCast);
    }
};

// 23881 - Bloodthirst
class spell_warr_bloodthirst : public SpellScript
{
    PrepareSpellScript(spell_warr_bloodthirst);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        uint32 APbonus = GetCaster()->GetTotalAttackPowerValue(BASE_ATTACK);
        if (Unit* victim = GetHitUnit())
            APbonus += victim->GetTotalAuraModifier(SPELL_AURA_MELEE_ATTACK_POWER_ATTACKER_BONUS);

        SetEffectValue(CalculatePct(APbonus, GetEffectValue()));
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        GetCaster()->CastSpell(GetCaster(), SPELL_WARRIOR_BLOODTHIRST, true);
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_warr_bloodthirst::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
        OnEffectHit += SpellEffectFn(spell_warr_bloodthirst::HandleDummy, EFFECT_1, SPELL_EFFECT_DUMMY);
    }
};

// "X% of both weapons combined": the spell's WEAPON_PERCENT_DAMAGE effect deals X% of a main hand
// hit; this adds X% of an off-hand hit (dual-wield penalty included) when a player has one
// equipped. Called from OnHit, so crit, armor and damage taken mods still apply to the total.
static void AddOffhandWeaponPercent(SpellScript* script, SpellEffIndex effIndex)
{
    Player* caster = script->GetCaster()->ToPlayer();
    if (!caster || !caster->haveOffhandWeapon())
        return;

    int32 pct = script->GetSpellInfo()->GetEffect(effIndex).CalcValue(caster);
    uint32 offhand = caster->CalculateDamage(OFF_ATTACK, false, true);
    script->SetHitDamage(script->GetHitDamage() + int32(CalculatePct(offhand, pct)));
}

// 52174 - Heroic Leap landing damage (triggered by 81271): 50% of both weapons combined.
// EFFECT_2 is 50% main hand weapon damage.
class spell_warr_heroic_leap_damage : public SpellScript
{
    PrepareSpellScript(spell_warr_heroic_leap_damage);

    void AddOffhand()
    {
        AddOffhandWeaponPercent(this, EFFECT_2);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_warr_heroic_leap_damage::AddOffhand);
    }
};

// 81513 - Dauntless Spin (Fury alternate capstone, one-hand build; needs a one-handed weapon in data):
// 95% of both weapons combined (EFFECT_0 is the main hand part).
class spell_warr_dauntless_spin : public SpellScript
{
    PrepareSpellScript(spell_warr_dauntless_spin);

    void AddOffhand()
    {
        AddOffhandWeaponPercent(this, EFFECT_0);
    }

    // The 8 yd dash's charge movement plays the run animation over Whirlwind's spin (cast kit 369,
    // anim 126), and the spin doesn't resume. Replay the kit once the dash has landed (8 yd at
    // SPEED_CHARGE is about 0.2 sec).
    void Respin()
    {
        Unit* caster = GetCaster();
        caster->m_Events.AddEventAtOffset([caster]() { caster->SendPlaySpellVisual(DAUNTLESS_SPIN_WHIRLWIND_KIT); }, 250ms);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_warr_dauntless_spin::AddOffhand);
        AfterCast += SpellCastFn(spell_warr_dauntless_spin::Respin);
    }

    static constexpr uint32 DAUNTLESS_SPIN_WHIRLWIND_KIT = 369;
};

//29131 - bloodrage
class spell_warr_bloodrage : public AuraScript
{
    PrepareAuraScript(spell_warr_bloodrage);

    bool Load() override
    {
        return GetOwner()->GetTypeId() == TYPEID_PLAYER;
    }

    void UpdateCombat(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {

        Player* player = GetTarget()->ToPlayer();
        player->GetCombatManager().UpdateOwnerCombatState();

    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_warr_bloodrage::UpdateCombat, EFFECT_0, SPELL_AURA_PERIODIC_ENERGIZE, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_warr_bloodrage::UpdateCombat, EFFECT_0, SPELL_AURA_PERIODIC_ENERGIZE, AURA_EFFECT_HANDLE_REAL);
    }
};

// 23880 - Bloodthirst (Heal)
class spell_warr_bloodthirst_heal : public SpellScript
{
    PrepareSpellScript(spell_warr_bloodthirst_heal);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_BLOODTHIRST_DAMAGE });
    }

    void HandleHeal(SpellEffIndex /*effIndex*/)
    {
        SpellInfo const* spellInfo = sSpellMgr->AssertSpellInfo(SPELL_WARRIOR_BLOODTHIRST_DAMAGE);
        int32 const healPct = spellInfo->GetEffect(EFFECT_1).CalcValue(GetCaster());
        SetEffectValue(GetCaster()->CountPctFromMaxHealth(healPct));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_warr_bloodthirst_heal::HandleHeal, EFFECT_0, SPELL_EFFECT_HEAL);
    }
};

// -100 - Charge
class spell_warr_charge : public SpellScript
{
    PrepareSpellScript(spell_warr_charge);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_TALENT, SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_BUFF, SPELL_WARRIOR_CHARGE });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(GetEffectValue());
        caster->CastSpell(caster, SPELL_WARRIOR_CHARGE, args);

        // Juggernaut crit bonus
        if (caster->HasAura(SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_TALENT))
            caster->CastSpell(caster, SPELL_WARRIOR_JUGGERNAUT_CRIT_BONUS_BUFF, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_charge::HandleDummy, EFFECT_1, SPELL_EFFECT_DUMMY);
    }
};

// 12809 - Concussion Blow
class spell_warr_concussion_blow : public SpellScript
{
    PrepareSpellScript(spell_warr_concussion_blow);

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        SetEffectValue(CalculatePct(GetCaster()->GetTotalAttackPowerValue(BASE_ATTACK), GetEffectInfo(EFFECT_2).CalcValue()));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_warr_concussion_blow::HandleDummy, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// -58872 - Damage Shield
class spell_warr_damage_shield : public AuraScript
{
    PrepareAuraScript(spell_warr_damage_shield);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_DAMAGE_SHIELD_DAMAGE });
    }

    void OnProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        // % of amount blocked
        int32 damage = CalculatePct(int32(GetTarget()->GetShieldBlockValue()), aurEff->GetAmount());
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(damage);
        GetTarget()->CastSpell(eventInfo.GetProcTarget(), SPELL_WARRIOR_DAMAGE_SHIELD_DAMAGE, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_warr_damage_shield::OnProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -12162 - Deep Wounds
class spell_warr_deep_wounds : public SpellScript
{
    PrepareSpellScript(spell_warr_deep_wounds);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_WARRIOR_DEEP_WOUNDS_RANK_1,
            SPELL_WARRIOR_DEEP_WOUNDS_RANK_2,
            SPELL_WARRIOR_DEEP_WOUNDS_RANK_3,
            SPELL_WARRIOR_DEEP_WOUNDS_PERIODIC
        });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        int32 damage = GetEffectValue();
        Unit* caster = GetCaster();
        if (Unit* target = GetHitUnit())
        {
            ApplyPct(damage, 16 * GetSpellInfo()->GetRank());

            SpellInfo const* spellInfo = sSpellMgr->AssertSpellInfo(SPELL_WARRIOR_DEEP_WOUNDS_PERIODIC);

            ASSERT(spellInfo->GetMaxTicks() > 0);
            damage /= spellInfo->GetMaxTicks();

            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.AddSpellBP0(damage);
            caster->CastSpell(target, SPELL_WARRIOR_DEEP_WOUNDS_PERIODIC, args);
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_deep_wounds::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// -12834 - Deep Wounds Aura
class spell_warr_deep_wounds_aura : public AuraScript
{
    PrepareAuraScript(spell_warr_deep_wounds_aura);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo)
            return false;

        return eventInfo.GetActor()->GetTypeId() == TYPEID_PLAYER;
    }

    void OnProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* actor = eventInfo.GetActor();
        float damage = 0.f;

        if (eventInfo.GetDamageInfo()->GetAttackType() == OFF_ATTACK)
            damage = (actor->GetFloatValue(UNIT_FIELD_MINOFFHANDDAMAGE) + actor->GetFloatValue(UNIT_FIELD_MAXOFFHANDDAMAGE)) / 2.f;
        else
            damage = (actor->GetFloatValue(UNIT_FIELD_MINDAMAGE) + actor->GetFloatValue(UNIT_FIELD_MAXDAMAGE)) / 2.f;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(damage);
        actor->CastSpell(eventInfo.GetProcTarget(), GetEffectInfo(EFFECT_0).TriggerSpell, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_warr_deep_wounds_aura::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_warr_deep_wounds_aura::OnProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 12328 - Death Wish
class spell_warr_death_wish : public SpellScript
{
    PrepareSpellScript(spell_warr_death_wish);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({
            SPELL_WARRIOR_DEATH_WISH,
            SPELL_WARRIOR_DEATH_WISH_UNSTOPPABLE,
            SPELL_WARRIOR_IMPROVED_DEATH_WISH
        });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!caster->HasAura(SPELL_WARRIOR_IMPROVED_DEATH_WISH))
            return;

        caster->CastSpell(caster, SPELL_WARRIOR_DEATH_WISH_UNSTOPPABLE, true);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_warr_death_wish::HandleAfterCast);
    }
};

// -5308 - Execute
class spell_warr_execute : public SpellScript
{
    PrepareSpellScript(spell_warr_execute);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_EXECUTE });
    }

    void HandleEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();

        if (!caster || !target)
            return;

        // TC stores rage as rage * 10.
        // The normal spell system has already paid Execute's base rage cost
        // before this dummy effect is handled, so this is the remaining rage.
        int32 rageUsed = caster->GetPower(POWER_RAGE);

        // Vanilla Execute consumes all remaining rage on a successful hit.
        if (rageUsed > 0)
            caster->SetPower(POWER_RAGE, 0);

        // 1.12-style damage: base Execute damage + bonus from extra rage.
        // DamageMultiplier comes from the Execute spell data.
        int32 bp = GetEffectValue()
            + int32(rageUsed * GetEffectInfo().DamageMultiplier);

        CastSpellExtraArgs args(GetOriginalCaster()->GetGUID());
        args.AddSpellBP0(bp);

        caster->CastSpell(target, SPELL_WARRIOR_EXECUTE, args);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_execute::HandleEffect, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};
// -29723 - Sudden Death
// -46913 - Bloodsurge
class spell_warr_extra_proc : public AuraScript
{
    PrepareAuraScript(spell_warr_extra_proc);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_WARRIOR_T10_MELEE_4P_BONUS,
            SPELL_WARRIOR_EXTRA_CHARGE,
            SPELL_WARRIOR_SLAM_GCD_REDUCED,
            SPELL_WARRIOR_EXECUTE_GCD_REDUCED
        });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        Unit* target = GetTarget();
        AuraEffect const* bonusAurEff = target->GetAuraEffect(SPELL_WARRIOR_T10_MELEE_4P_BONUS, EFFECT_0);
        if (!bonusAurEff)
            return;

        if (!roll_chance_i(bonusAurEff->GetAmount()))
            return;

        target->CastSpell(nullptr, SPELL_WARRIOR_EXTRA_CHARGE, aurEff);

        SpellInfo const* auraInfo = aurEff->GetSpellInfo();
        if (auraInfo->IsRankOf(sSpellMgr->AssertSpellInfo(SPELL_WARRIOR_BLOODSURGE_R1)))
            target->CastSpell(nullptr, SPELL_WARRIOR_SLAM_GCD_REDUCED, aurEff);
        else if (auraInfo->IsRankOf(sSpellMgr->AssertSpellInfo(SPELL_WARRIOR_SUDDEN_DEATH_R1)))
            target->CastSpell(nullptr, SPELL_WARRIOR_EXECUTE_GCD_REDUCED, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_warr_extra_proc::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 58375 - Glyph of Blocking
class spell_warr_glyph_of_blocking : public AuraScript
{
    PrepareAuraScript(spell_warr_glyph_of_blocking);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_GLYPH_OF_BLOCKING });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* caster = eventInfo.GetActor();
        caster->CastSpell(caster, SPELL_WARRIOR_GLYPH_OF_BLOCKING, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_warr_glyph_of_blocking::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 58387 - Glyph of Sunder Armor
class spell_warr_glyph_of_sunder_armor : public AuraScript
{
    PrepareAuraScript(spell_warr_glyph_of_sunder_armor);

    void HandleEffectCalcSpellMod(AuraEffect const* aurEff, SpellModifier*& spellMod)
    {
        if (!spellMod)
        {
            spellMod = new SpellModifier(aurEff->GetBase());
            spellMod->op = SpellModOp(aurEff->GetMiscValue());
            spellMod->type = SPELLMOD_FLAT;
            spellMod->spellId = GetId();
            spellMod->mask = aurEff->GetSpellEffectInfo().SpellClassMask;
        }

        spellMod->value = aurEff->GetAmount();
    }

    void Register() override
    {
        DoEffectCalcSpellMod += AuraEffectCalcSpellModFn(spell_warr_glyph_of_sunder_armor::HandleEffectCalcSpellMod, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -59088 - Improved Spell Reflection
class spell_warr_improved_spell_reflection : public AuraScript
{
    PrepareAuraScript(spell_warr_improved_spell_reflection);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_IMPROVED_SPELL_REFLECTION_TRIGGER });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        Unit* caster = eventInfo.GetActor();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellMod(SPELLVALUE_MAX_TARGETS, aurEff->GetAmount());
        caster->CastSpell(caster, SPELL_WARRIOR_IMPROVED_SPELL_REFLECTION_TRIGGER, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_warr_improved_spell_reflection::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 3411 - Intervene
class spell_warr_intervene : public SpellScript
{
    PrepareSpellScript(spell_warr_intervene);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_INTERVENE_THREAT });
    }

    void HandleThreat(SpellEffIndex /*effIndex*/)
    {
        Unit* target = GetHitUnit();
        target->CastSpell(target, SPELL_WARRIOR_INTERVENE_THREAT, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_intervene::HandleThreat, EFFECT_0, SPELL_EFFECT_CHARGE);
    }
};

// 5246 - Intimidating Shout
class spell_warr_intimidating_shout : public SpellScript
{
    PrepareSpellScript(spell_warr_intimidating_shout);

    void FilterTargets(std::list<WorldObject*>& unitList)
    {
        unitList.remove(GetExplTargetWorldObject());
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_warr_intimidating_shout::FilterTargets, EFFECT_1, TARGET_UNIT_SRC_AREA_ENEMY);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_warr_intimidating_shout::FilterTargets, EFFECT_2, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

// 70844 - Item - Warrior T10 Protection 4P Bonus
class spell_warr_item_t10_prot_4p_bonus : public AuraScript
{
    PrepareAuraScript(spell_warr_item_t10_prot_4p_bonus);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_STOICISM });
    }

    void HandleProc(ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* target = eventInfo.GetActionTarget();
        int32 bp0 = CalculatePct(target->GetMaxHealth(), GetEffectInfo(EFFECT_1).CalcValue());
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(bp0);
        target->CastSpell(nullptr, SPELL_WARRIOR_STOICISM, args);
    }

    void Register() override
    {
        OnProc += AuraProcFn(spell_warr_item_t10_prot_4p_bonus::HandleProc);
    }
};

// 12975 - Last Stand
class spell_warr_last_stand : public SpellScript
{
    PrepareSpellScript(spell_warr_last_stand);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_LAST_STAND_TRIGGERED });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(caster->CountPctFromMaxHealth(30));
        caster->CastSpell(caster, SPELL_WARRIOR_LAST_STAND_TRIGGERED, args);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_warr_last_stand::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 7384, 7887, 11584, 11585 - Overpower
class spell_warr_overpower : public SpellScript
{
    PrepareSpellScript(spell_warr_overpower);

    void HandleEffect(SpellEffIndex /*effIndex*/)
    {
        uint32 spellId = 0;
        if (GetCaster()->HasAura(SPELL_WARRIOR_UNRELENTING_ASSAULT_RANK_1))
            spellId = SPELL_WARRIOR_UNRELENTING_ASSAULT_TRIGGER_1;
        else if (GetCaster()->HasAura(SPELL_WARRIOR_UNRELENTING_ASSAULT_RANK_2))
            spellId = SPELL_WARRIOR_UNRELENTING_ASSAULT_TRIGGER_2;

        if (!spellId)
            return;

        if (Player* target = GetHitPlayer())
            if (target->IsNonMeleeSpellCast(false, false, true)) // UNIT_STATE_CASTING should not be used here, it's present during a tick for instant casts
                target->CastSpell(target, spellId, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_overpower::HandleEffect, EFFECT_0, SPELL_EFFECT_ANY);
    }
};

// -772 - Rend
class spell_warr_rend : public AuraScript
{
    PrepareAuraScript(spell_warr_rend);

    void CalculateAmount(AuraEffect const* aurEff, int32& amount, bool& canBeRecalculated)
    {
        if (Unit* caster = GetCaster())
        {
            canBeRecalculated = false;

            // Classic scaling: total bonus damage equals 20% of the caster's attack power.
            float ap = caster->GetTotalAttackPowerValue(BASE_ATTACK);
            uint32 amplitude = aurEff->GetAmplitude();
            uint32 maxDuration = aurEff->GetBase()->GetMaxDuration();
            if (!maxDuration)
                maxDuration = GetSpellInfo()->GetMaxDuration();

            uint32 totalTicks = amplitude ? maxDuration / amplitude : 0;
            if (!totalTicks)
                totalTicks = 1;

            float apPerTick = ap * 0.2f / totalTicks;
            amount += int32(caster->ApplyEffectModifiers(GetSpellInfo(), aurEff->GetEffIndex(), apPerTick));

            // "If used while your target is above 75% health, Rend does 35% more damage."
            // as for 3.1.3 only ranks above 9 (wrong tooltip?)
            if (GetSpellInfo()->GetRank() >= 9)
            {
                if (GetUnitOwner()->HasAuraState(AURA_STATE_HEALTH_ABOVE_75_PERCENT, GetSpellInfo(), caster))
                    AddPct(amount, GetEffectInfo(EFFECT_2).CalcValue(caster));
            }
        }
    }

    void Register() override
    {
         DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_warr_rend::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// 20230 - Retaliation
class spell_warr_retaliation : public AuraScript
{
    PrepareAuraScript(spell_warr_retaliation);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_RETALIATION_DAMAGE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // check attack comes not from behind and warrior is not stunned
        return GetTarget()->isInFront(eventInfo.GetActor(), float(M_PI)) && !GetTarget()->HasUnitState(UNIT_STATE_STUNNED);
    }

    void HandleEffectProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(eventInfo.GetProcTarget(), SPELL_WARRIOR_RETALIATION_DAMAGE, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_warr_retaliation::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_warr_retaliation::HandleEffectProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// -29834 - Second Wind
class spell_warr_second_wind : public AuraScript
{
    PrepareAuraScript(spell_warr_second_wind);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_WARRIOR_SECOND_WIND_TRIGGER_1,
            SPELL_WARRIOR_SECOND_WIND_TRIGGER_2
        });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        if (!spellInfo)
            return false;

        return (spellInfo->GetAllEffectsMechanicMask() & ((1 << MECHANIC_ROOT) | (1 << MECHANIC_STUN))) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        static uint32 const triggeredSpells[2] = { SPELL_WARRIOR_SECOND_WIND_TRIGGER_1, SPELL_WARRIOR_SECOND_WIND_TRIGGER_2 };

        PreventDefaultAction();
        Unit* caster = eventInfo.GetActionTarget();
        uint32 spellId = triggeredSpells[GetSpellInfo()->GetRank() - 1];
        caster->CastSpell(caster, spellId, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_warr_second_wind::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_warr_second_wind::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 64380, 65941 - Shattering Throw
class spell_warr_shattering_throw : public SpellScript
{
    PrepareSpellScript(spell_warr_shattering_throw);

    void HandleScript(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);

        // remove shields, will still display immune to damage part
        if (Unit* target = GetHitUnit())
            target->RemoveAurasWithMechanic(1 << MECHANIC_IMMUNE_SHIELD, AURA_REMOVE_BY_ENEMY_SPELL);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_shattering_throw::HandleScript, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

// -1464 - Slam
class spell_warr_slam : public SpellScript
{
    PrepareSpellScript(spell_warr_slam);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_SLAM });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (!GetHitUnit())
            return;
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(GetEffectValue());
        GetCaster()->CastSpell(GetHitUnit(), SPELL_WARRIOR_SLAM, args);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_slam::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 12292, 18765, 35429 - Sweeping Strikes
class spell_warr_sweeping_strikes : public AuraScript
{
    PrepareAuraScript(spell_warr_sweeping_strikes);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_1, SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_2 });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        // Battle and Berserker Stance are melee-class spells. A stance change
        // must not spend a charge even when another enemy is in range.
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || damageInfo->GetDamageType() == NODAMAGE)
            return false;

        _procTarget = eventInfo.GetActor()->SelectNearbyTarget(eventInfo.GetProcTarget());
        return _procTarget != nullptr;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        if (DamageInfo* damageInfo = eventInfo.GetDamageInfo())
        {
            SpellInfo const* spellInfo = damageInfo->GetSpellInfo();
            if (spellInfo && (spellInfo->Id == SPELL_WARRIOR_BLADESTORM_PERIODIC_WHIRLWIND || (spellInfo->Id == SPELL_WARRIOR_EXECUTE && !_procTarget->HasAuraState(AURA_STATE_HEALTHLESS_20_PERCENT))))
            {
                // If triggered by Execute (while target is not under 20% hp) or Bladestorm deals normalized weapon damage
                GetTarget()->CastSpell(_procTarget, SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_2, aurEff);
            }
            else
            {
                CastSpellExtraArgs args(aurEff);
                args.AddSpellBP0(damageInfo->GetDamage());
                GetTarget()->CastSpell(_procTarget, SPELL_WARRIOR_SWEEPING_STRIKES_EXTRA_ATTACK_1, args);
            }
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_warr_sweeping_strikes::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_warr_sweeping_strikes::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }

    Unit* _procTarget = nullptr;
};

// -46951 - Sword and Board
class spell_warr_sword_and_board : public AuraScript
{
    PrepareAuraScript(spell_warr_sword_and_board);

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        // Remove cooldown on Shield Slam
        GetTarget()->GetSpellHistory()->ResetCooldowns([](SpellHistory::CooldownStorageType::iterator itr) -> bool
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(itr->first);
            return spellInfo && spellInfo->GetCategory() == SPELL_CATEGORY_SHIELD_SLAM;
        }, true);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_warr_sword_and_board::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 28845 - Cheat Death
class spell_warr_t3_prot_8p_bonus : public AuraScript
{
    PrepareAuraScript(spell_warr_t3_prot_8p_bonus);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (eventInfo.GetActionTarget()->HealthBelowPct(20))
            return true;

        DamageInfo* damageInfo = eventInfo.GetDamageInfo();
        if (damageInfo && damageInfo->GetDamage())
            if (GetTarget()->HealthBelowPctDamaged(20, damageInfo->GetDamage()))
                return true;

        return false;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_warr_t3_prot_8p_bonus::CheckProc);
    }
};

// 50720 - Vigilance
class spell_warr_vigilance : public AuraScript
{
    PrepareAuraScript(spell_warr_vigilance);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo(
        {
            SPELL_WARRIOR_GLYPH_OF_VIGILANCE,
            SPELL_WARRIOR_VIGILANCE_PROC,
            SPELL_WARRIOR_VIGILANCE_REDIRECT_THREAT,
            SPELL_GEN_DAMAGE_REDUCTION_AURA
        });
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        target->CastSpell(target, SPELL_GEN_DAMAGE_REDUCTION_AURA, true);

        if (Unit* caster = GetCaster())
            target->CastSpell(caster, SPELL_WARRIOR_VIGILANCE_REDIRECT_THREAT, true);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* target = GetTarget();
        if (target->HasAura(SPELL_GEN_DAMAGE_REDUCTION_AURA) &&
            !(target->HasAura(SPELL_PALADIN_BLESSING_OF_SANCTUARY) ||
            target->HasAura(SPELL_PALADIN_GREATER_BLESSING_OF_SANCTUARY) ||
            target->HasAura(SPELL_PRIEST_RENEWED_HOPE)))
        {
            target->RemoveAurasDueToSpell(SPELL_GEN_DAMAGE_REDUCTION_AURA);
        }

        target->GetThreatManager().UnregisterRedirectThreat(SPELL_WARRIOR_VIGILANCE_REDIRECT_THREAT, GetCasterGUID());
    }

    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        _procTarget = GetCaster();
        return _procTarget != nullptr;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(_procTarget, SPELL_WARRIOR_VIGILANCE_PROC, aurEff);
    }

    void Register() override
    {
        OnEffectApply += AuraEffectApplyFn(spell_warr_vigilance::HandleApply, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        OnEffectRemove += AuraEffectRemoveFn(spell_warr_vigilance::HandleRemove, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        DoCheckProc += AuraCheckProcFn(spell_warr_vigilance::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_warr_vigilance::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }

    Unit* _procTarget = nullptr;
};

// 59665 - Vigilance (Redirect Threat)
class spell_warr_vigilance_redirect_threat : public SpellScript
{
    PrepareSpellScript(spell_warr_vigilance_redirect_threat);

    void CheckGlyph(SpellEffIndex /*effIndex*/)
    {
        if (Unit* warrior = GetHitUnit())
            if (AuraEffect const* glyph = warrior->GetAuraEffect(SPELL_WARRIOR_GLYPH_OF_VIGILANCE, EFFECT_0))
                SetEffectValue(GetEffectValue() + glyph->GetAmount());
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_vigilance_redirect_threat::CheckGlyph, EFFECT_0, SPELL_EFFECT_REDIRECT_THREAT);
    }
};

// 50725 - Vigilance (Reset Taunt Cooldown)
class spell_warr_vigilance_trigger : public SpellScript
{
    PrepareSpellScript(spell_warr_vigilance_trigger);

    void HandleScript(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);

        // Remove Taunt cooldown
        if (Player* target = GetHitPlayer())
            target->GetSpellHistory()->ResetCooldown(SPELL_WARRIOR_TAUNT, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_vigilance_trigger::HandleScript, EFFECT_0, SPELL_EFFECT_SCRIPT_EFFECT);
    }
};

//81492 disarm wrapper
class spell_warr_disarm_wrapper : public SpellScript
{
    PrepareSpellScript(spell_warr_disarm_wrapper);

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Unit* target = GetHitUnit())
        {
            AuraApplication* aa = GetCaster()->GetAuraApplication(81491);
            if (aa)
            {
                GetCaster()->CastSpell(target, 81493, true);
            }
            else
            {
                GetCaster()->CastSpell(target, 676, true);
            }
        }
    }
    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_warr_disarm_wrapper::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Manhandle - Protection's alternate capstone (owner, 2026-12-04): "Can pick up
// a unit for 3 seconds, making you move 75% slower. They are unable to act
// during this time. Activating the ability again brings up a reticle to throw
// them. If it's an enemy unit, they take damage when they land. If the thrown
// unit (ally or enemy) lands on top of an enemy the enemy takes damage. Losing
// control of your character drops the unit." Grabbable = anything that can be
// knocked back (owner).
//
// The carry is the stock player-vehicle arrangement of Blood-Queen Lana'thel's
// Frenzied Bloodthirst (71474): the hold aura gives the warrior a vehicle kit
// (aura 296: Vehicle 1001, one passive seat on the head). While it lasts, the
// button(s) holding Manhandle show Hurl (spell_warr_manhandle_hold). An
// override bar (aura 293) did that first, but it replaced the whole main bar
// (owner, 2026-12-04: "it should just be the same button").
enum ManhandleSpells
{
    SPELL_WARRIOR_MANHANDLE         = 81518,    // talent: grab (dummy, any unit, melee range)
    SPELL_WARRIOR_MANHANDLE_HURL    = 81519,    // the override bar's throw (dummy, ground reticle, 15 yd)
    SPELL_WARRIOR_MANHANDLE_HOLD    = 81520,    // warrior, 3 sec: vehicle kit + override bar + 75% slow
    SPELL_WARRIOR_MANHANDLE_HELD    = 81530,    // carried unit: stun without a mechanic, 5 sec, removed by hand
    SPELL_WARRIOR_MANHANDLE_LANDING = 81531,    // a thrown enemy's landing damage
    SPELL_WARRIOR_MANHANDLE_SPLASH  = 81532     // enemies where it lands
};

float constexpr MANHANDLE_SPLASH_RADIUS = 5.0f;
// Launch speed upward: the arc peaks speedZ^2 / 2g above the start, ~5.8 yd
// (owner, 2026-12-04: higher than the first 10 = ~2.6 yd).
float constexpr MANHANDLE_THROW_SPEED_Z = 15.0f;

// "Anything that can be knocked back": Spell::EffectKnockBack's own bar
// (no world or dungeon boss, no creature flagged immune to knockback), plus
// what a seat cannot hold.
static SpellCastResult ManhandleCheckTarget(Unit const* warrior, Unit const* target)
{
    if (warrior->GetVehicleKit() || warrior->GetVehicle() || warrior->IsMounted())
        return SPELL_FAILED_CANT_DO_THAT_RIGHT_NOW;
    if (!target || target == warrior || !target->IsAlive() || !target->IsInWorld())
        return SPELL_FAILED_BAD_TARGETS;
    if (target->GetVehicle() || target->GetVehicleKit() || target->IsCharmed() || target->HasUnitState(UNIT_STATE_POSSESSED))
        return SPELL_FAILED_BAD_TARGETS;
    if (Creature const* creature = target->ToCreature())
    {
        if (creature->isWorldBoss() || creature->IsDungeonBoss() || creature->IsTotem())
            return SPELL_FAILED_BAD_TARGETS;
        if (creature->GetCreatureTemplate()->flags_extra & CREATURE_FLAG_EXTRA_IMMUNITY_KNOCKBACK)
            return SPELL_FAILED_IMMUNE;
    }
    if (!warrior->IsFriendlyTo(target) && !warrior->IsValidAttackTarget(target))
        return SPELL_FAILED_BAD_TARGETS;
    return SPELL_CAST_OK;
}

static Unit* ManhandleGetHeld(Unit* warrior)
{
    if (!warrior->HasAura(SPELL_WARRIOR_MANHANDLE_HOLD))
        return nullptr;
    Vehicle* kit = warrior->GetVehicleKit();
    return kit ? kit->GetPassenger(0) : nullptr;
}

// 81518 - Manhandle
class spell_warr_manhandle : public SpellScript
{
    PrepareSpellScript(spell_warr_manhandle);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_MANHANDLE_HOLD, SPELL_WARRIOR_MANHANDLE_HELD });
    }

    SpellCastResult CheckCast()
    {
        return ManhandleCheckTarget(GetCaster(), GetExplTargetUnit());
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* warrior = GetCaster();
        Unit* target = GetHitUnit();
        if (!target || ManhandleCheckTarget(warrior, target) != SPELL_CAST_OK)
            return;

        if (!warrior->IsFriendlyTo(target))
            warrior->EngageWithTarget(target);

        warrior->CastSpell(warrior, SPELL_WARRIOR_MANHANDLE_HOLD, true);
        if (!warrior->GetVehicleKit())
        {
            warrior->RemoveAurasDueToSpell(SPELL_WARRIOR_MANHANDLE_HOLD);
            return;
        }

        target->InterruptNonMeleeSpells(true);
        warrior->AddAura(SPELL_WARRIOR_MANHANDLE_HELD, target);
        // Seat 0, forced: fully triggered, so a stunned, casting or hostile
        // unit still boards (Unit::EnterVehicle's cast would refuse those).
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(1);
        target->CastSpell(warrior, VEHICLE_SPELL_RIDE_HARDCODED, args);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_warr_manhandle::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_warr_manhandle::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 81520 - Manhandle (the hold). Checked every 250 ms: losing control of the
// warrior (stun, fear, confuse, charm, possess), mounting, or the seat
// emptying ends it, and ending it sets the unit down where the warrior stands.
class spell_warr_manhandle_hold : public AuraScript
{
    PrepareAuraScript(spell_warr_manhandle_hold);

    // The button(s) holding Manhandle show Hurl. Only the client's copy
    // changes: one SMSG_ACTION_BUTTONS built from the saved bars with
    // Manhandle -> Hurl, and the real bars again when the hold ends. The saved
    // bars never change, so a logout or crash mid-hold leaves nothing behind.
    // Hurl is learned with the talent (spell_learn_spell 81518 -> 81519), so
    // the client knows it; the client clears a button holding a spell it does
    // not know and reports the clear back (RiftProgression), which would cost
    // the real Manhandle button - hence the HasSpell guard.
    static void SendBars(Player* player, bool holding)
    {
        if (!holding)
        {
            player->SendActionButtons(1);
            return;
        }
        WorldPacket data(SMSG_ACTION_BUTTONS, 1 + MAX_ACTION_BUTTONS * 4);
        data << uint8(1);
        for (uint8 button = 0; button < MAX_ACTION_BUTTONS; ++button)
        {
            ActionButton const* ab = player->GetActionButton(button);
            uint32 packed = ab ? ab->packedData : 0;
            if (ab && ab->GetType() == ACTION_BUTTON_SPELL && ab->GetAction() == SPELL_WARRIOR_MANHANDLE)
                packed = SPELL_WARRIOR_MANHANDLE_HURL | (uint32(ACTION_BUTTON_SPELL) << 24);
            data << uint32(packed);
        }
        player->SendDirectMessage(&data);
    }

    void HandleBarsOn(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetTarget()->ToPlayer())
            if (player->HasSpell(SPELL_WARRIOR_MANHANDLE_HURL))
                SendBars(player, true);
    }

    void HandleBarsOff(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetTarget()->ToPlayer())
            if (player->HasSpell(SPELL_WARRIOR_MANHANDLE_HURL))
                SendBars(player, false);
    }

    void CalcPeriodic(AuraEffect const* /*aurEff*/, bool& isPeriodic, int32& amplitude)
    {
        isPeriodic = true;
        amplitude = 250;
    }

    void HandleTick(AuraEffect const* aurEff)
    {
        Unit* warrior = GetTarget();
        bool drop = warrior->HasUnitState(UNIT_STATE_CONTROLLED | UNIT_STATE_POSSESSED) || warrior->IsCharmed()
            || warrior->IsMounted() || !warrior->GetVehicleKit();
        // The seat is boarded on the next update (VehicleJoinEvent); a seat
        // still empty after two ticks never got its unit, or lost it.
        if (!drop && aurEff->GetTickNumber() >= 2 && !ManhandleGetHeld(warrior))
            drop = true;
        if (drop)
            Remove();
    }

    // Before the vehicle kit goes (and ejects the unit at the warrior's feet):
    // a unit still seated was not thrown, so it can act again.
    void HandleRemoveKit(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* warrior = GetTarget();
        if (Vehicle* kit = warrior->GetVehicleKit())
            if (Unit* held = kit->GetPassenger(0))
                held->RemoveAurasDueToSpell(SPELL_WARRIOR_MANHANDLE_HELD, warrior->GetGUID());
    }

    void Register() override
    {
        DoEffectCalcPeriodic += AuraEffectCalcPeriodicFn(spell_warr_manhandle_hold::CalcPeriodic, EFFECT_2, SPELL_AURA_MOD_DECREASE_SPEED);
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_warr_manhandle_hold::HandleTick, EFFECT_2, SPELL_AURA_MOD_DECREASE_SPEED);
        OnEffectRemove += AuraEffectRemoveFn(spell_warr_manhandle_hold::HandleRemoveKit, EFFECT_0, SPELL_AURA_SET_VEHICLE_ID, AURA_EFFECT_HANDLE_REAL);
        AfterEffectApply += AuraEffectApplyFn(spell_warr_manhandle_hold::HandleBarsOn, EFFECT_0, SPELL_AURA_SET_VEHICLE_ID, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_warr_manhandle_hold::HandleBarsOff, EFFECT_0, SPELL_AURA_SET_VEHICLE_ID, AURA_EFFECT_HANDLE_REAL);
    }
};

// Enemies of the warrior where the thrown unit lands (not the thrown unit).
struct ManhandleSplashCheck
{
    ManhandleSplashCheck(Unit* warrior, Unit* thrown, Position const& landing) : _warrior(warrior), _thrown(thrown), _landing(landing) { }

    bool operator()(Unit* unit) const
    {
        return unit != _thrown && unit->IsAlive() && unit->GetExactDist(_landing) <= MANHANDLE_SPLASH_RADIUS
            && _warrior->IsValidAttackTarget(unit)
            && unit->IsWithinLOS(_landing.GetPositionX(), _landing.GetPositionY(), _landing.GetPositionZ() + 1.0f);
    }

    Unit* _warrior;
    Unit* _thrown;
    Position _landing;
};

// When the thrown unit lands: it can act again, and the damage goes out.
class ManhandleLandingEvent : public BasicEvent
{
public:
    ManhandleLandingEvent(Unit* warrior, ObjectGuid thrown, Position const& landing) : _warrior(warrior), _thrown(thrown), _landing(landing) { }

    bool Execute(uint64 /*time*/, uint32 /*diff*/) override
    {
        Unit* thrown = ObjectAccessor::GetUnit(*_warrior, _thrown);
        if (thrown)
            thrown->RemoveAurasDueToSpell(SPELL_WARRIOR_MANHANDLE_HELD, _warrior->GetGUID());
        if (!_warrior->IsAlive() || !_warrior->IsInWorld())
            return true;

        if (thrown && thrown->IsAlive() && _warrior->IsValidAttackTarget(thrown))
            _warrior->CastSpell(thrown, SPELL_WARRIOR_MANHANDLE_LANDING, true);

        std::list<Unit*> under;
        ManhandleSplashCheck check(_warrior, thrown, _landing);
        Trinity::UnitListSearcher<ManhandleSplashCheck> searcher(_warrior, under, check);
        Cell::VisitAllObjects(_warrior, searcher, _warrior->GetExactDist(_landing) + MANHANDLE_SPLASH_RADIUS + 5.0f);
        for (Unit* unit : under)
            _warrior->CastSpell(unit, SPELL_WARRIOR_MANHANDLE_SPLASH, true);
        return true;
    }

private:
    Unit* _warrior;
    ObjectGuid _thrown;
    Position _landing;
};

// 81519 - Hurl
class spell_warr_manhandle_hurl : public SpellScript
{
    PrepareSpellScript(spell_warr_manhandle_hurl);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_WARRIOR_MANHANDLE_HOLD, SPELL_WARRIOR_MANHANDLE_LANDING, SPELL_WARRIOR_MANHANDLE_SPLASH });
    }

    SpellCastResult CheckCast()
    {
        Unit* warrior = GetCaster();
        if (!ManhandleGetHeld(warrior))
            return SPELL_FAILED_CANT_DO_THAT_RIGHT_NOW;

        // The landing must be ground the warrior could walk to - Heroic
        // Leap's own check (spell_warr_leap), without its combat rule (owner,
        // 2026-12-04: "ensure you cannot throw onto invalid terrain").
        WorldLocation const* dest = GetExplTargetDest();
        if (!dest)
            return SPELL_FAILED_BAD_TARGETS;
        if (dest->GetPositionZ() - warrior->GetPositionZ() > 20.0f)
            return SPELL_FAILED_NOPATH;

        PathGenerator path(warrior);
        if (!path.CalculatePath(dest->GetPositionX(), dest->GetPositionY(), dest->GetPositionZ()))
            return SPELL_FAILED_NOPATH;

        PathType const pathType = path.GetPathType();
        if ((pathType & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)) ||
            (path.HasNavigationData() && (pathType & (PATHFIND_NOT_USING_PATH | PATHFIND_SHORTCUT))))
            return SPELL_FAILED_NOPATH;

        return SPELL_CAST_OK;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* warrior = GetCaster();
        Unit* held = ManhandleGetHeld(warrior);
        WorldLocation const* dest = GetHitDest();
        if (!held || !dest)
            return;

        Position landing = dest->GetPosition();
        warrior->UpdateAllowedPositionZ(landing.m_positionX, landing.m_positionY, landing.m_positionZ);

        // Off the seat straight onto the arc (Unit::_ExitVehicle's jump exit),
        // then its ride aura (whose handler finds it already off) and the
        // hold, so the hold's removal - which sets a still-seated unit down
        // and frees it - finds the seat empty. The unit stays stunned in the
        // air until it lands.
        // A lob: the height sets the airtime, and the unit covers the
        // distance in exactly that time, so a short toss floats as high as a
        // long one instead of slamming down.
        float const flight = 2.0f * MANHANDLE_THROW_SPEED_Z / Movement::gravity;
        float const speedXY = std::max(held->GetExactDist(landing) / flight, 1.0f);
        held->_ExitVehicle(&landing, speedXY, MANHANDLE_THROW_SPEED_Z);
        warrior->RemoveAurasByType(SPELL_AURA_CONTROL_VEHICLE, held->GetGUID());
        warrior->RemoveAurasDueToSpell(SPELL_WARRIOR_MANHANDLE_HOLD);
        warrior->m_Events.AddEvent(new ManhandleLandingEvent(warrior, held->GetGUID(), landing),
            warrior->m_Events.CalculateTime(Milliseconds(uint32(flight * IN_MILLISECONDS) + 100)));
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_warr_manhandle_hurl::CheckCast);
        OnEffectHit += SpellEffectFn(spell_warr_manhandle_hurl::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_warrior_spell_scripts()
{
    new spell_polearm_staff_outer_aura_loader();
    new spell_warr_polearm_staff_inner_aura_player();

    RegisterSpellScript(spell_warr_bloodthirst);
    RegisterSpellScript(spell_warr_dauntless_spin);
    RegisterSpellScript(spell_warr_heroic_leap_damage);
    RegisterSpellScript(spell_warr_bloodthirst_heal);
    RegisterSpellScript(spell_warr_charge);
    RegisterSpellScript(spell_warr_concussion_blow);
    RegisterSpellScript(spell_warr_damage_shield);
    RegisterSpellScript(spell_warr_deep_wounds);
    RegisterSpellScript(spell_warr_deep_wounds_aura);
    RegisterSpellScript(spell_warr_death_wish);
    RegisterSpellScript(spell_warr_execute);
    RegisterSpellScript(spell_warr_extra_proc);
    RegisterSpellScript(spell_warr_glyph_of_blocking);
    RegisterSpellScript(spell_warr_glyph_of_sunder_armor);
    RegisterSpellScript(spell_warr_improved_spell_reflection);
    RegisterSpellScript(spell_warr_intervene);
    RegisterSpellScript(spell_warr_intimidating_shout);
    RegisterSpellScript(spell_warr_item_t10_prot_4p_bonus);
    RegisterSpellScript(spell_warr_last_stand);
    RegisterSpellScript(spell_warr_overpower);
    RegisterSpellScript(spell_warr_rend);
    RegisterSpellScript(spell_warr_retaliation);
    RegisterSpellScript(spell_warr_second_wind);
    RegisterSpellScript(spell_warr_shattering_throw);
    RegisterSpellScript(spell_warr_slam);
    RegisterSpellScript(spell_warr_sweeping_strikes);
    RegisterSpellScript(spell_warr_sword_and_board);
    RegisterSpellScript(spell_warr_t3_prot_8p_bonus);
    RegisterSpellScript(spell_warr_vigilance);
    RegisterSpellScript(spell_warr_vigilance_redirect_threat);
    RegisterSpellScript(spell_warr_vigilance_trigger);
    RegisterSpellScript(spell_warr_bloodrage);
    RegisterSpellScript(spell_warr_leap);
    RegisterSpellScript(spell_warr_disarm_wrapper);
    RegisterSpellScript(spell_warr_stance_switch_trigger);
    RegisterSpellScript(spell_warr_manhandle);
    RegisterSpellScript(spell_warr_manhandle_hold);
    RegisterSpellScript(spell_warr_manhandle_hurl);
}
