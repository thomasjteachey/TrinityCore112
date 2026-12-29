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
 * Scripts for the item spells of the Eternity realm (WoW: Forever's items): weapon procs, trinkets, relics and worn auras.
 * Every script here is inert until `spell_script_names` binds it, and only Eternity's world database does. What the shared
 * ones do for a spell is in tables of that database, read by EternityItemRules.h.
 * Scriptnames in this file are prefixed with "spell_ety_item_".
 * The items that are used rather than worn (potions, crates, camps, quest items) are in spell_eternity_item_uses.cpp.
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "Containers.h"
#include "EternityItemRules.h"
#include "GameEventMgr.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "Unit.h"
#include "Util.h"
#include <algorithm>
#include <list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

enum EternityItemSpells
{
    SPELL_ETY_ITEM_WOLFSHEAD_HELM               = 17768,
    SPELL_ETY_ITEM_ALCHEMISTS_STONE_HEAL        = 21399,
    SPELL_ETY_ITEM_ALCHEMISTS_STONE_MANA        = 21400,
    SPELL_ETY_ITEM_MAELSTROM_WEAPON_R1          = 408498,
    SPELL_ETY_ITEM_MAELSTROM_WEAPON_BUFF        = 408505,
    SPELL_ETY_ITEM_PRIMAL_BLOODTHIRST           = 418508,
    SPELL_ETY_ITEM_REVELATION                   = 1248808,
    SPELL_ETY_ITEM_VENOMOUS_BLOOD               = 1251986,
    SPELL_ETY_ITEM_VENOMOUS_BLOOD_SPLASH        = 1251993,
    SPELL_ETY_ITEM_VENOMOUS_BLOOD_DAMAGE        = 1251995,
    SPELL_ETY_ITEM_TORTURE_DAMAGE               = 1293429,
    SPELL_ETY_ITEM_TORTURED                     = 1293451,
    SPELL_ETY_ITEM_GAHZRILLA_STATIC             = 1294477,
    SPELL_ETY_ITEM_EVERLOOK_DELIVERY            = 1295633,
    SPELL_ETY_ITEM_MOONSHADOW_SHADOW            = 1300437,
    SPELL_ETY_ITEM_MOONSHADOW_ARCANE            = 1300438,
    SPELL_ETY_ITEM_LOST_SEASONS_FIRE            = 1306675,
    SPELL_ETY_ITEM_LOST_SEASONS_NATURE          = 1306677,
    SPELL_ETY_ITEM_LOST_SEASONS_SHADOW          = 1306678,
    SPELL_ETY_ITEM_LOST_SEASONS_FROST           = 1306679,
    SPELL_ETY_ITEM_PRISM_NATURE                 = 1308131,
    SPELL_ETY_ITEM_PRISM_ARCANE                 = 1308132,
    SPELL_ETY_ITEM_ELECTROSHOCK                 = 1315996,
    SPELL_ETY_ITEM_WAXING_MOON                  = 1319378,
    SPELL_ETY_ITEM_WANING_MOON                  = 1319382,

    // bonuses of item sets
    SPELL_ETY_ITEM_WILDHEART_MANA               = 27782,
    SPELL_ETY_ITEM_WILDHEART_RAGE               = 27783,
    SPELL_ETY_ITEM_WILDHEART_ENERGY             = 27784,
    SPELL_ETY_ITEM_WISDOM_OF_THE_TIMBERMAW      = 1294070,
    SPELL_ETY_ITEM_FORBEARANCE_BONUS            = 1301697,
    SPELL_ETY_ITEM_LIFE_TAP_BONUS               = 1301715,
    SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA        = 1321558
};

enum EternityItemMisc
{
    ETY_ITEM_GAME_EVENT_NIGHTS                  = 25
};

namespace
{
    // Runs `check` on the owner of an aura again and again for as long as that very aura is on; `check` ends it by
    // returning false.
    template<typename Check>
    class EtyAuraWatcher : public BasicEvent
    {
        public:
            EtyAuraWatcher(Unit* owner, Aura const* aura, Milliseconds interval, Check&& check)
                : _owner(owner), _aura(aura), _spellId(aura->GetId()), _interval(interval), _check(std::move(check)) { }

            bool Execute(uint64 /*e_time*/, uint32 /*p_time*/) override
            {
                // the pointer is only compared: the aura may be gone
                bool found = false;
                auto range = _owner->GetOwnedAuras().equal_range(_spellId);
                for (auto itr = range.first; itr != range.second && !found; ++itr)
                    found = itr->second == _aura;

                if (!found || !_check())
                    return true;

                _owner->m_Events.AddEvent(this, _owner->m_Events.CalculateTime(_interval));
                return false;
            }

        private:
            Unit* _owner;
            Aura const* _aura;
            uint32 _spellId;
            Milliseconds _interval;
            Check _check;
    };

    template<typename Check>
    void EtyWatchAura(Unit* owner, Aura const* aura, Milliseconds interval, Check&& check)
    {
        owner->m_Events.AddEvent(new EtyAuraWatcher<std::decay_t<Check>>(owner, aura, interval, std::forward<Check>(check)),
            owner->m_Events.CalculateTime(interval));
    }

    // Names stand for all ranks of a spell.
    bool EtyIsNamed(SpellInfo const* spellInfo, std::string_view name)
    {
        return spellInfo && spellInfo->SpellName[LOCALE_enUS] && name == spellInfo->SpellName[LOCALE_enUS];
    }

    // True when the attack behind a proc was made with the item that carries the aura.
    bool EtyIsProcOfWeapon(Aura const* aura, ProcEventInfo const& eventInfo)
    {
        DamageInfo const* damageInfo = eventInfo.GetDamageInfo();
        Player const* player = aura->GetOwner()->ToPlayer();
        if (!damageInfo || !player || damageInfo->GetAttackType() >= MAX_ATTACK)
            return false;

        Item const* weapon = player->GetWeaponForAttack(damageInfo->GetAttackType());
        return weapon && weapon->GetGUID() == aura->GetCastItemGUID();
    }

    // The unit nearest to `center` within `range` that passes `accept`; critters never do.
    template<typename Accept>
    Unit* EtyFindNearestUnit(Unit* center, float range, Accept&& accept)
    {
        std::list<Unit*> units;
        Trinity::AnyUnitInObjectRangeCheck check(center, range);
        Trinity::UnitListSearcher<Trinity::AnyUnitInObjectRangeCheck> searcher(center, units, check);
        Cell::VisitAllObjects(center, searcher, range);

        Unit* nearest = nullptr;
        for (Unit* unit : units)
        {
            if (unit == center || (unit->GetTypeId() == TYPEID_UNIT && unit->GetCreatureType() == CREATURE_TYPE_CRITTER) || !accept(unit))
                continue;
            if (!nearest || center->GetExactDistSq(unit) < center->GetExactDistSq(nearest))
                nearest = unit;
        }
        return nearest;
    }
}

/*
 * "Deals N times as much damage to ..." (table eternity_spell_versus)
 */

// The direct damage spells of the table
class spell_ety_item_versus : public SpellScript
{
    PrepareSpellScript(spell_ety_item_versus);

    static constexpr float NearestAllyRange = 8.0f;

    // before the hit: it may be what takes the target below the health, or stops it
    void HandleBeforeHit(SpellMissInfo /*missInfo*/)
    {
        EternityRules::SpellVersus const* versus = EternityRules::GetSpellVersus(GetSpellInfo()->Id);
        _matches = versus && EternityRules::Matches(*versus, GetCaster(), GetHitUnit());
    }

    void HandleHit()
    {
        EternityRules::SpellVersus const* versus = EternityRules::GetSpellVersus(GetSpellInfo()->Id);
        if (versus && _matches)
            SetHitDamage(int32(GetHitDamage() * versus->Multiplier));
    }

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        EternityRules::SpellVersus const* versus = EternityRules::GetSpellVersus(GetSpellInfo()->Id);
        if (!caster || !target || !versus)
            return;

        if (versus->ExtraSpell && (versus->ExtraAlways || _matches) && target->IsAlive())
        {
            caster->CastSpell(target, versus->ExtraSpell, true);
            if (versus->ExtraAlways && _matches)
            {
                if (Aura* extra = target->GetAura(versus->ExtraSpell, caster->GetGUID()))
                {
                    int32 const duration = int32(extra->GetMaxDuration() * versus->Multiplier);
                    extra->SetMaxDuration(duration);
                    extra->SetDuration(duration);
                }
            }
        }

        // "... to the target and their nearest ally": the second cast is told from the first by its third value
        SpellEffectInfo const& mark = GetSpellInfo()->GetEffect(EFFECT_2);
        if (versus->NearestAlly && GetSpellValue()->EffectBasePoints[EFFECT_2] == mark.BasePoints)
        {
            Unit* ally = EtyFindNearestUnit(target, NearestAllyRange, [caster, target](Unit* unit)
            {
                return unit != caster && unit->IsFriendlyTo(target) && caster->IsValidAttackTarget(unit);
            });
            if (ally)
            {
                CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                args.AddSpellBP2(0);
                args.SetCastItem(GetCastItem());
                caster->CastSpell(ally, GetSpellInfo()->Id, args);
            }
        }
    }

    void Register() override
    {
        BeforeHit += BeforeSpellHitFn(spell_ety_item_versus::HandleBeforeHit);
        OnHit += SpellHitFn(spell_ety_item_versus::HandleHit);
        AfterHit += SpellHitFn(spell_ety_item_versus::HandleAfterHit);
    }

    bool _matches = false;
};

// 1299869 - Corpse Eater: a life steal
class spell_ety_item_versus_leech : public SpellScript
{
    PrepareSpellScript(spell_ety_item_versus_leech);

    void HandleLeech(SpellEffIndex /*effIndex*/)
    {
        SetEffectValue(int32(GetEffectValue() * EternityRules::GetVersusMultiplier(GetSpellInfo()->Id, GetCaster(), GetHitUnit())));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_versus_leech::HandleLeech, EFFECT_0, SPELL_EFFECT_HEALTH_LEECH);
    }
};

// 1295744 - Rot, 1300787 - Rend, 1308463 - Split
class spell_ety_item_versus_dot : public AuraScript
{
    PrepareAuraScript(spell_ety_item_versus_dot);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        // from behind or from the front is settled when the wound is made
        if (!_multiplier)
            _multiplier = EternityRules::GetVersusMultiplier(GetId(), GetCaster(), GetUnitOwner());

        amount = int32(amount * _multiplier);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_versus_dot::CalculateAmount, EFFECT_ALL, SPELL_AURA_PERIODIC_DAMAGE);
    }

    float _multiplier = 0.0f;
};

// 17308 - Stun: "Orcs and Ogres are stunned for $s2 times as long."
// 1300493 - Devilsaur Glare: "The duration of this effect is doubled if the target was moving."
class spell_ety_item_versus_duration : public SpellScript
{
    PrepareSpellScript(spell_ety_item_versus_duration);

    void HandleBeforeHit(SpellMissInfo /*missInfo*/)
    {
        _multiplier = EternityRules::GetVersusMultiplier(GetSpellInfo()->Id, GetCaster(), GetHitUnit());
    }

    void HandleAfterHit()
    {
        Aura* aura = _multiplier > 1.0f ? GetHitAura() : nullptr;
        if (!aura || aura->GetMaxDuration() <= 0)
            return;

        int32 const duration = int32(aura->GetMaxDuration() * _multiplier);
        aura->SetMaxDuration(duration);
        aura->SetDuration(duration);
    }

    void Register() override
    {
        BeforeHit += BeforeSpellHitFn(spell_ety_item_versus_duration::HandleBeforeHit);
        AfterHit += SpellHitFn(spell_ety_item_versus_duration::HandleAfterHit);
    }

    float _multiplier = 1.0f;
};

// 1301046 - Fury of Forgewright (Ironfoe): "Attacks against Orcs are $s2 times as likely to activate this effect."
// 15600 - Hand of Justice: "Attacks against Dwarves are $s2 times as likely to activate this effect."
// spell_proc has the chance against them; the second effect only holds the number.
class spell_ety_item_versus_chance : public AuraScript
{
    PrepareAuraScript(spell_ety_item_versus_chance);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        EternityRules::SpellVersus const* versus = EternityRules::GetSpellVersus(GetId());
        return !versus || versus->Multiplier <= 1.0f || EternityRules::Matches(*versus, GetTarget(), eventInfo.GetActionTarget())
            || roll_chance_f(100.0f / versus->Multiplier);
    }

    void HandleSecondProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_versus_chance::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_versus_chance::HandleSecondProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// Seed of Renewal marks the victim with 443678. Forever's summon (443631)
// and party heal (443464) aren't client spells here. Keep the mark's
// duration, dispels and caster ownership, and log the heal under the item.
class spell_ety_item_seed_of_renewal : public AuraScript
{
    PrepareAuraScript(spell_ety_item_seed_of_renewal);

    static void Pulse(TempSummon* blossom)
    {
        Unit* owner = blossom->GetSummonerUnit();
        SpellInfo const* seed = sSpellMgr->GetSpellInfo(443278);
        if (!owner || !seed || !blossom->IsInWorld())
            return;

        // 443464 has a 0.022 healing coefficient and radius index 9.
        uint32 const amount = uint32(std::max(0.0f, 24.0f + 0.022f * owner->SpellBaseHealingBonusDone(SPELL_SCHOOL_MASK_NATURE)));
        std::list<Unit*> party;
        owner->GetPartyMembers(party);
        for (Unit* member : party)
        {
            if (!blossom->IsWithinDistInMap(member, 20.0f, true, false, false) || !blossom->IsWithinLOSInMap(member))
                continue;

            uint32 const taken = member->SpellHealingBonusTaken(owner, seed, amount, DOT);
            HealInfo heal(owner, member, taken, seed, SPELL_SCHOOL_MASK_NATURE);
            owner->HealBySpell(heal);
        }
    }

    void Grow(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* caster = GetCaster();
        if (!caster || GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_DEATH || !GetTarget()->ToCreature())
            return;

        // 443631 duration index 3. The summon's own event queue expires
        // with it, and each tick resolves the current party and positions.
        if (TempSummon* blossom = caster->SummonCreature(221104, GetTarget()->GetPosition(), TEMPSUMMON_TIMED_DESPAWN, 60s))
        {
            blossom->SetReactState(REACT_PASSIVE);
            for (auto offset = 2s; offset <= 60s; offset += 2s)
                blossom->m_Events.AddEventAtOffset([blossom]() { Pulse(blossom); }, offset);
        }
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_seed_of_renewal::Grow, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1292028 - Devious Strike: "a $h% chance when striking from behind"
// 1300128 - Frostburn: "Melee attacks deal $1300130s1 additional Fire damage against Frozen targets."
// 1305424 - Shard of the Scale: "when you kill a Dragonkin that gives experience"
// 1318323 - Scented Runewood Brooch: "Harmful spell casts and attacks against Furbolg have a chance to ..."
// Procs that need a match.
class spell_ety_item_versus_only : public AuraScript
{
    PrepareAuraScript(spell_ety_item_versus_only);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        EternityRules::SpellVersus const* versus = EternityRules::GetSpellVersus(GetId());
        return versus && EternityRules::Matches(*versus, GetTarget(), eventInfo.GetActionTarget());
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_versus_only::CheckProc);
    }
};

// 1318944 - Blackhand's Breadth: "increasing your Critical Strike chance against them by $s1% for $d. This effect is doubled
// against Orcs and Ogres."
class spell_ety_item_versus_amount : public AuraScript
{
    PrepareAuraScript(spell_ety_item_versus_amount);

    void CalcAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        amount = int32(amount * EternityRules::GetVersusMultiplier(GetId(), GetCaster(), GetUnitOwner()));
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_versus_amount::CalcAmount, EFFECT_0, SPELL_AURA_ANY);
    }
};

// 12766 - Cloud of Chained Essence: "Deals $1300240s2 times as much damage to Trolls." The cloud is one aura for all who
// stand in it, so a match takes the rest of its share as a hit of its own on each tick.
class spell_ety_item_versus_cloud : public AuraScript
{
    PrepareAuraScript(spell_ety_item_versus_cloud);

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Unit* caster = GetCaster();
        Unit* target = GetTarget();
        int32 const extra = int32(aurEff->GetAmount() * (EternityRules::GetVersusMultiplier(GetId(), caster, target) - 1.0f));
        if (!caster || extra <= 0 || !target->IsAlive())
            return;

        SpellNonMeleeDamage hit(caster, target, GetId(), GetSpellInfo()->SchoolMask);
        caster->CalculateSpellDamageTaken(&hit, extra, GetSpellInfo());
        Unit::DealDamageMods(hit.target, hit.damage, &hit.absorb);
        caster->DealSpellDamage(&hit, false);
        caster->SendSpellNonMeleeDamageLog(&hit);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_item_versus_cloud::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

/*
 * Auras that do something only while a condition holds (table eternity_aura_while)
 */
class spell_ety_item_aura_while : public AuraScript
{
    PrepareAuraScript(spell_ety_item_aura_while);

public:
    static bool Holds(EternityRules::AuraWhile const& row, Unit* owner, uint32 stillMs)
    {
        switch (row.Condition)
        {
            case EternityRules::WHILE_BAGS_FULL:
                return owner->GetTypeId() == TYPEID_PLAYER && !owner->ToPlayer()->GetFreeInventorySpace();
            case EternityRules::WHILE_NIGHT:
                return sGameEventMgr->IsActiveEvent(ETY_ITEM_GAME_EVENT_NIGHTS);
            case EternityRules::WHILE_BLEEDING:
                return owner->HasAuraWithMechanic(1 << MECHANIC_BLEED);
            case EternityRules::WHILE_IN_AREA_GROUP:
                return EternityRules::IsInAreaGroup(owner, row.Arg);
            case EternityRules::WHILE_NOT_MOVED:
                return stillMs >= row.Arg * IN_MILLISECONDS;
            case EternityRules::WHILE_AURA_NAMED:
            {
                SpellInfo const* named = sSpellMgr->GetSpellInfo(row.Arg);
                if (!named || !named->SpellName[LOCALE_enUS])
                    return false;
                for (auto const& pair : owner->GetAppliedAuras())
                    if (EtyIsNamed(pair.second->GetBase()->GetSpellInfo(), named->SpellName[LOCALE_enUS]))
                        return true;
                return false;
            }
            case EternityRules::WHILE_CARRYING_ITEM:
                return owner->GetTypeId() == TYPEID_PLAYER && owner->ToPlayer()->HasItemCount(row.Arg);
            case EternityRules::WHILE_IN_WATER:
                return (owner->GetLiquidStatus() & MAP_LIQUID_STATUS_IN_CONTACT) != 0;
            default:
                return false;
        }
    }

private:
    // Resolve conditional amounts before the first stat/speed update. The
    // watcher below handles subsequent changes while the item stays equipped.
    void CalculateAmount(AuraEffect const* effect, int32& amount, bool& /*canBeRecalculated*/)
    {
        if (Unit* owner = GetUnitOwner())
            for (EternityRules::AuraWhile const& row : EternityRules::GetAuraWhile(GetId()))
                if (row.Mode == EternityRules::AURA_WHILE_AMOUNT && row.Effect == effect->GetEffIndex())
                    amount = Holds(row, owner, 0) ? row.Amount : int32(row.Buff);
    }

    // False when the aura itself has gone.
    static bool Look(Unit* owner, uint32 spellId, Aura* aura, uint32 stillMs)
    {
        for (EternityRules::AuraWhile const& row : EternityRules::GetAuraWhile(spellId))
        {
            bool const holds = Holds(row, owner, stillMs);
            switch (row.Mode)
            {
                case EternityRules::AURA_WHILE_BUFF:
                {
                    Aura* buff = owner->GetAura(row.Buff, owner->GetGUID());
                    if (!holds)
                    {
                        if (buff)
                            owner->RemoveAurasDueToSpell(row.Buff, owner->GetGUID());
                    }
                    else if (!buff)
                    {
                        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                        if (row.Amount)
                            args.AddSpellBP0(row.Amount);
                        owner->CastSpell(owner, row.Buff, args);
                    }
                    else if (buff->GetMaxDuration() > 0 && buff->GetDuration() < 3 * IN_MILLISECONDS)
                        buff->RefreshDuration();
                    break;
                }
                case EternityRules::AURA_WHILE_AMOUNT:
                    if (AuraEffect* effect = aura->GetEffect(row.Effect))
                        if (int32 const amount = holds ? row.Amount : int32(row.Buff); effect->GetAmount() != amount)
                            effect->ChangeAmount(amount);
                    break;
                case EternityRules::AURA_WHILE_KEEP:
                    if (!holds)
                    {
                        aura->Remove();
                        return false;
                    }
                    break;
                default:
                    break;
            }
        }
        return true;
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* owner = GetUnitOwner();
        Aura* aura = GetAura();
        if (!owner || EternityRules::GetAuraWhile(GetId()).empty())
            return;

        // Golden Banana snapshots the duration on use. Crossing the border
        // changes the stat bonus without restarting or extending the timer.
        if (GetId() == 1287571 && EternityRules::IsInAreaGroup(owner, EternityRules::AREA_GROUP_FOREST) &&
            GetMaxDuration() == GetSpellInfo()->GetDuration() && GetDuration() == GetMaxDuration())
        {
            SetMaxDuration(2 * GetMaxDuration());
            SetDuration(GetMaxDuration());
        }

        EtyWatchAura(owner, aura, 1s, [owner, aura, spellId = GetId(), last = owner->GetPosition(), stillMs = uint32(0)]() mutable
        {
            if (owner->isMoving() || owner->GetExactDistSq(&last) > 0.01f)
                stillMs = 0;
            else
                stillMs += IN_MILLISECONDS;
            last = owner->GetPosition();
            return Look(owner, spellId, aura, stillMs);
        });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        for (EternityRules::AuraWhile const& row : EternityRules::GetAuraWhile(GetId()))
            if (row.Mode == EternityRules::AURA_WHILE_BUFF)
                GetTarget()->RemoveAurasDueToSpell(row.Buff, GetTarget()->GetGUID());
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_aura_while::CalculateAmount, EFFECT_ALL, SPELL_AURA_ANY);
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_aura_while::HandleApply, EFFECT_FIRST_FOUND, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_aura_while::HandleRemove, EFFECT_FIRST_FOUND, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

// "... is doubled in Strongholds and Cities": twice the amount while a row of the aura holds
static int32 EtyDoubledWhile(uint32 auraSpellId, Unit* owner, int32 amount)
{
    for (EternityRules::AuraWhile const& row : EternityRules::GetAuraWhile(auraSpellId))
        if (row.Mode == EternityRules::AURA_WHILE_DOUBLED && spell_ety_item_aura_while::Holds(row, owner, 0))
            return amount * 2;
    return amount;
}

// 1324298 - Krol'dok Resolve: "Healing is doubled in Strongholds and Cities."
// 1324318 - Violet Meditation: "This Mana Regeneration is doubled in Strongholds and Cities."
// 1324684 - Defias Juggernaut: "This effect is doubled in swamps."
// 1324686 - Unearthed Barrier: "Damage is doubled in swamps."
class spell_ety_item_proc_while : public AuraScript
{
    PrepareAuraScript(spell_ety_item_proc_while);

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        SpellInfo const* triggered = sSpellMgr->GetSpellInfo(GetEffectInfo(EFFECT_0).TriggerSpell);
        if (!triggered || !eventInfo.GetProcTarget())
            return;

        PreventDefaultAction();

        Unit* wearer = GetTarget();
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(EtyDoubledWhile(GetId(), wearer, triggered->GetEffect(EFFECT_0).CalcValue(wearer)));
        wearer->CastSpell(eventInfo.GetProcTarget(), triggered->Id, args);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_proc_while::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

/*
 * Class relics (table eternity_relic)
 */
class spell_ety_item_relic : public AuraScript
{
    PrepareAuraScript(spell_ety_item_relic);

    static bool IsTrigger(EternityRules::Relic const& relic, ProcEventInfo const& eventInfo)
    {
        return EtyIsNamed(eventInfo.GetSpellInfo(), relic.TriggerName) && (!relic.CritOnly || (eventInfo.GetHitMask() & PROC_HIT_CRITICAL));
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        std::vector<EternityRules::Relic> const& relics = EternityRules::GetRelics(GetId());
        return std::any_of(relics.begin(), relics.end(), [&eventInfo](EternityRules::Relic const& relic) { return IsTrigger(relic, eventInfo); });
    }

    // every rank the player knows
    template<typename Do>
    static void ForEachKnownSpell(Player* player, std::string_view name, Do&& perform)
    {
        std::vector<uint32> known;
        for (auto const& pair : player->GetSpellMap())
            if (EtyIsNamed(sSpellMgr->GetSpellInfo(pair.first), name) && player->GetSpellHistory()->HasCooldown(pair.first))
                known.push_back(pair.first);
        for (uint32 spellId : known)
            perform(spellId);
    }

    void HandleProc(ProcEventInfo& eventInfo)
    {
        Player* player = GetTarget()->ToPlayer();
        Unit* target = eventInfo.GetActionTarget();
        AuraEffect const* first = GetEffect(EFFECT_0);
        if (!player || !target || !first)
            return;

        for (EternityRules::Relic const& relic : EternityRules::GetRelics(GetId()))
        {
            if (!IsTrigger(relic, eventInfo))
                continue;

            bool const matches = !relic.TypeMask || (target->GetCreatureTypeMask() & relic.TypeMask);
            int32 const amount = std::abs(first->GetAmount());
            switch (relic.Action)
            {
                case EternityRules::RELIC_COOLDOWN:
                    if (matches)
                        ForEachKnownSpell(player, relic.TargetName, [player, amount](uint32 spellId) { player->GetSpellHistory()->ModifyCooldown(spellId, -amount); });
                    break;
                case EternityRules::RELIC_RESET:
                    if (matches)
                        ForEachKnownSpell(player, relic.TargetName, [player](uint32 spellId) { player->GetSpellHistory()->ResetCooldown(spellId, true); });
                    break;
                case EternityRules::RELIC_COOLDOWN_PER_HOT:
                {
                    int32 heals = 0;
                    for (AuraEffect const* heal : target->GetAuraEffectsByType(SPELL_AURA_PERIODIC_HEAL))
                        if (heal->GetCasterGUID() == player->GetGUID())
                            ++heals;
                    if (heals)
                        ForEachKnownSpell(player, relic.TargetName, [player, amount, heals](uint32 spellId) { player->GetSpellHistory()->ModifyCooldown(spellId, -amount * heals); });
                    break;
                }
                case EternityRules::RELIC_EXTEND:
                {
                    int32 longer = amount;
                    if (AuraEffect const* second = GetEffect(EFFECT_1))
                        if (relic.TypeMask && matches)
                            longer += second->GetAmount();
                    for (auto const& pair : target->GetAppliedAuras())
                    {
                        Aura* aura = pair.second->GetBase();
                        if (aura->GetCasterGUID() != player->GetGUID() || aura->GetDuration() <= 0 || !EtyIsNamed(aura->GetSpellInfo(), relic.TargetName))
                            continue;
                        int32 const duration = aura->GetDuration() + longer;
                        if (duration > aura->GetMaxDuration())
                            aura->SetMaxDuration(duration);
                        aura->SetDuration(duration);
                    }
                    break;
                }
                default:
                    break;
            }
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_relic::CheckProc);
        OnProc += AuraProcFn(spell_ety_item_relic::HandleProc);
    }
};

// 1291078 - Lightning Bolt Can Activate Maelstrom Weapon
// "Your Lightning Bolt ability can now also trigger the Maelstrom Weapon talent, but with a $s1% reduced chance."
// The talent's own proc is spell_ety_sha_maelstrom_weapon; its chance and values are repeated here.
class spell_ety_item_maelstrom_totem : public AuraScript
{
    PrepareAuraScript(spell_ety_item_maelstrom_totem);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_MAELSTROM_WEAPON_BUFF });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return EtyIsNamed(eventInfo.GetSpellInfo(), "Lightning Bolt");
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();

        static constexpr uint32 Talents[] = { SPELL_ETY_ITEM_MAELSTROM_WEAPON_R1, 1400006, 1400007, 1400008, 1400009 };
        static constexpr uint32 Helpers[] = { 1410063, 1410064, 1410065, 1410066, 1410067 };

        Unit* shaman = GetTarget();
        for (std::size_t rank = std::size(Talents); rank-- > 0; )
        {
            AuraEffect const* reduction = shaman->GetAuraEffect(Talents[rank], EFFECT_0);
            AuraEffect const* perSpeed = shaman->GetAuraEffect(Talents[rank], EFFECT_1);
            if (!reduction || !perSpeed)
                continue;

            uint32 speed = shaman->GetAttackTime(BASE_ATTACK);
            if (Player const* player = shaman->ToPlayer())
                if (Item const* weapon = player->GetWeaponForAttack(BASE_ATTACK, true))
                    speed = weapon->GetTemplate()->Delay;

            if (!roll_chance_f(float(speed) * float(perSpeed->GetAmount()) / 600.0f * float(100 - aurEff->GetAmount()) / 100.0f))
                return;

            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(reduction->GetAmount());
            args.AddSpellBP1(reduction->GetAmount());
            if (SpellInfo const* helper = sSpellMgr->GetSpellInfo(Helpers[rank]))
                args.AddSpellBP2(helper->GetEffect(EFFECT_1).CalcValue());
            shaman->CastSpell(shaman, SPELL_ETY_ITEM_MAELSTROM_WEAPON_BUFF, args);
            return;
        }
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_maelstrom_totem::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_maelstrom_totem::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

/*
 * Weapon and trinket procs
 */

// 1293433 - Torture
// "Melee attacks with this weapon torture the target, dealing $1293429s1 Fire damage and increasing your damage dealt to
// that target with this effect by $1293429s1, stacking up to $1293451u times."
class spell_ety_item_torture : public AuraScript
{
    PrepareAuraScript(spell_ety_item_torture);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_TORTURE_DAMAGE, SPELL_ETY_ITEM_TORTURED });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return eventInfo.GetActionTarget() && EtyIsProcOfWeapon(GetAura(), eventInfo);
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* wielder = GetTarget();
        Unit* target = eventInfo.GetActionTarget();
        int32 const damage = sSpellMgr->AssertSpellInfo(SPELL_ETY_ITEM_TORTURE_DAMAGE)->GetEffect(EFFECT_0).CalcValue(wielder);
        CastSpellExtraArgs args(aurEff);
        args.AddSpellBP0(damage * int32(1 + target->GetAuraCount(SPELL_ETY_ITEM_TORTURED)));
        wielder->CastSpell(target, SPELL_ETY_ITEM_TORTURE_DAMAGE, args);
        if (target->IsAlive())
            wielder->CastSpell(target, SPELL_ETY_ITEM_TORTURED, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_torture::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_torture::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// Procs that cast one of two spells, picked at random, on the target of the attack or on the wearer
template<uint32 First, bool FirstOnSelf, uint32 Second, bool SecondOnSelf>
class spell_ety_item_either_or : public AuraScript
{
    PrepareAuraScript(spell_ety_item_either_or);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ First, Second });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        bool const first = roll_chance_i(50);
        Unit* target = (first ? FirstOnSelf : SecondOnSelf) ? GetTarget() : eventInfo.GetActionTarget();
        if (target && target->IsAlive())
            GetTarget()->CastSpell(target, first ? First : Second, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_either_or::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1300435 - Moonshadow: "a chance to deal $1300437s1 Arcane or Shadow damage"
using spell_ety_item_moonshadow = spell_ety_item_either_or<SPELL_ETY_ITEM_MOONSHADOW_SHADOW, false, SPELL_ETY_ITEM_MOONSHADOW_ARCANE, false>;

// 1308128 - Prism of Duality: "to deal $1308132s1 Nature or Arcane damage"
using spell_ety_item_prism_of_duality = spell_ety_item_either_or<SPELL_ETY_ITEM_PRISM_NATURE, false, SPELL_ETY_ITEM_PRISM_ARCANE, false>;

// 1309550 - Claymore of Two Moons: "a chance to Wax, dealing Arcane damage or Wane, granting Strength"
using spell_ety_item_two_moons = spell_ety_item_either_or<SPELL_ETY_ITEM_WAXING_MOON, false, SPELL_ETY_ITEM_WANING_MOON, true>;

// 1306676 - Bulwark of Lost Seasons
// "Deals $1306675s1 damage whenever you block. Damage range and school change with the Season."
// The seasons are the calendar's: Frost in winter, Nature in spring, Fire in summer, Shadow in autumn.
class spell_ety_item_lost_seasons : public AuraScript
{
    PrepareAuraScript(spell_ety_item_lost_seasons);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_LOST_SEASONS_FIRE, SPELL_ETY_ITEM_LOST_SEASONS_NATURE, SPELL_ETY_ITEM_LOST_SEASONS_SHADOW, SPELL_ETY_ITEM_LOST_SEASONS_FROST });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        static constexpr uint32 Seasons[] = { SPELL_ETY_ITEM_LOST_SEASONS_FROST, SPELL_ETY_ITEM_LOST_SEASONS_NATURE, SPELL_ETY_ITEM_LOST_SEASONS_FIRE, SPELL_ETY_ITEM_LOST_SEASONS_SHADOW };
        // December, January and February are winter
        uint32 const season = uint32((TimeBreakdown(GameTime::GetGameTime()).tm_mon + 1) % 12) / 3;
        if (Unit* attacker = eventInfo.GetActor())
            GetTarget()->CastSpell(attacker, Seasons[season], aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_lost_seasons::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1306682 - Rumination
// "Misses with Rumination have a $h% chance to strike again."
class spell_ety_item_rumination : public AuraScript
{
    PrepareAuraScript(spell_ety_item_rumination);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return eventInfo.GetActionTarget() && (eventInfo.GetHitMask() & PROC_HIT_MISS) && EtyIsProcOfWeapon(GetAura(), eventInfo);
    }

    void HandleProc(AuraEffect const* /*aurEff*/, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        GetTarget()->AttackerStateUpdate(eventInfo.GetActionTarget(), eventInfo.GetDamageInfo()->GetAttackType(), true);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_rumination::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_rumination::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1311505 - Grounded Electroshocks
// "Dealing damage has a chance to deal $1315996s1 Nature damage to you or your current target."
class spell_ety_item_electroshocks : public AuraScript
{
    PrepareAuraScript(spell_ety_item_electroshocks);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_ELECTROSHOCK });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* wearer = GetTarget();
        Unit* target = wearer->GetVictim() ? wearer->GetVictim() : eventInfo.GetActionTarget();
        if (!target || roll_chance_i(50))
            target = wearer;
        wearer->CastSpell(target, SPELL_ETY_ITEM_ELECTROSHOCK, aurEff);
    }

    void HandleSecondProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_electroshocks::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_electroshocks::HandleSecondProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 1292706 - Mana Drain
// "When struck in combat, drain $s1 mana from the attacker."
class spell_ety_item_mana_drain : public AuraScript
{
    PrepareAuraScript(spell_ety_item_mana_drain);

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        Unit* wearer = GetTarget();
        Unit* attacker = eventInfo.GetActor();
        if (!attacker || attacker == wearer || !attacker->GetMaxPower(POWER_MANA))
            return;

        int32 const drained = -attacker->ModifyPower(POWER_MANA, -aurEff->GetAmount());
        if (drained > 0 && wearer->GetMaxPower(POWER_MANA))
            wearer->EnergizeBySpell(wearer, GetSpellInfo(), drained, POWER_MANA);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_mana_drain::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1293881 - Pendulum of Doom
// "Each swing alternates your attack speed between $1293885s1% faster and $1293886s1% slower."
class spell_ety_item_pendulum : public AuraScript
{
    PrepareAuraScript(spell_ety_item_pendulum);

    static constexpr int32 Faster = 100;
    static constexpr int32 Slower = -50;

    void HandleProc(ProcEventInfo& /*eventInfo*/)
    {
        if (AuraEffect* speed = GetEffect(EFFECT_0))
            speed->ChangeAmount(speed->GetAmount() == Faster ? Slower : Faster);
    }

    void Register() override
    {
        OnProc += AuraProcFn(spell_ety_item_pendulum::HandleProc);
    }
};

// 1249118 - Eternal Power and 1294064 - Rock Sentinel.
class spell_ety_item_combat_heal : public AuraScript
{
    PrepareAuraScript(spell_ety_item_combat_heal);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        if (!GetTarget()->IsInCombat())
            return false;
        if (GetId() == 1294064)
            return eventInfo.GetHealInfo() != nullptr;

        SpellInfo const* spell = eventInfo.GetSpellInfo();
        return EtyIsNamed(spell, "Greater Heal") || EtyIsNamed(spell, "Healing Touch") ||
            EtyIsNamed(spell, "Healing Wave") || EtyIsNamed(spell, "Holy Light");
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_combat_heal::CheckProc);
    }
};

// 370391 - Failsafe Phylactery. Only the actual equipped copy can shatter.
class spell_ety_item_failsafe_phylactery : public AuraScript
{
    PrepareAuraScript(spell_ety_item_failsafe_phylactery);

    bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ 370417 }); }

    void CalculateAmount(AuraEffect const* /*effect*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        amount = -1; // the check below decides which hit to absorb
    }

    void Absorb(AuraEffect* /*effect*/, DamageInfo& damage, uint32& absorbed)
    {
        Player* wearer = GetTarget()->ToPlayer();
        if (!wearer || damage.GetDamage() < wearer->GetHealth())
            return;

        Item* item = wearer->GetItemByGuid(GetAura()->GetCastItemGUID());
        if (!item || item->GetEntry() != 191312 || !item->IsEquipped())
            return;

        absorbed = damage.GetDamage();
        wearer->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
        wearer->CastSpell(wearer, 370417, true);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_failsafe_phylactery::CalculateAmount, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB);
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_ety_item_failsafe_phylactery::Absorb, EFFECT_0);
    }
};

// 1294477 - Static Electricity (Gahz'rilla Fang)
// "Movement can generate Static Electricity." One stack for each second on the move.
class spell_ety_item_static_electricity : public AuraScript
{
    PrepareAuraScript(spell_ety_item_static_electricity);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* owner = GetTarget();
        Aura* aura = GetAura();
        EtyWatchAura(owner, aura, 1s, [owner, aura]()
        {
            if (owner->isMoving() && aura->GetStackAmount() < aura->GetSpellInfo()->StackAmount)
                aura->ModStackAmount(1);
            return true;
        });
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_static_electricity::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 3742 - Gahz'rilla Fang
// "Deal $s1 Nature damage, increased by $1294477s1% per stack of Static Electricity." The stacks go into the hit.
// spell_ety_item_versus does the rest of the tooltip.
class spell_ety_item_gahzrilla_fang : public SpellScript
{
    PrepareSpellScript(spell_ety_item_gahzrilla_fang);

    void HandleHit()
    {
        if (AuraEffect const* charge = GetCaster()->GetAuraEffect(SPELL_ETY_ITEM_GAHZRILLA_STATIC, EFFECT_0))
        {
            int32 damage = GetHitDamage();
            AddPct(damage, charge->GetAmount());
            SetHitDamage(damage);
        }
    }

    void HandleAfterHit()
    {
        if (Aura* charge = GetCaster()->GetAura(SPELL_ETY_ITEM_GAHZRILLA_STATIC))
            charge->SetStackAmount(1);
    }

    void Register() override
    {
        OnHit += SpellHitFn(spell_ety_item_gahzrilla_fang::HandleHit);
        AfterHit += SpellHitFn(spell_ety_item_gahzrilla_fang::HandleAfterHit);
    }
};

// 1295271 - Everlook Delivery Bot
// "Marks a target for delivery. After landing $s1 to $s2 spells or attacks, deal $1295633s1 Fire damage. Number of spells
// or attacks is halved in Snowy areas."
class spell_ety_item_delivery_bot : public AuraScript
{
    PrepareAuraScript(spell_ety_item_delivery_bot);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_EVERLOOK_DELIVERY });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return eventInfo.GetActor() && eventInfo.GetActor()->GetGUID() == GetCasterGUID();
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        if (!_needed)
        {
            int32 const least = std::max(GetSpellInfo()->GetEffect(EFFECT_0).CalcValue(), 1);
            int32 const most = std::max(GetSpellInfo()->GetEffect(EFFECT_1).CalcValue(), least);
            _needed = urand(uint32(least), uint32(most));
            if (EternityRules::IsInAreaGroup(GetTarget(), EternityRules::AREA_GROUP_SNOWY))
                _needed = std::max(_needed / 2, 1u);
        }

        if (++_landed < _needed)
            return;

        eventInfo.GetActor()->CastSpell(GetTarget(), SPELL_ETY_ITEM_EVERLOOK_DELIVERY, aurEff);
        Remove();
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_delivery_bot::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_delivery_bot::HandleProc, EFFECT_2, SPELL_AURA_DUMMY);
    }

    uint32 _needed = 0;
    uint32 _landed = 0;
};

// 24352 - Devilsaur Glare (Devilsaur Eye): "Your next melee or ranged attack within $d will Root the target. Only works
// against Beasts." Attacks on others leave the charge.
class spell_ety_item_devilsaur_glare : public AuraScript
{
    PrepareAuraScript(spell_ety_item_devilsaur_glare);

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Unit const* target = eventInfo.GetActionTarget();
        return target && target->GetCreatureType() == CREATURE_TYPE_BEAST;
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_devilsaur_glare::CheckProc);
    }
};

// 17619 - Alchemist's Stone: "Increases the effects that healing and mana potions have on the wearer by $s1%."
// spell_item_alchemists_stone, which this replaces, always adds 40%.
class spell_ety_item_alchemists_stone : public AuraScript
{
    PrepareAuraScript(spell_ety_item_alchemists_stone);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_ALCHEMISTS_STONE_HEAL, SPELL_ETY_ITEM_ALCHEMISTS_STONE_MANA });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        SpellInfo const* potion = eventInfo.GetSpellInfo();
        Unit* drinker = eventInfo.GetActionTarget();
        if (!potion || !drinker)
            return;

        for (SpellEffectInfo const& effect : potion->GetEffects())
        {
            if (!effect.IsEffect(SPELL_EFFECT_HEAL) && !effect.IsEffect(SPELL_EFFECT_ENERGIZE))
                continue;

            CastSpellExtraArgs args(aurEff);
            args.AddSpellBP0(CalculatePct(effect.CalcValue(drinker), aurEff->GetAmount()));
            drinker->CastSpell(nullptr, effect.IsEffect(SPELL_EFFECT_HEAL) ? SPELL_ETY_ITEM_ALCHEMISTS_STONE_HEAL : SPELL_ETY_ITEM_ALCHEMISTS_STONE_MANA, args);
        }
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_alchemists_stone::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1322605 - Shifting Power, with 17768 - Wolfshead Helm: "...and an additional $m2 Energy from activating Shifting Power."
class spell_ety_item_wolfshead_helm : public SpellScript
{
    PrepareSpellScript(spell_ety_item_wolfshead_helm);

    void HandleAfterCast()
    {
        if (AuraEffect const* helm = GetCaster()->GetAuraEffect(SPELL_ETY_ITEM_WOLFSHEAD_HELM, EFFECT_1))
            GetCaster()->EnergizeBySpell(GetCaster(), GetSpellInfo(), helm->GetAmount(), POWER_ENERGY);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_item_wolfshead_helm::HandleAfterCast);
    }
};

// 1278877 - Awakened Wisp (Taldramir, the Whispering Wood)
// "If brought below 20% health, it flourishes to instantly heal for its remaining potential."
class spell_ety_item_awakened_wisp : public AuraScript
{
    PrepareAuraScript(spell_ety_item_awakened_wisp);

    static constexpr int32 FlourishBelowPct = 20;

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Unit* owner = GetTarget();
        Aura* aura = GetAura();
        EtyWatchAura(owner, aura, 250ms, [owner, aura]()
        {
            if (!owner->IsAlive() || !owner->HealthBelowPct(FlourishBelowPct))
                return true;

            AuraEffect const* heal = aura->GetEffect(EFFECT_0);
            int32 const remaining = heal ? heal->GetAmount() * int32(heal->GetRemainingTicks()) : 0;
            Unit* healer = aura->GetCaster();
            SpellInfo const* spellInfo = aura->GetSpellInfo();
            aura->Remove();
            if (remaining > 0)
            {
                HealInfo healInfo(healer ? healer : owner, owner, uint32(remaining), spellInfo, spellInfo->GetSchoolMask());
                healInfo.GetHealer()->HealBySpell(healInfo);
            }
            return false;
        });
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_awakened_wisp::HandleApply, EFFECT_0, SPELL_AURA_PERIODIC_HEAL, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1277872 - Taldramir, the Whispering Wood: the first effect casts the wisp by itself, the second only holds the 20%
class spell_ety_item_whispering_wood : public AuraScript
{
    PrepareAuraScript(spell_ety_item_whispering_wood);

    void HandleSecondProc(AuraEffect const* /*aurEff*/, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_whispering_wood::HandleSecondProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 418509 - Primal Bloodthirst
// "On landing a killing blow that grants experience or honor, your next attack will critically strike."
class spell_ety_item_primal_bloodthirst : public AuraScript
{
    PrepareAuraScript(spell_ety_item_primal_bloodthirst);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_PRIMAL_BLOODTHIRST });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        Player const* player = GetTarget()->ToPlayer();
        return player && eventInfo.GetProcTarget() && player->isHonorOrXPTarget(eventInfo.GetProcTarget());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_ITEM_PRIMAL_BLOODTHIRST, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_ety_item_primal_bloodthirst::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_ety_item_primal_bloodthirst::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 1248806 - Revelation: "Critical Strike chance of your next non-periodic spell increased by $s1%." The aura says "cast a
// spell on a proc" and leaves the spell out.
class spell_ety_item_revelation : public AuraScript
{
    PrepareAuraScript(spell_ety_item_revelation);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_REVELATION });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& /*eventInfo*/)
    {
        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_ITEM_REVELATION, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_revelation::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 1251986 - Venomous Blood (the drinker), 1251993 - Venomous Blood (splashed onto an enemy)
// "Gain $U doses of Venomous Blood. Whenever you suffer Bleed damage, one dose is spread to a nearby enemy within $s2 yds.
// Venomous Blood deals $s1 Nature damage per dose when it expires."
class spell_ety_item_venomous_blood : public AuraScript
{
    PrepareAuraScript(spell_ety_item_venomous_blood);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_VENOMOUS_BLOOD, SPELL_ETY_ITEM_VENOMOUS_BLOOD_SPLASH, SPELL_ETY_ITEM_VENOMOUS_BLOOD_DAMAGE });
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetId() == SPELL_ETY_ITEM_VENOMOUS_BLOOD)
            SetStackAmount(uint8(GetSpellInfo()->StackAmount));
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        SpellInfo const* bleed = eventInfo.GetSpellInfo();
        return bleed && (bleed->GetAllEffectsMechanicMask() & (1 << MECHANIC_BLEED));
    }

    void HandleProc(ProcEventInfo& /*eventInfo*/)
    {
        AuraEffect const* reach = GetEffect(EFFECT_1);
        if (!reach)
            return;

        Unit* drinker = GetTarget();
        Unit* enemy = EtyFindNearestUnit(drinker, float(reach->GetAmount()), [drinker](Unit* unit) { return drinker->IsValidAttackTarget(unit) && unit->IsInCombatWith(drinker); });
        if (!enemy)
            return;

        drinker->CastSpell(enemy, SPELL_ETY_ITEM_VENOMOUS_BLOOD_SPLASH, true);
        ModStackAmount(-1);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        // both hurt for the drinker's amount per dose
        int32 const perDose = sSpellMgr->AssertSpellInfo(SPELL_ETY_ITEM_VENOMOUS_BLOOD)->GetEffect(EFFECT_0).CalcValue();
        Unit* target = GetTarget();
        Unit* caster = GetCaster() ? GetCaster() : target;
        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(perDose * GetStackAmount());
        caster->CastSpell(target, SPELL_ETY_ITEM_VENOMOUS_BLOOD_DAMAGE, args);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_venomous_blood::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        DoCheckProc += AuraCheckProcFn(spell_ety_item_venomous_blood::CheckProc);
        OnProc += AuraProcFn(spell_ety_item_venomous_blood::HandleProc);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_venomous_blood::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

/*
 * Bonuses of item sets
 */

// 1321560 - Siphon the Grave
// "When your Mana falls below $s1%, restore $1321558o1 Mana over $1321558d. Restores twice as much Mana in Haunted and
// Wasteland areas. May only occur once every ${300/60} min."
class spell_ety_item_siphon_the_grave : public AuraScript
{
    PrepareAuraScript(spell_ety_item_siphon_the_grave);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA });
    }

    void HandleApply(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        Unit* wearer = GetTarget();
        EtyWatchAura(wearer, GetAura(), 1s, [wearer, spellId = GetId(), below = float(aurEff->GetAmount())]
        {
            SpellHistory* history = wearer->GetSpellHistory();
            if (!wearer->IsAlive() || !wearer->GetMaxPower(POWER_MANA) || wearer->GetPower(POWER_MANA) * 100.0f >= below * wearer->GetMaxPower(POWER_MANA)
                || history->HasCooldown(SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA))
                return true;

            CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
            args.AddSpellBP0(EtyDoubledWhile(spellId, wearer, sSpellMgr->AssertSpellInfo(SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA)->GetEffect(EFFECT_0).CalcValue(wearer)));
            wearer->CastSpell(wearer, SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA, args);
            history->AddCooldown(SPELL_ETY_ITEM_SIPHON_THE_GRAVE_MANA, 0, 5min);
            return true;
        });
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_siphon_the_grave::HandleApply, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1294087 - Teachings of the Furbolgs
// "Your attacks have a chance to increase your Attack Power by $1294071s1 and your healing spells have a chance to
// increase your Intellect by $1294070s1 for $1294071d."
class spell_ety_item_teachings_of_the_furbolgs : public AuraScript
{
    PrepareAuraScript(spell_ety_item_teachings_of_the_furbolgs);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_WISDOM_OF_THE_TIMBERMAW });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        if (!eventInfo.GetHealInfo() || !eventInfo.GetHealInfo()->GetHeal())
            return;

        PreventDefaultAction();
        GetTarget()->CastSpell(GetTarget(), SPELL_ETY_ITEM_WISDOM_OF_THE_TIMBERMAW, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_teachings_of_the_furbolgs::HandleProc, EFFECT_0, SPELL_AURA_PROC_TRIGGER_SPELL);
    }
};

// 450608 - Wildheart Raiment
// "Chance on spellcast to restore $27782s1 Mana, on melee attack to regenerate $27784o1 Energy over $27784d, and when struck
// by a melee attack to generate ${$27783m1/10} Rage."
class spell_ety_item_wildheart : public AuraScript
{
    PrepareAuraScript(spell_ety_item_wildheart);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_ITEM_WILDHEART_MANA, SPELL_ETY_ITEM_WILDHEART_RAGE, SPELL_ETY_ITEM_WILDHEART_ENERGY });
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();

        uint32 gain = SPELL_ETY_ITEM_WILDHEART_MANA;
        if (eventInfo.GetTypeMask() & (PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK | PROC_FLAG_TAKEN_SPELL_MELEE_DMG_CLASS))
            gain = SPELL_ETY_ITEM_WILDHEART_RAGE;
        else if (eventInfo.GetTypeMask() & PROC_FLAG_DONE_MELEE_AUTO_ATTACK)
            gain = SPELL_ETY_ITEM_WILDHEART_ENERGY;
        GetTarget()->CastSpell(GetTarget(), gain, aurEff);
    }

    void Register() override
    {
        OnEffectProc += AuraEffectProcFn(spell_ety_item_wildheart::HandleProc, EFFECT_0, SPELL_AURA_DUMMY);
    }
};

// 25771 - Forbearance, for the wearer of 1301697
// "Reduces the duration of Forbearance any time you gain it by ${$m1/-1000}.1 sec."
class spell_ety_item_forbearance : public AuraScript
{
    PrepareAuraScript(spell_ety_item_forbearance);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        AuraEffect const* bonus = GetTarget()->GetAuraEffect(SPELL_ETY_ITEM_FORBEARANCE_BONUS, EFFECT_0);
        if (!bonus || GetMaxDuration() <= 0)
            return;

        int32 const duration = std::max(GetMaxDuration() + bonus->GetAmount(), 1);
        SetMaxDuration(duration);
        SetDuration(duration);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_forbearance::HandleApply, EFFECT_0, SPELL_AURA_ANY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 31818 - Life Tap (the mana), for the wearer of 1301715
// "Your Life Tap generates $s1% more Mana at no additional Health cost."
class spell_ety_item_life_tap : public SpellScript
{
    PrepareSpellScript(spell_ety_item_life_tap);

    void HandleEnergize(SpellEffIndex /*effIndex*/)
    {
        AuraEffect const* bonus = GetCaster()->GetAuraEffect(SPELL_ETY_ITEM_LIFE_TAP_BONUS, EFFECT_0);
        if (!bonus)
            return;

        int32 mana = GetEffectValue();
        SetEffectValue(AddPct(mana, bonus->GetAmount()));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_life_tap::HandleEnergize, EFFECT_0, SPELL_EFFECT_ENERGIZE);
    }
};

void AddSC_eternity_item_spell_scripts()
{
    RegisterSpellScript(spell_ety_item_versus);
    RegisterSpellScript(spell_ety_item_versus_leech);
    RegisterSpellScript(spell_ety_item_versus_dot);
    RegisterSpellScript(spell_ety_item_versus_duration);
    RegisterSpellScript(spell_ety_item_versus_chance);
    RegisterSpellScript(spell_ety_item_versus_only);
    RegisterSpellScript(spell_ety_item_seed_of_renewal);
    RegisterSpellScript(spell_ety_item_versus_amount);
    RegisterSpellScript(spell_ety_item_versus_cloud);
    RegisterSpellScript(spell_ety_item_aura_while);
    RegisterSpellScript(spell_ety_item_proc_while);
    RegisterSpellScript(spell_ety_item_relic);
    RegisterSpellScript(spell_ety_item_maelstrom_totem);
    RegisterSpellScript(spell_ety_item_torture);
    RegisterSpellScript(spell_ety_item_moonshadow);
    RegisterSpellScript(spell_ety_item_prism_of_duality);
    RegisterSpellScript(spell_ety_item_two_moons);
    RegisterSpellScript(spell_ety_item_lost_seasons);
    RegisterSpellScript(spell_ety_item_rumination);
    RegisterSpellScript(spell_ety_item_electroshocks);
    RegisterSpellScript(spell_ety_item_mana_drain);
    RegisterSpellScript(spell_ety_item_pendulum);
    RegisterSpellScript(spell_ety_item_static_electricity);
    RegisterSpellScript(spell_ety_item_failsafe_phylactery);
    RegisterSpellScript(spell_ety_item_combat_heal);
    RegisterSpellScript(spell_ety_item_gahzrilla_fang);
    RegisterSpellScript(spell_ety_item_delivery_bot);
    RegisterSpellScript(spell_ety_item_devilsaur_glare);
    RegisterSpellScript(spell_ety_item_alchemists_stone);
    RegisterSpellScript(spell_ety_item_wolfshead_helm);
    RegisterSpellScript(spell_ety_item_awakened_wisp);
    RegisterSpellScript(spell_ety_item_whispering_wood);
    RegisterSpellScript(spell_ety_item_primal_bloodthirst);
    RegisterSpellScript(spell_ety_item_revelation);
    RegisterSpellScript(spell_ety_item_venomous_blood);
    RegisterSpellScript(spell_ety_item_siphon_the_grave);
    RegisterSpellScript(spell_ety_item_teachings_of_the_furbolgs);
    RegisterSpellScript(spell_ety_item_wildheart);
    RegisterSpellScript(spell_ety_item_forbearance);
    RegisterSpellScript(spell_ety_item_life_tap);
}
