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
//   items (BattlegroundBLTItems.cpp; the WC3 gold, 6-slot inventory, shops, drops):
//   out  INV:<gold>:<slot1>:..:<slot6>    a slot is "<item code>,<charges>,<cooldown s>" or "-"
//        SHOP:<shop type code>         a shop was clicked (its card opens)
//        ERR:<text>                    WC3's red error line
//   in   USE:<slot 0-5>  SELL:<slot>  DROP:<slot>  SWAP:<from>:<to>  BUY:<item code>  INV

#include "BattlegroundBLTHeroData.h"
#include "ObjectGuid.h"
#include "Position.h"
#include "SharedDefines.h"
#include "UnitDefines.h"

#include <array>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class BattlegroundBLT;
class BltFoes;
class BltFog;
class Creature;
class GameObject;
class Map;
class Player;
class SpellInfo;
class Unit;
class WorldObject;
struct CalcDamageInfo;

// The heroes as kBltHeroes lists them.
enum BltHeroIndex : int32
{
    BLT_HERO_ARAGORN  = 0,
    BLT_HERO_BOROMIR  = 1,
    BLT_HERO_FRODO    = 2,
    BLT_HERO_GANDALF  = 3,
    BLT_HERO_GIMLI    = 4,
    BLT_HERO_LEGOLAS  = 5
};

class TC_GAME_API BltHeroLayer
{
    friend class BltFoes;
    friend class BltFog;

public:
    // What the items in a player hero's inventory add (BattlegroundBLTItems.cpp).
    // WC3 stacks flat bonuses; crit, evasion, life steal, orbs, speed and the
    // auras do not stack, so those keep the best one.
    struct ItemBonus
    {
        float str = 0.0f, agi = 0.0f, intel = 0.0f;
        float damage = 0.0f, armor = 0.0f, life = 0.0f, regen = 0.0f;
        float attackSpeed = 0.0f;           // fraction (+0.5 = 50%)
        float evasion = 0.0f;               // fraction
        float lifeSteal = 0.0f;             // fraction
        float moveSpeed = 0.0f;             // WC3 units
        float critChance = 0.0f, critMult = 0.0f;
        float orbDamage = 0.0f, orbChance = 0.0f;
        float immolation = 0.0f, immolationArea = 0.0f;
        float regenAura = 0.0f, regenAuraArea = 0.0f;   // fraction of max health a second
        float vampiricAura = 0.0f, vampiricArea = 0.0f;  // Palantír: allies' attacks steal life
        float commandAura = 0.0f, commandArea = 0.0f;    // Palantír: allies' attacks +fraction
        float spellReduction = 0.0f;        // Orb of Ulmo: fraction of hostile spell damage taken away
        float spellShieldCooldown = 0.0f;   // seconds: a spell shield blocks one hostile spell this often
        bool spellImmune = false;           // Ring of Awakening
    };

    struct Hero
    {
        ObjectGuid guid;                    // the player, or the companion creature
        bool isPlayer = false;
        uint8 index = 0;                    // into kBltHeroes
        uint8 level = 1;
        uint32 xp = 0;                      // total WC3 XP
        std::array<uint8, 5> learned{};     // ability level by slot (Z X C V, Attribute Bonus)
        float scale = 1.0f;                 // "same hero again": 1 - 0.15 / deaths, compounding
        uint8 deaths = 0;
        bool died = false;                  // ends -repick
        // runtime
        float regenHP = 0.0f, regenMana = 0.0f;
        std::array<uint32, 5> cooldown{};   // companions: ms left per slot (players use spell cooldowns)
        bool fury = false;                  // Swordsman's Fury toggled on
        uint32 furyTick = 0;
        uint32 reincarnationReady = 0;      // GameTimeMS when Legacy of Numenor is ready again
        uint32 aiTimer = 0;
        // items (players only)
        float tomeStr = 0.0f, tomeAgi = 0.0f, tomeInt = 0.0f;   // tomes read: the hero's for good
        ItemBonus items;                    // from the inventory, rebuilt when it changes
        uint32 hasteUntil = 0;              // a Speed rune
        float haste = 0.0f;
        uint32 spellShieldReady = 0;        // GameTimeMS the spell shield is up again
        uint32 revealUntil = 0;             // Palantír: enemies near are marked until then
        float revealYards = 0.0f;
        std::vector<ObjectGuid> summons;    // Ring of Awakening's constructs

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
    BltFoes* GetFoes() const;
    BltFog* GetFog() const;
    void SpawnPickUnits();
    void OnPlayerAdded(Player* player);
    void OnPlayerRemoved(ObjectGuid guid, bool left);    // left: for good, not a logout
    void OnDoorsOpen();
    // The heroes still waiting to be picked turn to gate kG.
    void FaceGate();
    // Who says a hero's line (BltHeroIndex; -1 any hero).
    Unit* Speaker(int32 index) const;
    void OnPlayerDied(Player* player);
    void OnPlayerRevived(Player* player);
    bool ApplyCreatureStats(Creature* creature) const;   // false: not a unit the WC3 data knows
    void OnEnd();

    // picking
    void HandleUnitClick(Player* player, Creature* unit);
    void HandleRequest(Player* player, std::string_view request);
    void Repick(Player* player);
    bool RaiseTo(Player* player, uint8 level);           // .balin level
    bool ToggleDeathless(Player* player);                // .balin deathless: a killing blow heals instead
    std::string Describe() const;                        // .balin state: the companions

    // the hooks (BltHero::)
    Hero* Find(ObjectGuid guid);
    Hero const* Find(ObjectGuid guid) const;
    void UpdatePlayerStats(Player* player, Hero const& hero) const;
    bool CalculateMeleeDamage(Unit* attacker, Unit* victim, CalcDamageInfo* info);
    void OnUnitDeath(Unit* killer, Unit* victim);
    void OnAbilityCast(Unit* caster, uint32 spellId, Unit* target, Position const* dest);

    // ability execution (players through their spells, companions directly)
    void ExecuteAbility(Unit* caster, Hero& hero, uint8 ability, uint8 level, Unit* target, Position const* dest);

    // items, gold and shops (BattlegroundBLTItems.cpp)
    void SpawnItemsAndShops();
    void RegisterUnitDrop(ObjectGuid creature, uint32 unitIndex);   // index into kBltUnits
    void MarkSiegeUnit(ObjectGuid creature);                        // WC3 group Ar: the first waves
    void MarkSummon(ObjectGuid creature) { _wc3Summons.insert(creature); }  // WC3 "summoned": half the kill XP
    bool HandleObjectClick(Player* player, GameObject* go);         // true: an item or a shop
    void OnCheckpoint(uint32 wc3Checkpoint);                        // 1 = the Cave Troll
    void OnArmyReleased();
    void OnOutdoors();                                              // the Balrog is dead (WC3 Ao)
    void DropAt(char const* code, Position const& where);           // an item on the ground
    void DismissCompanions();                                       // after the troll, a full party goes on alone
    uint32 PowerHeroes() const;                                     // WC3 az: what the enemies' levels go by
    void SettleStartGold();                                         // the party is final: its start gold
    std::vector<Position> Viewers() const;                          // the fog of war: whoever sees for the party
    void BossGold(uint32 amount, Position const& where, bool outdoors);

    // the run's death rules and scoreboard (BattlegroundBLT)
    bool IsRingbearer(ObjectGuid guid);                             // Frodo (HC05): his death loses the run
    void Eliminate(Player* player);                                 // out of tries: gold and XP to the others
    void OnRunRevive(Player* player, float invulnerable);           // after the siege: invulnerable + an I01T
    std::string BoardRow(ObjectGuid guid);                          // "hero,level,kills,gold earned"
    void SendToAll(std::string const& line);                        // SendLine to everyone in the run
    void DropTable(int16 table, float x, float y, float z);         // a broken crate's loot (kBltDropTables)

private:
    struct ItemSlot
    {
        int16 item = -1;                    // into kBltItems
        uint8 charges = 0;
        uint32 readyAt = 0;                 // GameTimeMS the item's cooldown ends
    };

    struct Purse                            // a player's: kept across heroes and relogs
    {
        uint32 gold = 0;
        std::array<ItemSlot, 6> slots{};
        ObjectGuid shop;                    // the shop last opened
        bool started = false;               // start gold and the first starting items given
        uint32 startGold = 0;               // what of it was start gold (settled when the doors open)
        uint32 earned = 0;                  // all gold ever gained (the board)
        uint32 kills = 0;                   // final blows (the board)
    };

    struct GroundItem
    {
        int16 item = -1;
        uint8 charges = 0;
    };

    struct PendingHeal                      // life steal, an item reincarnation's revive
    {
        ObjectGuid guid;
        float amount = 0.0f;                // <0: to full
        uint32 spell = 0;
        uint32 at = 0;                      // GameTimeMS
    };

    struct Shop
    {
        uint8 type = 0;                     // into kBltShopTypes
        uint8 spot = 0;                     // into kBltShopSpots
    };

    // items
    Purse* PurseOf(ObjectGuid guid);
    void SendInventory(Player* player);
    void SendError(Player* player, std::string const& text) const;
    void RecalcItems(Player* player);
    bool CanCarry(Player* player, Purse const& purse, int16 item, std::string& why) const;
    bool GiveItem(Player* player, int16 item, uint8 charges, int8 slot = -1);
    bool UseEffects(Player* player, Hero& hero, int16 item, bool& consumed);
    void UseItem(Player* player, uint8 slot);
    void BuyItem(Player* player, std::string_view code);
    void SellItem(Player* player, uint8 slot);
    void DropItem(Player* player, uint8 slot);
    void SwapItems(Player* player, uint8 from, uint8 to);
    void AddGold(Player* player, int32 amount);
    void GiveStartingItems(Player* player, Hero const& hero);
    bool ItemReincarnation(Unit* victim, Hero& hero, uint32& damage);
    void OnItemKill(Unit* killer, Creature* victim);
    void UpdateItems(uint32 diff);
    void UpdateSummons(Hero& hero, Player* owner);
    void SpawnWells();
    void UpdateWells();
    float ItemAura(Unit const* unit, float ItemBonus::*value, float ItemBonus::*area) const;   // best ally item aura on unit
    bool ItemSpellDefense(Unit* victim, float& damage);           // spell shield / immunity / reduction
    bool IsItemSummon(Unit const* unit) const;
    uint32 RevealAround(Player* player, float yards, float seconds);   // Palantír: foes marked
    void HandleItemRequest(Player* player, std::string_view request);
    GameObject* SpawnGroundItem(int16 item, uint8 charges, float x, float y, float z);
    void SpawnShop(uint8 spot, uint8 type, ObjectGuid replace);
    void SetShopType(char const* var, uint8 from, uint8 to);
    Shop const* ShopInRange(Player* player) const;
    float HeroAttackSpeed(Hero const& hero) const;
    float HeroSpeed(Hero const& hero) const;                        // WC3 units, before auras
    bool IsWc3HeroUnit(Unit const* unit) const;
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
    float DamageTakenFactor(Unit const* victim, bool spell) const;   // Shield Mastery, Dwarven Fury, invulnerability, the foes' immunities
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
    std::set<ObjectGuid> _deathless;
    bool _started = false;
    bool _ended = false;                    // the run is over: nothing ticks any more

    std::map<ObjectGuid, Purse> _purses;
    std::map<ObjectGuid, GroundItem> _groundItems;
    std::map<ObjectGuid, Shop> _shops;
    std::map<ObjectGuid, int16> _unitDrops;                        // creature -> drop table
    std::set<ObjectGuid> _siegeUnits;
    std::set<ObjectGuid> _wc3Summons;
    std::vector<PendingHeal> _pendingHeals;
    uint32 _wc3Checkpoint = 0;                                      // WC3 BR: checkpoints reached
    bool _outdoors = false;
    uint32 _goldCarry = 0;                                          // trigger zE's remainder (Ag)
    uint32 _itemTimer = 0;
    uint32 _revealTimer = 0;
    std::vector<ObjectGuid> _wells;       // by kBltWells
    bool _waygateOpen = false;            // Jb leads to checkpoint 3 (trigger YF)
    int32 _farWaygates = -1;              // the rect jq and JC lead to (triggers YX, YY), -1: wells only
    ObjectGuid _treasure;                 // the King's Emerald in the Hall of Azir (WC3 JX)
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
    // WorldObject::CanSeeOrDetect: an enemy in the fog of war, unseen by the players.
    TC_GAME_API bool HiddenByFog(WorldObject const* seer, WorldObject const* object);
    // Unit::Kill, every death on the map: WC3 XP, companions, hero deaths.
    TC_GAME_API void OnUnitDeath(Unit* killer, Unit* victim);
}

#endif
