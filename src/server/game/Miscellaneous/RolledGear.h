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
 * Off unless Centurion.RolledGear.Enable = 1. Monster rarity also needs Centurion.MonsterRarity.Enable = 1.
 */

#ifndef TRINITY_ROLLED_GEAR_H
#define TRINITY_ROLLED_GEAR_H

#include "Define.h"
#include "RolledGearTable.h"

class Creature;
class GameObject;
class Item;
class Player;
class SpellInfo;
class Unit;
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
    // Puts the player's totals from one set of values to another.
    TC_GAME_API void Change(Player* player, Totals const& now);

    // ---- creatures ----

    // A creature that is being made, or one that comes back to life in place, gets its rarity.
    TC_GAME_API void RollMonster(Creature* creature, bool again);
    // The same with a rarity of the caller's choice (the .monster command).
    TC_GAME_API void MakeMonster(Creature* creature, uint8 rarity);
    TC_GAME_API uint32 MonsterField(Unit const* unit);
    TC_GAME_API float HealthFactor(Creature const* creature);

    // ---- fighting ----

    // spell is nullptr for a white hit.
    TC_GAME_API float DamageFactor(Unit const* attacker, Unit const* victim, SpellInfo const* spell, WeaponAttackType attack);
    TC_GAME_API void OnDamage(Unit* attacker, Unit const* victim, uint32 damage);
    TC_GAME_API float DebuffFactor(Unit const* caster, Unit const* target, SpellInfo const* spell, uint32 mechanicMask);

    // ---- loot ----

    TC_GAME_API void AddCreatureLoot(Creature* creature, Player* looter);
    TC_GAME_API void AddChestLoot(GameObject* chest, Player* looter);
}

#endif
