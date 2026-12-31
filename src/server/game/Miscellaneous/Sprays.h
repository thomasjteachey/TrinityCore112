/*
 * Centurion: sprays.
 *
 * A player stamps one of a fixed set of emblems on the wall, floor or ground they look at, and
 * everybody near by sees it until it wears off. The Mados client finds the spot and draws the paint;
 * the server only decides whether a spray is allowed and tells the clients around it. No game object
 * and no creature: a spray is a few numbers in memory.
 *
 * Twelve emblems of our own are free for everybody. Every WoW icon can be a spray too, and those are
 * won one at a time from a box (the Random Spray, sold beside the Random Mount and Random Tabard). A
 * box never holds an icon the account already has. What an account has won is in account_spray in the
 * characters database, for all its characters on the realm.
 *
 * It all travels on the addon-message channel, see Sprays.cpp. A client that never says HI is told nothing.
 *
 * Everything runs on the world thread except OpenBox, which only leaves a note for it.
 *
 * Off unless Centurion.Sprays.Enable = 1.
 */

#ifndef TRINITY_SPRAYS_H
#define TRINITY_SPRAYS_H

#include "Define.h"
#include "SprayIcons.h"
#include <string_view>

class Item;
class Player;

namespace Sprays
{
    // Tells the Mados client that this realm has sprays: 0 while it has none, else 1 plus ten times the
    // seconds between two sprays. Any other client keeps it unread.
    constexpr uint32 WORLD_STATE = 45120;

    // The emblems the client has pictures for: Emblem01 to Emblem12.
    constexpr uint32 EMBLEMS = 12;

    TC_GAME_API uint32 GetWorldState();

    // CCGAMEREQ "SPRAY:<argument>".
    TC_GAME_API void HandleRequest(Player* player, std::string_view argument);
    // CMSG_OPEN_ITEM, any thread: true when the item is the Random Spray, which Update then opens.
    TC_GAME_API bool OpenBox(Player const* player, Item const* item);
    // Opens boxes; and once a second shows sprays to those who came near them and takes away what is over.
    TC_GAME_API void Update(uint32 diff);
    // The configuration was read, at the start or by .reload config. After a reload everyone online learns
    // whether there are sprays, and how fast.
    TC_GAME_API void OnConfigLoad(bool reload);
    TC_GAME_API void OnLogout(Player const* player);
}

#endif
