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


#include "EternityClassRules.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Util.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
    struct Keys
    {
        bool ForeverClasses;
        bool HealPushbackImmunity;
        bool NoCombatTraps;

        Keys()
        {
            // Quiet reads: no "missing property" line in a realm whose conf
            // does not have the keys.
            ForeverClasses       = sConfigMgr->GetBoolDefault("Eternity.Rules.ForeverClasses", false, true);
            HealPushbackImmunity = sConfigMgr->GetBoolDefault("Eternity.Rules.Centurion.HealPushbackImmunity", true, true);
            NoCombatTraps        = sConfigMgr->GetBoolDefault("Eternity.Rules.Centurion.NoCombatTraps", true, true);
        }
    };

    Keys const& GetKeys()
    {
        static Keys const keys;
        return keys;
    }
}

namespace
{
    // A table that only Eternity's world database has. Looked for before it
    // is read, so a realm without it logs nothing.
    bool WorldTableExists(char const* table)
    {
        std::string const sql = std::string("SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '") + table + "'";
        return bool(WorldDatabase.Query(sql.c_str()));
    }

    std::unordered_map<uint32, uint32> const& GetSpellSpecificTable()
    {
        static std::unordered_map<uint32, uint32> const table = []
        {
            std::unordered_map<uint32, uint32> rows;
            if (!GetKeys().ForeverClasses || !WorldTableExists("eternity_spell_specific"))
                return rows;

            if (QueryResult result = WorldDatabase.Query("SELECT spell, `specific` FROM eternity_spell_specific"))
            {
                do
                {
                    Field* fields = result->Fetch();
                    rows[fields[0].GetUInt32()] = fields[1].GetUInt32();
                } while (result->NextRow());
            }

            TC_LOG_INFO("server.loading", ">> Eternity: {} spells take their exclusive kind (seal, judgement ...) from eternity_spell_specific", rows.size());
            return rows;
        }();
        return table;
    }
}

namespace
{
    // replaced spell -> (aura or talent that asks for it, spell cast instead)
    using OverrideMap = std::unordered_map<uint32, std::vector<std::pair<uint32, uint32>>>;

    OverrideMap const& GetOverrideTable()
    {
        static OverrideMap const table = []
        {
            OverrideMap rows;
            if (!GetKeys().ForeverClasses || !WorldTableExists("eternity_spell_override"))
                return rows;

            uint32 count = 0;
            if (QueryResult result = WorldDatabase.Query("SELECT aura_spell, replaced_spell, replacement_spell FROM eternity_spell_override"))
            {
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const aura = fields[0].GetUInt32();
                    uint32 const replaced = fields[1].GetUInt32();
                    uint32 const replacement = fields[2].GetUInt32();
                    if (!sSpellMgr->GetSpellInfo(aura) || !sSpellMgr->GetSpellInfo(replaced) || !sSpellMgr->GetSpellInfo(replacement))
                    {
                        TC_LOG_ERROR("sql.sql", "eternity_spell_override: row ({}, {}, {}) names a spell that does not exist, skipped", aura, replaced, replacement);
                        continue;
                    }
                    rows[replaced].emplace_back(aura, replacement);
                    ++count;
                } while (result->NextRow());
            }

            TC_LOG_INFO("server.loading", ">> Eternity: {} spell overrides (one spell cast as another while a talent or buff is held)", count);
            return rows;
        }();
        return table;
    }
}

SpellInfo const* EternityRules::GetOverrideSpell(Player const* caster, SpellInfo const* spellInfo)
{
    if (!GetKeys().ForeverClasses || !caster || !spellInfo)
        return nullptr;

    OverrideMap const& table = GetOverrideTable();
    auto itr = table.find(spellInfo->Id);
    if (itr == table.end())
        return nullptr;

    for (std::pair<uint32, uint32> const& row : itr->second)
    {
        SpellInfo const* holder = sSpellMgr->GetSpellInfo(row.first);
        if (!holder)
            continue;

        // A talent counts while it is known (its passive may carry no aura of
        // its own once the override effect is gone); a buff while it is up.
        bool const held = caster->HasAura(row.first) || (holder->IsPassive() && caster->HasSpell(row.first));
        if (held)
            return sSpellMgr->GetSpellInfo(row.second);
    }

    return nullptr;
}

bool EternityRules::GetSpellSpecific(uint32 spellId, uint32& specific)
{
    if (!GetKeys().ForeverClasses)
        return false;

    auto const& table = GetSpellSpecificTable();
    auto itr = table.find(spellId);
    if (itr == table.end())
        return false;

    specific = itr->second;
    return true;
}

bool EternityRules::ForeverClasses()
{
    return GetKeys().ForeverClasses;
}

void EternityRules::RefreshLoneWolf(Player* hunter)
{
    if (!hunter || hunter->GetClass() != CLASS_HUNTER || !ForeverClasses())
        return;

    if (AuraEffect* damage = hunter->GetAuraEffect(415370, EFFECT_0))
        damage->RecalculateAmount(hunter);
}

bool EternityRules::CenturionHealPushbackImmunity()
{
    return GetKeys().HealPushbackImmunity;
}

bool EternityRules::CenturionNoCombatTraps()
{
    return GetKeys().NoCombatTraps;
}

namespace
{
    // The hidden aura Lingering Rage triggers on Forever. Never cast here: its
    // id only names the talent's effect and the timer.
    uint32 const SPELL_LINGERING_RAGE_HIDDEN = 1323966;

    // The client counts rage down by itself out of combat, 12.5 tenths a
    // second, and adds the player's rage regeneration field to that. While the
    // rage is held the field cancels the countdown, or the bar would fall and
    // jump back.
    float const CLIENT_RAGE_DECAY = 12.5f;

    void SetClientRageHeld(Player* player, bool held)
    {
        uint16 const field = UNIT_FIELD_POWER_REGEN_FLAT_MODIFIER + AsUnderlyingType(POWER_RAGE);
        float const value = held ? CLIENT_RAGE_DECAY : 0.0f;
        if (player->GetFloatValue(field) != value)
            player->SetFloatValue(field, value);
    }
}

void EternityRules::OnExitCombat(Player* player)
{
    if (!ForeverClasses() || player->GetClass() != CLASS_WARRIOR)
        return;

    int32 hold = 0;
    for (AuraEffect const* aurEff : player->GetAuraEffectsByType(SPELL_AURA_PROC_TRIGGER_SPELL))
        if (aurEff->GetSpellEffectInfo().TriggerSpell == SPELL_LINGERING_RAGE_HIDDEN)
            hold = std::max(hold, aurEff->GetAmount());

    if (hold > 0)
    {
        player->GetSpellHistory()->AddCooldown(SPELL_LINGERING_RAGE_HIDDEN, 0, Milliseconds(hold));
        SetClientRageHeld(player, true);
    }
}

bool EternityRules::HoldsRage(Player* player)
{
    if (!ForeverClasses() || player->GetClass() != CLASS_WARRIOR)
        return false;

    bool const held = player->GetSpellHistory()->HasCooldown(SPELL_LINGERING_RAGE_HIDDEN);
    SetClientRageHeld(player, held);
    return held;
}

namespace
{
    uint8 const EFFECT_MOD_PROC_COOLDOWN = 255;

    struct EffectMod
    {
        uint32 Aura;
        bool Pct;
        int32 Value;
    };

    struct EffectModTables
    {
        std::unordered_set<uint32> Helpers;
        std::unordered_map<uint64, std::vector<EffectMod>> Mods;    // (spell << 8 | effect) -> rows

        static uint64 Key(uint32 spellId, uint8 effIndex) { return (uint64(spellId) << 8) | effIndex; }
    };

    EffectModTables const& GetEffectModTables()
    {
        static EffectModTables const tables = []
        {
            EffectModTables t;
            if (!GetKeys().ForeverClasses)
                return t;

            if (WorldTableExists("eternity_spell_helper"))
                if (QueryResult result = WorldDatabase.Query("SELECT helper_spell FROM eternity_spell_helper"))
                    do
                        t.Helpers.insert(result->Fetch()[0].GetUInt32());
                    while (result->NextRow());

            uint32 count = 0;
            if (WorldTableExists("eternity_spell_effect_mod"))
            {
                if (QueryResult result = WorldDatabase.Query("SELECT aura_spell, target_spell, target_effect, pct, value FROM eternity_spell_effect_mod"))
                {
                    do
                    {
                        Field* fields = result->Fetch();
                        uint32 const aura = fields[0].GetUInt32();
                        uint32 const target = fields[1].GetUInt32();
                        uint8 const effIndex = fields[2].GetUInt8();
                        if (!sSpellMgr->GetSpellInfo(aura) || !sSpellMgr->GetSpellInfo(target) || (effIndex >= MAX_SPELL_EFFECTS && effIndex != EFFECT_MOD_PROC_COOLDOWN))
                        {
                            TC_LOG_ERROR("sql.sql", "eternity_spell_effect_mod: row ({}, {}, {}) names a spell or effect that does not exist, skipped", aura, target, effIndex);
                            continue;
                        }
                        t.Mods[EffectModTables::Key(target, effIndex)].push_back({ aura, fields[3].GetBool(), fields[4].GetInt32() });
                        ++count;
                    } while (result->NextRow());
                }
            }

            TC_LOG_INFO("server.loading", ">> Eternity: {} helper spells, {} effect modifiers 3.3.5 has no number for", t.Helpers.size(), count);
            return t;
        }();
        return tables;
    }

    // Flat rows first, then percent, as the core's own spell modifiers do.
    template <typename T>
    void ApplyEffectModRows(EffectModTables const& tables, Unit const* owner, uint32 spellId, uint8 effIndex, T& value)
    {
        auto itr = tables.Mods.find(EffectModTables::Key(spellId, effIndex));
        if (itr == tables.Mods.end())
            return;

        float flat = 0.0f;
        float mul = 1.0f;
        for (EffectMod const& mod : itr->second)
        {
            if (!owner->HasAura(mod.Aura))
                continue;

            if (mod.Pct)
                mul *= (100.0f + float(mod.Value)) / 100.0f;
            else
                flat += float(mod.Value);
        }

        value = T((float(value) + flat) * mul);
    }
}

bool EternityRules::ApplyHelperEffectMods(Player const* modOwner, uint32 spellId, uint8 effIndex, float& value)
{
    if (!GetKeys().ForeverClasses)
        return false;

    EffectModTables const& tables = GetEffectModTables();
    if (!tables.Helpers.count(spellId))
        return false;

    ApplyEffectModRows(tables, modOwner, spellId, effIndex, value);
    return true;
}

void EternityRules::ApplyProcCooldownMods(Unit const* owner, uint32 spellId, Milliseconds& cooldown)
{
    if (!GetKeys().ForeverClasses || !owner || cooldown <= Milliseconds::zero())
        return;

    int64 ms = cooldown.count();
    ApplyEffectModRows(GetEffectModTables(), owner, spellId, EFFECT_MOD_PROC_COOLDOWN, ms);
    cooldown = Milliseconds(std::max<int64>(ms, 0));
}

namespace
{
    std::vector<std::pair<uint32, int32>> const& GetAutoAttackMods()
    {
        static std::vector<std::pair<uint32, int32>> const table = []
        {
            std::vector<std::pair<uint32, int32>> rows;
            if (!GetKeys().ForeverClasses || !WorldTableExists("eternity_spell_autoattack_mod"))
                return rows;

            if (QueryResult result = WorldDatabase.Query("SELECT spell, pct FROM eternity_spell_autoattack_mod"))
            {
                do
                {
                    Field* fields = result->Fetch();
                    if (sSpellMgr->GetSpellInfo(fields[0].GetUInt32()))
                        rows.emplace_back(fields[0].GetUInt32(), fields[1].GetInt32());
                    else
                        TC_LOG_ERROR("sql.sql", "eternity_spell_autoattack_mod: spell {} does not exist, skipped", fields[0].GetUInt32());
                } while (result->NextRow());
            }

            TC_LOG_INFO("server.loading", ">> Eternity: {} auto-attack damage modifiers", rows.size());
            return rows;
        }();
        return table;
    }
}

void EternityRules::ApplyAutoAttackMods(Unit const* attacker, float& doneTotalMod)
{
    if (!GetKeys().ForeverClasses)
        return;

    for (std::pair<uint32, int32> const& row : GetAutoAttackMods())
        if (attacker->HasAura(row.first))
            AddPct(doneTotalMod, row.second);
}
