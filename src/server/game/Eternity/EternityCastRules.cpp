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

#include "EternityCastRules.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Timer.h"
#include "Unit.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace
{
    // ---------------------------------------------------------------------
    // Keys. Read once, on first use; every default is "as the core does today".
    // Read quietly: Centurion's conf does not have these lines and its log
    // must not gain a "missing property" line for each.
    // ---------------------------------------------------------------------
    struct Keys
    {
        bool DispelWithoutTarget;
        int32 VanishIgnoresFaerieFire;      // 0 off, 1 Vanish's own aura, 2 also Stealth while that aura lasts
        bool DiminishingFromTable;
        float LowRankProcPenaltyPct;        // 0 off
        int32 LowRankProcLevelGap;
        bool ClearcastingForever;
        bool StunPetWhileSummoning;

        Keys()
        {
            DispelWithoutTarget     = sConfigMgr->GetBoolDefault("Eternity.Rules.DispelWithoutTarget", false, true);
            VanishIgnoresFaerieFire = std::clamp(sConfigMgr->GetIntDefault("Eternity.Rules.VanishIgnoresFaerieFire", 0, true), 0, 2);
            DiminishingFromTable    = sConfigMgr->GetBoolDefault("Eternity.Rules.DiminishingFromTable", false, true);
            LowRankProcPenaltyPct   = std::clamp(sConfigMgr->GetFloatDefault("Eternity.Rules.LowRankProcPenaltyPct", 0.0f, true), 0.0f, 100.0f);
            LowRankProcLevelGap     = std::max(sConfigMgr->GetIntDefault("Eternity.Rules.LowRankProcLevelGap", 12, true), 0);
            ClearcastingForever     = sConfigMgr->GetBoolDefault("Eternity.Rules.ClearcastingForever", false, true);
            StunPetWhileSummoning   = sConfigMgr->GetBoolDefault("Eternity.Rules.StunPetWhileSummoning", false, true);
        }
    };

    Keys const& GetKeys()
    {
        static Keys const keys;
        return keys;
    }

    // ---------------------------------------------------------------------
    // Spell ids. Eternity's converted data, manifest of 2026-12-24
    // (wow/data/dbc/eternity/manifest.json); stock ids where Forever kept them.
    // ---------------------------------------------------------------------
    template <std::size_t N>
    bool Contains(std::array<uint32, N> const& ids, uint32 id)
    {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    }

    // C2: the stealth aura Vanish (1856, 1857, 26889) puts on the rogue
    constexpr std::array<uint32, 3> VanishStealthAuras = { 11327, 11329, 26888 };
    constexpr uint32 SpellStealthRank1 = 1784;

    // C4: talents whose trigger chance drops for low ranks, every rank
    constexpr std::array<uint32, 13> LowRankPenaltyTalents =
    {
        11213, 12574, 12575, 12576, 12577,  // Arcane Concentration
        11071, 12496, 12497,                // Frostbite
        400647, 1400107,                    // Fingers of Frost
        19228, 1400048, 1400049             // Improved Wing Clip
    };

    // C5: talents that grant Clearcasting, every rank
    constexpr std::array<uint32, 7> ClearcastingTalents =
    {
        11213, 12574, 12575, 12576, 12577,  // Arcane Concentration (mage) -> 12536
        16164,                              // Elemental Focus (shaman)    -> 16246
        16864                               // Omen of Clarity (druid)     -> 16870
    };
    constexpr uint32 SpellMageClearcasting    = 12536;
    constexpr uint32 SpellMissileBarrageProc  = 400589;
    constexpr uint32 SpellArcaneMissilesRank1 = 5143;

    bool IsVanishStealthAura(SpellInfo const* spellInfo)
    {
        return spellInfo && Contains(VanishStealthAuras, spellInfo->Id);
    }

    bool IsRankOf(SpellInfo const* spellInfo, uint32 firstRankId)
    {
        if (!spellInfo)
            return false;
        if (spellInfo->Id == firstRankId)
            return true;
        SpellInfo const* first = spellInfo->GetFirstRankSpell();
        return first && first->Id == firstRankId;
    }

    // Faerie Fire in any shape: the druid's spell (and Faerie Fire (Feral)),
    // or a creature's copy, which has no class family but the same name.
    bool IsFaerieFire(SpellInfo const* spellInfo)
    {
        if (!spellInfo)
            return false;
        if (spellInfo->SpellFamilyName == SPELLFAMILY_HUNTER)   // Flare
            return false;
        if (spellInfo->SpellFamilyName == SPELLFAMILY_DRUID)    // the only druid source of this immunity
            return true;
        char const* name = spellInfo->SpellName[0];
        return name && std::strncmp(name, "Faerie Fire", 11) == 0;
    }

    bool StealthSpellQualifies(int32 mode, Unit const* unit, SpellInfo const* stealthSpell)
    {
        if (mode <= 0 || !stealthSpell || stealthSpell->Dispel != DISPEL_STEALTH)
            return false;

        if (IsVanishStealthAura(stealthSpell))
            return true;

        // mode 2: the rogue's Stealth, for as long as Vanish's own aura is on him
        if (mode >= 2 && unit && IsRankOf(stealthSpell, SpellStealthRank1))
            for (uint32 vanishAura : VanishStealthAuras)
                if (unit->HasAura(vanishAura))
                    return true;

        return false;
    }

    // ---------------------------------------------------------------------
    // C3: diminishing returns from eternity_spell_diminish
    // ---------------------------------------------------------------------
    struct GroupRule
    {
        std::atomic<bool> FromTable{ false };
        std::atomic<uint32> ResetMs{ 15000 };
        std::atomic<float> Multiplier{ 0.5f };
        std::atomic<uint32> ImmuneAt{ uint32(DIMINISHING_LEVEL_IMMUNE) };
    };

    // Written while spell infos load (start-up, spell hot swap), read by map
    // threads afterwards, hence the atomics.
    std::array<GroupRule, DIMINISHING_MAX> GroupRules;
    // Used only between LoadDiminishingTable and the end of the spell info pass.
    std::unordered_map<uint32, DiminishingGroup> SpellGroups;

    // Forever's SpellDiminish row id -> the core's group.
    //  1 Root         -> DIMINISHING_CONTROLLED_ROOT   3 Stun   -> DIMINISHING_CONTROLLED_STUN
    //  4 Charm        -> DIMINISHING_MIND_CONTROL      5 Mez    -> DIMINISHING_DISORIENT
    //  6 Fear         -> DIMINISHING_FEAR              7 Silence-> DIMINISHING_SILENCE
    //  8 Kidney Shot  -> DIMINISHING_KIDNEY            9 Distract -> DIMINISHING_DISTRACT (new)
    // 10 Stun (proc)  -> DIMINISHING_STUN             13 Root (proc) -> DIMINISHING_ROOT
    // 125 Cyclone     -> DIMINISHING_CYCLONE
    // 2 Snare has no spells and no core equal (the core does not diminish
    // snares): a row naming it is reported and skipped.
    bool MapForeverGroup(uint32 foreverGroup, DiminishingGroup& group)
    {
        switch (foreverGroup)
        {
            case 1:   group = DIMINISHING_CONTROLLED_ROOT; return true;
            case 3:   group = DIMINISHING_CONTROLLED_STUN; return true;
            case 4:   group = DIMINISHING_MIND_CONTROL;    return true;
            case 5:   group = DIMINISHING_DISORIENT;       return true;
            case 6:   group = DIMINISHING_FEAR;            return true;
            case 7:   group = DIMINISHING_SILENCE;         return true;
            case 8:   group = DIMINISHING_KIDNEY;          return true;
            case 9:   group = DIMINISHING_DISTRACT;        return true;
            case 10:  group = DIMINISHING_STUN;            return true;
            case 13:  group = DIMINISHING_ROOT;            return true;
            case 125: group = DIMINISHING_CYCLONE;         return true;
            default:  return false;
        }
    }

    // ---------------------------------------------------------------------
    // C4: is this cast a rank the caster has outgrown?
    // ---------------------------------------------------------------------
    // Blizzard's notes give the threshold ("learned more than 12 levels below
    // the caster") but not the size of the penalty. Read here as: the rank's
    // own level is more than the gap below the caster AND a higher rank of the
    // same spell exists at or below the caster's level, so the best rank a
    // character can have is never penalised and triggered helper spells
    // (no level, no ranks) are left alone.
    bool IsOutgrownRank(SpellInfo const* spellInfo, uint32 casterLevel, int32 gap)
    {
        if (!spellInfo || !spellInfo->SpellLevel)
            return false;
        if (int32(casterLevel) - int32(spellInfo->SpellLevel) <= gap)
            return false;
        SpellInfo const* next = spellInfo->GetNextRankSpell();
        return next && next->SpellLevel && next->SpellLevel <= casterLevel;
    }
}

// =========================================================================
// C1
// =========================================================================
bool EternityRules::DispelWithoutTarget(Unit const* caster)
{
    return GetKeys().DispelWithoutTarget && caster && caster->GetCharmerOrOwnerPlayerOrPlayerItself();
}

// =========================================================================
// C2
// =========================================================================
bool EternityRules::StealthPassesDispelImmunity(Unit const* unit, SpellInfo const* stealthSpell,
    std::unordered_multimap<uint32, uint32> const& dispelImmunities)
{
    int32 const mode = GetKeys().VanishIgnoresFaerieFire;
    if (!StealthSpellQualifies(mode, unit, stealthSpell))
        return false;

    // every source of the "cannot stealth" immunity must be a Faerie Fire
    auto range = dispelImmunities.equal_range(DISPEL_STEALTH);
    for (auto itr = range.first; itr != range.second; ++itr)
        if (!IsFaerieFire(sSpellMgr->GetSpellInfo(itr->second)))
            return false;

    return true;
}

bool EternityRules::StealthSurvivesDispelImmunity(Unit const* unit, SpellInfo const* stealthSpell, SpellInfo const* immunitySource)
{
    int32 const mode = GetKeys().VanishIgnoresFaerieFire;
    return StealthSpellQualifies(mode, unit, stealthSpell) && IsFaerieFire(immunitySource);
}

// =========================================================================
// C3
// =========================================================================
void EternityRules::LoadDiminishingTable()
{
    if (!GetKeys().DiminishingFromTable)
        return;

    uint32 const oldMSTime = getMSTime();

    SpellGroups.clear();
    for (GroupRule& rule : GroupRules)
    {
        rule.FromTable = false;
        rule.ResetMs = 15000;
        rule.Multiplier = 0.5f;
        rule.ImmuneAt = uint32(DIMINISHING_LEVEL_IMMUNE);
    }

    //                                               0      1              2         3           4
    QueryResult result = WorldDatabase.Query("SELECT spell, forever_group, reset_ms, multiplier, immune_at FROM eternity_spell_diminish");
    if (!result)
    {
        TC_LOG_ERROR("server.loading", ">> Eternity.Rules.DiminishingFromTable is on but eternity_spell_diminish is empty or missing: the core's diminishing groups stay.");
        return;
    }

    uint32 count = 0;
    do
    {
        Field* fields = result->Fetch();
        uint32 const spellId      = fields[0].GetUInt32();
        uint32 const foreverGroup = fields[1].GetUInt32();
        uint32 const resetMs      = fields[2].GetUInt32();
        float const multiplier    = fields[3].GetFloat();
        uint32 const immuneAt     = fields[4].GetUInt8();

        DiminishingGroup group = DIMINISHING_NONE;
        if (!MapForeverGroup(foreverGroup, group))
        {
            TC_LOG_ERROR("sql.sql", "eternity_spell_diminish: spell {} names Forever group {} which has no group in the core; the spell keeps the core's group.", spellId, foreverGroup);
            continue;
        }

        // A spell in two Forever groups cannot be expressed (one group per spell here): first row wins.
        if (!SpellGroups.emplace(spellId, group).second)
        {
            TC_LOG_ERROR("sql.sql", "eternity_spell_diminish: spell {} is listed in more than one group; only the first is used.", spellId);
            continue;
        }

        GroupRule& rule = GroupRules[group];
        if (!rule.FromTable)
        {
            rule.ResetMs = resetMs;
            rule.Multiplier = std::clamp(multiplier, 0.0f, 1.0f);
            rule.ImmuneAt = std::max<uint32>(immuneAt, 1);
            rule.FromTable = true;
        }
        else if (rule.ResetMs != resetMs || std::fabs(rule.Multiplier - multiplier) > 0.001f || rule.ImmuneAt != std::max<uint32>(immuneAt, 1))
            TC_LOG_ERROR("sql.sql", "eternity_spell_diminish: spell {} gives group {} other reset, multiplier or immunity values than an earlier row; the first row's values are used.", spellId, foreverGroup);

        ++count;
    } while (result->NextRow());

    TC_LOG_INFO("server.loading", ">> Loaded {} Eternity diminishing group overrides in {} ms", count, GetMSTimeDiffToNow(oldMSTime));
}

bool EternityRules::GetDiminishingGroupOverride(uint32 spellId, DiminishingGroup& group)
{
    if (!GetKeys().DiminishingFromTable)
        return false;

    auto itr = SpellGroups.find(spellId);
    if (itr == SpellGroups.end())
        return false;

    group = itr->second;
    return true;
}

uint32 EternityRules::DiminishingResetMs(DiminishingGroup group)
{
    if (!GetKeys().DiminishingFromTable || group >= DIMINISHING_MAX)
        return 15000;

    return GroupRules[group].ResetMs;
}

float EternityRules::DiminishingDurationMod(DiminishingGroup group, DiminishingLevels level, float coreMod)
{
    if (!GetKeys().DiminishingFromTable || group >= DIMINISHING_MAX)
        return coreMod;

    GroupRule const& rule = GroupRules[group];
    if (!rule.FromTable)
        return coreMod;

    if (uint32(level) >= rule.ImmuneAt)
        return 0.0f;

    return std::pow(rule.Multiplier.load(), float(level));
}

bool EternityRules::DiminishedSpellIsImmune(DiminishingGroup group)
{
    return GetKeys().DiminishingFromTable && group == DIMINISHING_DISTRACT;
}

// =========================================================================
// C4 + C5
// =========================================================================
float EternityRules::ModProcChance(Aura const* aura, ProcEventInfo& eventInfo, float chance)
{
    Keys const& keys = GetKeys();
    if (keys.LowRankProcPenaltyPct <= 0.0f && !keys.ClearcastingForever)
        return chance;

    if (!aura || chance <= 0.0f)
        return chance;

    uint32 const auraId = aura->GetId();
    SpellInfo const* procSpellInfo = eventInfo.GetSpellInfo();

    if (keys.ClearcastingForever)
    {
        if (Contains(ClearcastingTalents, auraId))
        {
            if (Spell const* procSpell = eventInfo.GetProcSpell())
            {
                // not from an ability cast out of combat
                if (!procSpell->m_eternityCastStartedInCombat)
                    return 0.0f;

                // one roll per cast, not one per target hit
                std::vector<uint32>& rolled = procSpell->m_eternityOncePerCastProcs;
                if (std::find(rolled.begin(), rolled.end(), auraId) != rolled.end())
                    return 0.0f;
                rolled.push_back(auraId);
            }
            else if (Unit* actor = eventInfo.GetActor())
            {
                // no cast behind the event (a periodic tick, a weapon swing): the moment itself decides
                if (!actor->IsInCombat())
                    return 0.0f;
            }
        }
        else if (auraId == SpellMageClearcasting)
        {
            // Arcane Missiles under Missile Barrage leaves Clearcasting for the next spell
            Unit* actor = eventInfo.GetActor();
            if (actor && IsRankOf(procSpellInfo, SpellArcaneMissilesRank1) && actor->HasAura(SpellMissileBarrageProc))
                return 0.0f;
        }
    }

    if (keys.LowRankProcPenaltyPct > 0.0f && Contains(LowRankPenaltyTalents, auraId))
    {
        Unit const* owner = aura->GetType() == UNIT_AURA_TYPE ? aura->GetUnitOwner() : nullptr;
        if (owner && IsOutgrownRank(procSpellInfo, owner->GetLevel(), keys.LowRankProcLevelGap))
            chance *= (100.0f - keys.LowRankProcPenaltyPct) / 100.0f;
    }

    return chance;
}

// =========================================================================
// C6
// =========================================================================
bool EternityRules::StunPetWhileSummoning(Unit const* caster)
{
    return GetKeys().StunPetWhileSummoning && caster && caster->GetTypeId() == TYPEID_PLAYER && caster->GetClass() == CLASS_WARLOCK;
}
