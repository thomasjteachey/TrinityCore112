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

#ifndef TRINITY_PLAYERBOT_OBC_CLONE_H
#define TRINITY_PLAYERBOT_OBC_CLONE_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"

#include <functional>
#include <string>
#include <vector>

class Battleground;
class Map;
class Player;
class WorldSession;

namespace playerbot
{
// Obsidian Colosseum "Dark <name>" clone mirror.
//
// When a real human joins an in-progress Obsidian Colosseum (BATTLEGROUND_OBC)
// instance, this manager creates a transient in-memory copy of that human's
// character - gear, active talents, glyphs, level, skills, and spells - on the
// OPPOSITE team of the same instance under normal playerbot PvP control, and
// displays it as "Dark <name>". It has no account or character-database row.
// When the human leaves, logs out, or the match ends, the clone is destroyed.
// A killing blow between counterparts grants the killer Bloodlust (2825) for
// 60 seconds.
//
// Everything lives in the scripts/playerbot lib and is driven by the world
// update tick plus the OnPVPKill / OnLogout player-script hooks, so the
// game-lib BattlegroundOBC class needs no knowledge of it.
class PlayerbotObcCloneManager
{
public:
    static void LoadConfig();

    // Compatibility hook; transient clones cannot survive a process restart.
    static void OnStartupSweep();

    // The guild every copy made here wears (Playerbot.Pvp.GuildName). 0 while
    // it is disabled or has not been resolved yet. A copy is never a real
    // member - it has no character row to be one with - so this is the id its
    // guild field carries and nothing more; the PvP-only characters the copies
    // are made from hold the real membership.
    static uint32 GetBotGuildId();

    // Destroy transient clones while map and battleground services are still alive.
    static void OnShutdown();

    // World-thread tick: provision clones for un-mirrored humans and tear down
    // clones whose human counterpart has left.
    static void OnWorldUpdate(uint32 diffMs);

    // Grant Bloodlust to the killer when a human and their own clone trade a
    // killing blow.
    static void OnPvpKill(Player* killer, Player* killed);

    // Tear down a human's clone immediately when the human logs out.
    static void OnPlayerLogout(Player const* player);

    // True while the given player is a live Obsidian Colosseum clone.
    static bool IsActiveClone(Player const* player);

    // Create and manage explicitly requested transient copies for private
    // custom games. The source character is never moved or modified.
    static Player* CreateCustomGameClone(Player* source, Battleground* bg, uint32 team, std::string const& displayPrefix);
    static bool QueueCustomGameClone(ObjectGuid sourceGuid, WorldSession* callbackSession, Battleground* bg,
        uint32 team, std::string const& displayPrefix);

    // Load a character that is not logged in into a temporary Player that never
    // enters the world, and hand it to onResolved as a clone source. It is
    // destroyed as soon as onResolved returns, so keep nothing from it but the
    // clones made from it. A character that logged in meanwhile is handed over
    // live instead. onResolved runs once when the load completes - with nullptr
    // if the character could not be loaded - on whichever thread next updates
    // callbackSession. If that session is gone first it never runs, so a caller
    // waiting on it needs its own timeout. Returns false, and never calls
    // onResolved, when nothing could be queued.
    static bool LoadOfflineCloneSource(ObjectGuid sourceGuid, WorldSession* callbackSession,
        std::function<void(Player* source)> onResolved);

    // The same load with no callback session: onResolved runs on the WORLD
    // thread, from OnWorldUpdate, while no map is updating - so it may put a
    // copy on any map. A session's callback can run on a map thread, where
    // Player::Create and LoadFromDB (both link into some other map) are unsafe.
    // World thread only.
    static bool LoadOfflineCloneSourceOnWorldThread(ObjectGuid sourceGuid,
        std::function<void(Player* source)> onResolved);

    // Open-world copies: the transient bounty hunters (PlayerbotPveManager.cpp).
    // A copy of source standing at position on map - a continent, never a
    // battleground, dungeon or lobby - under the source's own name, immune to
    // creatures in both directions, never saved, and owned here until
    // DestroyWorldClone. The PvE manager decides what it does and when it goes.
    // World thread only.
    //
    // A hired likeness (Custom/custom_hirelings.cpp) differs in two ways: it is
    // there to fight creatures, so it is not immune to them, and it goes by
    // displayName, so nobody mistakes it for the player it was copied from.
    static Player* CreateWorldClone(Player* source, Map* map, Position const& position,
        bool immuneToCreatures = true, std::string const& displayName = "");
    static bool DestroyWorldClone(ObjectGuid cloneGuid);
    // team 0 = every clone of the instance; otherwise only that team's
    // (the Violet Hold driver tears the enemy wave down between waves and
    // leaves the party's Fellowship allies standing).
    static void DestroyCustomGameClones(uint32 battlegroundInstanceId, uint32 team = 0);

    // The live custom-game clones seated in one battleground instance, for
    // callers that keep a roster topped up (the battleground fill driver):
    // which side each stands on and whom it copies, so the same source is not
    // dealt twice into one match.
    struct CustomGameCloneInfo
    {
        ObjectGuid cloneGuid;
        ObjectGuid sourceGuid;
        uint32 team = 0;
    };
    static std::vector<CustomGameCloneInfo> GetCustomGameClones(uint32 battlegroundInstanceId);

    // Tear down one specific clone. False when the guid is not a live
    // custom-game clone (already gone, or never one), or while its arena is
    // preparing/in progress. Arena clones remain until the result state.
    static bool DestroyCustomGameClone(ObjectGuid cloneGuid);

    // Resource-governor load shedding: remove a single clone from a running
    // custom match. Live arenas refuse shedding; other matches pick the team
    // currently fielding more clones and prefer a dead clone. Returns true
    // when a clone was removed.
    static bool ShedOneCustomGameClone(uint32 battlegroundInstanceId);

    // Create inert, transient roster previews in a private custom-game lobby.
    // rosterSlotId identifies one requested copy, allowing the same source
    // character to appear more than once in a lobby roster.
    static bool QueueCustomGameLobbyClone(ObjectGuid sourceGuid, WorldSession* callbackSession, uint32 mapId,
        uint32 lobbyInstanceId, uint32 rosterSlotId, uint32 team, bool isPlayerbot, Position const& position,
        std::string const& displayPrefix);
    static void SetCustomGameLobbyClonePosition(uint32 lobbyInstanceId, uint32 rosterSlotId, Position const& position);
    static void DestroyCustomGameLobbyClone(uint32 lobbyInstanceId, uint32 rosterSlotId);
    static void DestroyCustomGameLobbyClones(uint32 lobbyInstanceId);
};
}

#endif
