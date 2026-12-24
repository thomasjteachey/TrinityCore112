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

    // The defaults are the measured values (eternity_rules_rage.conf names the source of each), so
    // "Eternity.Rules.Rage.Enable = 1" alone gives the measured rule. Every read is quiet: a key
    // that is not in the file is the normal case on Centurion and must not write to its log.
    char const* const DEFAULT_ARMOR_SHARE = "42:20.3 44:29.9 46:35.6 50:37.9";

    std::mutex sLock;
    Constants sConstants;                       // guarded by sLock
    std::string sArmorShareText;                // guarded by sLock; the text sConstants.TakenArmorShare was parsed from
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
            k.DealtCritBonusWithHandFactor  = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Dealt.CritBonusWithHandFactor", false, true);
            k.DealtUseHastedSpeed           = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Dealt.UseHastedSpeed", false, true);

            k.TakenFactor                   = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.Factor", 2.5f, true);
            k.TakenUseAttackerLevel         = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Taken.UseAttackerLevel", true, true);
            k.TakenCountBlocked             = sConfigMgr->GetBoolDefault("Eternity.Rules.Rage.Taken.CountBlocked", true, true);
            k.TakenBerserkerRageFactor      = sConfigMgr->GetFloatDefault("Eternity.Rules.Rage.Taken.BerserkerRageFactor", 2.0f, true);

            std::string armorShare = sConfigMgr->GetStringDefault("Eternity.Rules.Rage.Taken.ArmorShare", DEFAULT_ARMOR_SHARE, true);
            if (armorShare == sArmorShareText)
            {
                // unchanged: keep the parsed points (and do not repeat a complaint about a bad pair every few seconds)
                k.TakenArmorShare = sConstants.TakenArmorShare;
                k.TakenArmorSharePoints = sConstants.TakenArmorSharePoints;
            }
            else
            {
                ParseArmorShare(armorShare, k);
                sArmorShareText = std::move(armorShare);
            }

            if (!sConstants.Enabled)
                TC_LOG_INFO("server.loading", "Eternity rules: WoW: Forever rage generation is ON (Eternity.Rules.Rage.Enable)");
        }
        else
        {
            sArmorShareText.clear();
            if (sConstants.Enabled)
                TC_LOG_INFO("server.loading", "Eternity rules: WoW: Forever rage generation is OFF (Eternity.Rules.Rage.Enable)");
        }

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

    // Did the core reduce this damage by the victim's armor before it reached Unit::DealDamage?
    // The same tests the three paths that deal mitigated damage make (Unit::CalculateMeleeDamage,
    // Unit::CalculateSpellDamageTaken, AuraEffect::HandlePeriodicDamageAurasTick / ...HealthLeechAuraTick).
    bool WasReducedByArmor(DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated)
    {
        if (!mitigated)                         // raw damage from a script or the environment: no armor was applied
            return false;

        switch (damageType)
        {
            case DIRECT_DAMAGE:
                // a weapon swing has no spell; with a spell this is damage redirected to another unit, dealt as it is
                return !spellProto && Unit::IsDamageReducedByArmor(schoolMask);
            case SPELL_DIRECT_DAMAGE:
                return spellProto && !spellProto->HasAttribute(SPELL_ATTR4_FIXED_DAMAGE) && Unit::IsDamageReducedByArmor(schoolMask, spellProto);
            case DOT:
                return spellProto && Unit::IsDamageReducedByArmor(schoolMask, spellProto);
            default:
                return false;
        }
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

    void RewardTaken(Unit* victim, Unit const* attacker, float damage, bool reducedByArmor, WeaponAttackType attackType, SpellInfo const* spellProto)
    {
        Constants const k = GetConstants();

        if (reducedByArmor)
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
        float addRage = DamageTakenRage(k, damage, reducedByArmor, level);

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

float SwingRage(Constants const& k, bool bear, bool twoHand, bool offHand, bool crit, uint32 weaponSpeedMs)
{
    float base = k.DealtPerSecond * float(weaponSpeedMs) / float(IN_MILLISECONDS);
    if (offHand)
        base *= k.DealtOffHandFactor;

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

float DamageTakenRage(Constants const& k, float damageBeforeArmor, bool reducedByArmor, uint8 level)
{
    float damage = damageBeforeArmor;
    if (reducedByArmor)
        damage *= 1.0f - ArmorSharePct(k, level) / 100.0f;

    return k.TakenFactor * damage / LevelConstant(level);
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
    float addRage = SwingRage(k, bear, !bear && HoldsTwoHander(attacker), attackType == OFF_ATTACK, crit, speedMs);

    // talents and effects that give more rage on attack
    AddPct(addRage, attacker->GetTotalAuraModifier(SPELL_AURA_MOD_RAGE_FROM_DAMAGE_DEALT));

    Award(attacker, addRage);
}

void RewardDamageTaken(Unit* victim, Unit const* attacker, uint32 damage, WeaponAttackType attackType,
    DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated)
{
    if (!damage)
        return;

    RewardTaken(victim, attacker, float(damage), WasReducedByArmor(damageType, schoolMask, spellProto, mitigated), attackType, spellProto);
}

void RewardBlockedDamage(Unit* victim, Unit const* attacker, uint32 blocked, WeaponAttackType attackType,
    SpellSchoolMask schoolMask, SpellInfo const* spellProto)
{
    if (!blocked || !GetConstants().TakenCountBlocked)
        return;

    // The block came off the damage after armor, so the blocked part had the armor applied to it as well.
    DamageEffectType const damageType = spellProto ? SPELL_DIRECT_DAMAGE : DIRECT_DAMAGE;
    RewardTaken(victim, attacker, float(blocked), WasReducedByArmor(damageType, schoolMask, spellProto, true), attackType, spellProto);
}
}
}
