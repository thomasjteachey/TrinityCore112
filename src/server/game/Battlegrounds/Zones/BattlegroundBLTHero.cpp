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

#include "BattlegroundBLTHero.h"
#include "AllStar.h"
#include "BattlegroundBLT.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Containers.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "ThreatManager.h"
#include "Util.h"
#include "WorldPacket.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace
{
    float constexpr Y = kBltWc3ToYards;                     // WC3 units -> yards
    uint32 constexpr DEATH_DIALOG_DELAY = 5 * IN_MILLISECONDS;
    uint32 constexpr RELEASE_DELAY = 25 * IN_MILLISECONDS;  // a dropped hero rejoins the pool
    uint32 constexpr DOUBLE_CLICK = 15 * IN_MILLISECONDS;
    // From the heroes' places in the tomb, gate kG lies this way.
    float constexpr GATE_FACING = float(M_PI) * 1.5f;
    uint32 constexpr STATS_PERIOD = IN_MILLISECONDS;
    uint32 constexpr COMPANION_XP_PERIOD = 30 * IN_MILLISECONDS;
    float constexpr WOW_RUN_SPEED = 7.0f;                   // yards a second at speed rate 1
    float constexpr AURA_RANGE = 1500.0f * Y;               // Aura of Resolve / Courage
    uint8 constexpr NO_ABILITY = 0xFF;

    // Damage Multiplier A047 (WC3 Demolish ANde, Normal difficulty): on every
    // enemy, level 10 - heroes in play; 75% of attacks multiplied.
    float constexpr kDemolishChance = 75.0f;
    float constexpr kDemolishUnits[9] = { 1.33f, 1.47f, 1.62f, 1.79f, 1.98f, 2.21f, 2.47f, 2.78f, 4.02f };
    float constexpr kDemolishHeroes[9] = { 1.33f, 1.58f, 1.9f, 2.32f, 2.91f, 3.79f, 5.27f, 8.22f, 30.0f };
    // Ugluk, the Uruks of Dol Guldur and Arashgul never get it (trigger gi).
    bool DemolishExempt(uint32 entry) { return entry == 924000 || entry == 924001 || entry == 924002; }

    // The breakable gates' twins (npc_rts_building): their WC3 hit points.
    struct TwinStats { uint32 entry; float hp; };
    TwinStats constexpr kTwins[] = { { 924100, 1000.0f }, { 924101, 500.0f }, { 924102, 500.0f }, { 924103, 4000.0f },
        { 924104, 4000.0f }, { 924105, 2000.0f }, { 924106, 500.0f },
        // loot destructables (gen_blt_data.py LOOT_HP): bookshelves, then crates and barrels
        { 924107, 200.0f }, { 924108, 10.0f }, { 924109, 10.0f }, { 924110, 10.0f }, { 924111, 10.0f },
        { 924112, 10.0f }, { 924113, 10.0f } };

    enum GroundKind : uint8
    {
        GROUND_DOT_UNIT,        // damage over time on one unit
        GROUND_HOT_UNIT,        // healing over time on one unit
        GROUND_DAMAGE_AREA,     // damage every period to enemies in the area
        GROUND_HEAL_AREA,       // healing every period to allies in the area
        GROUND_SPICES,          // Hot Spices: damage + the miss debuff
        GROUND_SWARM            // Vengeance of Moria: strikes random enemies around the caster
    };

    struct SpellRef { uint8 ability; uint8 level; };

    std::unordered_map<uint32, SpellRef> const& SpellIndex()
    {
        static std::unordered_map<uint32, SpellRef> const index = []
        {
            std::unordered_map<uint32, SpellRef> out;
            for (uint8 ab = 0; ab < BLT_AB_COUNT; ++ab)
                for (uint8 lv = 0; lv < kBltAbilities[ab].levels; ++lv)
                    out[kBltAbilities[ab].level[lv].spell] = SpellRef{ ab, uint8(lv + 1) };
            return out;
        }();
        return index;
    }

    BltCreatureStats const* CreatureStatsFor(uint32 entry)
    {
        static std::unordered_map<uint32, BltCreatureStats const*> const index = []
        {
            std::unordered_map<uint32, BltCreatureStats const*> out;
            for (BltCreatureStats const& stats : kBltCreatureStats)
                out[stats.entry] = &stats;
            return out;
        }();
        auto const itr = index.find(entry);
        return itr != index.end() ? itr->second : nullptr;
    }

    int32 HeroIndexOfEntry(uint32 entry)
    {
        for (uint8 i = 0; i < kBltHeroCount; ++i)
            if (kBltHeroes[i].creatureEntry == entry)
                return i;
        return -1;
    }

    BltAbilityLevel const& Row(uint8 ability, uint8 level)
    {
        BltAbility const& ab = kBltAbilities[ability];
        return ab.level[std::clamp<uint8>(level, 1, ab.levels) - 1];
    }

    // Total XP a hero needs to reach `level` (WC3: 200 for 2, then
    // A*prev + B*level + C).
    uint32 XpForLevel(uint8 level)
    {
        if (level <= 1)
            return 0;
        float total = kBltNeedHeroXP;
        for (uint8 l = 3; l <= level; ++l)
            total = kBltNeedHeroXPFormula[0] * total + kBltNeedHeroXPFormula[1] * l + kBltNeedHeroXPFormula[2];
        return uint32(total);
    }

    uint8 LevelForXp(uint32 xp)
    {
        uint8 level = 1;
        while (level < kBltMaxHeroLevel && xp >= XpForLevel(level + 1))
            ++level;
        return level;
    }

    // XP a kill of a unit of `level` is worth (GrantNormalXP / GrantHeroXP).
    float KillXp(uint8 level, bool hero)
    {
        level = std::max<uint8>(level, 1);
        if (hero)
        {
            uint32 const table = std::size(kBltGrantHeroXP);
            if (level <= table)
                return kBltGrantHeroXP[level - 1];
            float value = kBltGrantHeroXP[table - 1];
            for (uint32 l = table + 1; l <= level; ++l)
                value = kBltGrantHeroXPFormula[0] * value + kBltGrantHeroXPFormula[1] * l + kBltGrantHeroXPFormula[2];
            return value;
        }
        float value = kBltGrantNormalXP;
        for (uint32 l = 2; l <= level; ++l)
            value = kBltGrantNormalXPFormula[0] * value + kBltGrantNormalXPFormula[1] * l + kBltGrantNormalXPFormula[2];
        return value;
    }

    float ArmorFactor(float armor)
    {
        if (armor >= 0.0f)
            return 1.0f - (kBltDefenseArmor * armor) / (1.0f + kBltDefenseArmor * armor);
        return 2.0f - std::pow(1.0f - kBltDefenseArmor, -armor);
    }

    float RollDice(float dice, float sides)
    {
        float total = 0.0f;
        for (int32 i = 0; i < int32(dice); ++i)
            total += float(urand(1, std::max<uint32>(1, uint32(sides))));
        return total;
    }

    // The ability level an aura was given (Timed's bp0 on a dummy aura).
    int32 AuraAmount(Unit const* unit, uint32 spell, uint8 effect = 0)
    {
        if (!spell)
            return 0;
        AuraEffect const* eff = unit->GetAuraEffect(spell, effect);
        return eff ? eff->GetAmount() : 0;
    }

    bool IsWc3Hero(Unit const* unit)
    {
        if (Creature const* creature = unit->ToCreature())
            if (BltCreatureStats const* stats = CreatureStatsFor(creature->GetEntry()))
                return stats->armorType == BLT_ARMOR_HERO;
        return false;
    }
}

// ============================================================================ hero

uint8 BltHeroLayer::Hero::SpentPoints() const
{
    uint8 spent = 0;
    for (uint8 lv : learned)
        spent += lv;
    return spent;
}

float BltHeroLayer::Hero::AttributeBonus() const
{
    uint8 const ab = Info().abilities[4];
    if (ab == NO_ABILITY || !learned[4])
        return 0.0f;
    return Row(ab, learned[4]).data[0];
}

float BltHeroLayer::Hero::Str() const
{
    // Players gain no attributes a level (map data); the AI's trigger gives its
    // heroes +2 Str and +2 Int every level (FX/Rn).
    float const perLevel = isPlayer ? Info().strPlus : Info().strPlus + 2.0f;
    return (Info().str + perLevel * (level - 1) + AttributeBonus() + tomeStr) * scale + items.str;
}

float BltHeroLayer::Hero::Agi() const
{
    return (Info().agi + Info().agiPlus * (level - 1) + AttributeBonus() + tomeAgi) * scale + items.agi;
}

float BltHeroLayer::Hero::Int() const
{
    float const perLevel = isPlayer ? Info().intPlus : Info().intPlus + 2.0f;
    return (Info().intel + perLevel * (level - 1) + AttributeBonus() + tomeInt) * scale + items.intel;
}

float BltHeroLayer::Hero::Primary() const
{
    switch (Info().primary)
    {
        case BLT_AGI: return Agi();
        case BLT_INT: return Int();
        default:      return Str();
    }
}

// =========================================================================== layer

BltHeroLayer::BltHeroLayer(BattlegroundBLT* bg) : _bg(bg)
{
}

void BltHeroLayer::Reset()
{
    _heroes.clear();
    _picks.clear();
    _pickUnits.fill(ObjectGuid::Empty);
    _randomUnit.Clear();
    _releaseAt.fill(0);
    _ground.clear();
    _companionTimer = 0;
    _started = false;
    _ended = false;
    _purses.clear();
    _groundItems.clear();
    _shops.clear();
    _unitDrops.clear();
    _siegeUnits.clear();
    _wc3Summons.clear();
    _pendingHeals.clear();
    _goldCarry = 0;
    _itemTimer = 0;
    _revealTimer = 0;
    _wells.clear();
    _waygateOpen = false;
    _farWaygates = -1;
    _treasure.Clear();
    _wc3Checkpoint = 0;
    _outdoors = false;
}

BltFog* BltHeroLayer::GetFog() const
{
    return _bg->GetFog();
}

BltFoes* BltHeroLayer::GetFoes() const
{
    return _bg->GetFoes();
}

Map* BltHeroLayer::FindMap() const
{
    return _bg->FindBgMap();
}

Unit* BltHeroLayer::FindUnit(ObjectGuid guid) const
{
    Map* map = FindMap();
    if (!map || guid.IsEmpty())
        return nullptr;
    if (guid.IsPlayer())
        return ObjectAccessor::GetPlayer(map, guid);
    return map->GetCreature(guid);
}

Player* BltHeroLayer::FindPlayer(ObjectGuid guid) const
{
    Map* map = FindMap();
    return map ? ObjectAccessor::GetPlayer(map, guid) : nullptr;
}

// Everyone alive on the party's side: a player sees before picking a hero too.
std::vector<Position> BltHeroLayer::Viewers() const
{
    std::vector<Position> viewers;
    auto add = [this, &viewers](ObjectGuid guid)
    {
        if (Unit const* unit = FindUnit(guid))
            if (unit->IsAlive())
                viewers.push_back(unit->GetPosition());
    };
    for (auto const& entry : _bg->GetPlayers())
        add(entry.first);
    for (auto const& [guid, hero] : _heroes)
    {
        if (!hero.isPlayer)
            add(guid);
        for (ObjectGuid summon : hero.summons)
            add(summon);
    }
    return viewers;
}

BltHeroLayer::Hero* BltHeroLayer::Find(ObjectGuid guid)
{
    auto const itr = _heroes.find(guid);
    return itr != _heroes.end() ? &itr->second : nullptr;
}

BltHeroLayer::Hero const* BltHeroLayer::Find(ObjectGuid guid) const
{
    auto const itr = _heroes.find(guid);
    return itr != _heroes.end() ? &itr->second : nullptr;
}

uint32 BltHeroLayer::HeroCount() const
{
    return uint32(_heroes.size());
}

// WC3 levels its enemies by the heroes players hold (10 - az): four or more go on
// alone after the troll. A smaller party keeps its companions, and they count.
uint32 BltHeroLayer::PowerHeroes() const
{
    uint32 players = 0;
    for (auto const& [guid, hero] : _heroes)
        players += hero.isPlayer ? 1 : 0;
    return players >= 4 ? std::min<uint32>(players, 9) : std::clamp<uint32>(HeroCount(), 4, 9);
}

int32 BltHeroLayer::HeroOfIndex(uint8 index) const
{
    for (auto const& [guid, hero] : _heroes)
        if (hero.index == index)
            return hero.isPlayer ? 1 : 2;
    return -1;
}

// Who says a hero's line: whoever plays him, his companion, or the hero waiting to be
// picked. When he is gone or dead (or for hero -1) any hero still on his feet does.
Unit* BltHeroLayer::Speaker(int32 index) const
{
    std::vector<Unit*> standing;
    for (auto const& [guid, hero] : _heroes)
        if (Unit* unit = FindUnit(guid))
            if (unit->IsAlive())
            {
                if (int32(hero.index) == index)
                    return unit;
                standing.push_back(unit);
            }
    if (index >= 0 && index < int32(_pickUnits.size()))
        if (Unit* unit = FindUnit(_pickUnits[index]))
            return unit;
    return standing.empty() ? nullptr : Trinity::Containers::SelectRandomContainerElement(standing);
}

std::vector<uint8> BltHeroLayer::FreeHeroes() const
{
    uint32 const now = GameTime::GetGameTimeMS();
    std::vector<uint8> out;
    for (uint8 i = 0; i < kBltPlayableHeroes; ++i)
        if (HeroOfIndex(i) != 1 && (!_releaseAt[i] || _releaseAt[i] <= now))
            out.push_back(i);
    return out;
}

void BltHeroLayer::SendLine(Player* player, std::string const& line) const
{
    WorldSession* session = player ? player->GetSession() : nullptr;
    if (!session || session->IsVirtualSession())
        return;
    std::string const message = "CCGAME\tBLTHERO:" + line;
    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
        message, 0, player->GetName(), player->GetName());
    player->SendDirectMessage(&data);
}

void BltHeroLayer::SendState(Player* player) const
{
    Hero const* hero = player ? Find(player->GetGUID()) : nullptr;
    if (!hero)
    {
        SendLine(player, "NONE");
        return;
    }
    BltHeroInfo const& info = hero->Info();
    float const bonus = hero->AttributeBonus() * hero->scale;
    float const base = info.dmgPlus + hero->Primary() + hero->items.damage;
    uint8 armorType = 0;
    float const armor = ArmorOf(player, armorType);
    SendLine(player, Trinity::StringFormat("STATE:{}:{}:{}:{}:{}:{}:{},{},{},{},{}:{}:{}:{}:{}:{}:{}:{}:{}:{:.1f}:{}",
        info.code, uint32(hero->level), hero->xp, XpForLevel(hero->level), XpForLevel(std::min<uint8>(hero->level + 1, kBltMaxHeroLevel)),
        uint32(hero->FreePoints()), uint32(hero->learned[0]), uint32(hero->learned[1]), uint32(hero->learned[2]),
        uint32(hero->learned[3]), uint32(hero->learned[4]), int32(hero->Str()), int32(hero->Agi()), int32(hero->Int()),
        int32(bonus + hero->items.str), int32(bonus + hero->items.agi), int32(bonus + hero->items.intel), int32(base + info.dice), int32(base + info.dice * info.sides), armor,
        (hero->level <= 3 && !hero->died) ? 1 : 0));
}

// ------------------------------------------------------------------- stats

float BltHeroLayer::ArmorOf(Unit const* unit, uint8& armorType) const
{
    float armor = 0.0f;
    armorType = BLT_ARMOR_NORMAL;
    if (Hero const* hero = Find(unit->GetGUID()))
    {
        armorType = hero->Info().armorType;
        armor = hero->Info().armor + kBltAgiDefenseBase + kBltAgiDefenseBonus * hero->Agi() + hero->items.armor;
        // For the Shire!
        if (int32 const lv = AuraAmount(unit, BLT_SPELL_A019_BUFF))
            armor += Row(BLT_AB_A019, uint8(lv)).data[0];
    }
    else if (Creature const* creature = unit->ToCreature())
    {
        if (BltCreatureStats const* stats = CreatureStatsFor(creature->GetEntry()))
        {
            armor = stats->armor + _bg->GetFoes()->ArmorBonus(unit);
            armorType = stats->armorType;
        }
        else
            for (TwinStats const& twin : kTwins)
                if (twin.entry == creature->GetEntry())
                    armorType = BLT_ARMOR_NONE;
    }

    // Aura of Resolve: the best one an allied hero within range carries.
    float resolve = 0.0f;
    for (auto const& [guid, other] : _heroes)
    {
        uint8 lv = 0;
        for (uint8 slot = 0; slot < 5; ++slot)
            if (other.Info().abilities[slot] == BLT_AB_A00D)
                lv = other.learned[slot];
        if (!lv)
            continue;
        Unit const* carrier = FindUnit(guid);
        if (carrier && carrier->IsAlive() && carrier->IsWithinDist(unit, AURA_RANGE) && !carrier->IsHostileTo(unit))
            resolve = std::max(resolve, Row(BLT_AB_A00D, lv).data[0]);
    }
    return armor + resolve;
}

uint8 BltHeroLayer::AttackTypeOf(Unit const* unit) const
{
    if (Hero const* hero = Find(unit->GetGUID()))
        return hero->Info().attackType;
    if (Creature const* creature = unit->ToCreature())
        if (BltCreatureStats const* stats = CreatureStatsFor(creature->GetEntry()))
            return stats->attackType;
    return BLT_ATTACK_NORMAL;
}

void BltHeroLayer::UpdatePlayerStats(Player* player, Hero const& hero) const
{
    BltHeroInfo const& info = hero.Info();
    float hp = info.hp + kBltStrHitPointBonus * hero.Str() + hero.items.life;
    if (int32 const lv = AuraAmount(player, BLT_SPELL_A019_BUFF))
        hp += Row(BLT_AB_A019, uint8(lv)).data[1];
    // Master Marksman: +x% health
    for (uint8 slot = 0; slot < 5; ++slot)
        if (info.abilities[slot] == BLT_AB_A01Z && hero.learned[slot])
            hp *= 1.0f + Row(BLT_AB_A01Z, hero.learned[slot]).tip[0] / 100.0f;
    player->SetMaxHealth(uint32(std::max(1.0f, hp)));
    if (player->GetPowerType() != POWER_MANA)
        player->SetPowerType(POWER_MANA);
    player->SetMaxPower(POWER_MANA, uint32(std::max(0.0f, info.mana + kBltIntManaBonus * hero.Int())));
    uint8 armorType = 0;
    player->SetArmor(int32(std::lround(ArmorOf(player, armorType))));

    float cooldown = info.cooldown / HeroAttackSpeed(hero);
    if (int32 const lv = AuraAmount(player, BLT_SPELL_A02O_BUFF))
        cooldown /= 1.0f + Row(BLT_AB_A02O, uint8(lv)).tip[0] / 100.0f;
    if (player->HasAura(BLT_SPELL_A010_BUFF))
        cooldown /= 3.0f;                   // Flurry: attack speed maximized
    player->SetAttackTime(BASE_ATTACK, uint32(std::max(0.2f, cooldown) * IN_MILLISECONDS));
    float const base = info.dmgPlus + hero.Primary() + hero.items.damage;
    player->SetStatFloatValue(UNIT_FIELD_MINDAMAGE, std::max(0.0f, base + info.dice));
    player->SetStatFloatValue(UNIT_FIELD_MAXDAMAGE, std::max(0.0f, base + info.dice * info.sides));
}

void BltHeroLayer::ApplyStats(Unit* unit, Hero& hero) const
{
    BltHeroInfo const& info = hero.Info();
    if (Player* player = unit->ToPlayer())
        UpdatePlayerStats(player, hero);
    else
    {
        float hp = info.hp + kBltStrHitPointBonus * hero.Str();
        if (int32 const lv = AuraAmount(unit, BLT_SPELL_A019_BUFF))
            hp += Row(BLT_AB_A019, uint8(lv)).data[1];
        unit->SetMaxHealth(uint32(std::max(1.0f, hp)));
        if (unit->GetPowerType() != POWER_MANA)
            unit->SetPowerType(POWER_MANA);
        unit->SetMaxPower(POWER_MANA, uint32(std::max(0.0f, info.mana + kBltIntManaBonus * hero.Int())));
        float cooldown = info.cooldown / (1.0f + kBltAgiAttackSpeedBonus * hero.Agi());
        if (int32 const lv = AuraAmount(unit, BLT_SPELL_A02O_BUFF))
            cooldown /= 1.0f + Row(BLT_AB_A02O, uint8(lv)).tip[0] / 100.0f;
        unit->SetAttackTime(BASE_ATTACK, uint32(std::max(0.2f, cooldown) * IN_MILLISECONDS));
    }

    // Move speed: the WC3 speed, Master Marksman, an Aura of Courage nearby.
    float pct = (HeroSpeed(hero) * Y / WOW_RUN_SPEED - 1.0f) * 100.0f;
    for (uint8 slot = 0; slot < 5; ++slot)
        if (info.abilities[slot] == BLT_AB_A01Z && hero.learned[slot])
            pct += Row(BLT_AB_A01Z, hero.learned[slot]).tip[3];
    float courage = 0.0f;
    for (auto const& [guid, other] : _heroes)
        for (uint8 slot = 0; slot < 5; ++slot)
            if (other.Info().abilities[slot] == BLT_AB_A03G && other.learned[slot])
                if (Unit const* carrier = FindUnit(guid))
                    if (carrier->IsAlive() && carrier->IsWithinDist(unit, AURA_RANGE) && !carrier->IsHostileTo(unit))
                        courage = std::max(courage, Row(BLT_AB_A03G, other.learned[slot]).tip[1]);
    pct += courage;
    int32 const bp = int32(std::lround(pct));
    if (AuraEffect* eff = unit->GetAuraEffect(BLT_SPELL_SPEED, EFFECT_0))
    {
        if (eff->GetAmount() != bp)
            eff->ChangeAmount(bp);
    }
    else if (Aura* aura = unit->AddAura(BLT_SPELL_SPEED, unit))
        if (AuraEffect* added = aura->GetEffect(EFFECT_0))
            added->ChangeAmount(bp);
}

bool BltHeroLayer::ApplyCreatureStats(Creature* creature) const
{
    if (!creature)
        return false;
    float hp = 0.0f, mana = 0.0f;
    if (BltCreatureStats const* stats = CreatureStatsFor(creature->GetEntry()))
    {
        creature->SetLevel(std::max<uint8>(1, stats->level));
        creature->UpdateLevelDependantStats();
        hp = stats->hp;
        mana = stats->mana;
        // No cooldown in the data: a unit that only fights unburrowed. WC3's own default is 1.5 s.
        creature->SetAttackTime(BASE_ATTACK, uint32((stats->cooldown > 0.0f ? std::max(0.2f, stats->cooldown) : 1.5f) * IN_MILLISECONDS));
    }
    else
    {
        for (TwinStats const& twin : kTwins)
            if (twin.entry == creature->GetEntry())
                hp = twin.hp;
        if (hp <= 0.0f)
            return false;
    }
    creature->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, hp);
    creature->SetStatPctModifier(UNIT_MOD_HEALTH, TOTAL_PCT, 1.0f);
    creature->UpdateMaxHealth();
    creature->SetFullHealth();
    if (mana > 0.0f)
    {
        creature->SetStatFlatModifier(UNIT_MOD_MANA, BASE_VALUE, mana);
        creature->UpdateMaxPower(POWER_MANA);
        creature->SetFullPower(POWER_MANA);
    }
    return true;
}

void BltHeroLayer::Regenerate(Unit* unit, Hero& hero, uint32 diff)
{
    if (!unit->IsAlive())
        return;
    float const seconds = diff / 1000.0f;
    hero.regenHP += (hero.Info().regenHP + kBltStrRegenBonus * hero.Str() + hero.items.regen) * seconds;
    hero.regenMana += (hero.Info().regenMana + kBltIntRegenBonus * hero.Int()) * seconds;
    if (hero.regenHP >= 1.0f)
    {
        int32 const whole = int32(hero.regenHP);
        hero.regenHP -= whole;
        if (unit->GetHealth() < unit->GetMaxHealth())
            unit->ModifyHealth(whole);
    }
    if (hero.regenMana >= 1.0f)
    {
        int32 const whole = int32(hero.regenMana);
        hero.regenMana -= whole;
        if (unit->GetPower(POWER_MANA) < unit->GetMaxPower(POWER_MANA))
            unit->ModifyPower(POWER_MANA, whole);
    }
}

// ------------------------------------------------------------------- XP and learning

bool BltHeroLayer::CanLearn(Hero const& hero, uint8 slot) const
{
    if (slot >= 5 || !hero.FreePoints())
        return false;
    uint8 const ab = hero.Info().abilities[slot];
    if (ab == NO_ABILITY)
        return false;
    BltAbility const& ability = kBltAbilities[ab];
    uint8 const next = hero.learned[slot] + 1;
    if (next > ability.levels)
        return false;
    uint8 const skip = ability.levelSkip ? ability.levelSkip : kBltHeroAbilityLevelSkip;
    int32 const required = std::max<int32>(1, int32(ability.reqLevel) + (next - 1) * skip);
    return hero.level >= required;
}

void BltHeroLayer::Learn(Unit* unit, Hero& hero, uint8 slot)
{
    if (!CanLearn(hero, slot))
        return;
    uint8 const ab = hero.Info().abilities[slot];
    uint32 const oldSpell = hero.learned[slot] ? Row(ab, hero.learned[slot]).spell : 0;
    ++hero.learned[slot];
    uint32 const newSpell = Row(ab, hero.learned[slot]).spell;

    if (Player* player = unit->ToPlayer())
    {
        AllStar::TeachPersonaSpell(player, newSpell, oldSpell);
        // A first level goes on its own bar 1 button (1-4) when that is free.
        if (!oldSpell && slot < 4 && !player->GetActionButton(slot) && kBltAbilities[ab].kind != BLT_KIND_PASSIVE)
        {
            player->addActionButton(slot, newSpell, ACTION_BUTTON_SPELL);
            player->SendActionButtons(1);
        }
        ApplyStats(player, hero);
        SendState(player);
    }
    else
        ApplyStats(unit, hero);
}

void BltHeroLayer::AddXp(Unit* unit, Hero& hero, uint32 xp)
{
    if (!xp || hero.level >= kBltMaxHeroLevel)
        return;
    hero.xp += xp;
    uint8 const before = hero.level;
    hero.level = std::max(hero.level, LevelForXp(hero.xp));
    Player* player = unit->ToPlayer();
    if (hero.level != before)
    {
        unit->SetLevel(hero.level);
        ApplyStats(unit, hero);
        // WC3 restores nothing on a level up; the new maximum shows the gain.
        if (player)
        {
            player->SetFreeTalentPoints(0);
            SendLine(player, Trinity::StringFormat("LEVELUP:{}", uint32(hero.level)));
        }
        unit->SendPlaySpellVisual(24312 /*a level-up flash; WC3's own is a particle effect*/);
    }
    if (player)
    {
        uint32 const floor = XpForLevel(hero.level);
        uint32 const next = XpForLevel(std::min<uint8>(hero.level + 1, kBltMaxHeroLevel));
        player->SetUInt32Value(PLAYER_XP, hero.xp - floor);
        player->SetUInt32Value(PLAYER_NEXT_LEVEL_XP, std::max<uint32>(1, next - floor));
        SendState(player);
    }
}

void BltHeroLayer::OnUnitDeath(Unit* killer, Unit* victim)
{
    if (!victim)
        return;

    // A hero's own death.
    if (Hero* dead = Find(victim->GetGUID()))
    {
        dead->died = true;
        dead->fury = false;
        if (!dead->isPlayer)
        {
            // An AI hero's XP is shared out to the player heroes (WC3), and
            // its hero returns to the pool a little later.
            std::vector<std::pair<Player*, Hero*>> players;
            for (auto& [guid, hero] : _heroes)
                if (hero.isPlayer)
                    if (Player* player = FindPlayer(guid))
                        players.emplace_back(player, &hero);
            if (!players.empty())
                for (auto& [player, hero] : players)
                    AddXp(player, *hero, dead->xp / uint32(players.size()));
            _releaseAt[dead->index] = GameTime::GetGameTimeMS() + RELEASE_DELAY;
            _heroes.erase(victim->GetGUID());
        }
        return;
    }

    Creature* creature = victim->ToCreature();
    if (!creature || !killer)
        return;
    // Breakables (gates, rocks, crates) are WC3 destructables: no XP, bounty or runes.
    if (!CreatureStatsFor(creature->GetEntry()))
        return;
    // Only foes of the party pay XP.
    bool foe = false;
    for (auto const& [guid, hero] : _heroes)
        if (Unit* unit = FindUnit(guid))
        {
            foe = unit->IsHostileTo(creature);
            break;
        }
    if (!foe)
        return;
    OnItemKill(killer, creature);

    float xp = KillXp(creature->GetLevel(), IsWc3Hero(creature));
    // Every unit of the run is a TempSummon to the core; only what WC3 summons pays half.
    if (_wc3Summons.erase(creature->GetGUID()))
        xp *= kBltSummonedKillFactor;
    xp *= kBltHeroFactorXP / 100.0f;

    // Shared evenly by the living heroes within HeroExpRange of the death.
    std::vector<std::pair<Unit*, Hero*>> sharers;
    for (auto& [guid, hero] : _heroes)
        if (Unit* unit = FindUnit(guid))
            if (unit->IsAlive() && unit->IsWithinDist(creature, kBltHeroExpRange * Y))
                sharers.emplace_back(unit, &hero);
    if (sharers.empty())
        return;
    uint32 const share = uint32(xp / sharers.size());
    for (auto& [unit, hero] : sharers)
        AddXp(unit, *hero, share);
}

// ------------------------------------------------------------------- combat

float BltHeroLayer::DamageTakenFactor(Unit const* victim, bool spell) const
{
    if (victim->HasAura(BLT_SPELL_INVULNERABLE))
        return 0.0f;
    float factor = _bg->GetFoes()->DamageTaken(victim, spell);
    if (Hero const* hero = Find(victim->GetGUID()))
        for (uint8 slot = 0; slot < 5; ++slot)
            if (hero->Info().abilities[slot] == BLT_AB_A01H && hero->learned[slot])
                factor *= 1.0f - Row(BLT_AB_A01H, hero->learned[slot]).tip[0] / 100.0f;
    if (int32 const lv = AuraAmount(victim, BLT_SPELL_A02O_BUFF))
        factor *= 1.0f - Row(BLT_AB_A02O, uint8(lv)).tip[1] / 100.0f;
    return std::max(0.0f, factor);
}

bool BltHeroLayer::PreventDeath(Unit* victim, uint32& damage)
{
    if (damage < victim->GetHealth())
        return false;
    if (_deathless.count(victim->GetGUID()))
    {
        victim->SetFullHealth();
        damage = std::min(damage, victim->GetHealth() - 1);
        return true;
    }
    Hero* hero = Find(victim->GetGUID());
    if (!hero)
        return false;
    uint8 lv = 0;
    for (uint8 slot = 0; slot < 5; ++slot)
        if (hero->Info().abilities[slot] == BLT_AB_A00A)
            lv = hero->learned[slot];
    uint32 const now = GameTime::GetGameTimeMS();
    if (!lv || now < hero->reincarnationReady)
        return ItemReincarnation(victim, *hero, damage);

    // Legacy of Numenor (Reincarnation): the fatal blow is survived; after the
    // WC3 revive delay he stands up whole. Invulnerable meanwhile.
    BltAbilityLevel const& row = Row(BLT_AB_A00A, lv);
    hero->reincarnationReady = now + uint32(row.cooldown * IN_MILLISECONDS);
    damage = victim->GetHealth() > 1 ? uint32(victim->GetHealth() - 1) : 0;
    Timed(victim, victim, BLT_SPELL_INVULNERABLE, std::max(1.0f, row.data[0]));
    Ground revive;
    revive.caster = victim->GetGUID();
    revive.target = victim->GetGUID();
    revive.kind = GROUND_HOT_UNIT;
    revive.left = uint32(std::max(1.0f, row.data[0]) * IN_MILLISECONDS);
    revive.period = revive.left;
    revive.amount = float(victim->GetMaxHealth());
    revive.ability = BLT_AB_A00A;
    revive.level = lv;
    _ground.push_back(revive);
    return true;
}

bool BltHeroLayer::CalculateMeleeDamage(Unit* attacker, Unit* victim, CalcDamageInfo* info)
{
    Hero* ah = Find(attacker->GetGUID());
    BltCreatureStats const* cs = ah ? nullptr : (attacker->ToCreature() ? CreatureStatsFor(attacker->GetEntry()) : nullptr);
    if (!ah && !cs)
        return false;

    // A ranged attacker's swing is a melee swing from its WC3 range (GetAttackRange),
    // so the client draws nothing in flight: fire its WC3 missile (arrow, spear, bolt...)
    // at the target with it. The helper is a visual-only dummy; the damage stays here.
    if (uint32 const missile = ah ? ah->Info().missileSpell : cs->missileSpell)
        attacker->CastSpell(victim, missile, true);

    for (uint8 i = 0; i < MAX_ITEM_PROTO_DAMAGES; ++i)
    {
        info->Damages[i].DamageSchoolMask = SPELL_SCHOOL_MASK_NORMAL;
        info->Damages[i].Damage = 0;
    }

    // Misses only come from abilities: Hot Spices and Subdue on the attacker.
    float miss = float(AuraAmount(attacker, BLT_SPELL_A01J_DEBUFF, EFFECT_0));
    if (Aura const* subdue = attacker->GetAura(BLT_SPELL_A00V_DEBUFF))
        if (Hero const* caster = Find(subdue->GetCasterGUID()))
            for (uint8 slot = 0; slot < 5; ++slot)
                if (caster->Info().abilities[slot] == BLT_AB_A00V && caster->learned[slot])
                    miss = std::max(miss, Row(BLT_AB_A00V, caster->learned[slot]).tip[0]);
    if (miss > 0.0f && roll_chance_f(miss))
    {
        info->HitOutCome = MELEE_HIT_MISS;
        info->HitInfo |= HITINFO_MISS;
        info->TargetState = VICTIMSTATE_INTACT;
        info->CleanDamage = 0;
        return true;
    }

    // Evasion, a hero's items' or the foe's own (WC3 shows it as a miss).
    Hero const* vh = Find(victim->GetGUID());
    float const evasion = vh ? vh->items.evasion * 100.0f : _bg->GetFoes()->Evasion(victim);
    if (evasion > 0.0f && roll_chance_f(evasion))
    {
        info->HitOutCome = MELEE_HIT_MISS;
        info->HitInfo |= HITINFO_MISS;
        info->TargetState = VICTIMSTATE_INTACT;
        info->CleanDamage = 0;
        return true;
    }

    float damage = 0.0f;
    bool crit = false;
    if (ah)
    {
        BltHeroInfo const& h = ah->Info();
        damage = h.dmgPlus + ah->Primary() + ah->items.damage + RollDice(h.dice, h.sides);
        // Orbs (and Sting): bonus damage on some or every attack.
        if (ah->items.orbDamage > 0.0f && roll_chance_f(ah->items.orbChance))
            damage += ah->items.orbDamage;
        // Item critical strike.
        if (ah->items.critChance > 0.0f && roll_chance_f(ah->items.critChance))
        {
            damage *= std::max(1.0f, ah->items.critMult);
            crit = true;
        }
        if (int32 const lv = AuraAmount(attacker, BLT_SPELL_A019_BUFF))
            damage += Row(BLT_AB_A019, uint8(lv)).data[2];
        // Flurry: every attack a critical strike.
        if (Aura const* flurry = attacker->GetAura(BLT_SPELL_A010_BUFF))
        {
            uint8 const lv = uint8(std::max(1, AuraAmount(attacker, BLT_SPELL_A010_BUFF)));
            BltAbilityLevel const& row = Row(BLT_AB_A010, lv);
            damage = damage * std::max(1.0f, row.tip[1]) + row.tip[2];
            crit = true;
            (void)flurry;
        }
        // Shadow Realm: the attack out of invisibility surprises its target and
        // a few more.
        if (int32 const lv = AuraAmount(attacker, BLT_SPELL_A00K_BUFF))
        {
            BltAbilityLevel const& row = Row(BLT_AB_A00K, uint8(lv));
            damage += row.data[2];
            uint32 extra = uint32(std::max(0.0f, row.tip[1]));
            for (Unit* other : EnemiesNear(attacker, victim->GetPosition(), 8.0f))
                if (other != victim && extra)
                {
                    --extra;
                    DealAbilityDamage(attacker, other, row.data[2], row.spell);
                }
            attacker->RemoveAurasDueToSpell(BLT_SPELL_A00K_BUFF);
        }
    }
    else
    {
        damage = cs->dmgPlus + RollDice(cs->dice, cs->sides);
        // The enemies' Damage Multiplier, by the number of heroes in play: the
        // hero factor against heroes, the unit factor against the rest.
        if (!DemolishExempt(attacker->GetEntry()) && !IsItemSummon(attacker) && roll_chance_f(kDemolishChance))
        {
            uint32 const lv = uint32(std::clamp<int32>(10 - int32(PowerHeroes()), 1, 9) - 1);
            damage *= vh ? kDemolishHeroes[lv] : kDemolishUnits[lv];
        }
    }
    // The foes' own: bash, roar, howl, command auras, critical strikes.
    _bg->GetFoes()->Swing(attacker, victim, damage, crit);

    // Aura of Courage on the attacker's side (the best one in range); Horn Call
    // doubles friendly damage.
    float courage = 0.0f;
    for (auto const& [guid, other] : _heroes)
        for (uint8 slot = 0; slot < 5; ++slot)
            if (other.Info().abilities[slot] == BLT_AB_A03G && other.learned[slot])
                if (Unit const* carrier = FindUnit(guid))
                    if (carrier->IsAlive() && carrier->IsWithinDist(attacker, AURA_RANGE) && !carrier->IsHostileTo(attacker))
                        courage = std::max(courage, Row(BLT_AB_A03G, other.learned[slot]).tip[0]);
    damage *= 1.0f + courage / 100.0f;
    // The Palantír's command aura (+20% damage to the allies near its bearer).
    damage *= 1.0f + ItemAura(attacker, &ItemBonus::commandAura, &ItemBonus::commandArea);
    if (attacker->HasAura(BLT_SPELL_A007_BUFF))
        damage *= 2.0f;
    // Swordsman's Fury weakens the enemies around it.
    if (int32 const pct = AuraAmount(attacker, BLT_SPELL_A05T_DEBUFF))
        damage *= std::max(0.0f, 1.0f - pct / 100.0f);

    uint8 armorType = 0;
    float const armor = ArmorOf(victim, armorType);
    damage *= kBltDamageBonus[AttackTypeOf(attacker)][armorType];
    damage *= ArmorFactor(armor);
    float const taken = DamageTakenFactor(victim, false);
    if (taken <= 0.0f)
    {
        uint32 nothing = 0;
        _bg->GetFoes()->Struck(attacker, victim, nothing, true);
        info->HitInfo |= HITINFO_NORMALSWING;
        info->TargetState = VICTIMSTATE_IS_IMMUNE;
        info->HitOutCome = MELEE_HIT_NORMAL;
        info->CleanDamage = 0;
        return true;
    }
    damage *= taken;

    uint32 dealt = uint32(std::max(0.0f, std::round(damage)));
    _bg->GetFoes()->Struck(attacker, victim, dealt, true);
    PreventDeath(victim, dealt);

    // Aura of Resolve counterattacks whoever hits a protected hero (the best
    // one in range, once; dealt on the layer's next update, not mid-swing).
    if (Find(victim->GetGUID()))
    {
        ObjectGuid thornsFrom;
        uint8 thornsLevel = 0;
        for (auto const& [guid, other] : _heroes)
            for (uint8 slot = 0; slot < 5; ++slot)
                if (other.Info().abilities[slot] == BLT_AB_A00D && other.learned[slot] > thornsLevel)
                    if (Unit const* carrier = FindUnit(guid))
                        if (carrier->IsAlive() && carrier->IsWithinDist(victim, AURA_RANGE) && !carrier->IsHostileTo(victim))
                        {
                            thornsFrom = guid;
                            thornsLevel = other.learned[slot];
                        }
        if (thornsLevel)
        {
            Ground thorns;
            thorns.caster = thornsFrom;
            thorns.target = attacker->GetGUID();
            thorns.kind = GROUND_DOT_UNIT;
            thorns.left = 1;
            thorns.period = 1;
            thorns.amount = Row(BLT_AB_A00D, thornsLevel).tip[1];
            thorns.ability = BLT_AB_A00D;
            thorns.level = thornsLevel;
            _ground.push_back(thorns);
        }
    }

    // Deadly Combat: more targets share part of the blow.
    if (ah)
        if (int32 const lv = AuraAmount(attacker, BLT_SPELL_A027_BUFF))
        {
            BltAbilityLevel const& row = Row(BLT_AB_A027, uint8(lv));
            uint32 extra = uint32(std::max(0.0f, row.tip[0]));
            float const each = extra ? dealt * (row.tip[1] / 100.0f) / extra : 0.0f;
            for (Unit* other : EnemiesNear(attacker, victim->GetPosition(), 6.0f))
                if (other != victim && extra)
                {
                    --extra;
                    Ground split;
                    split.caster = attacker->GetGUID();
                    split.target = other->GetGUID();
                    split.kind = GROUND_DOT_UNIT;
                    split.left = 1;
                    split.period = 1;
                    split.amount = each;
                    split.ability = BLT_AB_A027;
                    split.level = uint8(lv);
                    _ground.push_back(split);
                }
        }

    // Item life steal, or the Palantír's vampiric aura on an ally (the better one).
    float const lifeSteal = std::max(ah ? ah->items.lifeSteal : 0.0f,
        ItemAura(attacker, &ItemBonus::vampiricAura, &ItemBonus::vampiricArea));
    if (dealt && lifeSteal > 0.0f)
        _pendingHeals.push_back({ attacker->GetGUID(), dealt * lifeSteal, 34914 /*Vampiric Touch, for the log*/, 0 });

    info->Damages[0].Damage = dealt;
    info->HitOutCome = crit ? MELEE_HIT_CRIT : MELEE_HIT_NORMAL;
    info->HitInfo |= HITINFO_AFFECTS_VICTIM | (crit ? HITINFO_CRITICALHIT : 0);
    info->TargetState = VICTIMSTATE_HIT;
    info->CleanDamage = 0;
    if (dealt)
        info->ProcVictim |= PROC_FLAG_TAKEN_DAMAGE;
    return true;
}

void BltHeroLayer::DealAbilityDamage(Unit* caster, Unit* victim, float amount, uint32 spellId, bool attack)
{
    if (!caster || !victim || !victim->IsAlive() || amount <= 0.0f)
        return;
    uint8 armorType = 0;
    float const armor = ArmorOf(victim, armorType);
    // Spell damage meets the armor type's spell table; a WC3 attack (the
    // splash of Shadow Realm, Deadly Combat, Aura of Resolve) the attack's.
    float damage = amount * kBltDamageBonus[attack ? AttackTypeOf(caster) : uint8(BLT_ATTACK_SPELLS)][armorType];
    if (attack)
        damage *= ArmorFactor(armor);
    damage *= DamageTakenFactor(victim, !attack);
    // A hostile spell meets the hero's spell shield, immunity or reduction items.
    if (!attack && caster->IsHostileTo(victim) && ItemSpellDefense(victim, damage))
    {
        SpellNonMeleeDamage log(caster, victim, spellId, SPELL_SCHOOL_MASK_NORMAL);
        log.resist = uint32(std::max(1.0f, amount));
        caster->SendSpellNonMeleeDamageLog(&log);
        return;
    }
    uint32 dealt = uint32(std::max(0.0f, std::round(damage)));
    _bg->GetFoes()->Struck(caster, victim, dealt, attack);
    if (!dealt)
        return;
    PreventDeath(victim, dealt);
    if (!victim->IsInCombatWith(caster))
        victim->EngageWithTarget(caster);
    SpellNonMeleeDamage log(caster, victim, spellId, SPELL_SCHOOL_MASK_NORMAL);
    log.damage = dealt;
    caster->DealSpellDamage(&log, false);
    caster->SendSpellNonMeleeDamageLog(&log);
}

void BltHeroLayer::Heal(Unit* caster, Unit* target, float amount, uint32 spellId)
{
    if (!caster || !target || !target->IsAlive() || amount <= 0.0f)
        return;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
    HealInfo heal(caster, target, uint32(amount), info, SPELL_SCHOOL_MASK_HOLY);
    Unit::DealHeal(heal);
    caster->SendHealSpellLog(heal);
}

std::vector<Unit*> BltHeroLayer::EnemiesNear(Unit* caster, Position const& pos, float yards) const
{
    std::list<Unit*> list;
    float const reach = caster->GetExactDist2d(pos) + yards + 5.0f;
    Trinity::AnyUnitInObjectRangeCheck check(caster, reach);
    Trinity::UnitListSearcher<Trinity::AnyUnitInObjectRangeCheck> searcher(caster, list, check);
    Cell::VisitAllObjects(caster, searcher, reach);
    std::vector<Unit*> out;
    for (Unit* unit : list)
        if (unit != caster && unit->IsAlive() && caster->IsValidAttackTarget(unit)
            && unit->GetExactDist2d(pos) <= yards + unit->GetCombatReach())
            out.push_back(unit);
    return out;
}

std::vector<Unit*> BltHeroLayer::AlliesNear(Unit* caster, Position const& pos, float yards) const
{
    std::list<Unit*> list;
    float const reach = caster->GetExactDist2d(pos) + yards + 5.0f;
    Trinity::AnyUnitInObjectRangeCheck check(caster, reach);
    Trinity::UnitListSearcher<Trinity::AnyUnitInObjectRangeCheck> searcher(caster, list, check);
    Cell::VisitAllObjects(caster, searcher, reach);
    std::vector<Unit*> out;
    if (caster->GetExactDist2d(pos) <= yards)
        out.push_back(caster);
    for (Unit* unit : list)
        if (unit != caster && unit->IsAlive() && !caster->IsHostileTo(unit) && caster->IsFriendlyTo(unit)
            && unit->GetExactDist2d(pos) <= yards + unit->GetCombatReach())
            out.push_back(unit);
    return out;
}

void BltHeroLayer::Timed(Unit* caster, Unit* target, uint32 spell, float seconds, int32 bp0, int32 bp1) const
{
    if (!caster || !target || !spell || !target->IsAlive())
        return;
    target->RemoveAurasDueToSpell(spell);
    Aura* aura = caster->AddAura(spell, target);
    if (!aura)
        return;
    int32 const ms = seconds > 0.0f ? int32(seconds * IN_MILLISECONDS) : -1;
    aura->SetMaxDuration(ms);
    aura->SetDuration(ms);
    if (bp0)
        if (AuraEffect* eff = aura->GetEffect(EFFECT_0))
            eff->ChangeAmount(bp0);
    if (bp1)
        if (AuraEffect* eff = aura->GetEffect(EFFECT_1))
            eff->ChangeAmount(bp1);
}

// ------------------------------------------------------------------- abilities

void BltHeroLayer::OnAbilityCast(Unit* caster, uint32 spellId, Unit* target, Position const* dest)
{
    if (!caster)
        return;
    if (spellId == BLT_SPELL_LEARN)
    {
        if (Player* player = caster->ToPlayer())
        {
            SendState(player);
            SendLine(player, "LEARN");
        }
        return;
    }
    if (spellId == BLT_SPELL_ATTACK_MELEE || spellId == BLT_SPELL_ATTACK_RANGED)
    {
        if (target && caster->IsValidAttackTarget(target))
            caster->Attack(target, true);
        return;
    }

    auto const itr = SpellIndex().find(spellId);
    Hero* hero = Find(caster->GetGUID());
    if (itr == SpellIndex().end() || !hero)
        return;
    ExecuteAbility(caster, *hero, itr->second.ability, itr->second.level, target, dest);
}

void BltHeroLayer::ExecuteAbility(Unit* caster, Hero& hero, uint8 ability, uint8 level, Unit* target, Position const* dest)
{
    BltAbilityLevel const& row = Row(ability, level);
    float const* d = row.data;
    float const* tip = row.tip;
    Position const at = dest ? *dest : (target ? target->GetPosition() : caster->GetPosition());
    auto const dur = [&row](Unit const* unit)
    {
        return (IsWc3Hero(unit) || unit->GetTypeId() == TYPEID_PLAYER) && row.heroDuration > 0.0f ? row.heroDuration : row.duration;
    };
    auto const stun = [this, caster](Unit* unit, float seconds)
    {
        if (seconds > 0.0f)
            Timed(caster, unit, BLT_SPELL_STUN, seconds);
    };

    switch (ability)
    {
        case BLT_AB_A009: // Roundhouse Swing
            for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), row.area * Y))
                DealAbilityDamage(caster, enemy, d[0], row.spell);
            break;
        case BLT_AB_A01E: // Healing Hands: some now, the rest over the duration
        {
            Unit* ally = target ? target : caster;
            Heal(caster, ally, tip[0], row.spell);
            Timed(caster, ally, BLT_SPELL_A01E_BUFF, row.duration);
            Ground hot;
            hot.caster = caster->GetGUID();
            hot.target = ally->GetGUID();
            hot.kind = GROUND_HOT_UNIT;
            hot.left = uint32(std::max(1.0f, row.duration) * IN_MILLISECONDS);
            hot.amount = d[0] / std::max(1.0f, row.duration);
            hot.ability = ability;
            hot.level = level;
            _ground.push_back(hot);
            break;
        }
        case BLT_AB_A05T: // Swordsman's Fury (toggle)
            hero.fury = !hero.fury;
            hero.furyTick = 0;
            if (hero.fury)
                Timed(caster, caster, BLT_SPELL_A05T_BUFF, 0.0f, level);
            else
                caster->RemoveAurasDueToSpell(BLT_SPELL_A05T_BUFF);
            break;
        case BLT_AB_A05I: // Charge: through the enemies to the point, hitting and stunning each once
        case BLT_AB_A013: // Jump
        {
            float const maxRange = std::max(1.0f, row.range * Y);
            float dist = std::min(caster->GetExactDist2d(at), maxRange);
            float const angle = caster->GetAbsoluteAngle(at);
            Position to = caster->GetPosition();
            caster->MovePositionToFirstCollision(to, dist, angle - caster->GetOrientation());
            if (ability == BLT_AB_A05I)
            {
                Position const from = caster->GetPosition();
                for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), dist + 3.0f))
                {
                    // within 2.5 yd of the path
                    float const ex = enemy->GetPositionX() - from.GetPositionX();
                    float const ey = enemy->GetPositionY() - from.GetPositionY();
                    float const along = ex * std::cos(angle) + ey * std::sin(angle);
                    float const across = std::fabs(-ex * std::sin(angle) + ey * std::cos(angle));
                    if (along < -1.0f || along > dist + 1.0f || across > 2.5f + enemy->GetCombatReach())
                        continue;
                    DealAbilityDamage(caster, enemy, tip[0], row.spell);
                    stun(enemy, tip[1]);
                }
                caster->GetMotionMaster()->MoveCharge(to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(), 42.0f);
            }
            else
            {
                if (Player* player = caster->ToPlayer())
                {
                    // A knockback away from a point behind the jumper lands it on the spot.
                    float const speedZ = 10.0f;
                    float const flight = 2.0f * speedZ / 19.29f;
                    float const speedXY = dist / flight;
                    player->KnockbackFrom(caster->GetPositionX() - std::cos(angle), caster->GetPositionY() - std::sin(angle), speedXY, speedZ);
                }
                else
                    caster->GetMotionMaster()->MoveJump(to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(), angle, 20.0f, 10.0f);
                Timed(caster, caster, BLT_SPELL_INVULNERABLE, std::max(1.0f, tip[0]));
            }
            break;
        }
        case BLT_AB_A007: // Horn Call
        {
            float const seconds = std::max(1.0f, row.duration);
            Timed(caster, caster, BLT_SPELL_INVULNERABLE, seconds);
            for (auto const& [guid, other] : _heroes)
                if (Unit* ally = FindUnit(guid))
                    if (ally->IsAlive() && !ally->IsHostileTo(caster))
                        Timed(caster, ally, BLT_SPELL_A007_BUFF, seconds, level);
            float const yards = (caster->IsOutdoors() ? 1200.0f : 768.0f) * Y;
            for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), yards))
            {
                Timed(caster, enemy, BLT_SPELL_A007_DEBUFF, seconds, level);
                if (Creature* creature = enemy->ToCreature())
                {
                    creature->GetThreatManager().AddThreat(caster, 1000000.0f, nullptr, true, true);
                    if (creature->AI())
                        creature->AI()->AttackStart(caster);
                }
            }
            break;
        }
        case BLT_AB_A010: // Flurry
            Timed(caster, caster, BLT_SPELL_A010_BUFF, std::max(1.0f, tip[0]), level);
            ApplyStats(caster, hero);
            break;
        case BLT_AB_A00K: // Shadow Realm
            Timed(caster, caster, BLT_SPELL_A00K_BUFF, row.duration, level);
            caster->CombatStop();
            break;
        case BLT_AB_A06A: // Gollum: Smeagol, a companion at Frodo's level
        {
            Map* map = caster->GetMap();
            for (auto itr = _heroes.begin(); itr != _heroes.end();)
            {
                if (!itr->second.isPlayer && itr->second.index == kBltPlayableHeroes)
                {
                    if (Creature* old = map->GetCreature(itr->first))
                        old->DespawnOrUnsummon();
                    itr = _heroes.erase(itr);
                }
                else
                    ++itr;
            }
            if (TempSummon* smeagol = map->SummonCreature(kBltHeroes[kBltPlayableHeroes].creatureEntry, at, nullptr, 0, caster))
            {
                Hero& gollum = _heroes[smeagol->GetGUID()];
                gollum.guid = smeagol->GetGUID();
                gollum.index = kBltPlayableHeroes;
                gollum.level = hero.level;
                gollum.xp = hero.xp;
                smeagol->SetFaction(caster->GetFaction());
                smeagol->RemoveNpcFlag(UNIT_NPC_FLAG_GOSSIP);
                smeagol->SetReactState(REACT_AGGRESSIVE);
                smeagol->SetLevel(gollum.level);
                ApplyStats(smeagol, gollum);
                smeagol->SetFullHealth();
                smeagol->GetMotionMaster()->MoveFollow(caster, 2.0f, ChaseAngle(float(M_PI)));
            }
            break;
        }
        case BLT_AB_A019: // For the Shire!
        {
            Timed(caster, caster, BLT_SPELL_A019_BUFF, row.duration, level);
            Timed(caster, caster, BLT_SPELL_INVULNERABLE, 0.5f);
            for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), 1000.0f * Y))
                stun(enemy, tip[3] > 0.0f ? tip[3] : 10.0f);
            ApplyStats(caster, hero);
            break;
        }
        case BLT_AB_A02M: // Light of Valinor (Gandalf)
        case BLT_AB_A03Y: // Light of Valinor (Mithrandir)
        {
            uint32 const debuff = ability == BLT_AB_A02M ? BLT_SPELL_A02M_DEBUFF : BLT_SPELL_A03Y_DEBUFF;
            float const seconds = std::max(1.0f, row.duration);
            for (Unit* enemy : EnemiesNear(caster, at, row.area * Y))
            {
                DealAbilityDamage(caster, enemy, tip[0], row.spell);
                Timed(caster, enemy, debuff, seconds, level);
                Ground dot;
                dot.caster = caster->GetGUID();
                dot.target = enemy->GetGUID();
                dot.kind = GROUND_DOT_UNIT;
                dot.left = uint32(seconds * IN_MILLISECONDS);
                dot.amount = tip[1] / seconds;
                dot.ability = ability;
                dot.level = level;
                _ground.push_back(dot);
            }
            break;
        }
        case BLT_AB_A003: // Chain Lightning
        case BLT_AB_A03Z:
        {
            Unit* current = target;
            float amount = d[0];
            uint32 jumps = uint32(std::max(1.0f, d[1]));
            std::vector<ObjectGuid> hit;
            while (current && jumps--)
            {
                DealAbilityDamage(caster, current, amount, row.spell);
                hit.push_back(current->GetGUID());
                amount *= std::max(0.0f, 1.0f - d[2]);
                Unit* next = nullptr;
                float best = 0.0f;
                for (Unit* enemy : EnemiesNear(caster, current->GetPosition(), row.area * Y))
                {
                    if (std::find(hit.begin(), hit.end(), enemy->GetGUID()) != hit.end())
                        continue;
                    float const dist = enemy->GetExactDist2d(current);
                    if (!next || dist < best)
                    {
                        next = enemy;
                        best = dist;
                    }
                }
                current = next;
            }
            break;
        }
        case BLT_AB_A008: // Flame of Arnor (Rain of Fire)
        {
            Ground fire;
            fire.caster = caster->GetGUID();
            fire.pos = at;
            fire.kind = GROUND_DAMAGE_AREA;
            fire.left = uint32(std::max(1.0f, row.duration) * IN_MILLISECONDS);
            fire.radius = row.area * Y;
            fire.amount = tip[0];
            fire.ability = ability;
            fire.level = level;
            _ground.push_back(fire);
            break;
        }
        case BLT_AB_A001: // Shield of Manwe
        case BLT_AB_A06H: // Daybreak's shield part
            Timed(caster, caster, BLT_SPELL_INVULNERABLE, std::max(1.0f, row.duration));
            Timed(caster, caster, ability == BLT_AB_A001 ? BLT_SPELL_A001_BUFF : BLT_SPELL_A06H_BUFF, std::max(1.0f, row.duration), level);
            if (ability == BLT_AB_A06H)
            {
                // Laurelin's light: a share of every foe's health, then more each second.
                for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), 2000.0f * Y))
                    DealAbilityDamage(caster, enemy, enemy->GetMaxHealth() * 0.02f * level + 100.0f * level, row.spell);
                Ground sun;
                sun.caster = caster->GetGUID();
                sun.target = caster->GetGUID();
                sun.kind = GROUND_DAMAGE_AREA;
                sun.left = uint32(std::max(1.0f, row.duration) * IN_MILLISECONDS);
                sun.radius = 2000.0f * Y;
                sun.amount = 50.0f * level;
                sun.ability = ability;
                sun.level = level;
                _ground.push_back(sun);
            }
            break;
        case BLT_AB_A01O: // Axe Throw (Storm Bolt)
            if (target)
            {
                DealAbilityDamage(caster, target, d[0], row.spell);
                stun(target, dur(target));
            }
            break;
        case BLT_AB_A01N: // Ground Slam (Thunder Clap)
            for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), row.area * Y))
            {
                DealAbilityDamage(caster, enemy, d[0], row.spell);
                Timed(caster, enemy, BLT_SPELL_A01N_DEBUFF, dur(enemy), -int32(d[1] * 100.0f), -int32(d[2] * 100.0f));
            }
            break;
        case BLT_AB_A02O: // Dwarven Fury
            Timed(caster, caster, BLT_SPELL_A02O_BUFF, tip[2] > 0.0f ? tip[2] : row.duration, level);
            ApplyStats(caster, hero);
            break;
        case BLT_AB_A02J: // Vengeance of Moria (Locust Swarm)
        {
            Ground swarm;
            swarm.caster = caster->GetGUID();
            swarm.target = caster->GetGUID();
            swarm.kind = GROUND_SWARM;
            swarm.left = uint32(std::max(1.0f, row.duration) * IN_MILLISECONDS);
            swarm.period = 250;
            swarm.radius = row.area * Y;
            // The stock ability's damage lives on its locust unit; the map's
            // version only says "massive". 20 x DataA a strike, four a second.
            swarm.amount = d[0] * 20.0f;
            swarm.ability = ability;
            swarm.level = level;
            _ground.push_back(swarm);
            break;
        }
        case BLT_AB_A063: // Sword Slash (Acid Bomb: DataD = primary damage)
            if (target)
            {
                DealAbilityDamage(caster, target, d[3], row.spell);
                if (target->IsAlive())
                    Timed(caster, target, BLT_SPELL_A063_DEBUFF, dur(target), int32(d[0] * 100.0f), int32(d[1] * 100.0f));
            }
            break;
        case BLT_AB_A02K: // Volley: a line of arrows toward the point
        {
            float const length = std::max(1.0f, d[2] * Y);
            float const width = std::max(1.0f, d[3] * Y);
            float const angle = caster->GetAbsoluteAngle(at);
            float left = d[1] > 0.0f ? d[1] : 1e9f;
            Position const from = caster->GetPosition();
            for (Unit* enemy : EnemiesNear(caster, from, length + 2.0f))
            {
                float const ex = enemy->GetPositionX() - from.GetPositionX();
                float const ey = enemy->GetPositionY() - from.GetPositionY();
                float const along = ex * std::cos(angle) + ey * std::sin(angle);
                float const across = std::fabs(-ex * std::sin(angle) + ey * std::cos(angle));
                if (along < 0.0f || along > length || across > width + enemy->GetCombatReach() || left <= 0.0f)
                    continue;
                float const amount = std::min(d[0], left);
                left -= amount;
                DealAbilityDamage(caster, enemy, amount, row.spell);
            }
            break;
        }
        case BLT_AB_A05P: // Hail of Arrows (Cluster Rockets)
        {
            float left = d[3] > 0.0f ? d[3] : 1e9f;
            for (Unit* enemy : EnemiesNear(caster, at, row.area * Y))
            {
                if (left <= 0.0f)
                    break;
                float const amount = std::min(tip[0], left);
                left -= amount;
                DealAbilityDamage(caster, enemy, amount, row.spell);
                stun(enemy, dur(enemy));
            }
            break;
        }
        case BLT_AB_A060: // Shadow Dance: dart from foe to foe
        {
            float const L = float(level);
            float const yards = (500.0f + 15.0f * std::pow(1.5f, L)) * Y;
            float const damage = hero.Str() + hero.Agi() + 150.0f * L - (10.0f * L * L - 20.0f);
            uint32 count = 2 + level;
            Unit* last = nullptr;
            for (Unit* enemy : EnemiesNear(caster, caster->GetPosition(), yards))
            {
                if (!count--)
                    break;
                DealAbilityDamage(caster, enemy, damage, row.spell);
                last = enemy;
            }
            if (last)
            {
                Position behind = last->GetPosition();
                last->MovePositionToFirstCollision(behind, last->GetCombatReach() + 1.0f, float(M_PI));
                caster->NearTeleportTo(behind.GetPositionX(), behind.GetPositionY(), behind.GetPositionZ(), behind.GetAbsoluteAngle(last));
            }
            break;
        }
        case BLT_AB_A027: // Deadly Combat
            Timed(caster, caster, BLT_SPELL_A027_BUFF, row.duration, level);
            break;
        case BLT_AB_A05X: // Bomb (Acid Bomb: DataD = primary, DataE = secondary damage)
            if (target)
            {
                DealAbilityDamage(caster, target, d[3], row.spell);
                for (Unit* enemy : EnemiesNear(caster, target->GetPosition(), row.area * Y))
                {
                    if (enemy != target)
                        DealAbilityDamage(caster, enemy, d[4], row.spell);
                    if (enemy->IsAlive())
                        Timed(caster, enemy, BLT_SPELL_A05X_DEBUFF, dur(enemy), int32(d[0] * 100.0f), int32(d[1] * 100.0f));
                }
            }
            break;
        case BLT_AB_A01J: // Hot Spices
        {
            Ground spices;
            spices.caster = caster->GetGUID();
            spices.pos = at;
            spices.kind = GROUND_SPICES;
            spices.left = uint32((tip[2] > 0.0f ? tip[2] : 15.0f) * IN_MILLISECONDS);
            spices.radius = row.area * Y;
            spices.amount = tip[0];
            spices.cap = tip[1];             // miss chance
            spices.ability = ability;
            spices.level = level;
            _ground.push_back(spices);
            break;
        }
        case BLT_AB_A053: // Healing Food: a cooking fire healing friends nearby
        {
            Ground food;
            food.caster = caster->GetGUID();
            food.pos = at;
            food.kind = GROUND_HEAL_AREA;
            food.left = uint32(std::max(1.0f, row.duration) * IN_MILLISECONDS);
            food.radius = 800.0f * Y;
            food.amount = tip[0] / std::max(1.0f, row.duration);
            food.ability = ability;
            food.level = level;
            _ground.push_back(food);
            break;
        }
        case BLT_AB_A00V: // Subdue: misses and a slow
            for (Unit* enemy : EnemiesNear(caster, at, std::max(row.area, 250.0f) * Y))
                Timed(caster, enemy, BLT_SPELL_A00V_DEBUFF, tip[2] > 0.0f ? tip[2] : 15.0f, -int32(tip[1]), 0);
            break;
        default:
            // Passives (Attribute Bonus, Shield Mastery, the auras, Legacy of
            // Numenor, Master Marksman) act through the hooks.
            break;
    }
}

void BltHeroLayer::UpdateGround(uint32 diff)
{
    // A tick can kill, and a death can add effects (Aura of Resolve, a revive) or end
    // the run, which clears them all: the list is worked off beside the member.
    std::vector<Ground> working;
    working.swap(_ground);
    std::vector<Ground> kept;
    kept.reserve(working.size());
    for (Ground& g : working)
    {
        if (_ended)
            break;
        Unit* caster = FindUnit(g.caster);
        uint32 const step = std::min(diff, g.left);
        g.left -= step;
        g.timer += step;
        bool const done = g.left == 0;
        if (caster && (g.timer >= g.period || done))
        {
            uint32 const ticks = std::max<uint32>(1, g.timer / std::max<uint32>(1, g.period));
            g.timer = 0;
            BltAbilityLevel const& row = Row(g.ability, g.level);
            Unit* bound = g.target.IsEmpty() ? nullptr : FindUnit(g.target);
            Position const center = bound ? bound->GetPosition() : g.pos;
            for (uint32 t = 0; t < ticks; ++t)
                switch (g.kind)
                {
                    case GROUND_DOT_UNIT:
                        if (bound)
                            DealAbilityDamage(caster, bound, g.amount, row.spell, g.ability == BLT_AB_A00D || g.ability == BLT_AB_A027);
                        break;
                    case GROUND_HOT_UNIT:
                        if (bound)
                            Heal(caster, bound, g.amount, row.spell);
                        break;
                    case GROUND_DAMAGE_AREA:
                        for (Unit* enemy : EnemiesNear(caster, center, g.radius))
                            DealAbilityDamage(caster, enemy, g.amount, row.spell);
                        if (g.ability == BLT_AB_A06H)
                            for (Unit* ally : AlliesNear(caster, center, g.radius))
                                Heal(caster, ally, g.amount, row.spell);
                        break;
                    case GROUND_HEAL_AREA:
                        for (Unit* ally : AlliesNear(caster, center, g.radius))
                            Heal(caster, ally, g.amount, row.spell);
                        break;
                    case GROUND_SPICES:
                        for (Unit* enemy : EnemiesNear(caster, center, g.radius))
                        {
                            DealAbilityDamage(caster, enemy, g.amount, row.spell);
                            Timed(caster, enemy, BLT_SPELL_A01J_DEBUFF, 2.0f, int32(g.cap));
                        }
                        break;
                    case GROUND_SWARM:
                    {
                        std::vector<Unit*> enemies = EnemiesNear(caster, center, g.radius);
                        if (!enemies.empty())
                            DealAbilityDamage(caster, Trinity::Containers::SelectRandomContainerElement(enemies), g.amount, row.spell);
                        break;
                    }
                    default:
                        break;
                }
        }
        if (!done && caster)
            kept.push_back(g);
    }
    if (_ended)
    {
        _ground.clear();
        return;
    }
    // New effects made meanwhile start on the next update.
    _ground.insert(_ground.begin(), kept.begin(), kept.end());
}

// ------------------------------------------------------------------- picking

void BltHeroLayer::FaceGate()
{
    for (ObjectGuid guid : _pickUnits)
        if (Unit* unit = FindUnit(guid))
            unit->SetFacingTo(GATE_FACING);
}

void BltHeroLayer::SpawnPickUnits()
{
    Map* map = FindMap();
    if (!map)
        return;
    for (uint8 i = 0; i < kBltPlayableHeroes; ++i)
    {
        BltHeroInfo const& info = kBltHeroes[i];
        if (HeroOfIndex(i) != -1 || (!_pickUnits[i].IsEmpty() && map->GetCreature(_pickUnits[i])))
            continue;
        // From just above the WC3 ground, as the event engine's SpawnUnit: from
        // high up the search lands on the collision-only LOS boxes over the floor.
        float z = map->GetHeight(info.x, info.y, info.z + 4.0f, true, 40.0f);
        if (z <= INVALID_HEIGHT)
            z = info.z;
        if (TempSummon* unit = map->SummonCreature(info.creatureEntry, Position(info.x, info.y, z, info.o)))
        {
            unit->SetHomePosition(info.x, info.y, z, info.o);
            unit->SetReactState(REACT_PASSIVE);
            _pickUnits[i] = unit->GetGUID();
        }
    }
    if (_randomUnit.IsEmpty() || !map->GetCreature(_randomUnit))
    {
        float z = map->GetHeight(kBltRandomHeroSpot[0], kBltRandomHeroSpot[1], kBltRandomHeroSpot[3] + 4.0f, true, 40.0f);
        if (z <= INVALID_HEIGHT)
            z = kBltRandomHeroSpot[3];
        if (TempSummon* unit = map->SummonCreature(BLT_NPC_RANDOM_HERO, Position(kBltRandomHeroSpot[0], kBltRandomHeroSpot[1], z, kBltRandomHeroSpot[2])))
        {
            unit->SetReactState(REACT_PASSIVE);
            _randomUnit = unit->GetGUID();
        }
    }
}

void BltHeroLayer::HandleUnitClick(Player* player, Creature* unit)
{
    if (!player || !unit)
        return;
    PickState& state = _picks[player->GetGUID()];
    int32 index = unit->GetGUID() == _randomUnit ? -2 : HeroIndexOfEntry(unit->GetEntry());
    if (index == -1)
        return;

    // Mid-run a companion can be taken over by a player who is choosing.
    if (_started && !state.choosing)
        return;

    uint32 const now = GameTime::GetGameTimeMS();
    bool const second = state.lastUnit == unit->GetGUID() && now - state.lastClick <= DOUBLE_CLICK;
    state.lastUnit = unit->GetGUID();
    state.lastClick = now;
    if (!second)
    {
        SendLine(player, index == -2 ? std::string("INFO:RANDOM") : "INFO:" + std::string(kBltHeroes[index].code));
        ChatHandler(player->GetSession()).PSendSysMessage("%s - click again to choose.",
            index == -2 ? "Random Hero" : kBltHeroes[index].properName);
        return;
    }
    state.lastUnit.Clear();
    if (index == -2)
    {
        std::vector<uint8> const free = FreeHeroes();
        if (free.empty())
            return;
        index = Trinity::Containers::SelectRandomContainerElement(free);
    }
    Pick(player, uint8(index));
}

void BltHeroLayer::Pick(Player* player, uint8 index)
{
    if (!player || index >= kBltPlayableHeroes)
        return;
    if (Find(player->GetGUID()))
        return;
    int32 const owner = HeroOfIndex(index);
    if (owner == 1)
    {
        ChatHandler(player->GetSession()).PSendSysMessage("%s is taken.", kBltHeroes[index].properName);
        return;
    }
    uint32 const now = GameTime::GetGameTimeMS();
    if (_releaseAt[index] > now)
        return;
    _releaseAt[index] = 0;

    Map* map = FindMap();
    Position spot(kBltHeroes[index].x, kBltHeroes[index].y, player->GetPositionZ(), kBltHeroes[index].o);
    // Once the run is on the start chamber is behind everyone: a new hero steps in
    // where the player stands (the checkpoint they were raised at).
    if (_started)
        spot = player->GetPosition();
    // A companion taken over: the player steps into its place.
    if (owner == 2)
        for (auto itr = _heroes.begin(); itr != _heroes.end(); ++itr)
            if (!itr->second.isPlayer && itr->second.index == index)
            {
                if (Creature* companion = map ? map->GetCreature(itr->first) : nullptr)
                {
                    spot = companion->GetPosition();
                    companion->DespawnOrUnsummon();
                }
                _heroes.erase(itr);
                break;
            }
    if (Creature* unit = (map && !_pickUnits[index].IsEmpty()) ? map->GetCreature(_pickUnits[index]) : nullptr)
    {
        if (!_started)
        {
            // Where he stood, looking at the gate (WC3 turns every picked hero to kG).
            spot = unit->GetPosition();
            spot.SetOrientation(GATE_FACING);
        }
        unit->DespawnOrUnsummon();
    }
    _pickUnits[index].Clear();

    Hero& hero = _heroes[player->GetGUID()];
    hero = Hero();
    hero.guid = player->GetGUID();
    hero.isPlayer = true;
    hero.index = index;
    PickState& state = _picks[player->GetGUID()];
    state.choosing = false;
    state.wantsNew = false;
    player->RemoveAurasDueToSpell(BLT_SPELL_CHOOSING);
    GiveStartingItems(player, hero);
    Dress(player, hero, true);
    player->NearTeleportTo(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), spot.GetOrientation());
    TC_LOG_INFO("bg.battleground", "BattlegroundBLT: {} picked {}.", player->GetName(), kBltHeroes[index].properName);
}

void BltHeroLayer::Dress(Player* player, Hero& hero, bool full)
{
    BltHeroInfo const& info = hero.Info();
    std::vector<uint32> spells;
    std::vector<std::pair<uint8, uint32>> buttons;
    for (uint8 slot = 0; slot < 5; ++slot)
    {
        uint8 const ab = info.abilities[slot];
        if (ab == NO_ABILITY || !hero.learned[slot])
            continue;
        uint32 const spell = Row(ab, hero.learned[slot]).spell;
        spells.push_back(spell);
        if (slot < 4 && kBltAbilities[ab].kind != BLT_KIND_PASSIVE)
            buttons.emplace_back(slot, spell);
    }
    // Bar 1 holds only the four hero abilities (Z X C V). The owner (12-16): learn
    // by clicking in the CENTURION_Balin frame, attack by right-clicking as in WoW
    // (ranged heroes swing from their WC3 range through BltHero::GetAttackRange).
    // The WC3 inventory is the layer's own (BattlegroundBLTItems.cpp), drawn by
    // the addon; the WoW backpack stays empty.
    if (!AllStar::ApplyCodePersona(player, spells, buttons, {}))
    {
        TC_LOG_ERROR("bg.battleground", "BattlegroundBLT: could not put {} on {}.", info.properName, player->GetName());
        return;
    }

    player->SetLevel(hero.level);
    player->SetFreeTalentPoints(0);
    player->SetPowerType(POWER_MANA);
    // Native too, so a RestoreDisplayId (an aura ending) keeps the hero's WC3
    // model; the persona's Restore runs InitDisplayIds, which puts the race back.
    player->SetNativeDisplayId(info.display);
    player->SetDisplayId(info.display);
    player->SetObjectScale(info.scale);
    uint32 const floor = XpForLevel(hero.level);
    player->SetUInt32Value(PLAYER_XP, hero.xp - std::min(hero.xp, floor));
    player->SetUInt32Value(PLAYER_NEXT_LEVEL_XP, std::max<uint32>(1, XpForLevel(std::min<uint8>(hero.level + 1, kBltMaxHeroLevel)) - floor));
    RecalcItems(player);
    SendInventory(player);
    ApplyStats(player, hero);
    if (full)
    {
        player->SetFullHealth();
        player->SetPower(POWER_MANA, player->GetMaxPower(POWER_MANA));
    }
    SendState(player);
}

void BltHeroLayer::Undress(Player* player)
{
    // Choosing: nothing of theirs and no hero - an empty persona, held still
    // once the run is on (the picker is the addon's).
    if (player->IsAlive())
        AllStar::ApplyCodePersona(player, {}, {}, {});
    PickState& state = _picks[player->GetGUID()];
    state.choosing = true;
    if (_started && player->IsAlive())
        Timed(player, player, BLT_SPELL_CHOOSING, 0.0f);
    SendLine(player, "NONE");
    std::string list;
    for (uint8 index : FreeHeroes())
        list += (list.empty() ? "" : ",") + std::string(kBltHeroes[index].code);
    SendLine(player, "PICKER:" + list);
}

void BltHeroLayer::Repick(Player* player)
{
    Hero* hero = player ? Find(player->GetGUID()) : nullptr;
    if (!hero)
        return;
    if (hero->level > 3 || hero->died)
    {
        ChatHandler(player->GetSession()).PSendSysMessage("You can only repick before level 4 and before your hero has died.");
        return;
    }
    uint8 const index = hero->index;
    _heroes.erase(player->GetGUID());
    if (!_started)
        SpawnPickUnits();
    else if (index < kBltPlayableHeroes)
        _pickUnits[index].Clear();
    Undress(player);
}

void BltHeroLayer::HandleRequest(Player* player, std::string_view request)
{
    if (!player)
        return;
    for (std::string_view prefix : { "USE:", "SELL:", "DROP:", "SWAP:", "BUY:" })
        if (request.substr(0, prefix.size()) == prefix)
        {
            HandleItemRequest(player, request);
            return;
        }
    if (request == "INV")
    {
        HandleItemRequest(player, request);
        return;
    }
    if (request.substr(0, 6) == "LEARN:")
    {
        if (Hero* hero = Find(player->GetGUID()))
            if (Optional<uint8> slot = Trinity::StringTo<uint8>(request.substr(6)))
                Learn(player, *hero, *slot);
    }
    else if (request.substr(0, 5) == "PICK:")
    {
        PickState const& state = _picks[player->GetGUID()];
        if (_started && !state.choosing)
            return;
        std::string_view const code = request.substr(5);
        if (code == "RANDOM")
        {
            std::vector<uint8> const free = FreeHeroes();
            if (!free.empty())
                Pick(player, Trinity::Containers::SelectRandomContainerElement(free));
            return;
        }
        for (uint8 i = 0; i < kBltPlayableHeroes; ++i)
            if (code == kBltHeroes[i].code)
                Pick(player, i);
    }
    else if (request == "SAME")
        _picks[player->GetGUID()].wantsNew = false;
    else if (request == "NEW")
    {
        PickState& state = _picks[player->GetGUID()];
        // The death dialog's answer: a living hero is not given up (the picker only
        // opens on the revive, so the player would be left with no hero at all).
        if (player->IsAlive())
        {
            SendLine(player, state.choosing ? "NONE" : "ERR:Your hero already stands.");
            return;
        }
        state.wantsNew = true;
        if (Hero* hero = Find(player->GetGUID()))
        {
            _releaseAt[hero->index] = GameTime::GetGameTimeMS() + RELEASE_DELAY;
            _heroes.erase(player->GetGUID());
        }
    }
    else if (request == "REPICK")
        Repick(player);
    else if (request == "FOG")
        _bg->GetFog()->Listen(player);
    else if (request == "STATE")
    {
        SendState(player);
        if (_purses.count(player->GetGUID()))
            SendInventory(player);
        if (_picks[player->GetGUID()].choosing && !Find(player->GetGUID()))
            Undress(player);
    }
}

bool BltHeroLayer::ToggleDeathless(Player* player)
{
    if (_deathless.erase(player->GetGUID()))
        return false;
    _deathless.insert(player->GetGUID());
    return true;
}

std::string BltHeroLayer::Describe() const
{
    std::string line = "companions:";
    for (auto const& [guid, hero] : _heroes)
        if (!hero.isPlayer)
        {
            Unit const* unit = FindUnit(guid);
            line += Trinity::StringFormat(" {} (level {}, {}/{}{})", hero.Info().properName, hero.level, unit ? unit->GetHealth() : 0,
                unit ? unit->GetMaxHealth() : 0, unit && unit->IsInCombat() ? ", fighting" : "");
        }
    return line;
}

bool BltHeroLayer::RaiseTo(Player* player, uint8 level)
{
    Hero* hero = Find(player->GetGUID());
    if (!hero)
        return false;
    while (hero->level < std::min<uint8>(level, kBltMaxHeroLevel))
        AddXp(player, *hero, 200);
    return true;
}

// ------------------------------------------------------------------- the run

void BltHeroLayer::OnPlayerAdded(Player* player)
{
    if (!player)
        return;
    if (Hero* hero = Find(player->GetGUID()))
    {
        // A relog into the run: the hero goes back on.
        if (player->IsAlive())
            Dress(player, *hero, false);
        return;
    }
    Undress(player);
    if (_purses.count(player->GetGUID()))
        SendInventory(player);
}

void BltHeroLayer::OnPlayerRemoved(ObjectGuid guid, bool left)
{
    // The hero is kept for a relog; the persona came off with the leave.
    _picks.erase(guid);
    if (!left)
        return;
    // Gone for good: the hero is free again and no longer counts as one in play.
    if (Hero const* hero = Find(guid))
    {
        for (ObjectGuid const summon : hero->summons)
            if (Unit* unit = FindUnit(summon))
                if (Creature* creature = unit->ToCreature())
                    creature->DespawnOrUnsummon();
        _releaseAt[hero->index] = GameTime::GetGameTimeMS() + RELEASE_DELAY;
        _heroes.erase(guid);
    }
    _purses.erase(guid);
}

void BltHeroLayer::OnDoorsOpen()
{
    _started = true;
    Map* map = FindMap();

    // Anyone still without a hero gets a random free one.
    for (auto& [guid, state] : _picks)
        if (!Find(guid))
            if (Player* player = FindPlayer(guid))
            {
                std::vector<uint8> free = FreeHeroes();
                for (auto itr = free.begin(); itr != free.end();)
                    itr = HeroOfIndex(*itr) == 2 ? free.erase(itr) : itr + 1;
                if (!free.empty())
                    Pick(player, Trinity::Containers::SelectRandomContainerElement(free));
            }

    // The heroes nobody picked fight beside the party.
    for (uint8 i = 0; i < kBltPlayableHeroes; ++i)
        if (HeroOfIndex(i) == -1)
            MakeCompanion(i);

    if (map)
        if (Creature* random = map->GetCreature(_randomUnit))
            random->DespawnOrUnsummon();
    _randomUnit.Clear();
    SettleStartGold();
}

void BltHeroLayer::MakeCompanion(uint8 index)
{
    Map* map = FindMap();
    if (!map)
        return;
    Creature* unit = _pickUnits[index].IsEmpty() ? nullptr : map->GetCreature(_pickUnits[index]);
    if (!unit)
        return;
    _pickUnits[index].Clear();

    // The party's side: whatever the players are.
    uint32 faction = 0;
    for (auto const& [guid, hero] : _heroes)
        if (hero.isPlayer)
            if (Player* player = FindPlayer(guid))
            {
                faction = player->GetFaction();
                break;
            }
    if (!faction)
        for (auto const& [guid, state] : _picks)
            if (Player* player = FindPlayer(guid))
            {
                faction = player->GetFaction();
                break;
            }
    if (faction)
        unit->SetFaction(faction);
    unit->RemoveNpcFlag(UNIT_NPC_FLAG_GOSSIP);
    unit->SetReactState(REACT_AGGRESSIVE);

    Hero& hero = _heroes[unit->GetGUID()];
    hero = Hero();
    hero.guid = unit->GetGUID();
    hero.index = index;
    CompanionLearn(unit, hero);
    unit->SetLevel(hero.level);
    ApplyStats(unit, hero);
    unit->SetFullHealth();
    unit->SetPower(POWER_MANA, unit->GetMaxPower(POWER_MANA));
}

// WC3 sends the AI heroes away once the Cave Troll is dead: their XP is shared out,
// each empty place pays 5000 gold, and their heroes can be picked again. That suits
// a full party; one to three players keep their companions to the end.
void BltHeroLayer::DismissCompanions()
{
    std::vector<ObjectGuid> players, companions;
    for (auto const& [guid, hero] : _heroes)
        (hero.isPlayer ? players : companions).push_back(guid);
    if (players.size() < 4 || companions.empty())
        return;

    uint32 xp = 0;
    for (ObjectGuid guid : companions)
    {
        xp += _heroes[guid].xp;
        if (Unit* unit = FindUnit(guid))
            if (Creature* creature = unit->ToCreature())
                creature->DespawnOrUnsummon(2s);
        _heroes.erase(guid);
    }
    uint32 const gold = 5000 * uint32(companions.size()) / uint32(players.size());
    for (ObjectGuid guid : players)
        if (Player* player = FindPlayer(guid))
        {
            AddGold(player, int32(gold));
            ChatHandler(player->GetSession()).PSendSysMessage("|cffffcc00+%u gold|r", gold);
            if (Hero* hero = Find(guid))
                AddXp(player, *hero, xp / uint32(players.size()));
        }
    _bg->SendTextToAll("The others stay behind to guard the tomb. You go on without them.");
}

void BltHeroLayer::CompanionLearn(Creature* creature, Hero& hero)
{
    // The ultimate the moment it opens, then the lowest-level ability, then
    // Attribute Bonus.
    while (hero.FreePoints())
    {
        uint8 pick = 0xFF;
        if (CanLearn(hero, 3))
            pick = 3;
        else
        {
            uint8 lowest = 0xFF;
            for (uint8 slot = 0; slot < 3; ++slot)
                if (CanLearn(hero, slot) && hero.learned[slot] < lowest)
                {
                    lowest = hero.learned[slot];
                    pick = slot;
                }
            if (pick == 0xFF && CanLearn(hero, 4))
                pick = 4;
        }
        if (pick == 0xFF)
            break;
        Learn(creature, hero, pick);
    }
}

void BltHeroLayer::UpdateCompanion(Creature* creature, Hero& hero, uint32 diff)
{
    if (!creature->IsAlive())
        return;
    CompanionLearn(creature, hero);
    for (uint32& cd : hero.cooldown)
        cd = cd > diff ? cd - diff : 0;

    hero.aiTimer += diff;
    if (hero.aiTimer < 1000)
        return;
    hero.aiTimer = 0;

    Unit* victim = creature->GetVictim();
    if (!victim)
    {
        // Keep up with the nearest living player hero.
        Player* lead = nullptr;
        float best = 0.0f;
        for (auto const& [guid, other] : _heroes)
            if (other.isPlayer)
                if (Player* player = FindPlayer(guid))
                    if (player->IsAlive())
                    {
                        float const dist = creature->GetExactDist2d(player);
                        if (!lead || dist < best)
                        {
                            lead = player;
                            best = dist;
                        }
                    }
        if (lead && best > 8.0f && creature->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
            creature->GetMotionMaster()->MoveFollow(lead, 3.0f + hero.index, ChaseAngle(float(M_PI) / 2 + hero.index * 0.6f));
        if (lead && best > 60.0f)
            creature->NearTeleportTo(lead->GetPositionX(), lead->GetPositionY(), lead->GetPositionZ(), lead->GetOrientation());
        // Swordsman's Fury goes off out of a fight.
        if (hero.fury)
        {
            hero.fury = false;
            creature->RemoveAurasDueToSpell(BLT_SPELL_A05T_BUFF);
        }
        return;
    }

    // Abilities on cooldown, as the WC3 AI casts them.
    for (uint8 slot = 0; slot < 4; ++slot)
    {
        uint8 const ab = hero.Info().abilities[slot];
        if (ab == NO_ABILITY || !hero.learned[slot] || hero.cooldown[slot])
            continue;
        BltAbility const& ability = kBltAbilities[ab];
        BltAbilityLevel const& row = Row(ab, hero.learned[slot]);
        if (ability.kind == BLT_KIND_PASSIVE || creature->GetPower(POWER_MANA) < uint32(row.cost))
            continue;
        if (ability.kind == BLT_KIND_TOGGLE && hero.fury)
            continue;
        Unit* target = nullptr;
        Position const* dest = nullptr;
        Position spot;
        switch (ability.kind)
        {
            case BLT_KIND_UNIT_ENEMY:
                if (creature->GetDistance(victim) > std::max(5.0f, row.range * Y))
                    continue;
                target = victim;
                break;
            case BLT_KIND_UNIT_FRIEND:
            {
                // The most hurt ally in range.
                float worst = 0.9f;
                for (Unit* ally : AlliesNear(creature, creature->GetPosition(), std::max(5.0f, row.range * Y)))
                    if (ally->GetHealthPct() / 100.0f < worst)
                    {
                        worst = ally->GetHealthPct() / 100.0f;
                        target = ally;
                    }
                if (!target)
                    continue;
                break;
            }
            case BLT_KIND_POINT:
                if (ab == BLT_AB_A053 || ab == BLT_AB_A06A)
                {
                    if (ab == BLT_AB_A053 && creature->GetHealthPct() > 70.0f)
                        continue;
                    spot = creature->GetPosition();
                }
                else
                {
                    if (creature->GetDistance(victim) > std::max(5.0f, row.range * Y))
                        continue;
                    spot = victim->GetPosition();
                }
                dest = &spot;
                break;
            default:
                if (ab != BLT_AB_A05T && EnemiesNear(creature, creature->GetPosition(), std::max(8.0f, row.area * Y)).empty())
                    continue;
                break;
        }
        creature->ModifyPower(POWER_MANA, -int32(row.cost));
        hero.cooldown[slot] = uint32(std::max(1.0f, row.cooldown) * IN_MILLISECONDS);
        ExecuteAbility(creature, hero, ab, hero.learned[slot], target, dest);
        break;
    }
}

void BltHeroLayer::OnPlayerDied(Player* player)
{
    if (!player)
        return;
    PickState& state = _picks[player->GetGUID()];
    state.deadFor = 0;
    state.dialogSent = false;
    state.wantsNew = false;
    if (Hero* hero = Find(player->GetGUID()))
    {
        hero->died = true;
        hero->fury = false;
    }
}

void BltHeroLayer::OnPlayerRevived(Player* player)
{
    if (!player)
        return;
    PickState& state = _picks[player->GetGUID()];
    state.dialogSent = false;
    Hero* hero = Find(player->GetGUID());
    if (!hero || state.wantsNew)
    {
        if (hero)
            _heroes.erase(player->GetGUID());
        Undress(player);
        return;
    }
    // "Same hero again" keeps 1 - (1 - 0.85) / tries of its stats, XP and gold: 85%
    // the first time, 92.5% the second, and so on (WC3, compounding).
    hero->deaths = uint8(std::min<uint32>(hero->deaths + 1u, 255u));
    float const kept = 1.0f - 0.15f / float(hero->deaths);
    hero->scale *= kept;
    hero->xp = uint32(hero->xp * kept);
    if (Purse* purse = PurseOf(player->GetGUID()))
        purse->gold = uint32(purse->gold * kept);
    hero->level = std::max<uint8>(1, LevelForXp(hero->xp));
    Dress(player, *hero, true);
}

void BltHeroLayer::OnEnd()
{
    for (auto& [guid, hero] : _heroes)
        hero.fury = false;
    _ground.clear();
    _pendingHeals.clear();
    _ended = true;
}

void BltHeroLayer::Update(uint32 diff)
{
    uint32 const now = GameTime::GetGameTimeMS();

    // the death dialog
    for (auto& [guid, state] : _picks)
    {
        Player* player = FindPlayer(guid);
        if (!player || player->IsAlive() || state.dialogSent || !Find(guid))
            continue;
        state.deadFor += diff;
        if (state.deadFor >= DEATH_DIALOG_DELAY)
        {
            state.dialogSent = true;
            SendLine(player, "DEATH");
        }
    }

    for (uint8 i = 0; i < kBltHeroCount; ++i)
        if (_releaseAt[i] && _releaseAt[i] <= now)
            _releaseAt[i] = 0;

    for (auto itr = _heroes.begin(); itr != _heroes.end();)
    {
        Hero& hero = itr->second;
        Unit* unit = FindUnit(itr->first);
        if (!unit)
        {
            // A companion that is gone (despawned); a player's hero waits for a relog.
            if (!hero.isPlayer)
            {
                itr = _heroes.erase(itr);
                continue;
            }
            ++itr;
            continue;
        }
        Regenerate(unit, hero, diff);
        hero.aiTimer += hero.isPlayer ? diff : 0;
        if (hero.isPlayer && hero.aiTimer >= STATS_PERIOD)
        {
            hero.aiTimer = 0;
            ApplyStats(unit, hero);
        }

        // Swordsman's Fury: mana and a sweep every second.
        if (hero.fury && unit->IsAlive())
        {
            hero.furyTick += diff;
            if (hero.furyTick >= 1000)
            {
                hero.furyTick -= 1000;
                uint8 lv = 0;
                for (uint8 slot = 0; slot < 5; ++slot)
                    if (hero.Info().abilities[slot] == BLT_AB_A05T)
                        lv = hero.learned[slot];
                BltAbilityLevel const& row = Row(BLT_AB_A05T, std::max<uint8>(1, lv));
                if (unit->GetPower(POWER_MANA) < uint32(row.data[1]))
                {
                    hero.fury = false;
                    unit->RemoveAurasDueToSpell(BLT_SPELL_A05T_BUFF);
                }
                else
                {
                    unit->ModifyPower(POWER_MANA, -int32(row.data[1]));
                    for (Unit* enemy : EnemiesNear(unit, unit->GetPosition(), std::max(row.area * Y, 4.0f)))
                    {
                        DealAbilityDamage(unit, enemy, row.data[0], row.spell);
                        Timed(unit, enemy, BLT_SPELL_A05T_DEBUFF, 2.0f, int32(row.tip[2]));
                    }
                }
            }
        }

        if (!hero.isPlayer)
            if (Creature* creature = unit->ToCreature())
            {
                uint32 const before = hero.aiTimer;
                UpdateCompanion(creature, hero, diff);
                if (hero.aiTimer < before)
                    ApplyStats(creature, hero);
            }
        ++itr;
    }

    // Companions are held at 90% of the players' average XP (WC3, every 30 s).
    _companionTimer += diff;
    if (_companionTimer >= COMPANION_XP_PERIOD)
    {
        _companionTimer = 0;
        uint64 total = 0;
        uint32 count = 0;
        for (auto const& [guid, hero] : _heroes)
            if (hero.isPlayer)
            {
                total += hero.xp;
                ++count;
            }
        if (count)
        {
            uint32 const target = uint32(total / count * 0.9);
            for (auto& [guid, hero] : _heroes)
                if (!hero.isPlayer && hero.xp < target)
                    if (Unit* unit = FindUnit(guid))
                        AddXp(unit, hero, target - hero.xp);
        }
    }

    UpdateGround(diff);
    UpdateItems(diff);
}

bool BltHeroLayer::IsWc3HeroUnit(Unit const* unit) const
{
    return IsWc3Hero(unit);
}

// ============================================================================ hooks

BltHeroLayer* BltHero::GetLayer(WorldObject const* object)
{
    if (!object || object->GetMapId() != MAP_ID || !object->IsInWorld())
        return nullptr;
    Map* map = object->GetMap();
    BattlegroundMap* bgMap = map ? map->ToBattlegroundMap() : nullptr;
    Battleground* bg = bgMap ? bgMap->GetBG() : nullptr;
    if (!bg || bg->GetTypeID() != BATTLEGROUND_BLT)
        return nullptr;
    return static_cast<BattlegroundBLT*>(bg)->GetHeroLayer();
}

bool BltHero::HiddenByFog(WorldObject const* seer, WorldObject const* object)
{
    if (object->GetTypeId() != TYPEID_UNIT || object->GetMapId() != MAP_ID)
        return false;
    Player const* player = seer->ToPlayer();
    if (!player || player->IsGameMaster())
        return false;
    BltHeroLayer const* layer = GetLayer(object);
    return layer && (layer->GetFoes()->HiddenByFog(object->GetGUID()) || layer->GetFog()->HidesObject(object->GetGUID()));
}

bool BltHero::UpdateMaxHealth(Player* player)
{
    BltHeroLayer* layer = GetLayer(player);
    BltHeroLayer::Hero const* hero = layer ? layer->Find(player->GetGUID()) : nullptr;
    if (!hero)
        return false;
    layer->UpdatePlayerStats(player, *hero);
    return true;
}

bool BltHero::UpdateMaxPower(Player* player, Powers power)
{
    BltHeroLayer* layer = GetLayer(player);
    BltHeroLayer::Hero const* hero = layer ? layer->Find(player->GetGUID()) : nullptr;
    if (!hero)
        return false;
    if (power == POWER_MANA)
        layer->UpdatePlayerStats(player, *hero);
    return true;
}

bool BltHero::UpdateArmor(Player* player)
{
    BltHeroLayer* layer = GetLayer(player);
    BltHeroLayer::Hero const* hero = layer ? layer->Find(player->GetGUID()) : nullptr;
    if (!hero)
        return false;
    layer->UpdatePlayerStats(player, *hero);
    return true;
}

bool BltHero::SuppressesRegen(Player const* player)
{
    BltHeroLayer* layer = GetLayer(player);
    return layer && layer->Find(player->GetGUID());
}

bool BltHero::BlocksXp(Player const* player)
{
    // Nobody earns WoW XP on the map: heroes earn WC3's, the choosing nothing.
    return player && player->GetMapId() == MAP_ID && GetLayer(player);
}

bool BltHero::CalculateMeleeDamage(Unit* attacker, Unit* victim, CalcDamageInfo* info)
{
    if (!attacker || !victim || attacker->GetMapId() != MAP_ID)
        return false;
    BltHeroLayer* layer = GetLayer(attacker);
    return layer && layer->CalculateMeleeDamage(attacker, victim, info);
}

float BltHero::GetAttackRange(Unit const* attacker)
{
    if (!attacker || attacker->GetMapId() != MAP_ID)
        return 0.0f;
    BltHeroLayer* layer = GetLayer(attacker);
    BltHeroLayer::Hero const* hero = layer ? layer->Find(attacker->GetGUID()) : nullptr;
    if (!hero)
    {
        // Ranged creatures (marksmen, spitters, the bosses' bolts) attack from their WC3
        // range too; chasing stops at GetMeleeRange, so they keep their distance.
        if (!layer || !attacker->ToCreature())
            return 0.0f;
        BltCreatureStats const* cs = CreatureStatsFor(attacker->GetEntry());
        return cs && cs->ranged ? cs->range * Y : 0.0f;
    }
    if (!hero->Info().ranged)
        return 0.0f;
    float range = hero->Info().range;
    for (uint8 slot = 0; slot < 5; ++slot)
        if (hero->Info().abilities[slot] == BLT_AB_A01Z && hero->learned[slot])
            range *= 1.0f + Row(BLT_AB_A01Z, hero->learned[slot]).tip[1] / 100.0f;
    return range * Y;
}

void BltHero::OnUnitDeath(Unit* killer, Unit* victim)
{
    if (!victim || victim->GetMapId() != MAP_ID)
        return;
    if (BltHeroLayer* layer = GetLayer(victim))
    {
        layer->OnUnitDeath(killer, victim);
        if (Creature* creature = victim->ToCreature())
            layer->GetFoes()->OnDeath(creature);
    }
}
