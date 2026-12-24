/*
 * Eternity realm rules: rage from dealing and taking damage as in WoW: Forever.
 *
 * Eternity (realm 9) and Centurion run the same worldserver binary. Everything
 * here is OFF unless the realm's own worldserver.conf sets
 *     Eternity.Rules.Rage.Enable = 1
 * With the key absent (Centurion) AppliesTo() is false for every unit and the
 * core's own Unit::RewardRage and its call sites run exactly as before.
 *
 * The rule (sources for every number: centurion/eternity/server/eternity_rules_rage.conf):
 *
 *   auto attack that reaches its target, once per swing
 *     rage = PerSecond * weapon speed in seconds
 *            * OffHandFactor (* talent bonus) in the off hand
 *            * TwoHandFactor with a two-hander, BearFactor in Bear Form
 *            * (1 + CritBonus) on a critical strike
 *     Weapon damage, attack power and level play no part. Speed is the weapon's
 *     own (2.5 in Bear Form), so haste means more rage per second.
 *
 *   damage taken
 *     rage = Factor * (1 - armor share) * damage / c(level) * multiplier
 *     c(level) is the core's own constant (230.6 at 60) and the armor share a
 *     table (about 22% to 40%), both at the ATTACKER's level. The victim's
 *     level, health, Stamina and real armor play no part.
 *       melee swing:              damage before armor and block, multiplier 1
 *                                 (a swing blocked in full gives none)
 *       other school, every tick: damage before armor, multiplier SpellFactor
 *       other physical hits:      damage as it landed, multiplier SpecialFactor
 *     Absorbed damage counts. An attacker whose power is mana or energy gives
 *     ManaEnergyAttackerFactor of it.
 *
 * Covered: players whose power is rage (warriors, druids in Bear and Dire Bear
 * Form). Creatures and pets keep the core's formula.
 *
 * Every constant is a conf key (Eternity.Rules.Rage.*), read on first use and
 * read again at most every few seconds, so ".reload config" on Eternity picks
 * up a changed number without a restart.
 */

#ifndef ETERNITY_RAGE_RULES_H
#define ETERNITY_RAGE_RULES_H

#include "Define.h"
#include "SharedDefines.h"
#include <array>

class SpellInfo;
class Unit;
enum DamageEffectType : uint8;

namespace EternityRules
{
namespace Rage
{
    // One point of the armor share line: at this level, this percent.
    struct ArmorSharePoint
    {
        uint8 Level = 0;
        float Pct   = 0.0f;
    };

    static constexpr std::size_t MAX_ARMOR_SHARE_POINTS = 12;
    static constexpr std::size_t MAX_OFF_HAND_BONUS_SPELLS = 8;

    // How a hit taken is read.
    enum TakenKind : uint8
    {
        TAKEN_SWING     = 0,    // a physical melee auto attack
        TAKEN_SPELL     = 1,    // damage of another school, and every periodic tick
        TAKEN_SPECIAL   = 2     // every other physical hit (special attacks, ranged shots)
    };

    struct Constants
    {
        bool  Enabled                   = false;

        float DealtPerSecond            = 0.0f;
        float DealtTwoHandFactor        = 1.0f;
        float DealtBearFactor           = 1.0f;
        float DealtOffHandFactor        = 1.0f;
        float DealtCritBonusWarrior     = 0.0f;     // 1 = 100% more
        float DealtCritBonusBear        = 0.0f;
        bool  DealtCritBonusWithHandFactor = true;  // false: the bonus is a share of the rage before TwoHandFactor / BearFactor
        bool  DealtUseHastedSpeed       = false;    // true: the swing time with haste in place of the weapon's own speed
        // Auras whose second effect (a dummy) is a percent of extra off-hand rage: Dual Wield Specialization.
        std::array<uint32, MAX_OFF_HAND_BONUS_SPELLS> DealtOffHandBonusSpells = { };
        uint8 DealtOffHandBonusSpellCount = 0;

        float TakenFactor               = 0.0f;
        float TakenSpellFactor          = 1.0f;
        float TakenSpecialFactor        = 1.0f;
        float TakenManaEnergyAttackerFactor = 1.0f;
        bool  TakenUseAttackerLevel     = true;     // false: the victim's level
        bool  TakenCountBlocked         = true;
        float TakenBerserkerRageFactor  = 1.0f;     // Berserker Rage (18499)
        // Share of the damage counted as stopped by armor, whatever the real armor is. Points in rising
        // level order: the first point's percent below it, the last point's above it, a straight line between.
        std::array<ArmorSharePoint, MAX_ARMOR_SHARE_POINTS> TakenArmorShare = { };
        uint8 TakenArmorSharePoints     = 0;
    };

    // The realm's numbers as last read from worldserver.conf.
    TC_GAME_API Constants GetConstants();

    // True when the rule is switched on for this realm and covers this unit. False for every unit on Centurion.
    TC_GAME_API bool AppliesTo(Unit const* unit);

    // The bare formulas: no unit, no auras, no rates. Rage in points (100 = a full bar).
    TC_GAME_API float SwingRage(Constants const& k, bool bear, bool twoHand, bool offHand, bool crit, uint32 weaponSpeedMs, float offHandBonusPct = 0.0f);
    TC_GAME_API float ArmorSharePct(Constants const& k, uint8 level);
    TC_GAME_API float LevelConstant(uint8 level);
    // damage: as the kind reads it (see the table at the top). level: the attacker's.
    TC_GAME_API float DamageTakenRage(Constants const& k, TakenKind kind, float damage, uint8 level, bool manaOrEnergyAttacker = false);

    // One auto attack that reached its target (Unit::DealMeleeDamage, once per swing).
    TC_GAME_API void RewardSwing(Unit* attacker, WeaponAttackType attackType, bool crit);

    // Damage taken (Unit::DealDamage). damage is what the core passes to Unit::RewardRage today: the damage
    // after armor with the absorbed part added back. mitigated: the damage came through the core's own
    // mitigation (the caller passed a CleanDamage), so physical damage had the victim's armor applied.
    TC_GAME_API void RewardDamageTaken(Unit* victim, Unit const* attacker, uint32 damage, WeaponAttackType attackType,
        DamageEffectType damageType, SpellSchoolMask schoolMask, SpellInfo const* spellProto, bool mitigated);

    // The blocked part of a melee swing that was blocked in part: it never reaches Unit::DealDamage
    // (Unit::DealMeleeDamage). Rage is linear in damage, so the two parts add up to the whole hit.
    TC_GAME_API void RewardBlockedDamage(Unit* victim, Unit const* attacker, uint32 blocked, WeaponAttackType attackType,
        SpellSchoolMask schoolMask);
}
}

#endif // ETERNITY_RAGE_RULES_H
