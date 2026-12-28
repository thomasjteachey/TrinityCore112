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

#include "EternityStatRules.h"
#include "Configuration/Config.h"
#include "CreatureData.h"
#include "DBCStores.h"
#include "Log.h"
#include "Player.h"
#include "Realm.h"
#include "SharedDefines.h"
#include "SpellAuraDefines.h"
#include "TemporarySummon.h"
#include "Unit.h"
#include "World.h"
#include <algorithm>
#include <string>

namespace
{
    // One class's Spirit-only mana regeneration: mana per 2 second tick while
    // not casting = tickBase + Spirit * tickPerSpirit.
    struct SpiritRegen
    {
        bool  used = false;
        float tickBase = 0.0f;
        float tickPerSpirit = 0.0f;
    };

    // Only the Eternity build opts into Forever class stats by default.
    struct StatRules
    {
        bool  foreverClassStats = false;
        float healthPerStamina = 10.0f;
        bool  meleeCritFromTable = false;
        bool  spellCritFromTable = false;
        bool  spiritManaRegen = false;
        SpiritRegen manaRegen[MAX_CLASSES];
        bool  flatArmorConstant = false;
        float rageDecayPerSecond = 1.0f;
        bool  smoothEnergy = false;
        float petFocusPerSecond = 6.0f;
        float warlockPetHealthPerOwnerStamina = 0.0f;
        bool  hunterPetCrit = false;
        bool  hunterPetExpertise = false;
        float resistCapPointsPerLevel = 0.0f;

        StatRules()
        {
            // quiet: a conf without these keys (Centurion's) must not log "missing name"
            // Same realm build discriminator as the Mados client. The default
            // also covers the original Eternity config before this key existed.
            char const* const classStatsKey = "Eternity.Rules.ForeverClassStats";
            foreverClassStats = realm.Build == 12343 && sConfigMgr->GetBoolDefault(classStatsKey, true, true);
            healthPerStamina   = NonNegative("Eternity.Rules.HealthPerStamina", 10.0f);
            meleeCritFromTable = sConfigMgr->GetBoolDefault("Eternity.Rules.Crit.AgilityFromGameTable", false, true);
            spellCritFromTable = sConfigMgr->GetBoolDefault("Eternity.Rules.Crit.IntellectFromGameTable", false, true);

            spiritManaRegen = sConfigMgr->GetBoolDefault("Eternity.Rules.ManaRegen.SpiritOnly", false, true);
            if (spiritManaRegen)
            {
                // Mana per two seconds from ForeverCore's OCTRegenMPPerSpirit.
                LoadSpiritRegen(CLASS_PALADIN, "Paladin", 15.0f, 0.20f);
                LoadSpiritRegen(CLASS_HUNTER,  "Hunter",  15.0f, 0.20f);
                LoadSpiritRegen(CLASS_PRIEST,  "Priest",  12.5f, 0.25f);
                LoadSpiritRegen(CLASS_SHAMAN,  "Shaman",  foreverClassStats ? 17.0f : 15.0f, 0.20f);
                LoadSpiritRegen(CLASS_MAGE,    "Mage",    12.5f, 0.25f);
                LoadSpiritRegen(CLASS_WARLOCK, "Warlock", foreverClassStats ? 15.0f : 8.0f, 0.20f);
                LoadSpiritRegen(CLASS_DRUID,   "Druid",   15.0f, 0.20f);

                // The old distributed config explicitly pinned both estimates.
                // Migrate only that pair. A versioned config honors any overrides.
                if (foreverClassStats && sConfigMgr->GetStringDefault(classStatsKey, "", true).empty() &&
                    manaRegen[CLASS_SHAMAN].tickBase == 15.0f && manaRegen[CLASS_WARLOCK].tickBase == 8.0f)
                {
                    manaRegen[CLASS_SHAMAN].tickBase = 17.0f;
                    manaRegen[CLASS_WARLOCK].tickBase = 15.0f;
                    TC_LOG_INFO("server.loading", "Using Forever mana tick bases for the legacy Eternity config (Shaman 17, Warlock 15).");
                }
            }

            flatArmorConstant  = sConfigMgr->GetBoolDefault("Eternity.Rules.Armor.NoHighLevelTerm", false, true);
            rageDecayPerSecond = NonNegative("Eternity.Rules.RageDecayPerSecond", 1.0f);
            smoothEnergy       = sConfigMgr->GetBoolDefault("Eternity.Rules.SmoothEnergy", false, true);
            petFocusPerSecond  = NonNegative("Eternity.Rules.PetFocusPerSecond", 6.0f);
            warlockPetHealthPerOwnerStamina = NonNegative("Eternity.Rules.WarlockPet.HealthPerOwnerStamina", 0.0f);
            hunterPetCrit      = sConfigMgr->GetBoolDefault("Eternity.Rules.HunterPet.InheritOwnerCrit", false, true);
            hunterPetExpertise = sConfigMgr->GetBoolDefault("Eternity.Rules.HunterPet.InheritOwnerExpertise", false, true);
            resistCapPointsPerLevel = NonNegative("Eternity.Rules.Resistance.CapPointsPerAttackerLevel", 0.0f);

            // Keep Centurion's log quiet when no Eternity rules are enabled.
            if (foreverClassStats || healthPerStamina != 10.0f || meleeCritFromTable || spellCritFromTable || spiritManaRegen || flatArmorConstant ||
                rageDecayPerSecond != 1.0f || smoothEnergy || petFocusPerSecond != 6.0f || warlockPetHealthPerOwnerStamina != 0.0f ||
                hunterPetCrit || hunterPetExpertise || resistCapPointsPerLevel != 0.0f)
            {
                TC_LOG_INFO("server.loading", "Eternity stat rules: health per Stamina {}, crit from game tables (Agility {}, Intellect {}), "
                    "Forever class stats {}, Spirit-only mana regeneration {}, flat armor constant {}, rage decay {}/s, smooth energy {}, pet focus {}/s, "
                    "warlock pet health per owner Stamina {}, hunter pet inherits crit {} and Expertise {}, "
                    "resistance for the 75% cap per attacker level {} (0 = fixed scale)",
                    healthPerStamina, meleeCritFromTable, spellCritFromTable, foreverClassStats, spiritManaRegen, flatArmorConstant,
                    rageDecayPerSecond, smoothEnergy, petFocusPerSecond, warlockPetHealthPerOwnerStamina, hunterPetCrit, hunterPetExpertise,
                    resistCapPointsPerLevel);
            }
        }

        static float NonNegative(char const* key, float def)
        {
            float const value = sConfigMgr->GetFloatDefault(key, def, true);
            if (value < 0.0f)
            {
                TC_LOG_ERROR("server.loading", "{} ({}) must not be negative. Using {} instead.", key, value, def);
                return def;
            }
            return value;
        }

        void LoadSpiritRegen(uint8 playerClass, char const* name, float tickBase, float tickPerSpirit)
        {
            std::string const prefix = std::string("Eternity.Rules.ManaRegen.") + name;
            SpiritRegen& regen = manaRegen[playerClass];
            regen.used = true;
            regen.tickBase = NonNegative((prefix + ".TickBase").c_str(), tickBase);
            regen.tickPerSpirit = NonNegative((prefix + ".TickPerSpirit").c_str(), tickPerSpirit);
        }
    };

    // Built on first use: by then the conf is loaded (the first callers are
    // players and pets updating their stats). Thread-safe by the language.
    StatRules const& Rules()
    {
        static StatRules const rules;
        return rules;
    }

    // Row of a per class and level game table (gtChanceTo*Crit.dbc): 100 levels per class.
    uint32 GameTableRow(uint8 playerClass, uint8 level)
    {
        level = std::clamp<uint8>(level, 1, GT_MAX_LEVEL);
        return uint32(playerClass - 1) * GT_MAX_LEVEL + level - 1;
    }

    Player const* HunterPetOwner(Unit const* unit)
    {
        if (!unit || !unit->IsHunterPet())
            return nullptr;

        Unit const* owner = unit->GetOwner();
        return owner ? owner->ToPlayer() : nullptr;
    }
}

bool EternityRules::UsesForeverClassStats()
{
    return Rules().foreverClassStats;
}

float EternityRules::HealthPerStamina()
{
    return Rules().healthPerStamina;
}

bool EternityRules::MeleeCritPerAgility(uint8 playerClass, uint8 level, float& pctPerPoint)
{
    if (!Rules().meleeCritFromTable || !playerClass || playerClass >= MAX_CLASSES)
        return false;

    GtChanceToMeleeCritEntry const* entry = sGtChanceToMeleeCritStore.LookupEntry(GameTableRow(playerClass, level));
    if (!entry)
        return false;

    // The table holds the chance as a fraction per point (0.0005 = 1% per 20 Agility).
    pctPerPoint = entry->Data * 100.0f;
    return true;
}

bool EternityRules::SpellCritPerIntellect(uint8 playerClass, uint8 level, float& pctPerPoint)
{
    if (!Rules().spellCritFromTable || !playerClass || playerClass >= MAX_CLASSES)
        return false;

    GtChanceToSpellCritEntry const* entry = sGtChanceToSpellCritStore.LookupEntry(GameTableRow(playerClass, level));
    if (!entry)
        return false;

    pctPerPoint = entry->Data * 100.0f;
    return true;
}

bool EternityRules::SpiritManaRegenPerSecond(Player const* player, float& manaPerSecond)
{
    StatRules const& rules = Rules();
    if (!rules.spiritManaRegen || !player)
        return false;

    uint8 const playerClass = player->GetClass();
    if (playerClass >= MAX_CLASSES || !rules.manaRegen[playerClass].used)
        return false;

    SpiritRegen const& regen = rules.manaRegen[playerClass];
    // The pair is per 2 second tick; the unit field the caller fills is per second.
    manaPerSecond = (regen.tickBase + player->GetStat(STAT_SPIRIT) * regen.tickPerSpirit) / 2.0f;
    return true;
}

bool EternityRules::FlatArmorConstant()
{
    return Rules().flatArmorConstant;
}

float EternityRules::RageDecayPerTick()
{
    // Player::RegenerateAll ticks rage every 2 seconds; 10 power units are 1 rage.
    return Rules().rageDecayPerSecond * 20.0f;
}

bool EternityRules::SmoothEnergy()
{
    return Rules().smoothEnergy;
}

void EternityRules::SyncEnergyPrediction(Player* player)
{
    if (!Rules().smoothEnergy || !player || !player->GetMaxPower(POWER_ENERGY))
        return;

    // What Player::Regenerate grants a second: 10 * Rate.Energy, the percent
    // auras on that, then the flat auras (amount per 5 seconds).
    float perSecond = 0.0f;
    if (!player->HasAuraTypeWithValue(SPELL_AURA_PREVENT_REGENERATE_POWER, POWER_ENERGY))
        perSecond = 10.0f * sWorld->getRate(RATE_POWER_ENERGY) * player->GetTotalAuraMultiplierByMiscValue(SPELL_AURA_MOD_POWER_REGEN_PERCENT, POWER_ENERGY)
            + float(player->GetTotalAuraModifierByMiscValue(SPELL_AURA_MOD_POWER_REGEN, POWER_ENERGY)) / 5.0f;

    // The client predicts energy as its own 10 a second plus these fields (the
    // first out of combat, the second in combat). SetFloatValue sends a value
    // only when it changes.
    float const modifier = perSecond - 10.0f;
    player->SetFloatValue(UNIT_FIELD_POWER_REGEN_FLAT_MODIFIER + uint16(POWER_ENERGY), modifier);
    player->SetFloatValue(UNIT_FIELD_POWER_REGEN_INTERRUPTED_FLAT_MODIFIER + uint16(POWER_ENERGY), modifier);
}

float EternityRules::PetFocusPerTick()
{
    return Rules().petFocusPerSecond * (float(PET_FOCUS_REGEN_INTERVAL) / float(IN_MILLISECONDS));
}

float EternityRules::WarlockPetHealthFromOwnerStamina(Guardian const* pet)
{
    float const perPoint = Rules().warlockPetHealthPerOwnerStamina;
    if (perPoint <= 0.0f || !pet || !pet->IsPet())
        return 0.0f;

    Unit const* owner = pet->GetOwner();
    if (!owner || owner->GetTypeId() != TYPEID_PLAYER || owner->GetClass() != CLASS_WARLOCK)
        return 0.0f;

    return owner->GetStat(STAT_STAMINA) * perPoint;
}

bool EternityRules::HunterPetInheritedCrit(Unit const* unit, float& chance)
{
    if (!Rules().hunterPetCrit)
        return false;

    Player const* owner = HunterPetOwner(unit);
    if (!owner)
        return false;

    chance = std::max(owner->GetFloatValue(PLAYER_CRIT_PERCENTAGE), owner->GetFloatValue(PLAYER_RANGED_CRIT_PERCENTAGE));
    return true;
}

float EternityRules::HunterPetExpertiseReduction(Unit const* unit)
{
    if (!Rules().hunterPetExpertise)
        return 0.0f;

    Player const* owner = HunterPetOwner(unit);
    return owner ? owner->GetExpertiseDodgeOrParryReduction(BASE_ATTACK) : 0.0f;
}

float EternityRules::ResistScale(float fixedScale, Unit const* caster)
{
    float const capPointsPerLevel = Rules().resistCapPointsPerLevel;
    if (capPointsPerLevel <= 0.0f || !caster)
        return fixedScale;

    // resistance / scale reaches the 0.75 cap at capPointsPerLevel * level points.
    return std::max(capPointsPerLevel * float(caster->GetLevel()), 1.0f) / 0.75f;
}
