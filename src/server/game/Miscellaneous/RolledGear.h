/*
 * Centurion: rolled gear (Nick's random loot) and monster rarity.
 *
 * Creatures and chests of the world and its dungeons drop, on top of their ordinary loot, items with a rolled rarity and
 * up to four prefixes and four suffixes. What an item is and what it does: RolledGearTable.h, which the Mados client has
 * too. Creatures themselves are white to orange: the better ones hit harder, last longer, carry modifiers and drop more.
 *
 * It is gear for world characters, the bots that live in the world among them: tournament characters neither get it nor
 * wear it, and the copies that fill battlegrounds only have what the character they copy wears. It has no rules of its own
 * for battlegrounds: it is no tournament gear, so a tournament match puts it away like everything else that has no
 * tournament twin (TournamentLoadout.cpp), and the world queue lets it in like any other gear of the world.
 *
 * A Wildforge Ember (EMBER, an ordinary item to keep, trade and sell) drops from the same creatures and chests. Used on a
 * piece, it takes one of its modifiers away at random and rolls another by the same rules: custom_rolled_gear.cpp has the
 * spell, tools/rolledgear/make_ember.py the item and the client's half.
 *
 * Quests give orbs (FIRST_ORB and on), which change a piece in larger ways: all modifiers anew, the next rarity, all prefixes or
 * all suffixes anew, one prefix or one suffix more or less. Their items and the client's half: tools/rolledgear/make_ember.py.
 *
 * Off unless Centurion.RolledGear.Enable = 1. Monster rarity also needs Centurion.MonsterRarity.Enable = 1.
 */

#ifndef TRINITY_ROLLED_GEAR_H
#define TRINITY_ROLLED_GEAR_H

#include "Define.h"
#include "RolledGearTable.h"
#include <memory>
#include <vector>

class Creature;
class GameObject;
class Item;
class Player;
class Quest;
class SpellInfo;
class Unit;
enum DamageEffectType : uint8;
enum WeaponAttackType : uint8;
struct Loot;

namespace RolledGear
{
    TC_GAME_API bool IsEnabled();
    TC_GAME_API void LoadConfig();

    // ---- items ----

    // World characters, people's and bots': no tournament character, no copy that fills a battleground.
    TC_GAME_API bool MayHave(Player const* player);
    // The seed of a new item, 0 for any other item.
    TC_GAME_API int32 NewSeed(uint32 entry);
    // Rolled gear and what changes it: only for those who may have such gear.
    inline bool IsLoot(uint32 entry) { return IsRolled(entry) || (entry >= EMBER && entry < FIRST_ORB + ORB_COUNT); }
    // A piece of the player's own, with modifiers, that is not on offer in a trade.
    TC_GAME_API bool CanReroll(Player const* player, Item const* item);
    // Another modifier for one of the item's, at random. What happened, for the player to read.
    TC_GAME_API std::string RerollOne(Player* player, Item* item);
    // Why this orb does nothing to this item, for the player to read; nullptr when it does.
    TC_GAME_API char const* WhyNot(Player const* player, Item const* item, Orb orb);
    // Does it. What happened, for the player to read.
    TC_GAME_API std::string UseOrb(Player* player, Item* item, Orb orb);
    // For a quest that was handed in for the first time, before its experience is given.
    TC_GAME_API void GiveQuestOrbs(Player* player, Quest const* quest);
    // item_instance.randomPropertyId was made for 16 bits, a rerolled item needs 32.
    TC_GAME_API void WidenSeeds();
    // A piece for somebody to be given, of their level and never a white one. 0: nothing for them.
    TC_GAME_API uint32 PickGift(Player const* player);
    // Puts the player's totals from one set of values to another.
    TC_GAME_API void Change(Player* player, Totals const& now);

    // ---- creatures ----

    // A creature that is being made, or one that comes back to life in place, gets its rarity.
    TC_GAME_API void RollMonster(Creature* creature, bool again);
    // The same with a rarity of the caller's choice (the .monster command).
    TC_GAME_API void MakeMonster(Creature* creature, uint8 rarity, std::vector<uint8> const& mods = {});
    TC_GAME_API uint32 MonsterField(Unit const* unit);
    TC_GAME_API float HealthFactor(Creature const* creature);

    // ---- fighting ----

    // spell is nullptr for a white hit.
    TC_GAME_API float DamageFactor(Unit const* attacker, Unit const* victim, SpellInfo const* spell, WeaponAttackType attack);
    TC_GAME_API void OnDamage(Unit* attacker, Unit* victim, uint32 damage, DamageEffectType type, SpellInfo const* spell);
    TC_GAME_API float DebuffFactor(Unit const* caster, Unit const* target, SpellInfo const* spell, uint32 mechanicMask);

    // ---- modifiers that do something of their own (MonsterMods.cpp) ----

    struct MonsterState;
    std::shared_ptr<MonsterState> NewMonsterState();
    // The creature gets these rarity and modifiers: whatever the ones before were up to ends.
    void StartMonster(Creature* creature, uint32 field);
    void UpdateMonster(Creature* creature, uint32 diff);
    void OnHit(Unit* attacker, Unit* victim, DamageEffectType type, SpellInfo const* spell);
    void OnKill(Unit* attacker, Unit* victim);
    // Made by another monster: no loot, no experience, no credit.
    TC_GAME_API bool IsMinion(Unit const* unit);
    float MinionHealth(Creature const* creature);
    float StateDamage(Creature const* creature);
    // Weapons stolen by a monster "of Borrowing" that was not killed: by mail to their owners, while the world runs and
    // after a restart.
    TC_GAME_API void MailLostWeapons();
    TC_GAME_API void MailLeftWeapons();

    // ---- loot ----

    TC_GAME_API void AddCreatureLoot(Creature* creature, Player* looter);
    TC_GAME_API void AddChestLoot(GameObject* chest, Player* looter);
}

#endif
