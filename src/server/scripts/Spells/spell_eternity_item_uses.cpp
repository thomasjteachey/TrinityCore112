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
 * Scripts for the item spells of the Eternity realm (WoW: Forever's items) that are used rather than worn: potions,
 * trinkets with a use, Waylaid crates, camps and feasts, quest items. The procs and worn auras are in
 * spell_eternity_items.cpp.
 * Every script here is inert until `spell_script_names` (or a gameobject_template row) names it, and only Eternity's world
 * database does. What the shared ones do for a spell is in tables of that database, read by EternityItemRules.h.
 * Scriptnames in this file are prefixed with "spell_ety_item_" and "go_ety_".
 */

#include "ScriptMgr.h"
#include "CellImpl.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "EternityItemRules.h"
#include "EternityWorldRules.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "SpellScript.h"
#include "TemporarySummon.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <list>
#include <set>
#include <string>
#include <string_view>
#include <vector>

enum EternityItemUseSpells
{
    SPELL_ETY_USE_DESPAWN_CASTER                = 19614,
    SPELL_ETY_USE_SKELETAL_ARTIFACT             = 370552,
    SPELL_ETY_USE_DEMAGNETIZED                  = 1226045,
    SPELL_ETY_USE_WELCOMING_CAMPFIRE            = 1229739,
    SPELL_ETY_USE_RAPID_POISON                  = 1231579,
    SPELL_ETY_USE_FOUL_DISEASE                  = 1231580,
    SPELL_ETY_USE_TAME_VULDREN                  = 1271102,
    SPELL_ETY_USE_POULTRYIZED                   = 1270942,
    SPELL_ETY_USE_TAME_BOAR                     = 1277851,
    SPELL_ETY_USE_TAME_WOLF                     = 1278060,
    SPELL_ETY_USE_TAME_BEAR                     = 1278061,
    SPELL_ETY_USE_TAME_GALESTRIDER              = 1280044,
    SPELL_ETY_USE_TAME_CRAWLER                  = 1280004,
    SPELL_ETY_USE_RESTORE_ESSENCE               = 1298497,
    SPELL_ETY_USE_RESTORE_ESSENCE_HEAL          = 1298498,
    SPELL_ETY_USE_COCOON_SPEED                  = 1301168,
    SPELL_ETY_USE_DIAMOND_FLASK_STRENGTH        = 1318070,
    SPELL_ETY_USE_CORPSE_CHOPPER_HEAL           = 1322305
};

enum EternityItemUseMisc
{
    GO_ETY_CAMPFIRE                             = 529161,
    NPC_ETY_LOREN_RAVENLOCK                     = 268044,
    NPC_ETY_DEATHGUARD_CREDIT                   = 1746,

    SKILL_ETY_BOOK_MAX                          = 75
};

namespace
{
    constexpr float EtyCampRange = 35.0f;           // the radius of the camp spells
    constexpr float EtyCampfireRange = 20.0f;       // the radius of Welcoming Campfire

    template<typename Accept>
    Creature* EtyFindNearestCreature(WorldObject const* center, float range, Accept&& accept)
    {
        Creature* nearest = nullptr;
        auto check = [&](Creature* creature)
        {
            if (!center->IsWithinDistInMap(creature, range) || !accept(creature))
                return false;
            if (!nearest || center->GetExactDistSq(creature) < center->GetExactDistSq(nearest))
                nearest = creature;
            return false;
        };
        std::list<Creature*> none;
        Trinity::CreatureListSearcher<decltype(check)> searcher(center, none, check);
        Cell::VisitAllObjects(center, searcher, range);
        return nearest;
    }

    template<typename Accept>
    std::list<GameObject*> EtyFindGameObjects(WorldObject const* center, float range, Accept&& accept)
    {
        std::list<GameObject*> found;
        auto check = [&](GameObject* object) { return center->IsWithinDistInMap(object, range) && accept(object); };
        Trinity::GameObjectListSearcher<decltype(check)> searcher(center, found, check);
        Cell::VisitAllObjects(center, searcher, range);
        return found;
    }

    bool EtyIsResting(Player const* player)
    {
        return player->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING);
    }

    bool EtyIsWellFed(Aura const* aura)
    {
        char const* name = aura->GetSpellInfo()->SpellName[LOCALE_enUS];
        return name && std::string_view(name) == "Well Fed" && aura->GetDuration() > 0;
    }

    // Mirage Mirror: "While out of combat in Desert areas"
    bool EtyIsMirage(Unit const* user)
    {
        return user && !user->IsInCombat() && EternityRules::IsInAreaGroup(user, EternityRules::AREA_GROUP_DESERT);
    }

    // The objects and bots a camp spell has put up: they know the spell that made them. The campfire and feasts, which need
    // no campfire, are not features.
    bool EtyIsCampFeature(uint32 madeBy)
    {
        SpellInfo const* spellInfo = madeBy && EternityRules::GetSpellObject(madeBy) ? sSpellMgr->GetSpellInfo(madeBy) : nullptr;
        return spellInfo && spellInfo->RequiresSpellFocus;
    }
}

/*
 * Potions, books and other things that are used up
 */

// 408755 - Blood Offering, 455876 - Polish: the item is used up ("destroy item", an effect 3.3.5 spells do not have on the
// item that casts them)
class spell_ety_item_uses_itself_up : public SpellScript
{
    PrepareSpellScript(spell_ety_item_uses_itself_up);

    void HandleCast()
    {
        if (Item const* item = GetCastItem())
            _entry = item->GetEntry();
    }

    void HandleAfterCast()
    {
        if (Player* player = GetCaster()->ToPlayer(); player && _entry)
            player->DestroyItemCount(_entry, 1, true);
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_ety_item_uses_itself_up::HandleCast);
        AfterCast += SpellCastFn(spell_ety_item_uses_itself_up::HandleAfterCast);
    }

    uint32 _entry = 0;
};

// 1231578, 1244863, 1244864, 1244865, 1244866, 1244867 - Discolored Healing Potions
// "Restores $s1 health instantly, however you also suffer $s2% of that amount over time. The symptoms of this effect can
// manifest as either a $1231579d poison or a $1231580d disease."
class spell_ety_item_discolored_potion : public SpellScript
{
    PrepareSpellScript(spell_ety_item_discolored_potion);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_RAPID_POISON, SPELL_ETY_USE_FOUL_DISEASE });
    }

    void HandleAfterHit()
    {
        uint32 const symptom = roll_chance_i(50) ? SPELL_ETY_USE_RAPID_POISON : SPELL_ETY_USE_FOUL_DISEASE;
        int32 const ticks = std::max<int32>(sSpellMgr->AssertSpellInfo(symptom)->GetMaxTicks(), 1);
        int32 const suffered = CalculatePct(GetHitHeal(), GetEffectInfo(EFFECT_1).CalcValue());
        if (suffered <= 0)
            return;

        CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
        args.AddSpellBP0(std::max(suffered / ticks, 1));
        GetCaster()->CastSpell(GetCaster(), symptom, args);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_item_discolored_potion::HandleAfterHit);
    }
};

// 1245608 - Mining Skill, 1245609 - Herbalism Skill, 1245610 - Skinning Skill
// "Increases your Mining skill by $m1. Cannot raise Mining skill over $m2. You will learn Mining if it is not already
// trained and you do not already know two other professions."
class spell_ety_item_profession_book : public SpellScript
{
    PrepareSpellScript(spell_ety_item_profession_book);

    struct Profession
    {
        uint32 Skill;
        uint32 Spell;       // the apprentice's spell
    };

    static Profession GetProfession(uint32 spellId)
    {
        switch (spellId)
        {
            case 1245608: return { SKILL_MINING, 2575 };
            case 1245609: return { SKILL_HERBALISM, 2366 };
            case 1245610: return { SKILL_SKINNING, 8613 };
            default:      return { 0, 0 };
        }
    }

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster()->ToPlayer();
        Profession const profession = GetProfession(GetSpellInfo()->Id);
        if (!player || !profession.Skill)
            return SPELL_FAILED_BAD_TARGETS;

        if (!player->HasSkill(profession.Skill))
            return player->GetFreePrimaryProfessionPoints() ? SPELL_CAST_OK : SPELL_FAILED_MIN_SKILL;

        return player->GetPureSkillValue(profession.Skill) < uint32(GetSpellInfo()->GetEffect(EFFECT_1).CalcValue()) ? SPELL_CAST_OK : SPELL_FAILED_HIGHLEVEL;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetHitPlayer();
        Profession const profession = GetProfession(GetSpellInfo()->Id);
        if (!player || !profession.Skill)
            return;

        if (!player->HasSkill(profession.Skill))
        {
            if (!player->GetFreePrimaryProfessionPoints())
                return;
            player->LearnSpell(profession.Spell, false);
            if (!player->HasSkill(profession.Skill))
                player->SetSkill(profession.Skill, 1, 1, SKILL_ETY_BOOK_MAX);
        }

        uint16 const most = uint16(GetEffectInfo(EFFECT_1).CalcValue());
        uint16 const maximum = std::max<uint16>(player->GetPureMaxSkillValue(profession.Skill), SKILL_ETY_BOOK_MAX);
        uint16 const value = player->GetPureSkillValue(profession.Skill);
        if (value < most)
            player->SetSkill(profession.Skill, player->GetSkillStep(profession.Skill), std::min<uint16>(value + uint16(GetEffectValue()), most), maximum);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_profession_book::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_profession_book::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 363881 - CHUG! CHUG! CHUG! CHUG! (Diamond Flask)
// "Restores $o1 Health over $d. This healing is strongest at first. If finished, gain $1318070s1 Strength for $1318070d."
class spell_ety_item_diamond_flask : public AuraScript
{
    PrepareAuraScript(spell_ety_item_diamond_flask);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_DIAMOND_FLASK_STRENGTH });
    }

    void HandleUpdate(AuraEffect* aurEff)
    {
        if (!_even)
            _even = aurEff->GetAmount();

        // the first tick heals five times what the last one does, and the sum stays $o1
        int32 const ticks = std::max<int32>(aurEff->GetTotalTicks(), 1);
        int32 const left = std::max<int32>(ticks - int32(aurEff->GetTickNumber()) + 1, 1);
        aurEff->SetAmount(_even * 2 * left / (ticks + 1));
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() == AURA_REMOVE_BY_EXPIRE)
            GetTarget()->CastSpell(GetTarget(), SPELL_ETY_USE_DIAMOND_FLASK_STRENGTH, true);
    }

    void Register() override
    {
        OnEffectUpdatePeriodic += AuraEffectUpdatePeriodicFn(spell_ety_item_diamond_flask::HandleUpdate, EFFECT_0, SPELL_AURA_PERIODIC_HEAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_diamond_flask::HandleRemove, EFFECT_0, SPELL_AURA_PERIODIC_HEAL, AURA_EFFECT_HANDLE_REAL);
    }

    int32 _even = 0;
};

// 1294877, 1294909, 1294911, 1294913 - Boosted
// "Increases your level to $s1 and grants you gear and supplies appropriate to that level for your class and tradeskills."
// Only the level: which gear and supplies is nowhere in the client's data.
class spell_ety_item_boost_potion : public SpellScript
{
    PrepareSpellScript(spell_ety_item_boost_potion);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster()->ToPlayer();
        return player && int32(player->GetLevel()) < GetSpellInfo()->GetEffect(EFFECT_0).CalcValue() ? SPELL_CAST_OK : SPELL_FAILED_HIGHLEVEL;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetHitPlayer();
        if (!player || int32(player->GetLevel()) >= GetEffectValue())
            return;

        player->GiveLevel(uint8(GetEffectValue()));
        player->InitTalentForLevel();
        player->SetXP(0);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_boost_potion::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_boost_potion::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1326475 - Flash Bundle
// "...burning all enemies within the area for $s1 Fire damage and an additional $s2 Fire damage every $t2 for $d."
// 3.3.5 gives the caster the second effect; the fire is left on the ground here instead.
class spell_ety_item_flash_bundle : public SpellScript
{
    PrepareSpellScript(spell_ety_item_flash_bundle);

    void HandleGround(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);
        WorldLocation const* ground = GetExplTargetDest();
        Unit* caster = GetCaster();
        SpellInfo const* spellInfo = GetSpellInfo();
        SpellEffectInfo const& fire = spellInfo->GetEffect(EFFECT_1);
        if (!ground || !caster || !fire.Amplitude)
            return;

        int32 const damage = fire.CalcValue(caster);
        float const radius = spellInfo->GetEffect(EFFECT_0).CalcRadius(caster);
        Position const where = *ground;
        for (int32 when = int32(fire.Amplitude); when <= spellInfo->GetDuration(); when += int32(fire.Amplitude))
        {
            caster->m_Events.AddEventAtOffset([caster, spellInfo, damage, radius, where, mapId = ground->GetMapId()]()
            {
                if (!caster->IsInWorld() || caster->GetMapId() != mapId)
                    return;

                std::list<Unit*> near;
                Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(caster, caster, caster->GetExactDist(&where) + radius);
                Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(caster, near, check);
                Cell::VisitAllObjects(caster, searcher, caster->GetExactDist(&where) + radius);
                for (Unit* unit : near)
                {
                    if (unit->GetExactDist(&where) > radius + unit->GetCombatReach() || !caster->IsValidAttackTarget(unit, spellInfo))
                        continue;
                    SpellNonMeleeDamage hit(caster, unit, spellInfo->Id, spellInfo->SchoolMask);
                    caster->CalculateSpellDamageTaken(&hit, damage, spellInfo);
                    Unit::DealDamageMods(hit.target, hit.damage, &hit.absorb);
                    caster->DealSpellDamage(&hit, false);
                    caster->SendSpellNonMeleeDamageLog(&hit);
                }
            }, Milliseconds(when));
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_flash_bundle::HandleGround, EFFECT_1, SPELL_EFFECT_APPLY_AURA);
    }
};

/*
 * Trinkets and tools with a use
 */

// 370531 - Skeletal Artifact
// "Entraps the soul of the dead target, granting you a beneficial effect."
class spell_ety_item_skeletal_artifact : public SpellScript
{
    PrepareSpellScript(spell_ety_item_skeletal_artifact);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_SKELETAL_ARTIFACT });
    }

    SpellCastResult CheckCast()
    {
        Unit const* target = GetExplTargetUnit();
        return target && !target->IsAlive() ? SPELL_CAST_OK : SPELL_FAILED_TARGET_NOT_DEAD;
    }

    void HandleAfterCast()
    {
        GetCaster()->CastSpell(GetCaster(), SPELL_ETY_USE_SKELETAL_ARTIFACT, true);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_skeletal_artifact::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_skeletal_artifact::HandleAfterCast);
    }
};

// 17448 - Testament of Hope
// "Restores $s1 health. Can only be used at $s2% health."
class spell_ety_item_testament_of_hope : public SpellScript
{
    PrepareSpellScript(spell_ety_item_testament_of_hope);

    SpellCastResult CheckCast()
    {
        if (Unit const* caster = GetCaster())
            if (caster->GetHealthPct() <= float(GetSpellInfo()->GetEffect(EFFECT_1).CalcValue()))
                return SPELL_CAST_OK;
        return SPELL_FAILED_CASTER_AURASTATE;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_testament_of_hope::CheckCast);
    }
};

// 1301167 - Transformative Cocoon
// "When the Stun expires, gain $1301168s1% increased movement speed for $1301168d."
class spell_ety_item_cocoon : public AuraScript
{
    PrepareAuraScript(spell_ety_item_cocoon);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_COCOON_SPEED });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() == AURA_REMOVE_BY_EXPIRE)
            GetTarget()->CastSpell(GetTarget(), SPELL_ETY_USE_COCOON_SPEED, true);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_cocoon::HandleRemove, EFFECT_1, SPELL_AURA_MOD_STUN, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1302833 - Mirage Mirror
// "Increases movement speed by $s1% for $d. While out of combat in Desert areas, gain an additional $s2% movement speed and
// become invisible."
class spell_ety_item_mirage_mirror : public SpellScript
{
    PrepareSpellScript(spell_ety_item_mirage_mirror);

    void HandleInvisibility(SpellEffIndex effIndex)
    {
        if (!EtyIsMirage(GetCaster()))
            PreventHitDefaultEffect(effIndex);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_mirage_mirror::HandleInvisibility, EFFECT_2, SPELL_EFFECT_FORCE_CAST);
    }
};

class spell_ety_item_mirage_mirror_aura : public AuraScript
{
    PrepareAuraScript(spell_ety_item_mirage_mirror_aura);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (EtyIsMirage(GetUnitOwner()))
            amount += GetSpellInfo()->GetEffect(EFFECT_1).CalcValue();
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_mirage_mirror_aura::CalculateAmount, EFFECT_0, SPELL_AURA_MOD_SPEED_ALWAYS);
    }
};

// 1320579 - Desert Winds
// "Slows nearby enemies by $s1% for $d, increased to $s2% in Desert areas."
class spell_ety_item_desert_winds : public AuraScript
{
    PrepareAuraScript(spell_ety_item_desert_winds);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& canBeRecalculated)
    {
        canBeRecalculated = false;
        if (EternityRules::IsInAreaGroup(GetUnitOwner(), EternityRules::AREA_GROUP_DESERT))
            amount = GetSpellInfo()->GetEffect(EFFECT_1).CalcValue();
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_desert_winds::CalculateAmount, EFFECT_0, SPELL_AURA_MOD_DECREASE_SPEED);
    }
};

// 1302968 - Wastewanderer Rations
// "Your Well Fed buffs metabolize 50% slower. This effect is increased by an additional $s1% in Wasteland areas."
// Every ten seconds the food buffs get back half of the time that went by, or three quarters in a wasteland.
class spell_ety_item_wastewanderer : public AuraScript
{
    PrepareAuraScript(spell_ety_item_wastewanderer);

    static constexpr Milliseconds Interval = 10s;

    static void Schedule(Unit* owner, Aura const* aura)
    {
        owner->m_Events.AddEventAtOffset([owner, aura]()
        {
            // the pointer is only compared: the rations may have been taken off
            Aura const* worn = owner->GetAura(aura_id);
            if (worn != aura)
                return;

            bool const wasteland = EternityRules::IsInAreaGroup(owner, EternityRules::AREA_GROUP_WASTELAND);
            int32 const back = CalculatePct(int32(Interval.count()), wasteland ? 75 : 50);
            for (auto const& pair : owner->GetOwnedAuras())
                if (EtyIsWellFed(pair.second))
                    pair.second->SetDuration(std::min(pair.second->GetDuration() + back, pair.second->GetMaxDuration()));
            Schedule(owner, aura);
        }, Interval);
    }

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Schedule(GetTarget(), GetAura());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_wastewanderer::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }

    static constexpr uint32 aura_id = 1302968;
};

// 1315972 - Slammed
// "Stuns target and yourself for $d. Ogres are Stunned for $1317450d and refund $1317450s2% of the cooldown."
class spell_ety_item_slammed : public SpellScript
{
    PrepareSpellScript(spell_ety_item_slammed);

    static constexpr uint32 OgreValues = 1317450;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ OgreValues });
    }

    void HandleAfterHit()
    {
        Unit* target = GetHitUnit();
        if (!target || target == GetCaster() || !(EternityRules::GetCreatureKinds(target) & EternityRules::CREATURE_KIND_OGRE))
            return;

        if (Aura* stun = target->GetAura(GetSpellInfo()->Id, GetCaster()->GetGUID()))
        {
            int32 const duration = sSpellMgr->AssertSpellInfo(OgreValues)->GetDuration();
            stun->SetMaxDuration(duration);
            stun->SetDuration(duration);
        }

        int32 const refund = CalculatePct(int32(GetCaster()->GetSpellHistory()->GetRemainingCooldown(GetSpellInfo())), sSpellMgr->AssertSpellInfo(OgreValues)->GetEffect(EFFECT_1).CalcValue());
        if (refund > 0)
            GetCaster()->GetSpellHistory()->ModifyCooldown(GetSpellInfo()->Id, -refund);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_item_slammed::HandleAfterHit);
    }
};

// 1315878 - Flamebreak Talisman. Only its second Agility bonus is conditional.
class spell_ety_item_flamebreak : public AuraScript
{
    PrepareAuraScript(spell_ety_item_flamebreak);

    void CalculateBonus(AuraEffect const* /*effect*/, int32& amount, bool& canBeRecalculated)
    {
        // Forever says "nearby" without a radius. Check within 10 yards on use.
        canBeRecalculated = false;
        if (!GetUnitOwner() || !EtyFindNearestCreature(GetUnitOwner(), 10.0f, [](Creature const* creature)
            { return creature->IsAlive() && creature->GetCreatureType() == CREATURE_TYPE_ELEMENTAL; }))
            amount = 0;
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_ety_item_flamebreak::CalculateBonus, EFFECT_1, SPELL_AURA_MOD_STAT);
    }
};

// 1302874 - Mysticbloom Seed. The heal and self-stun work everywhere.
class spell_ety_item_mysticbloom : public SpellScript
{
    PrepareSpellScript(spell_ety_item_mysticbloom);

    void HandleStamina(SpellEffIndex index)
    {
        if (!EternityRules::IsInAreaGroup(GetCaster(), EternityRules::AREA_GROUP_FOREST))
            PreventHitDefaultEffect(index);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_mysticbloom::HandleStamina, EFFECT_2, SPELL_EFFECT_FORCE_CAST);
    }
};

// 1292252 - Worgenbane and 1296664 - Irresistible Scent.
class spell_ety_item_creature_target : public SpellScript
{
    PrepareSpellScript(spell_ety_item_creature_target);

    SpellCastResult CheckTarget()
    {
        Unit const* target = GetExplTargetUnit();
        bool const charm = GetSpellInfo()->Id == 1296664;
        uint32 const kind = charm ? EternityRules::CREATURE_KIND_FURBOLG : EternityRules::CREATURE_KIND_WORGEN;
        if (!target || !(EternityRules::GetCreatureKinds(target) & kind))
            return SPELL_FAILED_BAD_TARGETS;
        if (charm && target->IsInCombat())
            return SPELL_FAILED_TARGET_AFFECTING_COMBAT;
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_creature_target::CheckTarget);
    }
};

// 1293306 - Grim Fetish
class spell_ety_item_grim_fetish : public SpellScript
{
    PrepareSpellScript(spell_ety_item_grim_fetish);

    void Filter(std::list<WorldObject*>& targets)
    {
        targets.remove_if([](WorldObject* object)
        {
            return !(EternityRules::GetCreatureKinds(object->ToUnit()) & EternityRules::CREATURE_KIND_SWINE);
        });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_item_grim_fetish::Filter, EFFECT_0, TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

// 1294617 - Theka's Last Breath already slows and transforms every victim.
class spell_ety_item_theka : public SpellScript
{
    PrepareSpellScript(spell_ety_item_theka);

    bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ 1294626 }); }

    void Stun()
    {
        Unit* target = GetHitUnit();
        if (target && (EternityRules::GetCreatureKinds(target) & EternityRules::CREATURE_KIND_QIRAJI_SILITHID))
            GetCaster()->CastSpell(target, 1294626, true);
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_ety_item_theka::Stun);
    }
};

// 1291097 - Damage Sigmoid. Only a depleted shield bursts. A timeout,
// manual cancellation or removal with capacity left does not deal damage.
class spell_ety_item_damage_sigmoid : public AuraScript
{
    PrepareAuraScript(spell_ety_item_damage_sigmoid);

    bool Validate(SpellInfo const* /*info*/) override { return ValidateSpellInfo({ 1291099 }); }

    void Burst(AuraEffect const* effect, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() == AURA_REMOVE_BY_ENEMY_SPELL && effect->GetAmount() <= 0)
            GetTarget()->CastSpell(GetTarget(), 1291099, true);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_damage_sigmoid::Burst, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1314412 - Renewing Flame. The shield's school mask selects Fire hits.
class spell_ety_item_renewing_flame : public AuraScript
{
    PrepareAuraScript(spell_ety_item_renewing_flame);

    void Heal(AuraEffect* /*effect*/, DamageInfo& /*damage*/, uint32& absorbed)
    {
        if (!absorbed)
            return;
        Unit* owner = GetTarget();
        HealInfo heal(owner, owner, absorbed, GetSpellInfo(), GetSpellInfo()->GetSchoolMask());
        owner->HealBySpell(heal);
    }

    void Register() override
    {
        AfterEffectAbsorb += AuraEffectAbsorbFn(spell_ety_item_renewing_flame::Heal, EFFECT_0);
    }
};

// 1315854 - Behemoth Bones. 1315849 already heals the caster. Pick the
// nearest other ally before the core applies the random one-target cap.
class spell_ety_item_behemoth_bones : public SpellScript
{
    PrepareSpellScript(spell_ety_item_behemoth_bones);

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        WorldObject const* caster = GetSpell()->GetCaster();
        Unit* nearest = nullptr;
        SpellEffectInfo const& heal = GetSpellInfo()->GetEffect(EFFECT_0);
        for (WorldObject* object : targets)
        {
            Unit* ally = object->ToUnit();
            if (!ally || ally == caster || !ally->IsAlive())
                continue;
            if (nearest && caster->GetExactDistSq(ally) >= caster->GetExactDistSq(nearest))
                continue;
            if (GetSpell()->CheckEffectTarget(ally, heal, GetExplTargetDest()) && !ally->IsImmunedToSpell(GetSpellInfo(), caster))
                nearest = ally;
        }

        targets.clear();
        if (nearest)
            targets.push_back(nearest);
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_ety_item_behemoth_bones::FilterTargets, EFFECT_0, TARGET_UNIT_DEST_AREA_ALLY);
    }
};

// 1309283 - !deepS (Inverted Stopwatch)
// "Increases movement speed while walking backwards by 200% for $d1."
class spell_ety_item_inverted_stopwatch : public AuraScript
{
    PrepareAuraScript(spell_ety_item_inverted_stopwatch);

    void UpdateSpeed(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->UpdateSpeed(MOVE_RUN_BACK);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_inverted_stopwatch::UpdateSpeed, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_inverted_stopwatch::UpdateSpeed, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1250889 - Potion of Predatory Senses. The first effect already grants stealth detection.
class spell_ety_item_predatory_senses : public AuraScript
{
    PrepareAuraScript(spell_ety_item_predatory_senses);

    Position _lastPosition;
    int32 _stillMs = 0;

    void ResetWait(AuraEffect const* /*effect*/, AuraEffectHandleModes /*mode*/)
    {
        _lastPosition = GetTarget()->GetPosition();
        _stillMs = 0;
    }

    void Scan(AuraEffect const* effect)
    {
        Player* viewer = GetTarget()->ToPlayer();
        if (!viewer || !viewer->IsAlive())
            return;

        // Also catch a short move that finished between ticks. Turning in place is fine.
        if (viewer->isMoving() || viewer->GetExactDistSq(_lastPosition) > 0.01f)
        {
            _lastPosition = viewer->GetPosition();
            _stillMs = 0;
            return;
        }

        _stillMs += effect->GetAmplitude();
        if (_stillMs < effect->GetAmount() * 1000)
            return;

        // Forever's third effect holds 15 without a unit. Treat it as the search radius.
        float const radius = float(GetSpellInfo()->GetEffect(EFFECT_2).CalcValue());
        if (radius <= 0.0f)
            return;

        std::list<Unit*> nearby;
        Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(viewer, viewer, radius);
        Trinity::UnitListSearcher<Trinity::AnyUnfriendlyUnitInObjectRangeCheck> searcher(viewer, nearby, check);
        Cell::VisitAllObjects(viewer, searcher, radius);
        for (Unit* enemy : nearby)
        {
            if (!enemy->isMoving() || !enemy->HasAuraType(SPELL_AURA_MOD_STEALTH) ||
                viewer->GetExactDist(enemy) > radius || !viewer->IsValidAttackTarget(enemy, nullptr, true) ||
                !viewer->IsWithinLOSInMap(enemy))
                continue;

            // Only the drinker gets the ground visual. Never send the hidden unit's GUID
            // or perform a real cast that could start combat or break stealth.
            WorldPackets::Spells::SpellGo packet;
            packet.Cast.CasterGUID = packet.Cast.CasterUnit = viewer->GetGUID();
            packet.Cast.SpellID = 1250900;
            packet.Cast.CastFlags = CAST_FLAG_PENDING | CAST_FLAG_UNKNOWN_9 | CAST_FLAG_NO_GCD;
            packet.Cast.CastTime = GameTime::GetGameTimeMS();
            packet.Cast.Target.Flags = TARGET_FLAG_DEST_LOCATION;
            packet.Cast.Target.DstLocation.emplace();
            packet.Cast.Target.DstLocation->Location = enemy->GetPosition();
            viewer->SendDirectMessage(packet.Write());
        }
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_predatory_senses::ResetWait, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL_OR_REAPPLY_MASK);
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_item_predatory_senses::Scan, EFFECT_1, SPELL_AURA_PERIODIC_DUMMY);
    }
};

// 1270941 - Poultryizer
// "Turns the target into a chicken for $1270942d. Well, that is assuming the transmogrification polarity has not been
// reversed..." The value of the effect is taken as the percent chance that it has.
class spell_ety_item_poultryizer : public SpellScript
{
    PrepareSpellScript(spell_ety_item_poultryizer);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_POULTRYIZED });
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* target = roll_chance_i(GetEffectValue()) ? GetCaster() : GetHitUnit();
        GetCaster()->CastSpell(target, SPELL_ETY_USE_POULTRYIZED, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_poultryizer::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1298497 - Restore Essence: "Releases the spirit from an Undead corpse within $a1 yds, laying it to rest and restoring
// $1298498s1 Health."
// 1322303 - Corpse Chopper: "Chop nearby Humanoid or Undead corpse in two, restoring $1322305s1 Health, $1322305s2 Mana, and
// ${$1322305m3/10} Rage."
class spell_ety_item_corpse : public SpellScript
{
    PrepareSpellScript(spell_ety_item_corpse);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_RESTORE_ESSENCE_HEAL, SPELL_ETY_USE_CORPSE_CHOPPER_HEAL });
    }

    Creature* FindCorpse()
    {
        uint32 types = 1 << (CREATURE_TYPE_UNDEAD - 1);
        if (GetSpellInfo()->Id != SPELL_ETY_USE_RESTORE_ESSENCE)
            types |= 1 << (CREATURE_TYPE_HUMANOID - 1);

        return EtyFindNearestCreature(GetCaster(), GetSpellInfo()->GetEffect(EFFECT_0).CalcRadius(GetCaster()), [types](Creature* creature)
        {
            return creature->getDeathState() == CORPSE && (creature->GetCreatureTypeMask() & types);
        });
    }

    SpellCastResult CheckCast()
    {
        return FindCorpse() ? SPELL_CAST_OK : SPELL_FAILED_NO_VALID_TARGETS;
    }

    void HandleAfterCast()
    {
        Creature* corpse = FindCorpse();
        if (!corpse)
            return;

        GetCaster()->CastSpell(GetCaster(), GetSpellInfo()->Id == SPELL_ETY_USE_RESTORE_ESSENCE ? SPELL_ETY_USE_RESTORE_ESSENCE_HEAL : SPELL_ETY_USE_CORPSE_CHOPPER_HEAL, true);
        // a corpse that still holds loot stays
        if (!corpse->HasDynamicFlag(UNIT_DYNFLAG_LOOTABLE))
            corpse->DespawnOrUnsummon(1s);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_corpse::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_corpse::HandleAfterCast);
    }
};

// 1271485 - Loot-A-Rang
// "Retrieves the loot from a nearby corpse." The corpse comes along: its loot can only be taken from close by.
class spell_ety_item_loot_a_rang : public SpellScript
{
    PrepareSpellScript(spell_ety_item_loot_a_rang);

    Creature* FindCorpse()
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return nullptr;

        return EtyFindNearestCreature(player, GetSpellInfo()->GetEffect(EFFECT_0).CalcRadius(player), [player](Creature* creature)
        {
            return creature->getDeathState() == CORPSE && creature->HasDynamicFlag(UNIT_DYNFLAG_LOOTABLE) && player->isAllowedToLoot(creature)
                && !player->IsWithinDistInMap(creature, INTERACTION_DISTANCE);
        });
    }

    SpellCastResult CheckCast()
    {
        return FindCorpse() ? SPELL_CAST_OK : SPELL_FAILED_NO_VALID_TARGETS;
    }

    void HandleAfterCast()
    {
        if (Creature* corpse = FindCorpse())
        {
            corpse->NearTeleportTo(GetCaster()->GetNearPosition(1.5f, 0.0f));
            GetCaster()->ToPlayer()->SendLoot(corpse->GetGUID(), LOOT_CORPSE);
        }
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_loot_a_rang::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_loot_a_rang::HandleAfterCast);
    }
};

// 1317740 - Smotts' Compass
// "Finds the nearest treasure chest, if one is nearby. Only outdoors." The minimap is pinged where it is.
class spell_ety_item_compass : public SpellScript
{
    PrepareSpellScript(spell_ety_item_compass);

    static bool IsTreasure(GameObject const* object)
    {
        if (object->GetGoType() != GAMEOBJECT_TYPE_CHEST || !object->isSpawned())
            return false;

        static constexpr std::array<std::string_view, 6> Names = { "Chest", "Footlocker", "Strongbox", "Coffer", "Lockbox", "Treasure" };
        std::string const& name = object->GetGOInfo()->name;
        return std::any_of(Names.begin(), Names.end(), [&name](std::string_view part) { return name.find(part) != std::string::npos; });
    }

    SpellCastResult CheckCast()
    {
        return GetCaster()->IsOutdoors() ? SPELL_CAST_OK : SPELL_FAILED_ONLY_OUTDOORS;
    }

    void HandleAfterCast()
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return;

        std::list<GameObject*> chests = EtyFindGameObjects(player, GetSpellInfo()->GetEffect(EFFECT_0).CalcRadius(player), &IsTreasure);
        if (chests.empty())
        {
            player->GetSession()->SendAreaTriggerMessage("The compass needle spins without settling.");
            return;
        }

        GameObject const* nearest = *std::min_element(chests.begin(), chests.end(), [player](GameObject const* left, GameObject const* right)
        {
            return player->GetExactDistSq(left) < player->GetExactDistSq(right);
        });
        WorldPacket data(MSG_MINIMAP_PING, 8 + 4 + 4);
        data << player->GetGUID();
        data << float(nearest->GetPositionX());
        data << float(nearest->GetPositionY());
        player->SendDirectMessage(&data);
        player->GetSession()->SendAreaTriggerMessage("The compass points to a treasure %u yards away.", uint32(player->GetExactDist(nearest)));
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_compass::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_compass::HandleAfterCast);
    }
};

// 434752 - Liminal Passage
// "Teleport to a party member. Both you and the target must be resting at an inn or city." The member is the one selected.
class spell_ety_item_liminal_passage : public SpellScript
{
    PrepareSpellScript(spell_ety_item_liminal_passage);

    Player* FindMember(SpellCastResult& result)
    {
        result = SPELL_FAILED_TARGET_NOT_IN_PARTY;
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return nullptr;

        Player* member = ObjectAccessor::FindPlayer(player->GetTarget());
        if (!member || member == player || !player->IsInSameGroupWith(member))
            return nullptr;

        result = SPELL_FAILED_NOT_HERE;
        if (!EtyIsResting(player) || !EtyIsResting(member) || player->GetMap()->Instanceable() || member->GetMap()->Instanceable())
            return nullptr;

        result = SPELL_CAST_OK;
        return member;
    }

    SpellCastResult CheckCast()
    {
        SpellCastResult result = SPELL_CAST_OK;
        FindMember(result);
        return result;
    }

    void HandleAfterCast()
    {
        SpellCastResult result = SPELL_CAST_OK;
        if (Player* member = FindMember(result))
            GetCaster()->ToPlayer()->TeleportTo(member->GetWorldLocation());
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_liminal_passage::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_liminal_passage::HandleAfterCast);
    }
};

// 1312670 - Crumbling Hearthstone
// "Returns you to Stormwind. Single-use."
class spell_ety_item_crumbling_hearthstone : public SpellScript
{
    PrepareSpellScript(spell_ety_item_crumbling_hearthstone);

    void HandleAfterCast()
    {
        if (Player* player = GetCaster()->ToPlayer())
            player->TeleportTo(0, -8833.38f, 628.628f, 94.0066f, 1.06465f);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_ety_item_crumbling_hearthstone::HandleAfterCast);
    }
};

// 1226001 - Tinker: Magnetic Displacement
// "...knocking you both away. Can only affect targets up to $1226007s1 levels higher than you. Some targets cannot be
// displaced. Targets can only be affected by this effect once every $1226045d."
class spell_ety_item_magnetic_displacement : public SpellScript
{
    PrepareSpellScript(spell_ety_item_magnetic_displacement);

    static constexpr int32 LevelsAbove = 2;
    static constexpr float SpeedXY = 17.5f;
    static constexpr float SpeedZ = 6.0f;

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_ETY_USE_DEMAGNETIZED });
    }

    SpellCastResult CheckCast()
    {
        Unit const* target = GetExplTargetUnit();
        if (!target)
            return SPELL_FAILED_BAD_TARGETS;
        if (int32(target->GetLevel()) > int32(GetCaster()->GetLevel()) + LevelsAbove)
            return SPELL_FAILED_HIGHLEVEL;
        if (target->HasAura(SPELL_ETY_USE_DEMAGNETIZED))
            return SPELL_FAILED_TARGET_AURASTATE;
        if (target->GetTypeId() == TYPEID_UNIT && target->ToCreature()->isWorldBoss())
            return SPELL_FAILED_BAD_TARGETS;
        return SPELL_CAST_OK;
    }

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        caster->CastSpell(target, SPELL_ETY_USE_DEMAGNETIZED, true);
        target->KnockbackFrom(caster->GetPositionX(), caster->GetPositionY(), SpeedXY, SpeedZ);
        caster->KnockbackFrom(target->GetPositionX(), target->GetPositionY(), SpeedXY, SpeedZ);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_magnetic_displacement::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_ety_item_magnetic_displacement::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1319256 - Summon Ravenlock (Ravenlock's War Horn)
// "Summon Loren Ravenlock to assist you in battle against Umbrinoth." Server event 107189. Umbrinoth is not on the realm, so
// Loren comes for two minutes and fights whatever the caller fights.
class spell_ety_item_ravenlock_horn : public SpellScript
{
    PrepareSpellScript(spell_ety_item_ravenlock_horn);

    static constexpr Milliseconds Stay = 2min;

    SpellCastResult CheckCast()
    {
        Unit* caller = GetCaster();
        bool const here = EtyFindNearestCreature(caller, 100.0f, [caller](Creature* creature)
        {
            return creature->GetEntry() == NPC_ETY_LOREN_RAVENLOCK && creature->IsAlive() && creature->IsSummon() && creature->ToTempSummon()->GetSummonerGUID() == caller->GetGUID();
        }) != nullptr;
        return here ? SPELL_FAILED_NOT_READY : SPELL_CAST_OK;
    }

    void HandleEvent(SpellEffIndex effIndex)
    {
        PreventHitDefaultEffect(effIndex);
        Unit* caller = GetCaster();
        TempSummon* loren = caller->SummonCreature(NPC_ETY_LOREN_RAVENLOCK, caller->GetNearPosition(3.0f, float(M_PI) / 2.0f), TEMPSUMMON_TIMED_DESPAWN, Stay, 0, GetSpellInfo()->Id);
        if (!loren)
            return;

        loren->SetFaction(caller->GetFaction());
        loren->SetReactState(REACT_DEFENSIVE);
        loren->GetMotionMaster()->MoveFollow(caller, 3.0f, float(M_PI) / 2.0f);
        if (Unit* victim = caller->GetVictim())
            if (loren->IsAIEnabled() && loren->IsValidAttackTarget(victim))
                loren->AI()->AttackStart(victim);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_ravenlock_horn::CheckCast);
        OnEffectHit += SpellEffectFn(spell_ety_item_ravenlock_horn::HandleEvent, EFFECT_0, SPELL_EFFECT_SEND_EVENT);
    }
};

/*
 * Waylaid crates (table eternity_spell_crate)
 * "Fill the crate with any bundle from the following list". The spell is cast on an item of the bundle.
 */
class spell_ety_item_crate : public SpellScript
{
    PrepareSpellScript(spell_ety_item_crate);

    EternityRules::CrateBundle const* GetBundle(SpellCastResult& result)
    {
        result = SPELL_FAILED_BAD_TARGETS;
        Player* player = GetCaster()->ToPlayer();
        Item const* offered = GetExplTargetItem();
        if (!player || !offered)
            return nullptr;

        for (EternityRules::CrateBundle const& bundle : EternityRules::GetCrateBundles(GetSpellInfo()->Id))
        {
            if (bundle.Item != offered->GetEntry())
                continue;

            result = player->HasItemCount(bundle.Item, bundle.Count) ? SPELL_CAST_OK : SPELL_FAILED_NEED_MORE_ITEMS;
            return result == SPELL_CAST_OK ? &bundle : nullptr;
        }
        return nullptr;
    }

    SpellCastResult CheckCast()
    {
        SpellCastResult result = SPELL_CAST_OK;
        GetBundle(result);
        return result;
    }

    void HandleCast()
    {
        SpellCastResult result = SPELL_CAST_OK;
        if (EternityRules::CrateBundle const* bundle = GetBundle(result))
            _bundle = *bundle;
    }

    void HandleAfterCast()
    {
        // the empty crate goes with its own charge; what is taken here makes room for the sealed one
        Player* player = GetCaster()->ToPlayer();
        if (!player || !_bundle.Item)
            return;

        player->DestroyItemCount(_bundle.Item, _bundle.Count, true);
        player->AddItem(_bundle.Result, 1);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_crate::CheckCast);
        OnCast += SpellCastFn(spell_ety_item_crate::HandleCast);
        AfterCast += SpellCastFn(spell_ety_item_crate::HandleAfterCast);
    }

    EternityRules::CrateBundle _bundle;
};

/*
 * Camps and feasts (tables eternity_spell_object and eternity_camp_buff)
 */

// "Places an Alchemy Laboratory usable for recipes that require it, and provides all of the benefits of a Mana Well.
// Requires a Campfire nearby. May be placed over a Mana Well to replace it." and the like. The campfire takes three such
// features, with Eternity.Rules.Camping as many as its own spell says (3, 5 or 10) and a fire of the world any number.
// Spells that place their object by themselves have no gameobject in the table.
class spell_ety_item_place_object : public SpellScript
{
    PrepareSpellScript(spell_ety_item_place_object);

    static constexpr std::size_t MaxFeatures = 3;

    // the player's fire the caster is at: the nearest one a spell has made
    static GameObject* FindBuiltFire(Unit* caster)
    {
        GameObject* nearest = nullptr;
        for (GameObject* object : EtyFindGameObjects(caster, EtyCampRange, [](GameObject const* object)
        {
            GameObjectTemplate const* info = object->GetGOInfo();
            return object->GetSpellId() && info->type == GAMEOBJECT_TYPE_SPELL_FOCUS && info->spellFocus.focusId == EternityRules::SPELL_FOCUS_COOKING_FIRE;
        }))
            if (!nearest || caster->GetExactDistSq(object) < caster->GetExactDistSq(nearest))
                nearest = object;
        return nearest;
    }

    SpellCastResult CheckCast()
    {
        EternityRules::SpellObject const* object = EternityRules::GetSpellObject(GetSpellInfo()->Id);
        if (!object)
            return SPELL_FAILED_NOT_HERE;

        // feasts and the campfire itself need no campfire and are not features of one
        if (!GetSpellInfo()->RequiresSpellFocus)
            return SPELL_CAST_OK;

        // around the caster, or around the fire with as many as that fire allows
        WorldObject* center = GetCaster();
        float range = EtyCampRange;
        std::size_t limit = MaxFeatures;
        if (EternityRules::Camping())
        {
            GameObject* fire = FindBuiltFire(GetCaster());
            SpellInfo const* fireSpell = fire ? sSpellMgr->GetSpellInfo(fire->GetSpellId()) : nullptr;
            if (!fireSpell)
                return SPELL_CAST_OK;

            center = fire;
            range = EternityRules::CAMP_FEATURE_RANGE;
            limit = std::max(fireSpell->GetEffect(EFFECT_0).CalcValue(), 0);
        }

        std::size_t features = EtyFindGameObjects(center, range, [object](GameObject const* placed)
        {
            return EtyIsCampFeature(placed->GetSpellId()) && placed->GetEntry() != object->Replaces;
        }).size();
        EtyFindNearestCreature(center, range, [object, &features](Creature const* placed)
        {
            uint32 const madeBy = placed->GetUInt32Value(UNIT_CREATED_BY_SPELL);
            if (EtyIsCampFeature(madeBy) && madeBy != object->Replaces)
                ++features;
            return false;
        });
        return features < limit ? SPELL_CAST_OK : SPELL_FAILED_NOT_HERE;
    }

    void HandleAfterCast()
    {
        EternityRules::SpellObject const* object = EternityRules::GetSpellObject(GetSpellInfo()->Id);
        Unit* caster = GetCaster();
        if (!object)
            return;

        // on the spot asked for, else a step ahead
        Position where = caster->GetNearPosition(3.0f, 0.0f);
        if (WorldLocation const* asked = GetExplTargetDest())
            if (asked->GetExactDist(caster) > 0.5f)
                where = *asked;

        if (object->Replaces)
        {
            for (GameObject* old : EtyFindGameObjects(caster, EtyCampRange, [object](GameObject const* placed) { return placed->GetSpellId() && placed->GetEntry() == object->Replaces; }))
            {
                where = old->GetPosition();
                old->SetRespawnTime(0);
                old->Delete();
            }
            if (Creature* old = EtyFindNearestCreature(caster, EtyCampRange, [object](Creature const* placed) { return placed->GetUInt32Value(UNIT_CREATED_BY_SPELL) == object->Replaces; }))
            {
                where = old->GetPosition();
                old->DespawnOrUnsummon();
            }
        }

        Milliseconds const stay = Milliseconds(std::max(GetSpellInfo()->GetDuration(), int32(IN_MILLISECONDS)));
        if (object->CreatureEntry)
        {
            if (TempSummon* bot = caster->SummonCreature(object->CreatureEntry, where, TEMPSUMMON_TIMED_DESPAWN, stay, 0, GetSpellInfo()->Id))
            {
                bot->SetUInt32Value(UNIT_CREATED_BY_SPELL, GetSpellInfo()->Id);
                if (object->NpcFlags)
                    bot->ReplaceAllNpcFlags(NPCFlags(object->NpcFlags));
            }
        }

        for (uint32 entry : { object->GameObjectEntry, object->Beside })
        {
            if (!entry)
                continue;
            QuaternionData const rotation = QuaternionData::fromEulerAnglesZYX(where.GetOrientation(), 0.0f, 0.0f);
            if (GameObject* placed = caster->SummonGameObject(entry, where, rotation, duration_cast<Seconds>(stay)))
                if (entry == object->GameObjectEntry)
                    placed->SetSpellId(GetSpellInfo()->Id);
        }
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_place_object::CheckCast);
        AfterCast += SpellCastFn(spell_ety_item_place_object::HandleAfterCast);
    }
};

// 529161 - Basic Campfire
// "Players sitting or crafting nearby for $1229739d will gain benefits from other camp features."
// With Eternity.Rules.Camping any fire does, and EternityRules::UpdateCamping looks after it instead.
struct go_ety_campfire : public GameObjectAI
{
    go_ety_campfire(GameObject* object) : GameObjectAI(object) { }

    static bool IsAtRest(Player const* player)
    {
        if (player->IsSitState())
            return true;

        Spell const* craft = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        return craft && craft->GetSpellInfo()->HasAttribute(SPELL_ATTR0_TRADESPELL);
    }

    void UpdateAI(uint32 diff) override
    {
        if (EternityRules::Camping())
            return;

        _timer += diff;
        if (_timer < IN_MILLISECONDS)
            return;
        _timer = 0;

        std::list<Player*> players;
        Trinity::AnyPlayerInObjectRangeCheck check(me, EtyCampfireRange);
        Trinity::PlayerListSearcher<Trinity::AnyPlayerInObjectRangeCheck> searcher(me, players, check);
        Cell::VisitWorldObjects(me, searcher, EtyCampfireRange);
        for (Player* player : players)
        {
            bool const warmed = player->HasAura(SPELL_ETY_USE_WELCOMING_CAMPFIRE);
            if (!warmed && !player->IsInCombat() && IsAtRest(player))
                player->CastSpell(player, SPELL_ETY_USE_WELCOMING_CAMPFIRE, true);
            else if (warmed && (player->IsInCombat() || player->isMoving()))
                player->RemoveAurasDueToSpell(SPELL_ETY_USE_WELCOMING_CAMPFIRE);
        }
    }

    private:
        uint32 _timer = 0;
};

// 1229739, 1289723 - Welcoming Campfire: after its minute, the buffs of the camp's features
class spell_ety_item_welcoming_campfire : public AuraScript
{
    PrepareAuraScript(spell_ety_item_welcoming_campfire);

    void HandlePeriodic(AuraEffect const* /*aurEff*/)
    {
        PreventDefaultAction();

        bool const camping = EternityRules::Camping();
        Player* player = GetTarget()->ToPlayer();
        if (!player || !(camping ? EternityRules::FindCampfire(player) : player->FindNearestGameObject(GO_ETY_CAMPFIRE, EtyCampfireRange)))
            return;

        // what stands around, looked up once; Forever also counts what is part of the world
        float const range = camping ? EternityRules::CAMP_FEATURE_RANGE : EtyCampRange;
        std::set<uint32> objects;
        for (GameObject const* placed : EtyFindGameObjects(player, range, [camping](GameObject const* object) { return camping || object->GetSpellId() != 0; }))
            objects.insert(placed->GetEntry());
        if (camping && EternityRules::IsAtTrainersCamp(player))
            objects.insert(EternityRules::GO_CAMP_TENT);
        std::set<uint32> creatures;     // by the spell that made them
        EtyFindNearestCreature(player, range, [&creatures](Creature const* creature)
        {
            creatures.insert(creature->GetUInt32Value(UNIT_CREATED_BY_SPELL));
            return false;
        });

        // rows come with the highest level first
        std::set<uint32> given;
        for (EternityRules::CampBuff const& row : EternityRules::GetCampBuffs())
        {
            if (player->GetLevel() < row.MinLevel || (row.Team && row.Team != player->GetTeam()))
                continue;
            if (!(row.IsCreature ? creatures : objects).count(row.Feature) || !given.insert(row.Buff).second)
                continue;

            if (row.RestedPct > 0.0f)
            {
                float const rested = float(player->GetUInt32Value(PLAYER_NEXT_LEVEL_XP)) * row.RestedPct / 100.0f;
                if (player->GetRestBonus() < rested)
                    player->SetRestBonus(rested);
            }

            if (row.Buff)
            {
                CastSpellExtraArgs args(TRIGGERED_FULL_MASK);
                if (row.Amounts[0])
                    args.AddSpellBP0(row.Amounts[0]);
                if (row.Amounts[1])
                    args.AddSpellBP1(row.Amounts[1]);
                if (row.Amounts[2])
                    args.AddSpellBP2(row.Amounts[2]);
                player->CastSpell(player, row.Buff, args);
            }
        }

        if (!camping)
            return;

        // the buffs themselves are hidden: Camp Benefits lists them, all but the tent's, which shows by itself
        given.erase(0);
        if (given.erase(EternityRules::SPELL_BOOSTED_REST))
            EternityRules::OnQuestCriteria(player, EternityRules::QUEST_CRITERIA_AURA, EternityRules::SPELL_BOOSTED_REST);
        if (!given.empty())
            player->AddAura(EternityRules::SPELL_CAMP_BENEFITS, player);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_ety_item_welcoming_campfire::HandlePeriodic, EFFECT_0, SPELL_AURA_PERIODIC_DUMMY);
    }
};

/*
 * Quest items
 */

// Items used on a creature of a quest (table eternity_spell_quest_use): its credit, its item, or the creature itself
class spell_ety_item_quest_use : public SpellScript
{
    PrepareSpellScript(spell_ety_item_quest_use);

    Creature* FindCreature(EternityRules::QuestUse const& use)
    {
        WorldLocation const* where = GetExplTargetDest();
        Unit* caster = GetCaster();
        float const range = use.Range + (where ? caster->GetExactDist(where) : 0.0f);
        return EtyFindNearestCreature(caster, range, [&use, where](Creature const* creature)
        {
            return creature->GetEntry() == use.CreatureEntry && (creature->IsAlive() || !use.Attack) && (!where || creature->GetExactDist(where) <= use.Range);
        });
    }

    SpellCastResult CheckCast()
    {
        for (EternityRules::QuestUse const& use : EternityRules::GetQuestUses(GetSpellInfo()->Id))
            if (FindCreature(use))
                return SPELL_CAST_OK;
        return SPELL_FAILED_NOT_HERE;
    }

    void HandleHit(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return;

        for (EternityRules::QuestUse const& use : EternityRules::GetQuestUses(GetSpellInfo()->Id))
        {
            Creature* creature = FindCreature(use);
            if (!creature)
                continue;

            if (use.Item)
                player->AddItem(use.Item, std::max<uint32>(use.Count, 1));
            if (use.Credit)
                player->KilledMonsterCredit(use.Credit, creature->GetGUID());
            if (use.Attack)
                creature->EngageWithTarget(player);
            if (use.Despawn)
                creature->DespawnOrUnsummon(0s, Seconds(creature->GetRespawnDelay()));
            return;
        }
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_ety_item_quest_use::CheckCast);
        OnEffectHit += SpellEffectFn(spell_ety_item_quest_use::HandleHit, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1319421 - Motivated (Executor's Motivator, quest 99134 "Discipline"): the conditions table allows deathguards only
class spell_ety_item_motivator : public AuraScript
{
    PrepareAuraScript(spell_ety_item_motivator);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
            player->KilledMonsterCredit(NPC_ETY_DEATHGUARD_CREDIT, GetTarget()->GetGUID());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_ety_item_motivator::HandleApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 1271103, 1277794, 1278028, 1278029, 1280003, 1280046 - the hunter Taming Rods
// The channel charms the beast when it ends, as spell_quest_taming_the_beast does for the older quests. Which spell belongs
// to which rod is from ForeverCore's classic_spell_hun_taming_rod.
class spell_ety_item_taming_rod : public AuraScript
{
    PrepareAuraScript(spell_ety_item_taming_rod);

    static uint32 GetTameSpell(uint32 channel)
    {
        switch (channel)
        {
            case 1271103: return SPELL_ETY_USE_TAME_VULDREN;
            case 1277794: return SPELL_ETY_USE_TAME_BOAR;
            case 1278028: return SPELL_ETY_USE_TAME_WOLF;
            case 1278029: return SPELL_ETY_USE_TAME_BEAR;
            case 1280003: return SPELL_ETY_USE_TAME_CRAWLER;
            case 1280046: return SPELL_ETY_USE_TAME_GALESTRIDER;
            default:      return 0;
        }
    }

    bool Validate(SpellInfo const* spellInfo) override
    {
        return ValidateSpellInfo({ GetTameSpell(spellInfo->Id), SPELL_ETY_USE_DESPAWN_CASTER });
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE)
            return;

        Unit* caster = GetCaster();
        if (caster && caster->IsAlive() && GetTarget()->IsAlive())
            caster->CastSpell(GetTarget(), GetTameSpell(GetId()), true);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_ety_item_taming_rod::HandleRemove, EFFECT_1, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_eternity_item_use_spell_scripts()
{
    RegisterSpellScript(spell_ety_item_uses_itself_up);
    RegisterSpellScript(spell_ety_item_discolored_potion);
    RegisterSpellScript(spell_ety_item_profession_book);
    RegisterSpellScript(spell_ety_item_diamond_flask);
    RegisterSpellScript(spell_ety_item_boost_potion);
    RegisterSpellScript(spell_ety_item_flash_bundle);
    RegisterSpellScript(spell_ety_item_skeletal_artifact);
    RegisterSpellScript(spell_ety_item_testament_of_hope);
    RegisterSpellScript(spell_ety_item_cocoon);
    RegisterSpellAndAuraScriptPair(spell_ety_item_mirage_mirror, spell_ety_item_mirage_mirror_aura);
    RegisterSpellScript(spell_ety_item_desert_winds);
    RegisterSpellScript(spell_ety_item_wastewanderer);
    RegisterSpellScript(spell_ety_item_slammed);
    RegisterSpellScript(spell_ety_item_inverted_stopwatch);
    RegisterSpellScript(spell_ety_item_predatory_senses);
    RegisterSpellScript(spell_ety_item_mysticbloom);
    RegisterSpellScript(spell_ety_item_flamebreak);
    RegisterSpellScript(spell_ety_item_creature_target);
    RegisterSpellScript(spell_ety_item_grim_fetish);
    RegisterSpellScript(spell_ety_item_theka);
    RegisterSpellScript(spell_ety_item_damage_sigmoid);
    RegisterSpellScript(spell_ety_item_renewing_flame);
    RegisterSpellScript(spell_ety_item_behemoth_bones);
    RegisterSpellScript(spell_ety_item_poultryizer);
    RegisterSpellScript(spell_ety_item_corpse);
    RegisterSpellScript(spell_ety_item_loot_a_rang);
    RegisterSpellScript(spell_ety_item_compass);
    RegisterSpellScript(spell_ety_item_liminal_passage);
    RegisterSpellScript(spell_ety_item_crumbling_hearthstone);
    RegisterSpellScript(spell_ety_item_magnetic_displacement);
    RegisterSpellScript(spell_ety_item_ravenlock_horn);
    RegisterSpellScript(spell_ety_item_crate);
    RegisterSpellScript(spell_ety_item_place_object);
    RegisterGameObjectAI(go_ety_campfire);
    RegisterSpellScript(spell_ety_item_welcoming_campfire);
    RegisterSpellScript(spell_ety_item_quest_use);
    RegisterSpellScript(spell_ety_item_motivator);
    RegisterSpellScript(spell_ety_item_taming_rod);
}
