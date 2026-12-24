/*
 * Eternity realm rules: rage from dealing and taking damage as in WoW: Forever.
 * See EternityRageRules.h for the rule and the gate.
 */

#include "EternityRageRules.h"
#include "Config.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "StringConvert.h"
#include "Unit.h"
#include "Util.h"
#include "VioletHoldBoons.h"
#include "World.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>

namespace EternityRules
{
namespace Rage
{
namespace
{
    // How often worldserver.conf is asked again (".reload config" replaces its values in memory).
    time_t const RELOAD_SECONDS = 10;

    uint32 const SPELL_BERSERKER_RAGE = 18499;

    // The defaults are the values of eternity_rules_rage.conf (which names the source of each), so
    // "Eternity.Rules.Rage.Enable = 1" alone gives the same rule. Every read is quiet: a key that
    // is not in the file is the normal case on Centurion and must not write to its log.
    char const* const DEFAULT_ARMOR_SHARE = "38:21.8 42:23.9 44:31 46:36 47:37.7 50:38 55:38.1 59:38 63:40";
    char const* const DEFAULT_OFF_HAND_BONUS_SPELLS = "23584 23585 23586 23587 23588";

    std::mutex sLock;
    Constants sConstants;                       // guarded by sLock
    std::string sArmorShareText;                // guarded by sLock; the texts the two lists in sConstants were parsed from
    std::string sOffHandBonusSpellsText;
    std::atomic<bool> sEnabled{ false };
    std::atomic<time_t> sNextRead{ 0 };

    void ParseArmorShare(std::string const& text, Constants& k)
    {
        k.TakenArmorSharePoints = 0;
        for (std::string_view pair : Trinity::Tokenize(text, ' ', false))
        {
            std::vector<std::string_view> parts = Trinity::Tokenize(pair, ':', false);
            Optional<uint8> level = parts.size() == 2 ? Trinity::StringTo<uint8>(parts[0]) : Optional<uint8>();
            Optional<float> pct = parts.size() == 2 ? Trinity::StringTo<float>(parts[1]) : Optional<float>();
            if (!level || !pct || *pct < 0.0f || *pct > 100.0f)
            {
                TC_LOG_ERROR("server.loading", "Eternity.Rules.Rage.Taken.ArmorShare: '{}' is not level:percent, skipped", std::string(pair));
                continue;
            }

            if (k.TakenArmorSharePoints >= MAX_ARMOR_SHARE_POINTS)
            {
                TC_LOG_ERROR("server.loading", "Eternity.Rules.Rage.Taken.ArmorShare: more than {} points, the rest are skipped", MAX_ARMOR_SHARE_POINTS);
                break;
            }

            k.TakenArmorShare[k.TakenArmorSharePoints++] = { *level, *pct };
        }

        std::sort(k.TakenArmorShare.begin(), k.TakenArmorShare.begin() + k.TakenArmorSharePoints,
            [](ArmorSharePoint const& a, ArmorSharePoint const& b) { return a.Level < b.Level; });
    }

    void ParseOffHandBonusSpells(std::string const& text, Constants& k)
    {
        k.DealtOffHandBonusSpellCount = 0;
        for (std::string_view token : Trinity::Tokenize(text, ' ', false))
        {
            Optional<uint32> spellId = Trinity::StringTo<uint32>(token);
            if (!spellId || !*spellId)
            {
                TC_LOG_ERROR("server.loading", "Eternity.Rules.Rage.Dealt.OffHandBonusSpells: '{}' is not a spell id, skipped", std::string(token));
                continue;
            }

            if (k.DealtOffHandBonusSpellCount >= MAX_OFF_HAND_BONUS_SPELLS)
            {
                TC_LOG_ERROR("server.loading", "Eternity.Rules.Rage.Dealt.OffHandBonusSpells: more than {} spells, the rest are skipped", MAX_OFF_HAND_BONUS_SPELLS);
                break;
            }

            k.DealtOffHandBonusSpells[k.DealtOffHandBonusSpellCount++] = *spellId;
        }
    }

    // Caller holds sLock.
    void Read()
    {
        Constants k;
        k.Enabled = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Enable", false, true);
        if (k.Enabled)
        {
            k.DealtPerSecond                = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.PerSecond", 3.46f, true);
            k.DealtTwoHandFactor            = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.TwoHandFactor", 1.3f, true);
            k.DealtBearFactor               = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.BearFactor", 1.3f, true);
            k.DealtOffHandFactor            = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.OffHandFactor", 0.5f, true);
            k.DealtCritBonusWarrior         = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.CritBonus.Warrior", 1.0f, true);
            k.DealtCritBonusBear            = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Dealt.CritBonus.Bear", 1.0f, true);
            k.DealtCritBonusWithHandFactor  = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Dealt.CritBonusWithHandFactor", true, true);
            k.DealtUseHastedSpeed           = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Dealt.UseHastedSpeed", false, true);

            k.TakenFactor                   = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.Factor", 2.5f, true);
            k.TakenSpellFactor              = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.SpellFactor", 2.0f, true);
            k.TakenSpecialFactor            = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.SpecialFactor", 2.0f, true);
            k.TakenManaEnergyAttackerFactor = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.ManaEnergyAttackerFactor", 0.5f, true);
            k.TakenUseAttackerLevel         = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Taken.UseAttackerLevel", true, true);
            k.TakenCountBlocked             = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Taken.CountBlocked", true, true);
            k.TakenBerserkerRageFactor      = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.BerserkerRageFactor", 2.0f, true);

            // The two lists are parsed again only when their text changed, so a complaint about a bad
            // entry is logged once and not every few seconds.
            std::string armorShare = sConfigMgr->GetStringDefault("Eternity.Rules.Rage.Taken.ArmorShare", DEFAULT_ARMOR_SHARE, true);
            if (sConstants.Enabled && armorShare == sArmorShareText)
            {
                k.TakenArmorShare = sConstants.TakenArmorShare;
                k.TakenArmorSharePoints = sConstants.TakenArmorSharePoints;
            }
            else
            {
                ParseArmorShare(armorShare, k);
                sArmorShareText = std::move(armorShare);
            }

            std::string offHandSpells = sConfigMgr->GetStringDefault("Eternity.Rules.Rage.Dealt.OffHandBonusSpells", DEFAULT_OFF_HAND_BONUS_SPELLS, true);
            if (sConstants.Enabled && offHandSpells == sOffHandBonusSpellsText)
            {
                k.DealtOffHandBonusSpells = sConstants.DealtOffHandBonusSpells;
                k.DealtOffHandBonusSpellCount = sConstants.DealtOffHandBonusSpellCount;
            }
            else
            {
                ParseOffHandBonusSpells(offHandSpells, k);
                sOffHandBonusSpellsText = std::move(offHandSpells);
            }

            if (!sConstants.Enabled)
                TC_LOG_INFO("server.loading", "Eternity rules: WoW: Forever rage generation is ON (Eternity.Rules.Rage.Enable)");
        }
        else if (sConstants.Enabled)
            TC_LOG_INFO("server.loading", "Eternity rules: WoW: Forever rage generation is OFF (Eternity.Rules.Rage.Enable)");

        sConstants = k;
        sEnabled.store(k.Enabled, std::memory_order_relaxed);
    }

    void Refresh()
    {
        time_t const now = GameTime::GetGameTime();
        if (now < sNextRead.load(std::memory_order_relaxed))
            return;

        std::lock_guard<std::mutex> guard(sLock);
        if (now < sNextRead.load(std::memory_order_relaxed))
            return;

        Read();
        sNextRead.store(now + RELOAD_SECONDS, std::memory_order_relaxed);
    }

    bool IsBear(Unit const* unit)
    {
        ShapeshiftForm const form = unit->GetShapeshiftForm();
        return form == FORM_BEAR || form == FORM_DIREBEAR;
    }

    bool HoldsTwoHander(Unit const* unit)
    {
        Player const* player = unit->ToPlayer();
        if (!player)
            return false;

        // useable: a broken weapon swings as fists, and fists are a one-hander
        Item const* weapon = player->GetWeaponForAttack(BASE_ATTACK, true);
        return weapon && weapon->GetTemplate()->InventoryType == INVTYPE_2HWEAPON;
    }

    // Dual Wield Specialization: the second effect of each rank is a dummy holding the percent.
    float OffHandBonusPct(Constants const& k, Unit const* attacker)
    {
        float pct = 0.0f;
        for (uint8 i = 0; i < k.DealtOffHandBonusSpellCount; ++i)
            if (AuraEffect const* bonus = attacker->GetAuraEffect(k.DealtOffHandBonusSpells[i], EFFECT_1))
                pct += float(bonus->GetAmount());

        return pct;
    }

    TakenKind KindOf(DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated)
    {
        if (damageType == DOT || !(schoolMask & SPELL_SCHOOL_MASK_NORMAL))
            return TAKEN_SPELL;

        // a weapon swing has no spell; DIRECT_DAMAGE with a spell is damage redirected to another unit
        if (damageType == DIRECT_DAMAGE && !spellProto && mitigated)
            return TAKEN_SWING;

        return TAKEN_SPECIAL;
    }

    // Did the core reduce this damage by the victim's armor before it reached Unit::DealDamage?
    // The same tests the paths that deal mitigated damage make (Unit::CalculateMeleeDamage,
    // AuraEffect::HandlePeriodicDamageAurasTick / ...HealthLeechAuraTick).
    bool WasReducedByArmor(DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated)
    {
        if (!mitigated)                         // raw damage from a script or the environment: no armor was applied
            return false;

        switch (damageType)
        {
            case DIRECT_DAMAGE:
                return !spellProto && Unit::IsDamageReducedByArmor(schoolMask);
            case DOT:
                return spellProto && Unit::IsDamageReducedByArmor(schoolMask, spellProto);
            default:
                return false;
        }
    }

    bool UsesManaOrEnergy(Unit const* attacker)
    {
        if (!attacker)
            return false;

        Powers const power = attacker->GetPowerType();
        return power == POWER_MANA || power == POWER_ENERGY;
    }

    // The modifiers the core's Unit::RewardRage applies to both kinds of rage, then the award itself.
    void Award(Unit* unit, float addRage)
    {
        // Violet Hold "Boon of Wrath"
        if (int32 boonPct = VioletHoldBoons::GetRageGenerationPct(unit))
            AddPct(addRage, boonPct);

        addRage *= sWorld->getRate(RATE_POWER_RAGE_INCOME);

        if (addRage > 0.0f)
            unit->ModifyPower(POWER_RAGE, int32(addRage * 10));
    }

    void RewardTaken(Unit* victim, Unit const* attacker, float damage, TakenKind kind, bool undoArmor, WeaponAttackType attackType, SpellInfo const* spellProto)
    {
        Constants const k = GetConstants();

        // A swing and a periodic tick are read before armor; a special attack as it landed (KindOf, the header's table).
        if (undoArmor && kind != TAKEN_SPECIAL)
        {
            // Undo the victim's real armor: what share of a hit does it let through against this attacker?
            // The share does not depend on the size of the hit, so a large probe gives it exactly enough.
            // (A periodic effect can outlive its caster: with no attacker the core needs a level, the victim's stands in.)
            static uint32 const PROBE = 100000;
            uint8 const attackerLevel = attacker ? 0 : victim->GetLevel();
            float const kept = float(Unit::CalcArmorReducedDamage(attacker, victim, PROBE, spellProto, attackType, attackerLevel)) / float(PROBE);
            if (kept > 0.01f)
                damage /= kept;
        }

        uint8 const level = (k.TakenUseAttackerLevel && attacker) ? attacker->GetLevelForTarget(victim) : victim->GetLevel();
        float addRage = DamageTakenRage(k, kind, damage, level, UsesManaOrEnergy(attacker));

        if (victim->HasAura(SPELL_BERSERKER_RAGE))
            addRage *= k.TakenBerserkerRageFactor;

        Award(victim, addRage);
    }
}

Constants GetConstants()
{
    Refresh();
    std::lock_guard<std::mutex> guard(sLock);
    return sConstants;
}

bool AppliesTo(Unit const* unit)
{
    Refresh();
    if (!sEnabled.load(std::memory_order_relaxed))
        return false;

    return unit && unit->GetTypeId() == TYPEID_PLAYER && unit->GetPowerType() == POWER_RAGE;
}

float SwingRage(Constants const& k, bool bear, bool twoHand, bool offHand, bool crit, uint32 weaponSpeedMs, float offHandBonusPct /*= 0.0f*/)
{
    float base = k.DealtPerSecond * float(weaponSpeedMs) / float(IN_MILLISECONDS);
    if (offHand)
        base *= k.DealtOffHandFactor * (1.0f + offHandBonusPct / 100.0f);

    float handFactor = 1.0f;
    if (bear)
        handFactor = k.DealtBearFactor;
    else if (twoHand && !offHand)
        handFactor = k.DealtTwoHandFactor;

    float rage = base * handFactor;
    if (crit)
    {
        float bonus = base * (bear ? k.DealtCritBonusBear : k.DealtCritBonusWarrior);
        if (k.DealtCritBonusWithHandFactor)
            bonus *= handFactor;

        rage += bonus;
    }

    return rage;
}

float ArmorSharePct(Constants const& k, uint8 level)
{
    if (!k.TakenArmorSharePoints)
        return 0.0f;

    ArmorSharePoint const* points = k.TakenArmorShare.data();
    uint8 const count = k.TakenArmorSharePoints;

    if (level <= points[0].Level)
        return points[0].Pct;

    for (uint8 i = 1; i < count; ++i)
    {
        if (level > points[i].Level)
            continue;

        ArmorSharePoint const& low = points[i - 1];
        ArmorSharePoint const& high = points[i];
        if (high.Level == low.Level)
            return high.Pct;

        return low.Pct + (high.Pct - low.Pct) * float(level - low.Level) / float(high.Level - low.Level);
    }

    return points[count - 1].Pct;
}

// The core's own rage conversion value (Unit::RewardRage): 230.6 at level 60.
float LevelConstant(uint8 level)
{
    float c = ((0.0091107836f * level * level) + 3.225598133f * level) + 4.2652911f;
    if (level > 70)
        c += 13.27f * (level - 70);

    return c;
}

float DamageTakenRage(Constants const& k, TakenKind kind, float damage, uint8 level, bool manaOrEnergyAttacker /*= false*/)
{
    float rage = k.TakenFactor * (1.0f - ArmorSharePct(k, level) / 100.0f) * damage / LevelConstant(level);

    switch (kind)
    {
        case TAKEN_SPELL:
            rage *= k.TakenSpellFactor;
            break;
        case TAKEN_SPECIAL:
            rage *= k.TakenSpecialFactor;
            break;
        default:
            break;
    }

    if (manaOrEnergyAttacker)
        rage *= k.TakenManaEnergyAttackerFactor;

    return rage;
}

void RewardSwing(Unit* attacker, WeaponAttackType attackType, bool crit)
{
    if (attackType != BASE_ATTACK && attackType != OFF_ATTACK)
        return;

    Constants const k = GetConstants();

    // Unit::GetAttackTime is the weapon's own speed (2.5 in Bear Form); the unit field is the swing time with haste.
    uint32 const speedMs = k.DealtUseHastedSpeed
        ? uint32(attacker->GetFloatValue(UNIT_FIELD_BASEATTACKTIME + AsUnderlyingType(attackType)))
        : attacker->GetAttackTime(attackType);

    bool const bear = IsBear(attacker);
    bool const offHand = attackType == OFF_ATTACK;
    float addRage = SwingRage(k, bear, !bear && HoldsTwoHander(attacker), offHand, crit, speedMs,
        offHand ? OffHandBonusPct(k, attacker) : 0.0f);

    // talents and effects that give more rage on attack
    AddPct(addRage, attacker->GetTotalAuraModifier(SPELL_AURA_MOD_RAGE_FROM_DAMAGE_DEALT));

    Award(attacker, addRage);
}

void RewardDamageTaken(Unit* victim, Unit const* attacker, uint32 damage, WeaponAttackType attackType,
    DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated)
{
    if (!damage)
        return;

    RewardTaken(victim, attacker, float(damage), KindOf(damageType, schoolMask, spellProto, mitigated),
        WasReducedByArmor(damageType, schoolMask, spellProto, mitigated), attackType, spellProto);
}

void RewardBlockedDamage(Unit* victim, Unit const* attacker, uint32 blocked, WeaponAttackType attackType, SpellSchoolMask schoolMask)
{
    if (!blocked || !GetConstants().TakenCountBlocked)
        return;

    // The block came off the damage after armor, so the blocked part had the armor applied to it as well.
    RewardTaken(victim, attacker, float(blocked), KindOf(DIRECT_DAMAGE, schoolMask, nullptr, true),
        WasReducedByArmor(DIRECT_DAMAGE, schoolMask, nullptr, true), attackType, nullptr);
}
}
}
