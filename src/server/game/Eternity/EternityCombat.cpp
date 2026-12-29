#include "EternityCombat.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "Util.h"
#include <cmath>

uint32 EternityRules::Combat::ChainHealDone(Unit* caster, Unit* target, SpellInfo const* spell, bool direct, float variance)
{
    SpellEffectInfo const& effect = spell->GetEffect(EFFECT_0);
    float const base = ChainHealPoints(spell->Id, variance, caster->GetLevel(), std::max(spell->BaseLevel, spell->SpellLevel),
        spell->MaxLevel, effect.RealPointsPerLevel);
    float const points = caster->ApplyEffectModifiers(spell, EFFECT_0, base);

    float pct = caster->SpellHealingPctDone(target, spell);
    if (direct)
        if (AuraEffect const* riptide = target->GetAuraEffect(SPELL_AURA_DUMMY, SPELLFAMILY_SHAMAN, 0, 0, 0x10, caster->GetGUID()))
            AddPct(pct, riptide->GetAmount());

    int32 const healing = caster->SpellHealingBonusDone(target, spell, uint32(std::round(std::max(points, 0.0f))), HEAL, effect, pct);
    return ChainHealWithVariance(healing, variance);
}

void EternityRules::Combat::ClassifyDamageSpell(SpellInfo& spell)
{
    // Forever has a create-area-trigger effect on Flamestrike. The converted
    // spell uses a persistent area aura for that part of the cast.
    bool damage = false;
    bool secondary = Flamestrike(spell.Id) || HurricaneWave(spell.Id);
    for (SpellEffectInfo const& effect : spell.GetEffects())
    {
        switch (effect.Effect)
        {
            case SPELL_EFFECT_SCHOOL_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_HEALTH_LEECH:
            case SPELL_EFFECT_POWER_BURN:
                damage = true;
                break;
            case SPELL_EFFECT_INTERRUPT_CAST:
            case SPELL_EFFECT_DUMMY:
            case SPELL_EFFECT_SCRIPT_EFFECT:
            case SPELL_EFFECT_ENERGIZE:
                secondary = true;
                break;
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_RAID:
            case SPELL_EFFECT_APPLY_AREA_AURA_ENEMY:
                switch (effect.ApplyAuraName)
                {
                    case SPELL_AURA_PERIODIC_DAMAGE:
                    case SPELL_AURA_PERIODIC_LEECH:
                    case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                    case SPELL_AURA_DAMAGE_SHIELD:
                    case SPELL_AURA_PROC_TRIGGER_DAMAGE:
                    case SPELL_AURA_PERIODIC_MANA_LEECH:
                    case SPELL_AURA_POWER_BURN:
                        damage = true;
                        break;
                    case SPELL_AURA_DUMMY:
                    case SPELL_AURA_PERIODIC_DUMMY:
                        break;
                    default:
                        if (effect.TargetA.GetCheckType() == TARGET_CHECK_ENEMY || effect.TargetB.GetCheckType() == TARGET_CHECK_ENEMY)
                            secondary = true;
                        break;
                }
                break;
            default:
                break;
        }
    }

    // Leave the usual control spell classification in place for spells with no damage.
    if (!damage)
        return;
    if (secondary && spell.DmgClass == SPELL_DAMAGE_CLASS_MAGIC && (spell.SchoolMask & SPELL_SCHOOL_MASK_MAGIC)
        && !(spell.SchoolMask & SPELL_SCHOOL_MASK_NORMAL))
        spell.AttributesCu |= SPELL_ATTR0_CU_BINARY_SPELL;
    else
        spell.AttributesCu &= ~SPELL_ATTR0_CU_BINARY_SPELL;
}

float EternityRules::Combat::SignedResistance(WorldObject const* caster, SpellSchoolMask mask, Unit const* target, SpellInfo const* spell)
{
    if (!(mask & SPELL_SCHOOL_MASK_MAGIC) || (mask & SPELL_SCHOOL_MASK_HOLY) ||
        (spell && (spell->HasAttribute(SPELL_ATTR4_IGNORE_RESISTANCES) || spell->Id == 116858)))
        return 0.0f;

    float resistance = std::max(0, target->GetResistance(mask));
    Unit const* unit = caster ? caster->ToUnit() : nullptr;
    int32 const level = unit ? std::max<int32>(1, unit->GetLevelForTarget(target)) : 1;
    if (unit && target->GetTypeId() == TYPEID_UNIT && !(spell && spell->HasAttribute(SPELL_ATTR0_CU_BINARY_SPELL)))
    {
        int32 const difference = target->GetLevelForTarget(caster) - level;
        if (difference > 0)
            resistance += int32(8.0f * difference * level / 63.0f);
    }

    // Eternity converts school piercing on equipment to negative target-resistance
    // auras. Use the owner's modifiers once. Totems don't inherit item piercing.
    Player const* owner = caster ? caster->GetSpellModOwner() : nullptr;
    Unit const* source = owner ? owner : unit;
    if (source)
    {
        bool const totem = unit && unit->IsTotem();
        resistance += source->GetTotalAuraModifier(SPELL_AURA_MOD_TARGET_RESISTANCE, [mask, totem](AuraEffect const* aura)
        {
            return (aura->GetMiscValue() & mask) && !(totem && aura->GetBase()->GetCastItemGUID());
        });
        if (owner && !totem)
            resistance -= owner->GetSpellPenetrationItemMod();
    }
    return ResistFraction(resistance, level);
}
