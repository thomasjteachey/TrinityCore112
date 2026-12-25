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

#ifndef TRINITYCORE_ACCOUNT_COLLECTIONS_H
#define TRINITYCORE_ACCOUNT_COLLECTIONS_H

// Account collections: the server half of Forever's Collections window.
//
// An account owns four lists - mounts, companion pets, toys and item
// appearances - shared by every character on it:
//
//   * a mount or companion one character learns is taught to the others when
//     they log in, as far as each of them could have learned it itself;
//   * a toy item that is used goes into the toy box and is cast from there,
//     with no item in the bags and the item's own cooldown per character;
//   * an item a character can wear adds its look to the wardrobe the moment
//     it binds, and the transmogrifier offers every collected look.
//
// The lists live in the realm's characters database, keyed by account. The
// client talks to all of this on the addon channel: "CCGAMEREQ\tCOLL:..." in,
// "CCGAME\tCO??:..." back. The protocol is written down in
// D:\mados-forever\protocol\collections.md; the rules are in
// AccountCollectionRules.h, where the unit tests can reach them.
//
// Playerbot accounts take no part: nothing is stored for them, nothing is
// taught to them and nothing is sent to them.

#include "AccountCollectionRules.h"
#include "Define.h"
#include "ObjectGuid.h"

#include <string>
#include <string_view>
#include <vector>

class ChatHandler;
class Creature;
class Item;
class Player;
class Spell;
struct ItemTemplate;

namespace AccountCollections
{
    using Rules::Kind;

    // ----------------------------------------------------------- server start

    // Reads the Eternity.Collections.* keys. Safe to call again on a config
    // reload.
    TC_GAME_API void LoadConfig();

    // Once, after the DBC stores, the item templates and the creature
    // templates are loaded: probes the tables, reads the toy list and the
    // sets, works out who may learn which mount, and runs the backfill if this
    // realm has never had one.
    TC_GAME_API void LoadData();

    [[nodiscard]] TC_GAME_API bool IsEnabled();

    // World thread, every tick: runs the queries of the accounts that just
    // logged in and lets go of the ones that left.
    TC_GAME_API void Update(uint32 diff);

    // --------------------------------------------------------------- sessions

    // Any thread (the network thread calls it): the account's lists are read
    // while the player is still on the character screen.
    TC_GAME_API void OnAccountLogin(uint32 accountId);

    // World thread, the character is loaded and not yet in the world: what
    // the account owns goes into its spellbook before the client is told what
    // it knows, so nothing is announced.
    TC_GAME_API void OnCharacterLoaded(Player* player);

    // The character is in the world: the sync goes out.
    TC_GAME_API void OnLogin(Player* player);
    TC_GAME_API void OnLogout(Player* player);

    // --------------------------------------------------------------- the hooks

    TC_GAME_API void OnSpellLearned(Player* player, uint32 spellId);
    TC_GAME_API void OnLevelChanged(Player* player);

    // From Spell::_cast once the spell has gone off. Not the player script's
    // OnSpellCast: that comes before the last check of a spell with a cast
    // time, which would then find the toy on cooldown and call the cast off.
    TC_GAME_API void OnSpellCast(Player* player, Spell* spell);

    // After Item::SetBinding(true), from every place an item binds.
    TC_GAME_API void OnItemBound(Player* player, Item* item);

    // From Player::VisualizeItem, for whatever is put on (after it bound, if
    // it binds): an item that never binds is collected by being worn.
    TC_GAME_API void OnItemWorn(Player* player, Item* item);

    // CMSG_USE_ITEM, after every check the handler makes: true when the item
    // was a toy the account did not have yet, or an old-style mount or
    // companion item (one that casts its spell instead of teaching it) the
    // account did not have yet. It is in the collection now, the item is gone
    // and nothing is cast.
    TC_GAME_API bool HandleCollectibleItemUse(Player* player, Item* item, uint8 castCount);

    // ------------------------------------------------------------ the wardrobe

    [[nodiscard]] TC_GAME_API bool HasAppearance(Player const* player, uint32 itemEntry);

    // Every collected look the transmogrifier would put on what the player
    // wears in `slot`, best quality first: the same rules as an item in the
    // bags (Trinity::Transmog::CanTransmogrify).
    TC_GAME_API void CollectAppearancesForSlot(Player const* player, uint8 slot, std::vector<ItemTemplate const*>& out);

    // The transmogrifier was spoken to: the wardrobe requests are answered
    // for as long as the player stays with this NPC. True when the client
    // shows its own wardrobe frame and wants no gossip menu.
    TC_GAME_API bool OnTransmogrifierOpened(Player* player, Creature* creature);

    // ---------------------------------------------------------------- the wire

    // "CCGAMEREQ\tCOLL:<argument>", world thread.
    TC_GAME_API void HandleRequest(Player* player, std::string_view argument);

    // ------------------------------------------------------------- GM commands

    [[nodiscard]] TC_GAME_API bool Has(Player const* player, Kind kind, uint32 id);

    // Adds to or removes from the account of an online player. Add teaches
    // and tells the client exactly as collecting it in play would. False when
    // the id is not something of that kind, or nothing changed.
    TC_GAME_API bool Add(Player* player, Kind kind, uint32 id);
    TC_GAME_API bool Remove(Player* player, Kind kind, uint32 id);

    // Runs the backfill again (it only ever adds). Returns rows added per
    // kind.
    struct BackfillResult
    {
        uint32 added[size_t(Kind::Count)] = { };
        uint32 accounts = 0;
    };
    TC_GAME_API BackfillResult RunBackfill();

    TC_GAME_API void WriteStatus(ChatHandler* handler, Player const* player);
}

#endif // TRINITYCORE_ACCOUNT_COLLECTIONS_H
