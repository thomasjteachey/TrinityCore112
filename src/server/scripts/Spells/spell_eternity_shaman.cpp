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
 * Eternity (the realm that runs WoW: Forever's classes): shaman spell scripts.
 * Scriptnames in this file are bound in eternityworld only
 * (centurion/eternity/server/eternity_spell_scripts_shaman.tsv).
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "EternityCombat.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Map.h"
#include "ItemTemplate.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "ThreatManager.h"
#include "Spell.h"
#include "Totem.h"
#include "Unit.h"
#include <algorithm>
#include <list>

enum EternityShamanSpells
{
    SPELL_ETY_SHA_EARTHBIND_TOTEM_PASSIVE       = 6474,
    SPELL_ETY_SHA_FLAMETONGUE_ATTACK            = 10444,
    SPELL_ETY_SHA_FLURRY_HASTE                  = 16257,
    SPELL_ETY_SHA_SPIRIT_WEAPONS                = 16268,
    SPELL_ETY_SHA_STORMSTRIKE                   = 17364,
    SPELL_ETY_SHA_ELEMENTAL_DEVASTATION_CRIT    = 30165,
    SPELL_ETY_SHA_MAELSTROM_WEAPON_BUFF         = 408505,
    SPELL_ETY_SHA_EARTH_SHIELD_HEAL             = 408519,
    SPELL_ETY_SHA_SPIRIT_OF_THE_ALPHA           = 408696,
    SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_HEAL       = 409333,
    SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_DAMAGE     = 409337,
    SPELL_ETY_SHA_MOLTEN_BLAST                  = 425339,
    SPELL_ETY_SHA_LOYAL_BETA                    = 443320,
    SPELL_ETY_SHA_EARTHBOUND                    = 1222988,
    SPELL_ETY_SHA_EARTHBOUND_ROOT               = 1238289,
    SPELL_ETY_SHA_IMPROVED_STORMSTRIKE_REGEN    = 1238931
};

enum EternityShamanFamilyFlags
{
    // SpellFamilyFlags[0]
    ETY_SHA_FLAG0_FLAME_SHOCK       = 0x10000000
};

namespace
{
    // Talent ranks and helper rows. The realm's rank chains are not relied on.
    constexpr uint32 ImprovedWeaponTotemsRanks[]  = { 29192, 29193 };
    constexpr uint32 ImprovedStormstrikeRanks[]   = { 1223031, 1400010 };
    constexpr uint32 MaelstromWeaponHelpers[]     = { 1410063, 1410064, 1410065, 1410066, 1410067 };
    constexpr uint32 RockbiterWeaponRanks[]       = { 8017, 8018, 8019, 10399, 16314, 16315, 16316 };

    template <std::size_t N>
    AuraEffect const* GetRankEffect(Unit const* unit, uint32 const (&ranks)[N], SpellEffIndex effIndex)
    {
        for (uint32 spellId : ranks)
            if (AuraEffect const* aurEff = unit->GetAuraEffect(spellId, effIndex))
                return aurEff;

        return nullptr;
    }

    // Improved Weapon Totems of the shaman whose totem gives a weapon totem aura.
    // Effect 0: Windfury Totem's attack power, effect 1: Flametongue Totem's damage.
    AuraEffect const* GetImprovedWeaponTotems(Unit const* totem, SpellEffIndex effIndex)
    {
        if (!totem)
            return nullptr;

        return GetRankEffect(totem->GetCharmerOrOwnerOrSelf(), ImprovedWeaponTotemsRanks, effIndex);
    }

    // The speed written on the main hand weapon ($mws), in milliseconds.
    uint32 GetMainHandWeaponSpeed(Unit const* unit)
    {
        if (Player const* player = unit->ToPlayer())
            if (Item const* weapon = player->GetWeaponForAttack(BASE_ATTACK, true))
                return weapon->GetTemplate()->Delay;

        return unit->GetAttackTime(BASE_ATTACK);
    }

    bool HasRockbiterWeapon(Player const* player)
    {
        for (WeaponAttackType attackType : { BASE_ATTACK, OFF_ATTACK })
        {
            Item const* weapon = player->GetWeaponForAttack(attackType, true);
            if (!weapon)
                continue;

            uint32 const enchantId = weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT);
            if (!enchantId)
                continue;

            for (uint32 rank : RockbiterWeaponRanks)
            {
                SpellInfo const* rockbiter = sSpellMgr->GetSpellInfo(rank);
                if (!rockbiter)
                    continue;

                for (SpellEffectInfo const& effect : rockbiter->GetEffects())
                    if (effect.IsEffect(SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY) && uint32(effect.MiscValue) == enchantId)
                        return true;
            }
        }

        return false;
    }

    // Spirit Weapons: "reduces all threat generated by your attacks by $s1%
    // while Rockbiter Weapon is not active, and increases all threat generated
    // by $s3% while Rockbiter Weapon is active." The talent's threat effect
    // holds one value or the other.
    void SyncSpiritWeapons(Player* player)
    {
        AuraEffect* threat = player->GetAuraEffect(SPELL_ETY_SHA_SPIRIT_WEAPONS, EFFECT_0);
        AuraEffect const* withRockbiter = player->GetAuraEffect(SPELL_ETY_SHA_SPIRIT_WEAPONS, EFFECT_2);
        if (!threat || !withRockbiter)
            return;

        int32 const wanted = HasRockbiterWeapon(player) ? withRockbiter->GetAmount() : threat->GetSpellEffectInfo().CalcValue(player);
        if (threat->GetAmount() != wanted)
            threat->ChangeAmount(wanted);
    }
}

// 8230, 8250, 10521, 15036 - Flametongue Totem (the aura on party members)
// "Main hand attacks deal an additional ${$16389m1/77} to ${$16389M1/25} Fire
// damage." The effect's value is the id of the proc spell.
// After ForeverCore's classic_spell_sha_weapon_totem_aura.
class spell_ety_sha_flametongue_totem : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_flametongue_totem);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ uint32(spellInfo->GetEffect(EFFECT_0).CalcValue()) });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        Unit const* target = eventInfo.GetActionTarget();
        return damageInfo && damageInfo->GetAttackType() == BASE_ATTACK && target && target->IsAlive();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        uint32 const procSpellId = uint32(aurEff->GetSpellEffectInfo().CalcValue());
        SpellInfo const* procSpell = sSpellMgr->GetSpellInfo(procSpellId);
        if (!procSpell)
            return;

        // Improved Weapon Totems: "increases the damage caused by your
        // Flametongue Totem by $s2%."
        CastSpellExtraArgs args(aurEff);
        if (AuraEffect const* improved = GetImprovedWeaponTotems(GetCaster(), EFFECT_1))
        {
            int32 value = procSpell->GetEffect(EFFECT_0).CalcValue();
            AddPct(value, improved->GetAmount());
            args.AddSpellBP0(value);
        }

        GetTarget()->CastSpell(eventInfo.GetActionTarget(), procSpellId, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_flametongue_totem::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_flametongue_totem::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 8248, 8253, 10523, 16389 - Flametongue Totem Proc
// The value is the damage of a hundred seconds of weapon speed, as with
// Flametongue Weapon; the aura's text gives the two ends ($m1/77 and $M1/25).
// After ForeverCore's classic_spell_sha_flametongue_proc.
class spell_ety_sha_flametongue_totem_proc : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_flametongue_totem_proc);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_FLAMETONGUE_ATTACK });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        float const value = float(GetEffectValue());
        if (value <= 0.0f)
            return;

        float damage = value * float(GetMainHandWeaponSpeed(caster)) / 100000.0f;
        damage = std::clamp(damage, value / 77.0f, value / 25.0f);

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(int32(damage));
        caster->CastSpell(target, SPELL_ETY_SHA_FLAMETONGUE_ATTACK, args);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_sha_flametongue_totem_proc::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 8515, 10609, 10612 - Windfury Totem (the aura on party members)
// "Main hand attacks have a $h% chance to grant 1 extra attack with $s2
// increased attack power." Effect 0's value is the id of the proc spell (the
// attack power aura and the extra attack), effect 1's the attack power.
// After ForeverCore's classic_spell_sha_weapon_totem_aura.
class spell_ety_sha_windfury_totem : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_windfury_totem);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ uint32(spellInfo->GetEffect(EFFECT_0).CalcValue()) });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetAttackType() == BASE_ATTACK;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        AuraEffect const* power = GetEffect(EFFECT_1);
        if (!power)
            return;

        // Improved Weapon Totems: "Increases the melee attack power bonus of
        // your Windfury Totem by $s1%."
        int32 attackPower = power->GetAmount();
        if (AuraEffect const* improved = GetImprovedWeaponTotems(GetCaster(), EFFECT_0))
            AddPct(attackPower, improved->GetAmount());

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(attackPower);
        GetTarget()->CastSpell(GetTarget(), uint32(aurEff->GetSpellEffectInfo().CalcValue()), args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_windfury_totem::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_windfury_totem::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 16176, 16235, 16240 - Ancestral Healing
// "Increases your target's armor value by $m1% for $16177d after getting a
// critical effect from one of your healing spells."
class spell_ety_sha_ancestral_healing : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_ancestral_healing);

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ spellInfo->GetEffect(EFFECT_0).TriggerSpell });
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
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), aurEff->GetSpellEffectInfo().TriggerSpell, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_ancestral_healing::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_ancestral_healing::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 16256, 16281, 16282, 16283, 16284 - Flurry
// "Increases your attack speed by $m1% for your next $16257n swings after
// dealing a melee critical strike."
class spell_ety_sha_flurry : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_flurry);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_FLURRY_HASTE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_SHA_FLURRY_HASTE, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_flurry::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_flurry::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 30160, 29179, 29180 - Elemental Devastation
// "Your Critical Strikes with direct damage spells increase your chance to
// get a Critical Strike with melee attacks by $m1% for $30165d."
class spell_ety_sha_elemental_devastation : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_elemental_devastation);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_ELEMENTAL_DEVASTATION_CRIT });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return eventInfo.GetSpellInfo() && eventInfo.GetDamageInfo() && (eventInfo.GetHitMask() & PROC_HIT_CRITICAL);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(aurEff->GetAmount());
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_SHA_ELEMENTAL_DEVASTATION_CRIT, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_elemental_devastation::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_elemental_devastation::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 16268 - Spirit Weapons
// "...reduces all threat generated by your attacks by $s1% while Rockbiter
// Weapon is not active, and increases all threat generated by $s3% while
// Rockbiter Weapon is active."
// Putting an imbue on a weapon has no script hook and the row has no proc
// flags: eternity_spell_proc_shaman.tsv has the talent asked on the shaman's
// attacks and casts, where the threat effect is set to the value that holds.
// The talent itself procs nothing.
class spell_ety_sha_spirit_weapons : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_spirit_weapons);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (uint32 rank : RockbiterWeaponRanks)
            if (!ValidateSpellInfo({ rank }))
                return false;

        return true;
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        // the weapons are not there yet when the talent is applied at login
        if (Player* player = GetTarget()->ToPlayer())
        {
            // Forever's 16268 has three aura effects but no SPELL_EFFECT_PARRY.
            if (player->GetClass() == CLASS_SHAMAN)
                player->SetCanParry(true);
            player->m_Events.AddEventAtOffset([player]() { SyncSpiritWeapons(player); }, Milliseconds(1));
        }
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        // Keep a separately learned Parry if the character has one.
        if (Player* player = GetTarget()->ToPlayer(); player && player->GetClass() == CLASS_SHAMAN)
            player->SetCanParry(player->HasSpell(3127) || player->HasSpell(3124) || player->HasSpell(18848));
    }

    bool CheckProc(ProcEventInfo& /*eventInfo*/)
    {
        if (Player* player = GetTarget()->ToPlayer())
            SyncSpiritWeapons(player);

        return false;
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_sha_spirit_weapons::HandleApply, EFFECT_0, SPELL_AURA_MOD_THREAT, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_sha_spirit_weapons::HandleRemove, EFFECT_0, SPELL_AURA_MOD_THREAT, AURA_EFFECT_HANDLE_REAL);
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_spirit_weapons::CheckProc);
    }
};

// 26545 - Lightning Shield (the dummy the shield ranks trigger)
// "...the attacker will be struck for $26364s1 Nature damage." Each rank of
// the shield names its own damage spell in its tooltip.
// After ForeverCore's classic_spell_sha_lightning_shield.
class spell_ety_sha_lightning_shield_proc : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_lightning_shield_proc);

    struct RankSpells
    {
        uint32 Shield;
        uint32 Damage;
    };

    static constexpr RankSpells Ranks[] =
    {
        { 324,   26364 },
        { 325,   26365 },
        { 905,   26366 },
        { 945,   26367 },
        { 8134,  26369 },
        { 10431, 26370 },
        { 10432, 26363 }
    };

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (RankSpells const& rank : Ranks)
            if (!ValidateSpellInfo({ rank.Damage }))
                return false;

        return true;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        for (RankSpells const& rank : Ranks)
        {
            if (caster->HasAura(rank.Shield))
            {
                caster->CastSpell(target, rank.Damage, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
                return;
            }
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_sha_lightning_shield_proc::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 408498, 1400006, 1400007, 1400008, 1400009 - Maelstrom Weapon
// "...when you deal damage with a melee attack, you have a
// ${($mws*$m2/60)*100}% chance (based on weapon speed) to reduce the cast time
// and Mana cost of your next Lightning Bolt spell by $m1% and to increase its
// damage by 15%. Stacks up to 5 times."
// The damage of each rank is effect 1 of its helper row (1410063-1410067).
class spell_ety_sha_maelstrom_weapon : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_maelstrom_weapon);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_MAELSTROM_WEAPON_BUFF });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return false;

        if (!(eventInfo.GetTypeMask() & (PROC_FLAG_DONE_MELEE_AUTO_ATTACK | PROC_FLAG_DONE_SPELL_MELEE_DMG_CLASS)))
            return false;

        // $mws is the main hand weapon's speed in seconds
        float const chance = float(GetMainHandWeaponSpeed(GetTarget())) * float(aurEff->GetAmount()) / 600.0f;
        return roll_chance_f(chance);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        AuraEffect const* reduction = GetEffect(EFFECT_0);
        if (!reduction)
            return;

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(reduction->GetAmount());
        args.AddSpellMod(SPELLVALUE_BASE_POINT1, reduction->GetAmount());
        if (AuraEffect const* damage = GetRankEffect(target, MaelstromWeaponHelpers, EFFECT_1))
            args.AddSpellMod(SPELLVALUE_BASE_POINT2, damage->GetAmount());

        target->CastSpell(target, SPELL_ETY_SHA_MAELSTROM_WEAPON_BUFF, args);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_sha_maelstrom_weapon::CheckProc, EFFECT_1, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_maelstrom_weapon::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 408514 - Earth Shield
// "...causing attacks to heal the shielded target for
// ${$m1*$<healpower>/100}. This effect can only occur once every few
// seconds. $n charges."
// The heal is the amount of the aura's first effect. $<healpower> is a level
// curve of the realm's SpellDescriptionVariables.dbc (entry 5017), which the
// server does not load: until it does, the amount is the row's plain $m1.
class spell_ety_sha_earth_shield : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_earth_shield);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_EARTH_SHIELD_HEAL });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        return damageInfo && damageInfo->GetDamage();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        Unit* target = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.SetOriginalCaster(GetCasterGUID());
        args.AddSpellBP0(aurEff->GetAmount());
        target->CastSpell(target, SPELL_ETY_SHA_EARTH_SHIELD_HEAL, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_earth_shield::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_earth_shield::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 408696 - Spirit of the Alpha
// "If cast on a target other than self, the Shaman also gains Loyal Beta...
// A target cannot have both Spirit of the Alpha and Loyal Beta at the same
// time."
class spell_ety_sha_spirit_of_the_alpha : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_spirit_of_the_alpha);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_LOYAL_BETA });
    }

    void HandleHit(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!target)
            return;

        target->RemoveAurasDueToSpell(SPELL_ETY_SHA_LOYAL_BETA);
        if (target == caster)
            return;

        caster->RemoveAurasDueToSpell(GetSpellInfo()->Id);
        caster->CastSpell(caster, SPELL_ETY_SHA_LOYAL_BETA, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_sha_spirit_of_the_alpha::HandleHit, EFFECT_0, SPELL_EFFECT_APPLY_AURA);
    }
};

// The row's third effect is an absorb of $s3 of every school, which nothing
// in the tooltip speaks of: it is kept from absorbing.
class spell_ety_sha_spirit_of_the_alpha_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_spirit_of_the_alpha_aura);

    void HandleAbsorb(AuraEffect* /*aurEff*/, DamageInfo& /*dmgInfo*/, uint32& absorbAmount)
    {
        PreventDefaultAction();
        absorbAmount = 0;
    }

    void Register() override
    {
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_ety_sha_spirit_of_the_alpha_aura::HandleAbsorb, EFFECT_2);
    }
};

// 409324 - Ancestral Guidance
// "For the next $d, $s1% of your damage is converted to healing on up to 3
// nearby party members, and $s2% of your healing is converted to damage on
// your most recent Flame Shock target."
// After ForeverCore's classic_spell_sha_ancestral_guidance.
class spell_ety_sha_ancestral_guidance : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_ancestral_guidance);

    static constexpr int32 MaxHealTargets = 3;  // "up to 3": the heal's row has no limit

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_HEAL, SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_DAMAGE });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (SpellInfo const* spellInfo = eventInfo.GetSpellInfo())
            if (spellInfo->Id == SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_HEAL || spellInfo->Id == SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_DAMAGE)
                return false;

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        HealInfo const* healInfo = eventInfo.GetHealInfo();
        return (damageInfo && damageInfo->GetDamage()) || (healInfo && healInfo->GetEffectiveHeal());
    }

    // The shaman's Flame Shock with the most time left is the latest one.
    Unit* FindFlameShockTarget(Unit* shaman) const
    {
        SpellInfo const* damageSpell = sSpellMgr->GetSpellInfo(SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_DAMAGE);
        if (!damageSpell)
            return nullptr;

        float const range = damageSpell->GetMaxRange(false, shaman);
        if (range <= 0.0f)
            return nullptr;

        std::list<Unit*> targets;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(shaman, shaman, range);
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(shaman, targets, check);
        Cell::VisitAllObjects(shaman, searcher, range);

        Unit* best = nullptr;
        int32 bestDuration = 0;
        for (Unit* unit : targets)
        {
            if (!unit->IsAlive() || !shaman->IsValidAttackTarget(unit))
                continue;

            AuraEffect const* flameShock = unit->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_SHAMAN, ETY_SHA_FLAG0_FLAME_SHOCK, 0, 0, shaman->GetGUID());
            if (!flameShock)
                continue;

            int32 const duration = flameShock->GetBase()->GetDuration();
            if (!best || duration > bestDuration)
            {
                best = unit;
                bestDuration = duration;
            }
        }

        return best;
    }

    void HandleDamage(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        if (!damageInfo || !damageInfo->GetDamage())
            return;

        int32 const heal = CalculatePct(int32(damageInfo->GetDamage()), aurEff->GetAmount());
        if (heal <= 0)
            return;

        Unit* shaman = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(heal);
        args.AddSpellMod(SPELLVALUE_MAX_TARGETS, MaxHealTargets);
        shaman->CastSpell(shaman, SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_HEAL, args);
    }

    void HandleHeal(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        HealInfo const* healInfo = eventInfo.GetHealInfo();
        if (!healInfo || !healInfo->GetEffectiveHeal())
            return;

        int32 const damage = CalculatePct(int32(healInfo->GetEffectiveHeal()), aurEff->GetAmount());
        if (damage <= 0)
            return;

        Unit* shaman = GetTarget();
        Unit* enemy = FindFlameShockTarget(shaman);
        if (!enemy)
            return;

        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(damage);
        shaman->CastSpell(enemy, SPELL_ETY_SHA_ANCESTRAL_GUIDANCE_DAMAGE, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_ancestral_guidance::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_ancestral_guidance::HandleDamage, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_ancestral_guidance::HandleHeal, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 425339 - Molten Blast
// "...for ${$<damagepower>*$m1/100+$m2/100*$AP} to
// ${$<damagepower>*$M1/100+$m2/100*$AP} Fire damage."
// The attack power part is added here. $<damagepower> is a level curve of the
// realm's SpellDescriptionVariables.dbc (entry 5020), which the server does
// not load: the first part stays the row's plain $m1 to $M1 until it does.
class spell_ety_sha_molten_blast : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_molten_blast);

    void HandleDamage(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        int32 const attackPowerPct = GetEffectInfo(EFFECT_1).CalcValue(caster);
        SetEffectValue(GetEffectValue() + int32(CalculatePct(caster->GetTotalAttackPowerValue(BASE_ATTACK), attackPowerPct)));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_sha_molten_blast::HandleDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 8050, 8052, 8053, 10447, 10448, 29228 - Flame Shock
// Molten Blast: "Flame Shock periodic damage has a $s3% chance to reset the
// cooldown on Molten Blast."
class spell_ety_sha_flame_shock : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_flame_shock);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_MOLTEN_BLAST });
    }

    void HandleTick(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        Player* shaman = caster ? caster->ToPlayer() : nullptr;
        if (!shaman || !shaman->HasSpell(SPELL_ETY_SHA_MOLTEN_BLAST))
            return;

        SpellHistory* history = shaman->GetSpellHistory();
        if (!history->HasCooldown(SPELL_ETY_SHA_MOLTEN_BLAST))
            return;

        SpellInfo const* moltenBlast = sSpellMgr->GetSpellInfo(SPELL_ETY_SHA_MOLTEN_BLAST);
        if (moltenBlast && roll_chance_i(moltenBlast->GetEffect(EFFECT_2).CalcValue(shaman)))
            history->ResetCooldown(SPELL_ETY_SHA_MOLTEN_BLAST, true);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_sha_flame_shock::HandleTick, EFFECT_1, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// 6474 - Earthbind Totem Passive
// Earthbound (1222988): "Your Earthbind Totem Immobilizes nearby targets for
// $1238289d when cast."
// After ForeverCore's classic_spell_sha_earthbind_totem_passive.
class spell_ety_sha_earthbind_totem_passive : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_earthbind_totem_passive);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_EARTHBOUND, SPELL_ETY_SHA_EARTHBOUND_ROOT });
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* totem = GetTarget();
        Unit* shaman = totem->GetOwner();
        if (!shaman)
            return;

        AuraEffect const* earthbound = shaman->GetAuraEffect(SPELL_ETY_SHA_EARTHBOUND, EFFECT_0);
        if (!earthbound || !roll_chance_i(earthbound->GetAmount()))
            return;

        totem->CastSpell(totem, SPELL_ETY_SHA_EARTHBOUND_ROOT, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_sha_earthbind_totem_passive::HandleApply, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }
};

// 17364 - Stormstrike
// Improved Stormstrike: "When you Stormstrike, you have a $m1% chance to gain
// $1238931s1% mana regeneration while casting spells for $1238931d..."
// After ForeverCore's classic_spell_sha_stormstrike.
class spell_ety_sha_stormstrike : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_stormstrike);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_IMPROVED_STORMSTRIKE_REGEN });
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        AuraEffect const* talent = GetRankEffect(caster, ImprovedStormstrikeRanks, EFFECT_0);
        if (!talent || !roll_chance_i(talent->GetAmount()))
            return;

        caster->CastSpell(caster, SPELL_ETY_SHA_IMPROVED_STORMSTRIKE_REGEN, CastSpellExtraArgs(TRIGGERED_FULL_MASK));
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_sha_stormstrike::HandleAfterCast);
    }
};

// 1223031, 1400010 - Improved Stormstrike
// "...and Stormstrike's cooldown has a $m2% chance to reset each time you
// Dodge or Parry."
class spell_ety_sha_improved_stormstrike : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_improved_stormstrike);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_SHA_STORMSTRIKE });
    }

    bool CheckProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (!(eventInfo.GetHitMask() & (PROC_HIT_DODGE | PROC_HIT_PARRY)))
            return false;

        if (!GetTarget()->GetSpellHistory()->HasCooldown(SPELL_ETY_SHA_STORMSTRIKE))
            return false;

        return roll_chance_i(aurEff->GetAmount());
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->GetSpellHistory()->ResetCooldown(SPELL_ETY_SHA_STORMSTRIKE, true);
    }

    void Register() override
    {
        DoCheckEffectProc += AuraCheckEffectProcFn(spell_ety_sha_improved_stormstrike::CheckProc, EFFECT_1, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_improved_stormstrike::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 408341, 408342, 408343, 408344, 408345 - Fire Nova
// "Instantly inflicts $408423s1 fire damage to enemies within $408423a1 yd of
// your active Fire totem."
class spell_ety_sha_fire_nova : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_fire_nova);

    static uint32 GetDamageSpell(uint32 spellId)
    {
        switch (spellId)
        {
            case 408341: return 408423;
            case 408342: return 408424;
            case 408343: return 408426;
            case 408344: return 408427;
            case 408345: return 408428;
            default:     return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        uint32 const damage = GetDamageSpell(spellInfo->Id);
        return damage && ValidateSpellInfo({ damage });
    }

    Creature* GetFireTotem() const
    {
        Unit* caster = GetCaster();
        Creature* totem = caster->GetMap()->GetCreature(caster->m_SummonSlot[SUMMON_SLOT_TOTEM_FIRE]);
        return totem && totem->IsTotem() ? totem : nullptr;
    }

    SpellCastResult CheckFireTotem()
    {
        if (GetFireTotem())
            return SPELL_CAST_OK;

        SetCustomCastResultMessage(SPELL_CUSTOM_ERROR_MUST_HAVE_FIRE_TOTEM);
        return SPELL_FAILED_CUSTOM_ERROR;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Creature* totem = GetFireTotem())
            GetCaster()->CastSpell(totem, GetDamageSpell(GetSpellInfo()->Id), true);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_sha_fire_nova::CheckFireTotem);
        OnEffectHitTarget += SpellEffectFn(spell_ety_sha_fire_nova::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// Water Shield: "When a spell, melee, or ranged attack hits the caster or when one of the caster's spells gets a critical result".
// A proc rule has one hit mask for both halves, so the rule lets every hit through and the caster's own spells are looked at here.
// 408510 - Water Shield
class spell_ety_sha_water_shield : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_water_shield);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (eventInfo.GetTypeMask() & (PROC_FLAG_DONE_SPELL_MAGIC_DMG_CLASS_POS | PROC_FLAG_DONE_SPELL_MAGIC_DMG_CLASS_NEG))
            return (eventInfo.GetHitMask() & PROC_HIT_CRITICAL) != 0;

        return true;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_water_shield::CheckProc);
    }
};

// Chain Heal and Riptide: "increases the effectiveness of your Chain Heal casts directly on that target by $s3%." Riptide stays.
// (The 3.3.5 script uses Riptide up and gives 25%.)
// 1064, 10622, 10623 - Chain Heal
class spell_ety_sha_chain_heal : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_chain_heal);

    void HandleHeal(SpellEffIndex index)
    {
        Unit* target = GetHitUnit();
        Unit* caster = GetOriginalCaster();
        SpellInfo const* spell = GetSpellInfo();
        auto const rank = EternityRules::Combat::ChainHealData(spell->Id);
        if (!caster || !target || !target->IsAlive() || !rank.Base || GetSpellValue()->EffectBasePoints[index] != GetEffectInfo().BasePoints)
            return;

        // Resolve each target before the core applies chain falloff and crits.
        PreventHitDefaultEffect(index);
        float const spread = rank.Variance * 0.5f;
        uint32 heal = EternityRules::Combat::ChainHealDone(caster, target, spell, target == GetExplTargetUnit(), frand(-spread, spread));
        heal = target->SpellHealingBonusTaken(caster, spell, heal, HEAL);
        if (target->HasAura(48920) && target->GetHealth() + heal >= target->GetMaxHealth())
            target->RemoveAura(48920);
        SetHitHeal(GetHitHeal() + int32(heal));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_ety_sha_chain_heal::HandleHeal, EFFECT_0, SPELL_EFFECT_HEAL);
    }
};

// Lightning Overload: "Gives your Lightning Bolt and Chain Lightning spells a $m1% chance to cast a second, similar spell on the
// same target at no additional cost that causes half damage and no threat." Forever has a second spell for every rank (half
// the damage, no threat); the 3.3.5 script casts WotLK's, whose damage is another. The chance is the talent's value, the row's
// proc chance is 100. After ForeverCore's classic_spell_sha_lightning_overload.
// 408438, 1400013, 1400014 - Lightning Overload
class spell_ety_sha_lightning_overload : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_lightning_overload);

    static uint32 GetOverloadSpell(uint32 spellId)
    {
        switch (spellId)
        {
            // Lightning Bolt
            case 403:   return 408439;
            case 529:   return 408440;
            case 548:   return 408441;
            case 915:   return 408442;
            case 943:   return 408443;
            case 6041:  return 408472;
            case 10391: return 408473;
            case 10392: return 408474;
            case 15207: return 408475;
            case 15208: return 408477;
            // Chain Lightning
            case 421:   return 408479;
            case 930:   return 408481;
            case 2860:  return 408482;
            case 10605: return 408484;
            default:    return 0;
        }
    }

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ 408439, 408440, 408441, 408442, 408443, 408472, 408473, 408474, 408475, 408477, 408479, 408481, 408482, 408484 });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* spellInfo = eventInfo.GetSpellInfo();
        Spell const* spell = eventInfo.GetProcSpell();
        Unit* target = eventInfo.GetActionTarget();
        if (!spellInfo || !spell || !target || spell->IsTriggered() || !GetOverloadSpell(spellInfo->Id))
            return false;

        // one roll for a cast: Chain Lightning's jumps are not further chances
        Unit const* direct = spell->m_targets.GetUnitTarget();
        if (direct && direct != target)
            return false;

        AuraEffect const* chance = GetEffect(EFFECT_0);
        return chance && roll_chance_i(chance->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), GetOverloadSpell(eventInfo.GetSpellInfo()->Id), aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_lightning_overload::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_lightning_overload::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Totemic Call: "Relocates your active totems to your location." Its summon effect names a marker creature the server used to do
// the work; here each totem goes where its own spell would have put it.
// 437009 - Totemic Call
class spell_ety_sha_totemic_call : public SpellScript
{
    PrepareSpellScript(spell_ety_sha_totemic_call);

    void HandleSummon(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);

        Unit* shaman = GetCaster();
        for (uint8 slot = SUMMON_SLOT_TOTEM_FIRE; slot < SUMMON_SLOT_TOTEM_FIRE + MAX_TOTEMS; ++slot)
        {
            Creature* totem = shaman->GetMap()->GetCreature(shaman->m_SummonSlot[slot]);
            if (!totem || !totem->IsTotem() || !totem->IsAlive())
                continue;

            float distance = 2.0f;
            float angle = 0.0f;
            if (SpellInfo const* created = sSpellMgr->GetSpellInfo(totem->GetUInt32Value(UNIT_CREATED_BY_SPELL)))
            {
                SpellEffectInfo const& summon = created->GetEffect(EFFECT_0);
                angle = summon.TargetA.CalcDirectionAngle();
                if (float radius = summon.CalcRadius(shaman))
                    distance = radius;
            }

            Position const destination = shaman->GetFirstCollisionPosition(distance, angle);
            totem->NearTeleportTo(destination.GetPositionX(), destination.GetPositionY(), destination.GetPositionZ(), totem->GetOrientation());
        }
    }

    static constexpr uint8 MAX_TOTEMS = 4;

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_ety_sha_totemic_call::HandleSummon, EFFECT_0, SPELL_EFFECT_SUMMON);
    }
};

namespace
{
    // One rank of a weapon imbue: the enchant on the weapon and the spell with the rank's numbers.
    struct ImbueRank
    {
        uint32 Enchant;
        uint32 Spell;
    };

    template <std::size_t N>
    SpellInfo const* GetImbueSpell(Item const* weapon, ImbueRank const (&ranks)[N])
    {
        uint32 const enchantId = weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT);
        for (ImbueRank const& rank : ranks)
            if (rank.Enchant == enchantId)
                return sSpellMgr->GetSpellInfo(rank.Spell);

        return nullptr;
    }

    // The imbued weapon the aura comes from, if the hit was made with it.
    Item* GetImbuedWeaponOfHit(Aura const* aura, ProcEventInfo& eventInfo)
    {
        Player* player = eventInfo.GetActor() ? eventInfo.GetActor()->ToPlayer() : nullptr;
        if (!player)
            return nullptr;

        Item* item = player->GetItemByGuid(aura->GetCastItemGUID());
        if (!item || !item->IsEquipped())
            return nullptr;

        uint32 const hand = item->GetSlot() == EQUIPMENT_SLOT_MAINHAND ? PROC_FLAG_DONE_MAINHAND_ATTACK
            : item->GetSlot() == EQUIPMENT_SLOT_OFFHAND ? PROC_FLAG_DONE_OFFHAND_ATTACK : 0;

        return (eventInfo.GetTypeMask() & hand) ? item : nullptr;
    }
}

// 436519 - Flametongue Weapon (the aura every rank's enchant gives)
// "Each hit causes ${$16344m1/77-1+($10444m1)} to ${$16344m1/25+($10444m1)}
// additional Fire damage, based on the speed of the weapon." The rank's value
// is the damage of a hundred seconds of weapon speed.
class spell_ety_sha_flametongue_weapon : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_flametongue_weapon);

    static constexpr ImbueRank Ranks[] =
    {
        { 5, 8026 }, { 4, 8028 }, { 3, 8029 }, { 523, 10445 }, { 1665, 16343 }, { 1666, 16344 }
    };

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (ImbueRank const& rank : Ranks)
            if (!ValidateSpellInfo({ rank.Spell }))
                return false;

        return ValidateSpellInfo({ SPELL_ETY_SHA_FLAMETONGUE_ATTACK });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit const* target = eventInfo.GetActionTarget();
        return target && target->IsAlive() && GetImbuedWeaponOfHit(GetAura(), eventInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Item* weapon = GetImbuedWeaponOfHit(GetAura(), eventInfo);
        SpellInfo const* rank = weapon ? GetImbueSpell(weapon, Ranks) : nullptr;
        if (!rank)
            return;

        float const value = float(rank->GetEffect(EFFECT_0).CalcValue(GetTarget()));
        float const damage = std::clamp(value * float(weapon->GetTemplate()->Delay) / 100000.0f, value / 77.0f, value / 25.0f);

        CastSpellExtraArgs args(aurEff);
        args.SetCastItem(weapon);
        args.AddSpellBP0(int32(damage));
        GetTarget()->CastSpell(eventInfo.GetActionTarget(), SPELL_ETY_SHA_FLAMETONGUE_ATTACK, args);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_flametongue_weapon::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_flametongue_weapon::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 439431 - Windfury Weapon (the aura every rank's enchant gives)
// "Each hit has a 20% chance of granting you $8233s2 extra attacks with
// $8233s1 extra melee attack power." The rank's own spell does both.
class spell_ety_sha_windfury_weapon : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_windfury_weapon);

    static constexpr ImbueRank Ranks[] =
    {
        { 283, 8233 }, { 284, 8236 }, { 525, 10484 }, { 1669, 16361 }
    };

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (ImbueRank const& rank : Ranks)
            if (!ValidateSpellInfo({ rank.Spell }))
                return false;

        return true;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return GetImbuedWeaponOfHit(GetAura(), eventInfo) != nullptr;
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Item* weapon = GetImbuedWeaponOfHit(GetAura(), eventInfo);
        if (SpellInfo const* rank = weapon ? GetImbueSpell(weapon, Ranks) : nullptr)
            GetTarget()->CastSpell(GetTarget(), rank->Id, CastSpellExtraArgs(aurEff).SetCastItem(weapon));
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_windfury_weapon::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_sha_windfury_weapon::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 10400, 15567, 15568, 15569, 16311, 16312, 16313 - Rockbiter Weapon (Passive)
// "...and allowing melee attacks to cause additional threat when using that
// weapon." Forever's proc spells hold the "desired threat per second", so a
// hit is worth that times the weapon's speed.
// After ForeverCore's classic_spell_sha_rockbiter_threat.
class spell_ety_sha_rockbiter_weapon : public AuraScript
{
    PrepareAuraScript(spell_ety_sha_rockbiter_weapon);

    static constexpr ImbueRank Ranks[] =
    {
        { 29, 20860 }, { 6, 20865 }, { 1, 20866 }, { 503, 20867 }, { 1663, 20868 }, { 683, 20870 }, { 1664, 20871 }
    };

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        for (ImbueRank const& rank : Ranks)
            if (!ValidateSpellInfo({ rank.Spell }))
                return false;

        return true;
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return GetImbuedWeaponOfHit(GetAura(), eventInfo) != nullptr;
    }

    void HandleProc(ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* shaman = GetTarget();
        Unit* target = eventInfo.GetActionTarget();
        Item* weapon = GetImbuedWeaponOfHit(GetAura(), eventInfo);
        SpellInfo const* rank = weapon ? GetImbueSpell(weapon, Ranks) : nullptr;
        if (!rank || !target || !target->IsAlive() || !target->CanHaveThreatList())
            return;

        float const threat = float(rank->GetEffect(EFFECT_0).CalcValue(shaman)) * float(weapon->GetTemplate()->Delay) / 1000.0f;
        target->GetThreatManager().AddThreat(shaman, threat, rank);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_sha_rockbiter_weapon::CheckProc);
        OnProc += AuraProcFn(spell_ety_sha_rockbiter_weapon::HandleProc);
    }
};

void AddSC_eternity_shaman_spell_scripts()
{
    RegisterSpellScript(spell_ety_sha_flametongue_totem);
    RegisterSpellScript(spell_ety_sha_flametongue_totem_proc);
    RegisterSpellScript(spell_ety_sha_windfury_totem);
    RegisterSpellScript(spell_ety_sha_ancestral_healing);
    RegisterSpellScript(spell_ety_sha_flurry);
    RegisterSpellScript(spell_ety_sha_elemental_devastation);
    RegisterSpellScript(spell_ety_sha_spirit_weapons);
    RegisterSpellScript(spell_ety_sha_lightning_shield_proc);
    RegisterSpellScript(spell_ety_sha_maelstrom_weapon);
    RegisterSpellScript(spell_ety_sha_earth_shield);
    RegisterSpellAndAuraScriptPair(spell_ety_sha_spirit_of_the_alpha, spell_ety_sha_spirit_of_the_alpha_aura);
    RegisterSpellScript(spell_ety_sha_ancestral_guidance);
    RegisterSpellScript(spell_ety_sha_molten_blast);
    RegisterSpellScript(spell_ety_sha_flame_shock);
    RegisterSpellScript(spell_ety_sha_earthbind_totem_passive);
    RegisterSpellScript(spell_ety_sha_stormstrike);
    RegisterSpellScript(spell_ety_sha_improved_stormstrike);
    RegisterSpellScript(spell_ety_sha_fire_nova);
    RegisterSpellScript(spell_ety_sha_water_shield);
    RegisterSpellScript(spell_ety_sha_chain_heal);
    RegisterSpellScript(spell_ety_sha_lightning_overload);
    RegisterSpellScript(spell_ety_sha_totemic_call);
    RegisterSpellScript(spell_ety_sha_flametongue_weapon);
    RegisterSpellScript(spell_ety_sha_windfury_weapon);
    RegisterSpellScript(spell_ety_sha_rockbiter_weapon);
}
