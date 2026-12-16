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

#ifndef __BATTLEGROUNDBLTHERO_H
#define __BATTLEGROUNDBLTHERO_H

// Balin's Tomb's WC3 hero layer (wow/import/balin/hero_design.md, confirmed by
// the owner 2026-12-16). Every player of BG 109 picks one of the nine
// Fellowship heroes and plays the run AS that hero: the WC3 model, level 1-30
// with WC3 XP, Str/Agi/Int, the four hero abilities and Attribute Bonus (one
// spell per ability level, 95000+, BattlegroundBLTHeroData.h). The character
// itself is put aside with All-Star's in-place persona swap (a code-built kit,
// AllStar::ApplyCodePersona) and comes back whole, bars included, when the
// player leaves. Heroes nobody picked fight beside the party as AI companions.
//
// On map 1691 EVERY unit fights by WC3's rules: the hooks below replace the
// melee roll (dice, armor formula, attack x armor type table, the enemies'
// Damage Multiplier, no miss/dodge/parry/block/crit), the hero's health, mana,
// armor, attack speed and regeneration, and WoW's XP.
//
// The CENTURION_Balin addon draws the WC3 console. Lines out are whispers
// "CCGAME\tBLTHERO:<line>"; requests back are "CCGAMEREQ\tBLT:<request>"
// (AddonRequestRoutes, registered by scripts/Custom/balin_heroes.cpp):
//   out  STATE:<code>:<level>:<xp>:<xpLevel>:<xpNext>:<points>:<l1>,..,<l5>:
//              <str>:<agi>:<int>:<bonusStr>:<bonusAgi>:<bonusInt>:<dmgMin>:<dmgMax>:<armor>:<canRepick>
//        NONE                          no hero (choosing, or left)
//        INFO:<code>                   the info board of a pick unit (first click)
//        PICKER:<code>,<code>,...      the free heroes, to choose from
//        LEARN                         open the learn card
//        LEVELUP:<level>
//        DEATH                         WC3's death dialog
//   in   LEARN:<slot 0-4>  PICK:<code|RANDOM>  SAME  NEW  REPICK  STATE

#include "BattlegroundBLTHeroData.h"
#include "ObjectGuid.h"
#include "Position.h"
#include "SharedDefines.h"
#include "UnitDefines.h"

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class BattlegroundBLT;
class Creature;
class Map;
class Player;
class SpellInfo;
class Unit;
class WorldObject;
struct CalcDamageInfo;

class TC_GAME_API BltHeroLayer
{
public:
    struct Hero
    {
        ObjectGuid guid;                    // the player, or the companion creature
        bool isPlayer = false;
        uint8 index = 0;                    // into kBltHeroes
        uint8 level = 1;
        uint32 xp = 0;                      // total WC3 XP
        std::array<uint8, 5> learned{};     // ability level by slot (Z X C V, Attribute Bonus)
        float scale = 1.0f;                 // "same hero again": 0.85 a death, compounding
        bool died = false;                  // ends -repick
        // runtime
        float regenHP = 0.0f, regenMana = 0.0f;
        std::array<uint32, 5> cooldown{};   // companions: ms left per slot (players use spell cooldowns)
        bool fury = false;                  // Swordsman's Fury toggled on
        uint32 furyTick = 0;
        uint32 reincarnationReady = 0;      // GameTimeMS when Legacy of Numenor is ready again
        uint32 aiTimer = 0;

        BltHeroInfo const& Info() const { return kBltHeroes[index]; }
        uint8 SpentPoints() const;
        uint8 FreePoints() const { return level > SpentPoints() ? uint8(level - SpentPoints()) : 0; }
        float AttributeBonus() const;       // Attribute Bonus' per-attribute points
        float Str() const;
        float Agi() const;
        float Int() const;
        float Primary() const;
    };

    explicit BltHeroLayer(BattlegroundBLT* bg);

    void Reset();
    void Update(uint32 diff);

    // battleground events
    void SpawnPickUnits();
    void OnPlayerAdded(Player* player);
    void OnPlayerRemoved(ObjectGuid guid);
    void OnDoorsOpen();
    void OnPlayerDied(Player* player);
    void OnPlayerRevived(Player* player);
    bool ApplyCreatureStats(Creature* creature) const;   // false: not a unit the WC3 data knows
    void OnEnd();

    // picking
    void HandleUnitClick(Player* player, Creature* unit);
    void HandleRequest(Player* player, std::string_view request);
    void Repick(Player* player);

    // the hooks (BltHero::)
    Hero* Find(ObjectGuid guid);
    Hero const* Find(ObjectGuid guid) const;
    void UpdatePlayerStats(Player* player, Hero const& hero) const;
    bool CalculateMeleeDamage(Unit* attacker, Unit* victim, CalcDamageInfo* info);
    void OnUnitDeath(Unit* killer, Unit* victim);
    void OnAbilityCast(Unit* caster, uint32 spellId, Unit* target, Position const* dest);

    // ability execution (players through their spells, companions directly)
    void ExecuteAbility(Unit* caster, Hero& hero, uint8 ability, uint8 level, Unit* target, Position const* dest);

private:
    struct PickState
    {
        ObjectGuid lastUnit;
        uint32 lastClick = 0;
        bool choosing = false;              // waiting for a pick (start, a repick, "Choose new hero")
        bool wantsNew = false;              // the death dialog's "Choose new hero"
        uint32 deadFor = 0;                 // ms dead (the dialog comes at 5 s)
        bool dialogSent = false;
    };

    struct Ground                           // a lasting area or periodic effect
    {
        ObjectGuid caster;
        ObjectGuid target;                  // a unit-bound effect (heal/damage over time), else the area
        Position pos;
        uint8 ability = 0;
        uint8 level = 1;
        uint8 kind = 0;
        uint32 left = 0;
        uint32 period = 1000;
        uint32 timer = 0;
        float radius = 0.0f;
        float amount = 0.0f;
        float cap = 0.0f;                   // total damage left (Hail of Arrows), 0 = none
    };

    Map* FindMap() const;
    Unit* FindUnit(ObjectGuid guid) const;
    Player* FindPlayer(ObjectGuid guid) const;
    uint32 HeroCount() const;               // every hero in play (players and companions)
    int32 HeroOfIndex(uint8 index) const;   // -1: free; else 1 = player, 2 = companion
    std::vector<uint8> FreeHeroes() const;

    // the hero on a player
    void Pick(Player* player, uint8 index);
    void Dress(Player* player, Hero& hero, bool full);
    void Undress(Player* player);
    void SendState(Player* player) const;
    void SendLine(Player* player, std::string const& line) const;
    void Learn(Unit* unit, Hero& hero, uint8 slot);
    bool CanLearn(Hero const& hero, uint8 slot) const;
    void AddXp(Unit* unit, Hero& hero, uint32 xp);
    void ApplyStats(Unit* unit, Hero& hero) const;
    void Regenerate(Unit* unit, Hero& hero, uint32 diff);

    // companions
    void MakeCompanion(uint8 index);
    void UpdateCompanion(Creature* creature, Hero& hero, uint32 diff);
    void CompanionLearn(Creature* creature, Hero& hero);

    // combat helpers
    float ArmorOf(Unit const* unit, uint8& armorType) const;
    uint8 AttackTypeOf(Unit const* unit) const;
    float DamageTakenFactor(Unit const* victim) const;   // Shield Mastery, Dwarven Fury, invulnerability
    bool PreventDeath(Unit* victim, uint32& damage);     // Legacy of Numenor
    void DealAbilityDamage(Unit* caster, Unit* victim, float amount, uint32 spellId, bool attack = false);
    void Heal(Unit* caster, Unit* target, float amount, uint32 spellId);
    std::vector<Unit*> EnemiesNear(Unit* caster, Position const& pos, float yards) const;
    std::vector<Unit*> AlliesNear(Unit* caster, Position const& pos, float yards) const;
    void Timed(Unit* caster, Unit* target, uint32 spell, float seconds, int32 bp0 = 0, int32 bp1 = 0) const;
    void UpdateGround(uint32 diff);

    BattlegroundBLT* _bg;
    std::map<ObjectGuid, Hero> _heroes;     // players and companions
    std::map<ObjectGuid, PickState> _picks;
    std::array<ObjectGuid, kBltHeroCount> _pickUnits{};
    ObjectGuid _randomUnit;
    std::array<uint32, kBltHeroCount> _releaseAt{};      // a hero dropped by a death rejoins the pool then
    std::vector<Ground> _ground;
    uint32 _companionTimer = 0;
    bool _started = false;
};

// The hooks the core calls. Each starts with a map check, so it costs nothing
// anywhere but map 1691.
namespace BltHero
{
    uint32 constexpr MAP_ID = 1691;

    TC_GAME_API BltHeroLayer* GetLayer(WorldObject const* object);
    // Player::UpdateMaxHealth / UpdateMaxPower / UpdateArmor: true when the
    // hero layer set the value.
    TC_GAME_API bool UpdateMaxHealth(Player* player);
    TC_GAME_API bool UpdateMaxPower(Player* player, Powers power);
    TC_GAME_API bool UpdateArmor(Player* player);
    // Player::RegenerateAll: a hero regenerates by WC3's rules (the layer's update).
    TC_GAME_API bool SuppressesRegen(Player const* player);
    // Player::GiveXP: a hero earns WC3 XP only.
    TC_GAME_API bool BlocksXp(Player const* player);
    // Unit::CalculateMeleeDamage: true when the WC3 roll filled `info`.
    TC_GAME_API bool CalculateMeleeDamage(Unit* attacker, Unit* victim, CalcDamageInfo* info);
    // Unit::GetMeleeRange: a ranged hero's attack range (0: none).
    TC_GAME_API float GetAttackRange(Unit const* attacker);
    // Unit::Kill, every death on the map: WC3 XP, companions, hero deaths.
    TC_GAME_API void OnUnitDeath(Unit* killer, Unit* victim);
}

#endif
